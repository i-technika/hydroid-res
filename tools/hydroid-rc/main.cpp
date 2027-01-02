// hydroid-rc: compiles an Android res/ folder into a .hrt file (ResourceTable::addHrt), writes the
// constants that code names its resources by (Constants.h), and prints such a folder or file as
// `aapt2 dump resources` does, its XML files as `aapt2 dump xmltree` does, the values of it that a
// device picks, or what a file names of other packages. It also makes the .hrt file of the
// framework smaller (Shrink.h).

#include "core/FileOffsetBits.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "Constants.h"
#include "Shrink.h"
#include "core/Formats.h"
#include "core/FullPath.h"
#include "core/PackageImage.h"
#include "hydroid/res/Config.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Value.h"
#include "hydroid/res/ValueParser.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"

namespace {

namespace fs = std::filesystem;
namespace rc = hydroid::rc;
namespace res = hydroid::res;
using res::detail::extended;
using res::detail::fullPath;

int usage() {
  std::fprintf(
      stderr,
      "usage: hydroid-rc --version\n"
      "       hydroid-rc compile <res-folder> -o <file.hrt> [--files <folder>]\n"
      "                       [--package-id <id>] [--min-sdk <api>]\n"
      "                       [--library <res-folder>]... [--framework <res>] [-I <res>]...\n"
      "                       [--feature-flags <flag=true|false,...>]... [<R>] [<package>]\n"
      "       hydroid-rc constants <res> <R> [--package-id <id>]\n"
      "                       [--library <res-folder>]... [--framework <res>] [-I <res>]...\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc dump <res> [--package-id <id>] [--framework <res>] [-I <res>]...\n"
      "                       [--library <res-folder>]...\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc xmltree <res> [--file <path>]... [--package-id <id>]\n"
      "                       [--min-sdk <api>] [--framework <res>] [-I <res>]...\n"
      "                       [--library <res-folder>]...\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc pick <res> <qualifiers> [--locales <tag,...>]\n"
      "                       [--locale-config <file>] [--package-id <id>]\n"
      "                       [--library <res-folder>]... [--framework <res>] [-I <res>]...\n"
      "                       [--feature-flags <flag=true|false,...>]... [--resolve]\n"
      "                       [--then <qualifiers> [--locales <tag,...>]]... [<package>]\n"
      "       hydroid-rc needs <file.hrt>\n"
      "       hydroid-rc shrink <framework.hrt> -o <file.hrt> [--keep <file>]...\n"
      "                       [--files-from <folder> --files <folder>]\n"
      "  <res>  a res/ folder, or a .hrt file that compile made of one, which has its\n"
      "        package, --package-id, --min-sdk, --feature-flags and --library in it, so\n"
      "        that none is given.\n"
      "        This and any other path that starts with - is given as ./-name\n"
      "  <R>  [--r-swift <file>] [--r-cpp <file>] [--r-csharp <file>]\n"
      "        [--r-namespace <name>] [--r-public]\n"
      "  compile  loads the folder as <package> (com.example by default), and writes it\n"
      "        to the .hrt file, which loads at once. The package android is the\n"
      "        framework, which is loaded with the id 01 and its feature flags. Neither\n"
      "        this nor what follows writes to a res/ folder or .hrt file that it is made\n"
      "        from.\n"
      "        A run that is killed can leave a hydroid-rc-*.tmp file beside what it was\n"
      "        writing, in the folder of --files too. That file can be deleted\n"
      "    --files  the folder to copy the images, fonts and raw files to, which the .hrt\n"
      "        file has only the paths of, each to its path in the APK\n"
      "        (res/drawable-hdpi-v4/icon.png), but as it is in <res-folder>: aapt2 packs\n"
      "        PNGs anew, and takes the border off a .9.png. What is there already stays,\n"
      "        but for those files\n"
      "    --r-swift, --r-cpp, --r-csharp  a file to write the ids to, as constants of that\n"
      "        language: R.string.title, R::string::title and R.String.title, and of a\n"
      "        <declare-styleable> its attributes and the place of each, as Android's R has\n"
      "        them. They are good with this .hrt file alone, and not where it is linked\n"
      "        again as it loads (relink). In a name, what an identifier cannot have is an\n"
      "        underscore (Theme_App). A file that has them already is left as it is, with\n"
      "        its time\n"
      "    --r-namespace  what R is put in, as app or app.views: a namespace, and in Swift\n"
      "        an enum\n"
      "    --r-public  R is public, in Swift and C#, and not of its module alone\n"
      "  constants  loads it so too, and writes the files of <R> alone, one at least. Those\n"
      "        of the package android have what is public in it, as android.R\n"
      "  dump  loads the folder so too, and prints it as `aapt2 dump resources` prints\n"
      "        an APK\n"
      "  xmltree  loads it so too, and prints its XML files as `aapt2 dump xmltree` prints\n"
      "        them, each after a line \"# \" and its path in the APK, in the order of those\n"
      "    --file  only the file of that path (res/layout/main.xml), with no such line\n"
      "    --min-sdk  the app's minSdkVersion. Up to 29, and with none given, a <gradient>\n"
      "        with no android:angle is given one of 0. Not for the package android,\n"
      "        which has its own\n"
      "  pick  loads it so too, and prints the value each resource has on the device\n"
      "        that <qualifiers> describe as a folder name does (ko-rKR-land-xhdpi; \"\"\n"
      "        for none), and whose languages, the most wanted first, are the BCP 47\n"
      "        tags of --locales (ko-KR,en-US): first the locale it reads them in, then\n"
      "        a line for each resource, with the configuration of its value. Without a\n"
      "        version (v34) among the qualifiers, the device is of API %d.%d; with one,\n"
      "        of that one, even where a folder so named is of a later (night-v4)\n"
      "    --locale-config  the app's LocaleConfig (res/xml/locales_config.xml), which\n"
      "        the resources are given after the first device, as Android gives it, if\n"
      "        that has more than one language: with a default locale, the devices\n"
      "        after it may read them in more than one\n"
      "    --library  the res/ folder of an Android library that the app uses, unpacked\n"
      "        from its .aar file, as AppCompat's, whose resources become the package's\n"
      "        own, as the Android Gradle plugin merges them. Each --library adds one, and\n"
      "        what it has is taken over that of those after it, and what the folder has\n"
      "        over that of all. Not for the package android\n"
      "    --framework  the res/ folder of the Android framework (framework/res), whose\n"
      "        resources the folder may name as @android:, or a .hrt file of it. A .hrt\n"
      "        file needs the one it was compiled with\n"
      "    -I  a package whose resources the folder may name, as @com.lib:string/s: a\n"
      "        .hrt file of it, or of the framework its res/ folder too. No other folder,\n"
      "        as one does not say its package and id: compile it first. Each -I adds one,\n"
      "        in the order given, after that of --framework, so that one that names\n"
      "        something of another goes after it. No two may have the same name or id\n"
      "    --package-id  the id of the package, from 0x7f, which it is by default, to\n"
      "        0xff, as 0x80 or 128: a library is given one that no other package has. Not\n"
      "        for the package android, which has its own\n"
      "    --feature-flags  the feature flags the folder may name in\n"
      "        android:featureFlag, and whether each is on, as aapt2 takes them\n"
      "        (a.b=true,c.d:ro=false), but that one without :ro is as one with it, and\n"
      "        @<file> is not read. Of a flag given twice the last counts. Not for the\n"
      "        package android, which has its own\n"
      "    --resolve  after a value that is a reference, \" -> \" and the value it leads\n"
      "        to on the device\n"
      "    --then  a device the same resources are then set to, of the languages of\n"
      "        the one before, its --locales and the locale of its qualifiers, unless\n"
      "        it names others: a language in its qualifiers, which drops the --locales\n"
      "        before, or --locales. pick prints the lines of each device in turn,\n"
      "        each starting with its locale\n"
      "  needs  prints the resources of other packages that a .hrt file names, which must\n"
      "        be there for it to be linked again as it loads (relink): a line for each,\n"
      "        as com.example:string/title, with PUBLIC if it was public as the file was\n"
      "        compiled, and of an <attr> the formats it took. Under that is each <enum>\n"
      "        or <flag> of it that the file uses, with its value, and where it takes a\n"
      "        text too, each that the file gives it, as a string of JSON. Where such a\n"
      "        text is the name of an <enum> or <flag> now, the file is not linked again\n"
      "        either. None of the packages has to be there, so no --framework or -I is\n"
      "        given\n"
      "  shrink  writes the .hrt file of the framework to another with only what is public\n"
      "        in it, which an app may name, and what that leads to, all with the same ids\n"
      "        and values. The app has that one in place of the whole one, and is compiled\n"
      "        with it. A .hrt file compiled with the whole one is linked again as it loads\n"
      "        (relink), or compiled again\n"
      "    --keep  a file that names resources to keep too, as android:string/ok, one in\n"
      "        each line, as needs prints them. Those of another package, lines that start\n"
      "        with # or a space and what follows a space in a line are passed over. Each\n"
      "        --keep adds one\n"
      "    --files-from  the folder that has the images, fonts and raw files of the whole\n"
      "        one, each at its path in the APK, as --files of compile copies them and a\n"
      "        release has them in files/\n"
      "    --files  the folder to copy those of them to that are still named\n",
      res::kEmulatedSdkVersion, res::kEmulatedMinorVersion);
  return 2;
}

// The UTF-8 text of an argument, whether u8string() returns std::string (C++17) or std::u8string.
std::string utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

// A package that is loaded before another, which may name what is in it: the res/ folder of the
// framework or a .hrt file, and the option that gives it, --framework or -I. To mayWrite also the
// folder of a --library.
struct Given {
  fs::path path;
  const char* option;
};

// What to load: the res/ folder of the package `package`, with the id `id` and `options`, or a .hrt
// file, and those before it, in their order.
struct Input {
  fs::path from;
  std::vector<Given> with;
  std::string package = "com.example";
  uint8_t id = res::kAppPackageId;
  res::LoadOptions options;
};

// What the arguments say of an Input, as they give it.
struct PackageArgs {
  std::optional<std::string> package;
  std::optional<fs::path> id;
  std::optional<int> minSdk;
  std::vector<fs::path> featureFlags;
  std::optional<fs::path> framework;
  std::vector<fs::path> includes;  // of each -I
  std::vector<fs::path> libraries;

