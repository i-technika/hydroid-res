// hydroid-rc: compiles an Android res/ folder into a .hrt file (ResourceTable::addHrt), and prints
// such a folder or file as `aapt2 dump resources` does, its XML files as `aapt2 dump xmltree` does,
// or the values of it that a device picks.

#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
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
#include <process.h>
#include <share.h>
#else
#include <unistd.h>
#endif

#include "core/PackageImage.h"
#include "hydroid/res/Config.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"

namespace {

namespace fs = std::filesystem;
namespace res = hydroid::res;

int usage() {
  std::fprintf(
      stderr,
      "usage: hydroid-rc --version\n"
      "       hydroid-rc compile <res-folder> -o <file.hrt> [--files <folder>]\n"
      "                       [--min-sdk <api>] [--framework <res>]\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc dump <res> [--framework <res>]\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc xmltree <res> [--file <path>]... [--min-sdk <api>]\n"
      "                       [--framework <res>]\n"
      "                       [--feature-flags <flag=true|false,...>]... [<package>]\n"
      "       hydroid-rc pick <res> <qualifiers> [--locales <tag,...>]\n"
      "                       [--locale-config <file>] [--framework <res>]\n"
      "                       [--feature-flags <flag=true|false,...>]... [--resolve]\n"
      "                       [--then <qualifiers> [--locales <tag,...>]]... [<package>]\n"
      "  <res>  a res/ folder, or a .hrt file that compile made of one, which has its\n"
      "        package, --min-sdk and --feature-flags in it, so that none is given\n"
      "  compile  loads the folder as <package> (com.example by default), id 7f, and\n"
      "        writes it to the .hrt file, which loads at once. The package android is\n"
      "        the framework, which is loaded with the id 01 and its feature flags\n"
      "    --files  the folder to copy the images, fonts and raw files to, which the .hrt\n"
      "        file has only the paths of, each to its path in the APK\n"
      "        (res/drawable-hdpi-v4/icon.png), but as it is in <res-folder>: aapt2 packs\n"
      "        PNGs anew, and takes the border off a .9.png. What is there already stays,\n"
      "        but for those files. It is neither <res-folder>, nor in it, nor the folder\n"
      "        that has it as res/\n"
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
      "        version (v34) among the qualifiers, the device is of API %d; with one,\n"
      "        of that one, even where a folder so named is of a later (night-v4)\n"
      "    --locale-config  the app's LocaleConfig (res/xml/locales_config.xml), which\n"
      "        the resources are given after the first device, as Android gives it, if\n"
      "        that has more than one language: with a default locale, the devices\n"
      "        after it may read them in more than one\n"
      "    --framework  the res/ folder of the Android framework (framework/res), whose\n"
      "        resources the folder may name as @android:, or a .hrt file of it. A .hrt\n"
      "        file needs the one it was compiled with\n"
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
      "        each starting with its locale\n",
      res::kEmulatedSdkVersion);
  return 2;
}

// The UTF-8 text of an argument, whether u8string() returns std::string (C++17) or std::u8string.
std::string utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

// What to load: the res/ folder of the package `package`, with `options`, or a .hrt file, and that
// of the framework, if any.
struct Input {
  fs::path from;
  std::optional<fs::path> framework;
  std::string package = "com.example";
  res::LoadOptions options;
};

// Whether `path` is taken for a .hrt file: any file is, and what is named as one, that an error may
// say it is not there.
bool isHrt(const fs::path& path) {
  std::error_code error;
  if (fs::is_directory(path, error)) return false;
  return path.extension() == ".hrt" || fs::is_regular_file(path, error);
}

// Gives `input` what the arguments say of its package: its name, the flags of each --feature-flags
// in turn, as aapt2 reads them, and its --min-sdk. False, said on stderr, for flags that are none,
// and for what a .hrt file has in it, or the package android of its own.
bool setPackage(Input& input, const std::optional<std::string>& package,
                const std::vector<fs::path>& featureFlags, std::optional<int> minSdk) {
  if (isHrt(input.from) && (package || !featureFlags.empty() || minSdk)) {
    std::cerr << "error: a .hrt file has its package, feature flags and minSdkVersion in it\n";
    return false;
  }
  if (package) input.package = *package;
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

// The table of `input`, whose last package is that of its folder or file. What there is to tell of
// the folders goes to stderr, of one that loads too: its strings too large for an APK, which aapt2
// prints as errors too, and goes on.
std::optional<res::ResourceTable> load(const Input& input) {
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  const auto addFramework = [&](const fs::path& from) {
    return isHrt(from) ? table.addHrt(from, &errors) : table.addFramework(from, &errors);
  };
  bool loaded = !input.framework || addFramework(*input.framework);
  if (loaded) {
    loaded = isHrt(input.from) || input.package == "android"
                 ? addFramework(input.from)
                 : table.addPackage(input.from, input.package, res::kAppPackageId, input.options,
                                    &errors);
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

// fopen, of a path, and of a file that others may have open too.
std::FILE* openFile(const fs::path& path, const std::string& mode) {
#ifdef _WIN32
  return _wfsopen(path.c_str(), std::wstring(mode.begin(), mode.end()).c_str(), _SH_DENYNO);
#else
  return std::fopen(path.c_str(), mode.c_str());
#endif
}

// A file that takes the place of the one at `to`, if any, once it is whole. Until then it is one
// beside it, of a name that is this process's and that nothing had (#407). So a program that has
// the one before mapped keeps it whole, and one that opens it finds one or the other, whole, also
// where several processes write it. It has the permissions of any new file.
class NewFile {
 public:
  explicit NewFile(const fs::path& to) : to_(to) {
#ifdef _WIN32
    const int process = _getpid();
#else
    const int process = getpid();
#endif
    const std::string name = "hydroid-rc-" + std::to_string(process) + "-";
    for (int i = 0;; i++) {
      written_ = to_.parent_path() / (name + std::to_string(i) + ".tmp");
      file_ = openFile(written_, "wbx");  // x: not one that is there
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
    std::error_code ignored;
    if (isThere_) fs::remove(written_, ignored);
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

// Whether the folder at `path`, which need not be there, is the folder `of` or in it, whatever the
// two are written as: through links, and in another case where that names the same.
bool isIn(const fs::path& path, const fs::path& of) {
  std::error_code error;
  // Absolute first: of a relative one with nothing there weakly_canonical may leave it relative.
  fs::path at = fs::absolute(path, error);
  if (fs::path resolved = fs::weakly_canonical(at, error); !error) at = std::move(resolved);
  while (true) {
    if (fs::equivalent(at, of, error)) return true;
    fs::path parent = at.parent_path();
    if (parent == at) return false;
    at = std::move(parent);
  }
}

// Copies the bytes of a file, but not its permissions: a copy that is read-only could not be
// written again on Windows (#408).
bool copyFile(const fs::path& from, const fs::path& to) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> in(openFile(from, "rb"), &std::fclose);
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

// Copies the files of `package`, which is of the folder `from`, that a .hrt file has only the paths
// of, each to its path in the APK under `to`. They are copied as they are in the folder, which is
// not all that aapt2 does: it packs PNGs anew, and makes the border of a .9.png a chunk of its own.
// Nothing is copied into `from`, where the next compile would find it as another resource (#409).
bool copyFiles(const res::Package& package, const fs::path& from, const fs::path& to) {
  std::set<fs::path> folders = {to / "res"};
  for (const res::FileRef& file : package.files) {
    if (file.type == res::FileType::Xml) continue;
    folders.insert((to / fs::u8path(file.path.view())).parent_path());
  }
  for (const fs::path& folder : folders) {
    if (!isIn(folder, from)) continue;
    std::cerr << "error: "
              << res::Diagnostic{folder, 0,
                                 "the files would be copied into the res/ folder they are of: give "
                                 "--files another folder"}
              << '\n';
    return false;
  }
  for (const res::FileRef& file : package.files) {
    if (file.type == res::FileType::Xml) continue;
    const fs::path target = to / fs::u8path(file.path.view());
    std::error_code error;
    fs::create_directories(target.parent_path(), error);
    if (error) return failed("copy the file here", target, error);
    if (!copyFile(from / fs::u8path(file.source.view()), target)) return false;
  }
  return true;
}

// The .hrt file goes last, so that where it is, the files are too. One that is likely of no use is
// told of, but no error, as it may be meant so (#412).
int compile(const Input& input, const fs::path& to, const std::optional<fs::path>& files) {
  const std::optional<res::ResourceTable> table = load(input);
  if (!table) return 1;
  const res::Package& package = table->packages().back();
  if (files && !copyFiles(package, input.from, *files)) return 1;
  const std::string_view bytes = res::toHrt(package);
  NewFile out(to);
  out.write(bytes.data(), bytes.size());
  if (const std::error_code error = out.place()) {
    failed("write the file", to, error);
    return 1;
  }
  if (package.types.empty()) warn(input.from, "no resources; expected a res/ folder");
  if ((res::detail::headerOf(package).flags & res::detail::kLeftAndroidAlone) != 0) {
    warn(to,
         "its XML files name something in the package android, so it does not load where that is "
         "loaded: compile it with --framework for that");
  }
  return 0;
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
// of the version it says, and of kEmulatedSdkVersion, through setConfiguration, if it says none.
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
  if (args.size() >= 3 && (args[1] == "compile" || args[1] == "dump" || args[1] == "xmltree")) {
    const bool compiles = args[1] == "compile";
    const bool trees = args[1] == "xmltree";
    std::vector<std::string> files;
    std::optional<fs::path> output;
    std::optional<fs::path> copies;
    std::optional<int> minSdk;
    Input input;
    input.from = args[2];
    std::optional<std::string> package;
    std::vector<fs::path> featureFlags;
    for (size_t i = 3; i < args.size(); i++) {
      // The one path after an option that is given once.
      std::optional<fs::path>* const path = args[i] == "--framework"           ? &input.framework
                                            : compiles && args[i] == "-o"      ? &output
                                            : compiles && args[i] == "--files" ? &copies
                                                                               : nullptr;
      if (path != nullptr) {
        if (*path || !hasValue(i)) return usage();
        *path = args[++i];
        continue;
      }
      if (args[i] == "--feature-flags") {
        if (!hasValue(i)) return usage();
        featureFlags.push_back(args[++i]);
        continue;
      }
      try {
        if (trees && args[i] == "--file") {
          if (!hasValue(i)) return usage();
          files.push_back(utf8(args[++i]));
        } else if ((compiles || trees) && args[i] == "--min-sdk") {
          if (minSdk || !hasValue(i)) return usage();
          const std::string text = utf8(args[++i]);
          int sdk = 0;
          const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), sdk);
          if (error != std::errc() || end != text.data() + text.size() || sdk < 1) {
            std::cerr << "error: not an API level: " << text << '\n';
            return 1;
          }
          minSdk = sdk;
        } else {
          if (package || isOption(args[i])) return usage();
          package = utf8(args[i]);
        }
      } catch (const std::system_error&) {
        std::cerr << "error: the package name is not Unicode text\n";
        return 1;
      }
    }
    if (compiles && (!output || output->empty() || (copies && copies->empty()))) return usage();
    if (compiles && isHrt(input.from)) {
      std::cerr << "error: compile takes a res/ folder, not a file\n";
      return 1;
    }
    if (!setPackage(input, package, featureFlags, minSdk)) return 1;
    // addPackage throws nothing about the folder, which it reports among its errors (#85).
    if (compiles) return compile(input, *output, copies);
    return trees ? xmltree(input, files) : dump(input);
  }
  if (args.size() >= 4 && args[1] == "pick" && !isOption(args[3])) {
    // The qualifiers, then --locales, --locale-config, --framework, --feature-flags, --resolve and
    // the package in any order, then each --then with its qualifiers and the --locales of those.
    // The file of --locale-config and the folder of --framework stay paths, as the folder does.
    struct Step {
      std::string qualifiers;
      std::optional<std::string> tags;
    };
    std::vector<Step> steps;
    std::optional<fs::path> localeConfigFile;
    std::optional<std::string> package;
    std::optional<fs::path> framework;
    std::vector<fs::path> featureFlags;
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
        if (args[i] == "--framework") {
          if (framework || last) return usage();
          framework = args[++i];
          continue;
        }
        if (args[i] == "--feature-flags") {
          if (last) return usage();
          featureFlags.push_back(args[++i]);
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
        } else if (!isOption(args[i]) && !package) {
          package = arg;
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
    input.framework = framework;
    if (!setPackage(input, package, featureFlags, std::nullopt)) return 1;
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