  // That of the option `arg`, which may be given more than once, or nullptr.
  std::vector<fs::path>* listOf(const fs::path& arg) {
    return arg == "--feature-flags" ? &featureFlags
           : arg == "-I"            ? &includes
           : arg == "--library"     ? &libraries
                                    : nullptr;
  }
};

// Whether `path` is taken for a .hrt file: any file is, and what is named as one, that an error may
// say it is not there.
bool isHrt(const fs::path& path) {
  const fs::path at = extended(path, res::detail::kLongestFile);
  std::error_code error;
  if (fs::is_directory(at, error)) return false;
  return path.extension() == ".hrt" || fs::is_regular_file(at, error);
}

// The package id that `arg` gives, a number as aapt2 reads it, 0x80 or 128, and one that it takes
// too: from 0x7f to 0xff. Those before are the framework's, and those Android gives the shared
// libraries as it loads them, which aapt2 takes with --allow-reserved-package-id alone. nullopt,
// said on stderr, for another.
std::optional<uint8_t> packageIdOf(const fs::path& arg) {
  std::string text;
  try {
    text = utf8(arg);
  } catch (const std::system_error&) {
    std::cerr << "error: the package id is not Unicode text\n";
    return std::nullopt;
  }
  const std::optional<res::Value> number = res::parseInteger(text);
  if (!number) {
    std::cerr << "error: package id '" << text << "' is not a valid integer\n";
    return std::nullopt;
  }
  const auto id = static_cast<uint32_t>(number->intValue());
  if (id < res::kAppPackageId || id > 0xff) {
    std::cerr << "error: invalid package id " << text << ": it must be from 0x7f to 0xff\n";
    return std::nullopt;
  }
  return static_cast<uint8_t>(id);
}

// Gives `input` what the arguments say of its package and of those before it: its name, its id, the
// flags of each --feature-flags in turn, as aapt2 reads them, its --min-sdk and libraries. False,
// said on stderr, for an id or flags that are none, and for what a .hrt file has in it, or the
// package android of its own.
bool setPackage(Input& input, const PackageArgs& args) {
  if (args.framework) input.with.push_back({*args.framework, "--framework"});
  for (const fs::path& path : args.includes) input.with.push_back({path, "-I"});
  const std::vector<fs::path>& featureFlags = args.featureFlags;
  const std::optional<int> minSdk = args.minSdk;
  if (isHrt(input.from) &&
      (args.package || args.id || !featureFlags.empty() || minSdk || !args.libraries.empty())) {
    std::cerr << "error: a .hrt file has its package, package id, feature flags, minSdkVersion and "
                 "libraries in it\n";
    return false;
  }
  if (args.package) input.package = *args.package;
  if (!args.libraries.empty() && input.package == "android") {
    std::cerr << "error: the package android is loaded with no libraries\n";
    return false;
  }
  input.options.libraries = args.libraries;
  if (args.id) {
    if (input.package == "android") {
      std::cerr << "error: the package android is loaded with its own package id\n";
      return false;
    }
    const std::optional<uint8_t> id = packageIdOf(*args.id);
    if (!id) return false;
    input.id = *id;
  }
  if (minSdk) {
    if (input.package == "android") {
      std::cerr << "error: the package android is loaded with its own minSdkVersion\n";
      return false;
    }
    input.options.minSdk = *minSdk;
  }
  if (!featureFlags.empty() && input.package == "android") {
    std::cerr << "error: the package android is loaded with its own feature flags\n";
    return false;
  }
  for (const fs::path& arg : featureFlags) {
    std::string why;
    try {
      if (res::parseFeatureFlags(utf8(arg), input.options.featureFlags, &why)) continue;
    } catch (const std::system_error&) {
      why = "the feature flags are not Unicode text";
    }
    std::cerr << "error: " << why << '\n';
    return false;
  }
  return true;
}

// Whether the package android of `table` is Android's, and not a library loaded as it: it has the
// first two ids of android.R.attr, which never change, and which only a <public id=""> gives these
// two in that order.
bool hasFramework(const res::ResourceTable& table) {
  return table.find("android:attr/theme") == res::ResId{0x01010000} &&
         table.find("android:attr/label") == res::ResId{0x01010001};
}

// Loads the folder that an -I gives into `table`, as the framework. One says neither its package
// nor its id, minSdk or flags, and those of the framework alone are known, so any other is an
// error, as every folder is to aapt2's -I. False, with why in `errors`: what to give in its place
// goes before what is wrong with the folder, which of a library is that it is not the framework.
bool addIncludedFolder(res::ResourceTable& table, const fs::path& folder,
                       std::vector<res::Diagnostic>& errors) {
  std::error_code error;
  if (!fs::is_directory(extended(folder, res::detail::kLongestFile), error)) {
    errors.push_back({folder, 0, "not a folder"});
    return false;
  }
  if (table.package("android")) {
    errors.push_back({folder, 0,
                      "-I takes a folder for the framework alone, and the package android is "
                      "already loaded: give a library as the .hrt file that compile makes of its "
                      "folder"});
    return false;
  }
  std::vector<res::Diagnostic> ofFolder;
  const bool loaded = table.addFramework(folder, &ofFolder) && hasFramework(table);
  if (!loaded) {
    errors.push_back({folder, 0,
                      "not loaded as the framework, which -I takes a folder for: give a library as "
                      "the .hrt file that compile makes of its folder"});
  }
  errors.insert(errors.end(), ofFolder.begin(), ofFolder.end());
  return loaded;
}

// The table of `input`, whose last package is that of its folder or file. What there is to tell of
// the folders goes to stderr, of one that loads too: its strings too large for an APK, which aapt2
// prints as errors too, and goes on.
std::optional<res::ResourceTable> load(const Input& input) {
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  const auto addFramework = [&](const fs::path& from) {
    return isHrt(from) ? table.addHrt(from, &errors) : table.addFramework(from, &errors);
  };
  bool loaded = true;
  for (const Given& given : input.with) {
    // --framework says what its folder is.
    const bool isIncluded = given.option == std::string_view("-I") && !isHrt(given.path);
    loaded = isIncluded ? addIncludedFolder(table, given.path, errors) : addFramework(given.path);
    if (!loaded) break;
  }
  if (loaded) {
    loaded = isHrt(input.from) || input.package == "android"
                 ? addFramework(input.from)
                 : table.addPackage(input.from, input.package, input.id, input.options, &errors);
  }
  for (const res::Diagnostic& e : errors) std::cerr << "error: " << e << '\n';
  if (!loaded) return std::nullopt;
  return table;
}

// What `error` says, in English. message() of an error of Windows is in the language of the system
// and its ANSI code page, which no reader takes beside a path in UTF-8 (#410), so one is given as
// the error of C++ it stands for, and by its number, as it stands for one with others.
std::string described(const std::error_code& error) {
  const std::error_condition condition = error.default_error_condition();
  if (condition.category() != std::generic_category()) {
    return "error " + std::to_string(error.value()) + " of the system";
  }
  std::string text = condition.message();
#ifdef _WIN32
  if (error.category() == std::system_category()) {
    text += " (Windows error " + std::to_string(error.value()) + ")";
  }
#endif
  return text;
}

// An error of the file system about `path`, on stderr. Always false.
bool failed(const char* what, const fs::path& path, const std::error_code& error) {
  std::cerr << "error: "
            << res::Diagnostic{path, 0, std::string("cannot ") + what + ": " + described(error)}
            << '\n';
  return false;
}

// Something of `path` that is no error, on stderr.
void warn(const fs::path& path, const char* what) {
  std::cerr << "warning: " << res::Diagnostic{path, 0, what} << '\n';
}

// Why the last function of <cstdio> failed.
std::error_code lastError() { return {errno != 0 ? errno : EIO, std::generic_category()}; }

// Opens a file to read, which others may have open too.
std::FILE* openFile(const fs::path& path) {
#ifdef _WIN32
  return _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
#else
  return std::fopen(path.c_str(), "rb");
#endif
}

// Removes a file. Not by fs::remove, which with the msvcrt.dll that a MinGW may build for finds
// none at a path as extended() gives it.
void removeFile(const fs::path& path) {
#ifdef _WIN32
  _wremove(path.c_str());
#else
  std::remove(path.c_str());
#endif
}

// Makes a file to write, or fails with EEXIST if there is one, or anything else, of that name.
std::FILE* createFile(const fs::path& path) {
#ifdef _WIN32
  // Not by the mode x, which that msvcrt.dll does not know.
  int file = -1;
  const int flags = _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT;
  if (const int why = _wsopen_s(&file, path.c_str(), flags, _SH_DENYNO, _S_IREAD | _S_IWRITE)) {
    errno = why;
    return nullptr;
  }
  std::FILE* const out = _wfdopen(file, L"wb");
  if (!out) {
    const int why = errno;
    _close(file);
    removeFile(path);
    errno = why;
  }
  return out;
#else
  return std::fopen(path.c_str(), "wbx");
#endif
}

// A file that takes the place of the one at `to`, if any, once it is whole. Until then it is one
// beside it, of a name that is this process's and that nothing had (#407). So a program that has
// the one before mapped keeps it whole, and one that opens it finds one or the other, whole, also
// where several processes write it. It has the permissions of any new file.
class NewFile {
 public:
  // With paths of any length, as that of the temporary file may be too long where `to` is not.
  explicit NewFile(const fs::path& to) : to_(extended(to)) {
#ifdef _WIN32
    const int process = _getpid();
#else
    const int process = getpid();
#endif
    const std::string name = "hydroid-rc-" + std::to_string(process) + "-";
    for (int i = 0;; i++) {
      written_ = extended(to.parent_path() / (name + std::to_string(i) + ".tmp"));
      file_ = createFile(written_);
      isThere_ = file_ != nullptr;
      if (isThere_) return;
      const std::error_code error = lastError();
      if (error == std::errc::file_exists) continue;
      error_ = error;
      return;
    }
  }
  NewFile(const NewFile&) = delete;
  NewFile& operator=(const NewFile&) = delete;
  ~NewFile() {
    if (file_) std::fclose(file_);
    if (isThere_) removeFile(written_);
  }

  // Whether it took them, and those before.
  bool write(const char* bytes, size_t size) {
    if (!error_ && std::fwrite(bytes, 1, size, file_) != size) error_ = lastError();
    return !error_;
  }

  // Puts it at `to`, unless something failed, here or before, which is returned.
  std::error_code place() {
    if (file_ && std::fclose(std::exchange(file_, nullptr)) != 0 && !error_) error_ = lastError();
    if (error_) return error_;
    fs::rename(written_, to_, error_);
#ifdef _WIN32
    // Windows refuses it while another process puts its own there, or has it open for a moment.
    for (int ms = 1; error_ == std::errc::permission_denied && ms <= 512; ms *= 2) {
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      fs::rename(written_, to_, error_);
    }
#endif
    isThere_ = static_cast<bool>(error_);
    return error_;
  }

 private:
  fs::path to_;
  fs::path written_;
  std::FILE* file_ = nullptr;
  bool isThere_ = false;  // whether there is one at written_ that this made
  std::error_code error_;
};

// `path`, of which only a part may be there, absolute and with the links of that part followed. But
// MinGW's libstdc++ follows none, so what it builds does not see that -o or --files leads through a
// symbolic link or a junction to the res/ folder that is compiled, or to one of Input::with. Nor
// does it with that msvcrt.dll for a path given as \\?\, where the file system finds nothing.
fs::path resolved(const fs::path& path) {
  std::error_code error;
  // Absolute first: of a relative one with nothing there weakly_canonical may leave it relative.
  fs::path at = fullPath(path);
  if (fs::path followed = fs::weakly_canonical(at, error); !error) return followed;
  return at;
}

// The folder that the file at `path` is in, or would be: of "a.hrt", the one this runs in.
fs::path folderOf(const fs::path& path) { return fullPath(path).parent_path(); }

// Whether the folder at `path`, which need not be there, is the folder `of` or in it, whatever the
// two are written as: through links that resolved() follows, and in another case where that names
// the same.
bool isIn(const fs::path& path, const fs::path& of) {
  fs::path at = resolved(path);
  while (true) {
    std::error_code error;
    if (fs::equivalent(at, of, error)) return true;
    fs::path parent = at.parent_path();
    if (parent == at) return false;
    at = std::move(parent);
  }
}

// Whether a file named `a` may be the one named `b` in the same folder. Where most disks take a
// name in any case, one is taken so, of ASCII at least.
bool isSameName(const fs::path& a, const fs::path& b) {
#if defined(_WIN32)
  return _wcsicmp(a.c_str(), b.c_str()) == 0;
#elif defined(__APPLE__)
  return strcasecmp(a.c_str(), b.c_str()) == 0;
#else
  return a == b;
#endif
}

// Whether what is at `a` and at `b` is one file, also through a link or by another form of a name.
bool isOneFile(const fs::path& a, const fs::path& b) {
#ifdef __linux__
  // Not by fs::equivalent, which looks at one and then the other. In between, another hydroid-rc
  // may put its files at both, and ext4 gives the number of the file that was at `a` to the next
  // one made, so that the new one at `b` may have it (#448). While a file is held open its number
  // is not free. Folders are not replaced so. APFS gives no number again, and NTFS only once it
  // has used the same record some 65,000 times.
  const int held = open(a.c_str(), O_PATH | O_CLOEXEC);
  if (held < 0) return false;
  struct stat x = {};
  struct stat y = {};
  static_assert(sizeof(x.st_ino) == 8, "FileOffsetBits.h is not the first include");
  const bool isOne = fstat(held, &x) == 0 && stat(b.c_str(), &y) == 0 && x.st_dev == y.st_dev &&
                     x.st_ino == y.st_ino;
  close(held);
  return isOne;
#else
  std::error_code error;
  return fs::equivalent(a, b, error);
#endif
}

// Whether the files at `a` and `b`, neither of which need be there, are one, as isIn has it.
bool isSame(const fs::path& a, const fs::path& b) {
  if (isOneFile(a, b)) return true;
  if (!isSameName(fullPath(a).filename(), fullPath(b).filename())) return false;
  // Up to a folder that is there, by the names of those that are not.
  fs::path x = resolved(folderOf(a));
  fs::path y = resolved(folderOf(b));
  std::error_code error;
  while (!fs::equivalent(x, y, error)) {
    if (!isSameName(x.filename(), y.filename())) return false;
    fs::path up = x.parent_path();
    if (up == x) return false;
    x = std::move(up);
    y = y.parent_path();
  }
  return true;
}

// Copies the bytes of a file, but not its permissions: a copy that is read-only could not be
// written again on Windows (#408).
bool copyFile(const fs::path& from, const fs::path& to) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> in(openFile(from), &std::fclose);
  if (!in) return failed("read the file", from, lastError());
  NewFile out(to);
  std::vector<char> bytes(size_t{1} << 16);
  size_t size = 0;
  do {
    size = std::fread(bytes.data(), 1, bytes.size(), in.get());
    if (std::ferror(in.get())) return failed("read the file", from, lastError());
  } while (size > 0 && out.write(bytes.data(), size));
  const std::error_code error = out.place();
  return !error || failed("copy the file here", to, error);
}

// The path that a file of a package is copied to under `to`, or nullopt for an XML file, which the
// .hrt file has in it.
std::optional<fs::path> copyOf(const res::FileRef& file, const fs::path& to) {
  if (file.type == res::FileType::Xml) return std::nullopt;
  // With no / on Windows, which is no separator in a path that starts with \\?\.
  return (to / fs::u8path(file.path.view())).make_preferred();
}

// A file that compile or constants writes: what it is, for an error, and the option that gives it.
struct Output {
  fs::path path;
  std::string what;
  std::string option;
};

// Whether `package` may be written to `outputs` and its files to `files`: not over what it is made
// from, nor into a res/ folder it is made from, where the next compile would find another resource,
// nor the one over the other (#409, #423). If not, why is said on stderr.
bool mayWrite(const res::Package& package, const Input& input, const std::vector<Output>& outputs,
              const std::optional<fs::path>& files) {
  const auto refuse = [](const fs::path& path, const std::string& why) {
    std::cerr << "error: " << res::Diagnostic{path, 0, why} << '\n';
    return false;
  };
  // Why `output` is not written, after its name: "would <why>: give <its option> another".
  const auto refuseOutput = [&](const Output& output, const std::string& why) {
    return refuse(output.path,
                  output.what + " would " + why + ": give " + output.option + " another");
  };
  std::vector<Given> withFiles;
  std::vector<Given> withFolders;
  for (const Given& given : input.with) {
    (isHrt(given.path) ? withFiles : withFolders).push_back(given);
  }
  for (const fs::path& library : input.options.libraries) {
    withFolders.push_back({library, "--library"});
  }
  for (const Output& output : outputs) {
    if (isHrt(input.from)) {
      if (isSame(output.path, input.from)) {
        return refuseOutput(output, "replace the file it is made from");
      }
    } else if (isIn(folderOf(output.path), input.from)) {
      return refuseOutput(output, "be put in the folder it is made from");
    }
    for (const Given& given : withFiles) {
      if (isSame(output.path, given.path)) {
        return refuseOutput(output, std::string("replace that of ") + given.option);
      }
    }
    for (const Given& given : withFolders) {
      if (isIn(folderOf(output.path), given.path)) {
        return refuseOutput(output, std::string("be put in the folder of ") + given.option);
      }
    }
    for (const Output& other : outputs) {
      if (&other == &output) break;
      if (isSame(output.path, other.path)) {
        return refuseOutput(output, "replace that of " + other.option);
      }
    }
  }
  if (!files) return true;
  const bool isFromFile = isHrt(input.from);
  std::set<fs::path> folders = {*files / "res"};
  for (const res::FileRef& file : package.files) {
    const std::optional<fs::path> copy = copyOf(file, *files);
    if (!copy) continue;
    folders.insert(copy->parent_path());
    for (const Output& output : outputs) {
      if (isSame(*copy, output.path)) {
        return refuseOutput(output, "replace a file that --files copies");
      }
    }
    if (isFromFile && isSame(*copy, input.from)) {
      return refuse(*copy, "a copy would replace the file it is made from: give --files another");
    }
    for (const Given& given : withFiles) {
      if (isSame(*copy, given.path)) {
        return refuse(*copy, std::string("a copy would replace the file of ") + given.option +
                                 ": give --files another");
      }
    }
  }
  for (const fs::path& folder : folders) {
    if (isIn(folder, input.from)) {
      return refuse(folder,
                    "the files would be copied into the folder they are from: give --files "
                    "another");
    }
    for (const Given& given : withFolders) {
      if (isIn(folder, given.path)) {
        return refuse(folder, std::string("the files would be copied into the folder of ") +
                                  given.option + ": give --files another");
      }
    }
  }
  return true;
}

// Where `file` is: in the folder of `input`, or else in the first of its libraries that has it.
fs::path sourceOf(const res::FileRef& file, const Input& input) {
  const fs::path source = fs::u8path(file.source.view());
  const fs::path own = input.from / source;
  std::error_code error;
  if (fs::exists(extended(own, res::detail::kLongestFile), error)) return own;
  for (const fs::path& library : input.options.libraries) {
    fs::path path = library / source;
    if (fs::exists(extended(path, res::detail::kLongestFile), error)) return path;
  }
  return own;  // gone since it was read, which the copy tells of
}

// Copies the files of `package` that a .hrt file has only the paths of, each from where `source`
// says to its path in the APK under `to`. They are copied as they are there, which for those of a
// res/ folder is not all that aapt2 does: it packs PNGs anew, and makes the border of a .9.png a
// chunk of its own.
bool copyFiles(const res::Package& package,
               const std::function<fs::path(const res::FileRef&)>& source, const fs::path& to) {
  for (const res::FileRef& file : package.files) {
    const std::optional<fs::path> target = copyOf(file, to);
    if (!target) continue;
    // Only what is too long otherwise, as with that msvcrt.dll the file system finds no folder at a
    // path as extended() gives it.
    std::error_code error;
    fs::create_directories(extended(target->parent_path(), res::detail::kLongestFolder), error);
    if (error) return failed("copy the file here", *target, error);
    if (!copyFile(source(file), *target)) return false;
  }
  return true;
}

// The files of constants to write, as the arguments give them.
struct RArgs {
  std::optional<fs::path> swift;
  std::optional<fs::path> cpp;
  std::optional<fs::path> csharp;
  std::optional<fs::path> in;  // --r-namespace
  bool isPublic = false;
};

// A file of constants, and its text.
struct CodeFile {
  rc::Language language;
  Output output;
  std::string text;
};

// The files that `args` gives, with no text yet.
std::vector<CodeFile> codeFilesOf(const RArgs& args) {
  std::vector<CodeFile> files;
  const auto add = [&](rc::Language language, const std::optional<fs::path>& path,
                       const char* option) {
    if (path) files.push_back({language, {*path, "the file of constants", option}, {}});
  };
  add(rc::Language::Swift, args.swift, "--r-swift");
  add(rc::Language::Cpp, args.cpp, "--r-cpp");
  add(rc::Language::CSharp, args.csharp, "--r-csharp");
  return files;
}

// Gives each of `files` the constants of the last package of `table`. False, said on stderr, for a
// --r-namespace that is no name, and for two resources that would have one.
bool makeCode(const res::ResourceTable& table, const RArgs& args, std::vector<CodeFile>& files) {
  if (files.empty()) return true;
  rc::CodeOptions options;
  options.isPublic = args.isPublic;
  if (args.in) {
    std::optional<std::vector<std::string>> in;
    try {
      in = rc::parseNamespace(utf8(*args.in));
    } catch (const std::system_error&) {
      // Not Unicode text, and so none.
    }
    if (!in) {
      std::cerr << "error: --r-namespace takes a name, as app or app.views\n";
      return false;
    }
    options.in = std::move(*in);
  }
  const rc::Constants constants = rc::constantsOf(table, table.packages().back());
  for (CodeFile& file : files) {
    std::vector<std::string> errors;
    std::optional<std::string> text = rc::codeOf(constants, file.language, options, errors);
    for (const std::string& error : errors) std::cerr << "error: " << error << '\n';
    if (!text) return false;
    file.text = std::move(*text);
  }
  return true;
}

// Whether the file at `path` is there, with `text` in it and no more.
bool hasText(const fs::path& path, std::string_view text) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> in(openFile(extended(path)), &std::fclose);
  if (!in) return false;
  // One byte more than there should be, to see that there is none.
  std::string there(text.size() + 1, '\0');
  there.resize(std::fread(there.data(), 1, there.size(), in.get()));
  return !std::ferror(in.get()) && there == text;
}

// Puts `bytes` at `to`, whole or not at all.
bool writeFile(const fs::path& to, std::string_view bytes) {
  NewFile out(to);
  out.write(bytes.data(), bytes.size());
  const std::error_code error = out.place();
  return !error || failed("write the file", to, error);
}

// Writes those that are not there as they should be. The others keep their time, so that a build
// does not compile again all that includes them.
bool writeFiles(const std::vector<CodeFile>& files) {
  for (const CodeFile& file : files) {
    if (!hasText(file.output.path, file.text) && !writeFile(file.output.path, file.text)) {
      return false;
    }
  }
  return true;
}

// The .hrt file goes last, so that where it is, the files are too. One that is likely of no use is
// told of, but no error, as it may be meant so (#412).
int compile(const Input& input, const fs::path& to, const std::optional<fs::path>& files,
            const RArgs& r) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  const res::Package& package = table->packages().back();
  std::vector<CodeFile> code = codeFilesOf(r);
  std::vector<Output> outputs = {{to, "the .hrt file", "-o"}};
  for (const CodeFile& file : code) outputs.push_back(file.output);
  if (!mayWrite(package, input, outputs, files) || !makeCode(*table, r, code)) return 1;
  const auto source = [&](const res::FileRef& file) { return sourceOf(file, input); };
  if (files && !copyFiles(package, source, *files)) return 1;
  if (!writeFiles(code) || !writeFile(to, res::toHrt(package))) return 1;
  if (package.types.empty()) warn(input.from, "no resources; expected a res/ folder");
  if ((res::detail::headerOf(package).flags & res::detail::kLeftAndroidAlone) != 0) {
    warn(to,
         "its XML files name something in the package android, so it does not load where that is "
         "loaded: compile it with --framework or -I for that");
  }
  return 0;
}

// Writes the files of constants of a folder or a .hrt file.
int constants(const Input& input, const RArgs& r) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  std::vector<CodeFile> code = codeFilesOf(r);
  std::vector<Output> outputs;
  for (const CodeFile& file : code) outputs.push_back(file.output);
  if (!mayWrite(table->packages().back(), input, outputs, std::nullopt)) return 1;
  return makeCode(*table, r, code) && writeFiles(code) ? 0 : 1;
}

int dump(const Input& input) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  res::dump(std::cout, table->packages().back());
  return 0;
}

// Prints the XML files of `files`, by their paths in the APK, or if it is empty all of them.
int xmltree(const Input& input, const std::vector<std::string>& files) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  const res::Package& package = table->packages().back();
  std::map<std::string_view, res::XmlNode> trees;
  for (const res::TypeTable& type : package.types) {
    for (const res::Entry& entry : type.entries) {
      for (const res::Candidate& candidate : entry.candidates) {
        if (const res::XmlNode root = res::xmlRoot(package, candidate.value)) {
          trees.emplace(package.files[candidate.value.index()].path, root);
        }
      }
    }
  }
  if (files.empty()) {
    for (const auto& [path, root] : trees) {
      std::cout << "# " << path << '\n';
      res::dump(std::cout, root);
    }
    return 0;
  }
  for (const std::string& file : files) {
    const auto found = trees.find(file);
    if (found == trees.end()) {
      std::cerr << "error: no XML file " << file << '\n';
      return 1;
    }
    res::dump(std::cout, found->second);
  }
  return 0;
}

// The '-' part of a folder name that is its version, as v21 or v36.1 are, or "" for none.
std::string_view versionPart(std::string_view qualifiers) {
  while (true) {
    const size_t dash = qualifiers.find('-');
    const std::string_view part = qualifiers.substr(0, dash);
    if (part.size() > 1 && (part[0] == 'v' || part[0] == 'V') && part[1] >= '0' && part[1] <= '9') {
      return part;
    }
    if (dash == std::string_view::npos) return {};
    qualifiers.remove_prefix(dash + 1);
  }
}

// The device of `qualifiers`, as parseConfig reads a folder name, but for the version that it
// raises to the first that knows a qualifier (night is night-v8, and night-v4 too): a device is
// of the version it says (v37 is 37.0), and of that of Version.h, through setConfiguration, if it
// says none.
// nullopt, said on stderr, for what is no folder name, and for a version no device has, which a
// folder may name only as it is raised: anydpi-v4.1 is anydpi-v21, but a minor version needs v36
// or later.
std::optional<res::Config> deviceOf(const std::string& qualifiers) {
  std::optional<res::Config> device = res::parseConfig(qualifiers);
  if (!device) {
    std::cerr << "error: not the qualifiers of a folder name: " << qualifiers << '\n';
    return std::nullopt;
  }
  std::optional<res::Config> version = res::Config();  // version 0, for none
  const std::string_view part = versionPart(qualifiers);
  if (!part.empty()) version = res::parseConfig(part);
  if (!version) {
    std::cerr << "error: not the version of a device: " << part
              << " (a minor version needs v36 or later)\n";
    return std::nullopt;
  }
  device->sdkVersion = version->sdkVersion;
  device->minorVersion = version->minorVersion;
  return device;
}

// "ko-KR,en-US" as the locales of setConfiguration.
std::optional<std::vector<res::Config>> localesOf(std::string_view tags) {
  std::vector<res::Config> locales;
  while (true) {
    const size_t comma = tags.find(',');
    const std::optional<res::Config> locale = res::parseLanguageTag(tags.substr(0, comma));
    if (!locale) return std::nullopt;
    locales.push_back(*locale);
    if (comma == std::string_view::npos) return locales;
    tags.remove_prefix(comma + 1);
  }
}

// A device as setConfiguration takes it.
struct Device {
  res::Config config;
  std::vector<res::Config> locales;
};

// `value` of `package` as `dump` prints it, the lines after its first indented under its resource.
void printValue(const res::Package& package, res::ResType type, const res::Value& value) {
  for (const char c : res::describe(package, type, value)) {
    std::cout << c;
    if (c == '\n') std::cout << "  ";
  }
}

// Prints what `resources` pick of the package `p`: the locale they chose, as "locale (ko-rKR)",
// then for each resource of the folder its line of `dump`, PUBLIC and all, followed by the
// configuration and the value it picked, or by "no value" if none matches. The lines that follow a
// style, array, plurals or attribute are indented under it. With `resolve`, a reference is followed
// by the configuration and the value it leads to, or by "not found".
void print(const res::Package& p, const res::Resources& resources, bool resolve) {
  const res::Config configuration = resources.configuration();
  res::Config locale;
  locale.lang = configuration.lang;
  locale.region = configuration.region;
  locale.script = configuration.script;
  locale.variant = configuration.variant;
  std::cout << "locale (" << res::toString(locale) << ")\n";
  for (const res::TypeTable& type : p.types) {
    if (type.type == res::ResType::Styleable) continue;  // left out of dump too
    for (const res::Entry& entry : type.entries) {
      const res::ResId id = res::makeResId(p.id, type.id, entry.id);
      char hex[16];
      std::snprintf(hex, sizeof hex, "0x%08x", static_cast<unsigned>(id));
      std::cout << "resource " << hex << ' ' << res::toString(type.type) << '/' << entry.name
                << (entry.isPublic ? " PUBLIC" : "");
      const res::Candidate* candidate = resources.candidate(id);
      if (candidate == nullptr) {
        std::cout << " no value\n";
        continue;
      }
      std::cout << " (" << res::toString(candidate->config) << ") ";
      printValue(p, type.type, candidate->value);
      if (resolve && candidate->value.kind() == res::ValueKind::Reference) {
        if (const std::optional<res::ResolvedValue> v = resources.getValue(id)) {
          std::cout << " -> (" << res::toString(v->candidate->config) << ") ";
          printValue(*v->package, v->package->typeWithId(res::typeId(v->id))->type, v->value);
        } else {
          std::cout << " -> not found";
        }
      }
      std::cout << '\n';
    }
  }
}

// What one Resources of the table picks as it is set to each of `devices` in turn, printed for
// each. As ContextImpl.setResources does, it is given `localeConfig`, if any, after the first,
// and only if that has more than one locale: an app first shown in one language never reads its
// resources in more, whatever the user adds later (golden/localeconfig's "fr then fr+es").
int pick(const Input& input, const std::vector<Device>& devices,
         const std::optional<res::LocaleConfig>& localeConfig, bool resolve) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  res::Resources resources(*table);
  for (size_t i = 0; i < devices.size(); i++) {
    resources.setConfiguration(devices[i].config, devices[i].locales);
    if (i == 0 && localeConfig && devices[i].locales.size() > 1) {
      resources.setLocaleConfig(*localeConfig);
    }
    print(table->packages().back(), resources, resolve);
  }
  return 0;
}

// `text` as a string of JSON, so that it is on one line, whatever reads that: a control character
// is escaped, as are U+2028 and U+2029, which end a line to some too.
std::string quoted(std::string_view text) {
  std::string out = "\"";
  const auto escape = [&out](unsigned codePoint) {
    char escaped[16];
    std::snprintf(escaped, sizeof escaped, "\\u%04x", codePoint);
    out += escaped;
  };
  for (size_t i = 0; i < text.size(); i++) {
    const auto at = [&](size_t place) {
      return place < text.size() ? static_cast<unsigned char>(text[place]) : 0u;
    };
    const unsigned c = at(i);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += text[i];
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\t') {
      out += "\\t";
    } else if (c < 0x20 || c == 0x7f) {
      escape(c);
    } else if (c == 0xc2 && at(i + 1) >= 0x80 && at(i + 1) < 0xa0) {  // U+0080 to U+009F
      escape(at(i + 1));
      i++;
    } else if (c == 0xe2 && at(i + 1) == 0x80 && (at(i + 2) == 0xa8 || at(i + 2) == 0xa9)) {
      escape(at(i + 2) == 0xa8 ? 0x2028 : 0x2029);
      i += 2;
    } else {
      out += text[i];
    }
  }
  return out + '"';
}

// Prints what the .hrt file `from` names of other packages, as the file itself says it, so that
// none of them has to be there: in the order of the packages, and of each in that of the types and
// then of the names. So files that name the same print the same, whatever the ids are. With that
// are the texts that may have become names, as relink() fails for them too.
int needs(const fs::path& from) {
  std::error_code error;
  if (fs::is_directory(extended(from, res::detail::kLongestFile), error)) {
    std::cerr << "error: needs takes a .hrt file, not a folder\n";
    return 1;
  }
  std::string why;
  const std::shared_ptr<const res::Package> package = res::detail::openHrt(from, false, &why);
  if (!package) {
    std::cerr << "error: " << res::Diagnostic{from, 0, why} << '\n';
    return 1;
  }
  // It may name more than this version knows of.
  why = res::detail::whyNotRelinked(*package);
  if (!why.empty()) {
    std::cerr << "error: " << res::Diagnostic{from, 0, why} << '\n';
    return 1;
  }
  std::map<res::ResId, std::set<std::string_view>> texts;
  for (const res::detail::GivenText& given : res::detail::textsGiven(*package)) {
    texts[given.attr].insert(given.text);
  }
  const res::detail::ImageHeader& header = res::detail::headerOf(*package);
  for (const res::detail::Dependency& of : header.dependencies) {
    for (const res::detail::Needed& needed : of.needs) {
      std::cout << of.name << ':' << res::toString(needed.type) << '/' << needed.name
                << (needed.isPublic ? " PUBLIC" : "");
      if (needed.formats != 0) {
        std::cout << " type=" << res::detail::formatsToString(needed.formats);
      }
      std::cout << '\n';
      for (const res::detail::NeededSymbol& symbol : needed.symbols) {
        const auto value = res::Value::integer(static_cast<int32_t>(symbol.value), symbol.format);
        std::cout << "  " << symbol.name << '='
                  << res::describe(*package, res::ResType::Attr, value) << '\n';
      }
      for (const std::string_view text : texts[needed.id]) {
        std::cout << "  " << quoted(text) << '\n';
      }
    }
  }
  if ((header.flags & res::detail::kLeftAndroidAlone) != 0) {
    warn(from,
         "its XML files name something in the package android that is not in the list, as it was "
         "compiled without that: compile it with --framework or -I for that");
  }
  return 0;
}

// Whether each file of `package` has a path in res/, as what is made of a res/ folder has: one that
// leads out of it would be copied over anything.
bool areFilesInRes(const res::Package& package) {
  return std::all_of(package.files.begin(), package.files.end(), [](const res::FileRef& file) {
    try {
      const fs::path path = fs::u8path(file.path.view());
      return !path.empty() && !path.has_root_path() && *path.begin() == "res" &&
             std::find(path.begin(), path.end(), "..") == path.end();
    } catch (const std::system_error&) {
      return false;  // not Unicode text
    }
  });
}

// The ids of the resources of `package` of `table` that the file `from`, of --keep, names. nullopt,
// with each line that names none said on stderr, if there is one, or the file cannot be read.
std::optional<std::vector<res::ResId>> keptBy(const fs::path& from, const res::ResourceTable& table,
                                              const res::Package& package) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> in(openFile(extended(from)), &std::fclose);
  if (!in) {
    failed("read the file", from, lastError());
    return std::nullopt;
  }
  std::string text;
  std::vector<char> bytes(size_t{1} << 16);
  while (const size_t size = std::fread(bytes.data(), 1, bytes.size(), in.get())) {
    text.append(bytes.data(), size);
  }
  if (std::ferror(in.get())) {
    failed("read the file", from, lastError());
    return std::nullopt;
  }
  const auto refuse = [&](int line, const std::string& why) {
    std::cerr << "error: " << res::Diagnostic{from, line, why} << '\n';
  };
  // What > writes in Windows PowerShell.
  if (text.substr(0, 2) == "\xff\xfe" || text.substr(0, 2) == "\xfe\xff") {
    refuse(0, "the file is UTF-16: write it in UTF-8");
    return std::nullopt;
  }
  bool isRight = true;
  std::vector<res::ResId> ids =
      rc::namedIn(text, table, package, [&](int line, const std::string& why) {
        refuse(line, why);
        isRight = false;
      });
  if (!isRight) return std::nullopt;
  return ids;
}

// Writes the framework of the .hrt file `from` to `to` without what no app can name, and what
// `keep` does not, and the files it has then from the folder `filesFrom` to `files`, if they are
// given. The .hrt file goes last, as that of compile.
int shrink(const fs::path& from, const fs::path& to, const std::vector<fs::path>& keep,
           const std::optional<fs::path>& filesFrom, const std::optional<fs::path>& files) {
  const auto refuse = [&](const std::string& why) {
    std::cerr << "error: " << res::Diagnostic{from, 0, why} << '\n';
    return 1;
  };
  std::error_code error;
  if (fs::is_directory(extended(from, res::detail::kLongestFile), error)) {
    std::cerr << "error: shrink takes a .hrt file, not a folder\n";
    return 1;
  }
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  const bool loaded = table.addHrt(from, &errors);
  for (const res::Diagnostic& e : errors) std::cerr << "error: " << e << '\n';
  if (!loaded) return 1;
  // An app names its own by ids and names that nothing here knows, from code as well.
  if (!hasFramework(table)) return refuse("not the framework, which is all that shrink takes");
  const res::Package& whole = table.packages().back();
  if (const std::string why = rc::whyNotShrunk(whole); !why.empty()) return refuse(why);

  Input input;
  input.from = from;
  std::vector<res::ResId> kept;
  for (const fs::path& path : keep) {
    const std::optional<std::vector<res::ResId>> ids = keptBy(path, table, whole);
    if (!ids) return 1;
    kept.insert(kept.end(), ids->begin(), ids->end());
    input.with.push_back({path, "--keep"});
  }
  const std::shared_ptr<const res::Package> package = rc::shrunk(whole, kept);
  if (!package) return refuse("it takes 2 GB or more");
  if (files) {
    if (!areFilesInRes(*package)) return refuse("it has a file that is not in res/");
    input.with.push_back({*filesFrom / "res", "--files-from"});
  }
  if (!mayWrite(*package, input, {{to, "the .hrt file", "-o"}}, files)) return 1;
  const auto source = [&](const res::FileRef& file) {
    return extended(copyOf(file, *filesFrom).value(), res::detail::kLongestFile);
  };
  if (files && !copyFiles(*package, source, *files)) return 1;
  return writeFile(to, res::toHrt(*package)) ? 0 : 1;
}

// Whether `arg` is written as an option is. Nothing else that an argument gives starts so: a path
// that does can be given as ./-name.
bool isOption(const fs::path& arg) { return !arg.empty() && arg.native()[0] == '-'; }

// Takes the arguments as paths, so that the folder reaches addPackage whole and the package as
// UTF-8: on Windows, the narrow argv of main holds them in the ANSI code page, which writes ? for
// a character it lacks, so wmain takes them in UTF-16 instead (#87). UTF-16 that is not Unicode
// text, as a lone surrogate is, has no UTF-8: u8string() throws on it, and for the package that is
// an error, not an abort. The library writes such a path with U+FFFD for what it lacks (#111).
int run(const std::vector<fs::path>& args) {
  if (args.size() == 2 && args[1] == "--version") {
    std::printf("hydroid-rc %s\n", res::version());
    return 0;
  }
  // Whether the option args[i] has a value after it, and not another option.
  const auto hasValue = [&](size_t i) { return i + 1 < args.size() && !isOption(args[i + 1]); };
  if (args.size() >= 3 && isOption(args[2])) return usage();
  if (args.size() == 3 && args[1] == "needs") return needs(args[2]);
  if (args.size() >= 3 && args[1] == "shrink") {
    std::optional<fs::path> output;
    std::optional<fs::path> from;
    std::optional<fs::path> copies;
    std::vector<fs::path> keep;
    for (size_t i = 3; i < args.size(); i += 2) {
      if (!hasValue(i) || args[i + 1].empty()) return usage();
      std::optional<fs::path>* const path = args[i] == "-o"             ? &output
                                            : args[i] == "--files-from" ? &from
                                            : args[i] == "--files"      ? &copies
                                                                        : nullptr;
      if (path ? path->has_value() : args[i] != "--keep") return usage();
      if (path) {
        *path = args[i + 1];
      } else {
        keep.push_back(args[i + 1]);
      }
    }
    if (!output || from.has_value() != copies.has_value()) return usage();
    return shrink(args[2], *output, keep, from, copies);
  }
  if (args.size() >= 3 && (args[1] == "compile" || args[1] == "constants" || args[1] == "dump" ||
                           args[1] == "xmltree")) {
    const bool compiles = args[1] == "compile";
    const bool trees = args[1] == "xmltree";
    const bool hasR = compiles || args[1] == "constants";
    std::vector<std::string> files;
    std::optional<fs::path> output;
    std::optional<fs::path> copies;
    RArgs r;
    Input input;
    input.from = args[2];
    PackageArgs of;
    for (size_t i = 3; i < args.size(); i++) {
      // The one path after an option that is given once.
      std::optional<fs::path>* const path = args[i] == "--framework"             ? &of.framework
                                            : args[i] == "--package-id"          ? &of.id
                                            : compiles && args[i] == "-o"        ? &output
                                            : compiles && args[i] == "--files"   ? &copies
                                            : hasR && args[i] == "--r-swift"     ? &r.swift
                                            : hasR && args[i] == "--r-cpp"       ? &r.cpp
                                            : hasR && args[i] == "--r-csharp"    ? &r.csharp
                                            : hasR && args[i] == "--r-namespace" ? &r.in
                                                                                 : nullptr;
      if (path != nullptr) {
        if (*path || !hasValue(i)) return usage();
        *path = args[++i];
        continue;
      }
      if (hasR && args[i] == "--r-public") {
        r.isPublic = true;
        continue;
      }
      if (std::vector<fs::path>* const list = of.listOf(args[i])) {
        if (!hasValue(i)) return usage();
        list->push_back(args[++i]);
        continue;
      }
      try {
        if (trees && args[i] == "--file") {
          if (!hasValue(i)) return usage();
          files.push_back(utf8(args[++i]));
        } else if ((compiles || trees) && args[i] == "--min-sdk") {
          if (of.minSdk || !hasValue(i)) return usage();
          const std::string text = utf8(args[++i]);
          int sdk = 0;
          const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), sdk);
          if (error != std::errc() || end != text.data() + text.size() || sdk < 1) {
            std::cerr << "error: not an API level: " << text << '\n';
            return 1;
          }
          of.minSdk = sdk;
        } else {
          if (of.package || isOption(args[i])) return usage();
          of.package = utf8(args[i]);
        }
      } catch (const std::system_error&) {
        std::cerr << "error: the package name is not Unicode text\n";
        return 1;
      }
    }
    if (compiles && (!output || output->empty() || (copies && copies->empty()))) return usage();
    for (const std::optional<fs::path>* const path : {&r.swift, &r.cpp, &r.csharp}) {
      if (*path && (*path)->empty()) return usage();
    }
    // constants has nothing else to write, and what is said of R is of a file.
    const bool hasFile = r.swift || r.cpp || r.csharp;
    if (!hasFile && ((hasR && !compiles) || r.in || r.isPublic)) return usage();
    if (compiles && isHrt(input.from)) {
      std::cerr << "error: compile takes a res/ folder, not a file\n";
      return 1;
    }
    if (!setPackage(input, of)) return 1;
    // addPackage throws nothing about the folder, which it reports among its errors (#85).
    if (compiles) return compile(input, *output, copies, r);
    if (hasR) return constants(input, r);
    return trees ? xmltree(input, files) : dump(input);
  }
  if (args.size() >= 4 && args[1] == "pick" && !isOption(args[3])) {
    // The qualifiers, then --locales, --locale-config, --package-id, --framework, -I,
    // --library, --feature-flags, --resolve and the package in any order, then each --then with its
    // qualifiers and the --locales of those. The file of --locale-config and what --framework and
    // -I give stay paths, as the folder does.
    struct Step {
      std::string qualifiers;
      std::optional<std::string> tags;
    };
    std::vector<Step> steps;
    std::optional<fs::path> localeConfigFile;
    PackageArgs of;
    bool resolve = false;
    try {
      steps.push_back({utf8(args[3]), std::nullopt});
      for (size_t i = 4; i < args.size(); i++) {
        const bool last = !hasValue(i);
        if (args[i] == "--locale-config") {
          if (localeConfigFile || last) return usage();
          localeConfigFile = args[++i];
          continue;
        }
        if (args[i] == "--framework" || args[i] == "--package-id") {
          std::optional<fs::path>& to = args[i] == "--framework" ? of.framework : of.id;
          if (to || last) return usage();
          to = args[++i];
          continue;
        }
        if (std::vector<fs::path>* const list = of.listOf(args[i])) {
          if (last) return usage();
          list->push_back(args[++i]);
          continue;
        }
        if (args[i] == "--resolve") {
          resolve = true;
          continue;
        }
        const std::string arg = utf8(args[i]);
        if (arg == "--locales" && !steps.back().tags && !last) {
          steps.back().tags = utf8(args[++i]);
        } else if (arg == "--then" && !last) {
          steps.push_back({utf8(args[++i]), std::nullopt});
        } else if (!isOption(args[i]) && !of.package) {
          of.package = arg;
        } else {
          return usage();
        }
      }
    } catch (const std::system_error&) {
      std::cerr << "error: an argument is not Unicode text\n";
      return 1;
    }
    std::vector<Device> devices;
    for (const Step& step : steps) {
      std::optional<res::Config> device = deviceOf(step.qualifiers);
      if (!device) return 1;
      // A device after another whose qualifiers name no language keeps the languages of that one,
      // as a phone that is turned does: its --locales, unless it gives its own, and the locale of
      // its qualifiers. One whose qualifiers name a language has that one, and its --locales only.
      std::vector<res::Config> locales;
      if (!devices.empty() && device->lang[0] == '\0') {
        const Device& before = devices.back();
        locales = before.locales;
        device->lang = before.config.lang;
        device->region = before.config.region;
        device->script = before.config.script;
        device->variant = before.config.variant;
      }
      if (step.tags) {
        std::optional<std::vector<res::Config>> parsed = localesOf(*step.tags);
        if (!parsed) {
          std::cerr << "error: not a list of BCP 47 language tags: " << *step.tags << '\n';
          return 1;
        }
        locales = std::move(*parsed);
      }
      devices.push_back({*device, std::move(locales)});
    }
    std::optional<res::LocaleConfig> localeConfig;
    if (localeConfigFile) {
      std::vector<res::Diagnostic> errors;
      localeConfig = res::parseLocaleConfig(*localeConfigFile, &errors);
      if (!localeConfig) {
        for (const res::Diagnostic& e : errors) std::cerr << "error: " << e << '\n';
        return 1;
      }
    }
    Input input;
    input.from = args[2];
    if (!setPackage(input, of)) return 1;
    return pick(input, devices, localeConfig, resolve);
  }
  return usage();
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) { return run(std::vector<fs::path>(argv, argv + argc)); }
#else
int main(int argc, char** argv) { return run(std::vector<fs::path>(argv, argv + argc)); }
#endif
