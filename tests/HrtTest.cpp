// Step 9 completion check: a table read from .hrt files is the one loaded from the res/ folders
// they were compiled from, which the other tests hold to aapt2 and to Android. And a .hrt file that
// is not whole, not of this version or not of these packages is an error, whatever is in it.

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "AndroidLibraries.h"
#include "Framework.h"
#include "HrtFile.h"
#include "TempDir.h"
#include "core/FullPath.h"
#include "core/Hash.h"
#include "core/PackageImage.h"
#include "hydroid/res/ColorStateList.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/FontFamily.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"
#include "hydroid_res.h"

namespace hydroid::res {
namespace {

using detail::ImageHeader;
using test::addThroughHrt;
using test::androidLibraries;
using test::frameworkTable;
using test::HrtTable;
using test::kLibrariesPackage;
using test::rehash;
using test::TempDir;
using test::writeBytes;

std::string errorsOf(const std::vector<Diagnostic>& errors) {
  std::ostringstream out;
  for (const Diagnostic& d : errors) out << d << '\n';
  return out.str();
}

// A .hrt file in memory, as an app gives its bytes: each time in a block of their size alone, which
// is freed as they are released, so that ASan sees a read past them and one after that.
class Given {
 public:
  // With each at an address that is `off` past a multiple of 8.
  explicit Given(std::string_view bytes, size_t off = 0) : bytes_(bytes), off_(off) {}
  Given(const Given&) = delete;
  Given& operator=(const Given&) = delete;
  ~Given() { EXPECT_EQ(released_, given_) << "goes before what has its bytes"; }

  std::shared_ptr<const void> give() {
    given_++;
    char* const block = new char[off_ + bytes_.size()];
    EXPECT_EQ(reinterpret_cast<uintptr_t>(block) % 8, 0u);
    last_ = block + off_;
    std::copy(bytes_.begin(), bytes_.end(), block + off_);
    return {last_, [this, block](const void* data) {
              EXPECT_TRUE(std::string_view(static_cast<const char*>(data), bytes_.size()) == bytes_)
                  << "the bytes were written to";
              released_++;
              delete[] block;
            }};
  }
  size_t size() const { return bytes_.size(); }
  int released() const { return released_; }
  // Whether `package` is in the bytes that were given last.
  bool has(const Package& package) const { return toHrt(package).data() == last_; }

 private:
  const std::string bytes_;
  const size_t off_;
  const char* last_ = nullptr;
  int given_ = 0;
  int released_ = 0;
};

// That the bytes of `file`, in memory, give what the file gave: added to `before`, or put in the
// place of a package of it, they make a table as `after`, or the same `errors`.
void expectTheSameOfBytes(const ResourceTable& before, const ResourceTable& after,
                          const std::filesystem::path& file, const HrtOptions& options,
                          bool replace, const std::vector<Diagnostic>& errors) {
  std::ifstream in(detail::extended(file), std::ios::binary);
  if (!in || !std::filesystem::is_regular_file(detail::extended(file))) return;
  const std::string bytes(std::istreambuf_iterator<char>(in), {});
  for (const size_t off : {0u, 1u, 4u}) {
    SCOPED_TRACE("as bytes, at 8n + " + std::to_string(off));
    Given given(bytes, off);
    ResourceTable table = before;
    std::vector<Diagnostic> told;
    const bool done = replace ? table.replaceHrt(given.give(), given.size(), options, &told)
                              : table.addHrt(given.give(), given.size(), options, &told);
    EXPECT_EQ(done, errors.empty());
    ASSERT_EQ(told.size(), errors.size()) << errorsOf(told);
    for (size_t i = 0; i < told.size(); i++) {
      EXPECT_TRUE(told[i].file.empty());
      EXPECT_EQ(told[i].line, 0);
      EXPECT_EQ(told[i].message, errors[i].message);
    }
    if (!done || off != 0) {
      EXPECT_EQ(given.released(), 1);
    }
    ASSERT_EQ(table.packages().size(), after.packages().size());
    for (size_t i = 0; i < table.packages().size(); i++) {
      EXPECT_TRUE(toHrt(table.packages()[i]) == toHrt(after.packages()[i])) << i;
    }
  }
}

// The one error of adding `file` to `table`, without the path of the file, which it must name; ""
// if it loads. Its bytes do the same.
std::string whyNot(ResourceTable& table, const std::filesystem::path& file) {
  std::vector<Diagnostic> errors;
  const ResourceTable before = table;
  const size_t packages = table.packages().size();
  const uint64_t revision = table.revision();
  const bool added = table.addHrt(file, &errors);
  expectTheSameOfBytes(before, table, file, {}, /*replace=*/false, errors);
  if (added) {
    EXPECT_TRUE(errors.empty()) << errorsOf(errors);
    EXPECT_EQ(table.packages().size(), packages + 1);
    EXPECT_NE(table.revision(), revision);
    return "";
  }
  EXPECT_EQ(table.packages().size(), packages);
  EXPECT_EQ(table.revision(), revision);
  EXPECT_EQ(errors.size(), 1u) << errorsOf(errors);
  if (errors.empty()) return "no error";
  EXPECT_EQ(errors[0].file, file);
  EXPECT_EQ(errors[0].line, 0);
  EXPECT_FALSE(errors[0].message.empty());
  return errors[0].message;
}

// All there is to read of `package`, as text: the dump, and what is not in it, the files and what
// is in the XML ones.
std::string textOf(const Package& package) {
  std::ostringstream out;
  dump(out, package);
  for (const FileRef& file : package.files) {
    out << file.path << " of " << file.source << " type " << static_cast<int>(file.type);
    for (const uint32_t i : file.inlined) out << ' ' << i;
    out << '\n';
  }
  for (const XmlTree& tree : package.xmlTrees) {
    const XmlNode root(package, tree);
    dump(out, root);
    for (XmlNode node = root; node; node = node.next(root)) {
      if (node.isElement() && node.parent()) out << node.parent().name() << ' ';
      for (size_t i = 0; i < node.namespaceCount(); i++) out << node.namespaceAt(i).prefix << ' ';
    }
    out << '\n';
  }
  for (const StyleableDecl& styleable : package.styleables) {
    for (const ResId attr : styleable.attrs) out << attr << ' ';
    out << '\n';
  }
  return out.str();
}

// `v` as dump prints it.
std::string textOf(const ResolvedValue& v) {
  return describe(*v.package, v.package->typeWithId(typeId(v.id))->type, v.value);
}

// What `resources` pick of every resource of `package`, and where each reference of it leads.
std::string picksOf(const Resources& resources, const Package& package) {
  std::ostringstream out;
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      const std::optional<ResolvedValue> v =
          resources.getValue(makeResId(package.id, type.id, entry.id));
      out << entry.name << ' ';
      if (v) out << v->id << ' ' << toString(v->candidate->config) << ' ' << textOf(*v);
      out << '\n';
    }
  }
  return out.str();
}

// `read`, from .hrt files, has the packages of `direct`, from res/ folders, and they give the same
// on each of `devices`.
void expectSame(const ResourceTable& direct, const ResourceTable& read,
                const std::vector<const char*>& devices) {
  ASSERT_EQ(direct.packages().size(), read.packages().size());
  for (size_t i = 0; i < direct.packages().size(); i++) {
    const Package& a = direct.packages()[i];
    const Package& b = read.packages()[i];
    SCOPED_TRACE(a.name);
    EXPECT_NE(&a, &b);
    EXPECT_EQ(a.name, b.name);
    EXPECT_EQ(a.id, b.id);
    EXPECT_TRUE(toHrt(a) == toHrt(b));
    EXPECT_TRUE(textOf(a) == textOf(b));
  }
  Resources ofDirect(direct);
  Resources ofRead(read);
  for (const char* device : devices) {
    SCOPED_TRACE(device);
    ofDirect.setConfiguration(parseConfig(device).value());
    ofRead.setConfiguration(parseConfig(device).value());
    for (size_t i = 0; i < direct.packages().size(); i++) {
      EXPECT_TRUE(picksOf(ofDirect, direct.packages()[i]) == picksOf(ofRead, read.packages()[i]))
          << direct.packages()[i].name;
    }
  }
}

// A res/ folder of golden/, and how its package is loaded.
struct GoldenApp {
  const char* res;
  const char* name;
  LoadOptions options = {};
};

// That with AppCompat and Material Components, if the build fetched them. Here and not in tests of
// its own, as each would read the framework again, which takes ten times as long as the libraries.
void addLibrariesTo(std::vector<GoldenApp>& apps) {
  LoadOptions options = androidLibraries();
  if (options.libraries.empty()) return;
  apps.push_back({HYDROID_LIBRARIES_APP_RES_DIR, kLibrariesPackage, std::move(options)});
}

// The framework, and what each app of golden/ has after it.
TEST(Hrt, GoldenTablesReadBackTheSame) {
  const HrtTable framework(frameworkTable());
  ASSERT_FALSE(testing::Test::HasFatalFailure());
  {
    SCOPED_TRACE("framework");
    expectSame(frameworkTable(), framework.table, {"ko-rKR-land-night-xhdpi"});
  }
  std::vector<GoldenApp> apps = {
      {HYDROID_TEST_RES_DIR, "com.itechnika.hydroid.golden"},
      {HYDROID_TABLE_RES_DIR, "com.itechnika.hydroid.table"},
      {HYDROID_SPANS_RES_DIR, "com.itechnika.hydroid.spans"},
      {HYDROID_TREES_RES_DIR, "com.itechnika.hydroid.trees"},
      {HYDROID_LOCALECONFIG_RES_DIR, "com.itechnika.hydroid.localeconfig"},
      {HYDROID_NOLOCALE_RES_DIR, "com.itechnika.hydroid.nolocale"},
  };
  addLibrariesTo(apps);
  for (const auto& [res, name, options] : apps) {
    SCOPED_TRACE(name);
    std::vector<Diagnostic> errors;
    ResourceTable direct = frameworkTable();
    ASSERT_TRUE(direct.addPackage(res, name, kAppPackageId, options, &errors)) << errorsOf(errors);
    // Compiled with the framework of a .hrt file, it is the same file.
    ResourceTable compiled = framework.table;
    ASSERT_TRUE(compiled.addPackage(res, name, kAppPackageId, options, &errors))
        << errorsOf(errors);
    EXPECT_TRUE(toHrt(*direct.package(name)) == toHrt(*compiled.package(name)));

    const TempDir dir;
    ResourceTable read = framework.table;
    ASSERT_NO_FATAL_FAILURE(addThroughHrt(read, *direct.package(name), dir));
    // Without the framework again, whose picks are compared above.
    const Package& a = *direct.package(name);
    const Package& b = *read.package(name);
    EXPECT_TRUE(textOf(a) == textOf(b));
    Resources ofDirect(direct);
    Resources ofRead(read);
    for (const char* device : {"", "ko-rKR-land-night-xhdpi", "en-rGB-sw600dp-ldpi-v30",
                               "ar-rEG-ldrtl-round-watch-tvdpi"}) {
      SCOPED_TRACE(device);
      ofDirect.setConfiguration(parseConfig(device).value());
      ofRead.setConfiguration(parseConfig(device).value());
      EXPECT_TRUE(picksOf(ofDirect, a) == picksOf(ofRead, b));
    }
  }
}

// A res/ folder with a value of every kind, files, inlined ones too, and names of its own, of
// com.lib and of others.
void writeEverything(const TempDir& dir, const std::string& res) {
  dir.write(res + "/values/v.xml", R"(<resources>
  <string name="s">text</string>
  <string name="empty"></string>
  <string name="styled">a <b>bold <i>both</i></b> end</string>
  <string name="unicode">한글 &#x1F600;</string>
  <string name="alias">@string/s</string>
  <string name="none">@null</string>
  <string name="nothing">@empty</string>
  <color name="c">#1234</color>
  <color name="ofLib">@com.lib:color/c</color>
  <dimen name="d">16.5dp</dimen>
  <item name="f" type="dimen" format="float">1.5</item>
  <item name="p" type="fraction">50%p</item>
  <bool name="b">true</bool>
  <integer name="i">-7</integer>
  <integer name="hex">0x10</integer>
  <item name="made" type="id"/>
  <attr name="mode"><enum name="off" value="0"/><enum name="on" value="0x1"/></attr>
  <attr name="size" format="dimension|reference"/>
  <attr name="count" format="integer" min="1" max="9"/>
  <declare-styleable name="View"><attr name="size"/><attr name="mode"/></declare-styleable>
  <style name="Base"><item name="size">1dp</item></style>
  <style name="Base.Child"><item name="mode">on</item><item name="size">?attr/size</item></style>
  <style name="OfLib" parent="com.lib:Theme"><item name="com.lib:tint">#fff</item></style>
  <array name="a"><item>@string/s</item><item>3</item><item>text</item></array>
  <plurals name="n"><item quantity="one">1</item><item quantity="other">more</item></plurals>
  <public type="string" name="s" id="0x7f0b0000"/>
</resources>)");
  dir.write(res + "/values-ko/v.xml", "<resources><string name='s'>ko</string></resources>");
  dir.write(res + "/values-land-night/v.xml",
            "<resources><string name='s'>land</string><bool name='b'>false</bool></resources>");
  dir.write(res + "/drawable-hdpi/icon.png", "png");
  dir.write(res + "/raw/data.bin", "data");
  dir.write(res + "/layout/main.xml",
            R"(<a xmlns:app="http://schemas.android.com/apk/res-auto"
   xmlns:aapt="http://schemas.android.com/aapt" xmlns:lib="http://schemas.android.com/apk/res/com.lib"
   app:size="2dp" lib:tint="@color/c" plain="x" id="@+id/root">
  text <b app:mode="on"/>
  <c><aapt:attr name="app:size"><d>in <e/></d></aapt:attr></c>
</a>)");
}

void writeLib(const TempDir& dir, const std::string& color = "#ff0000") {
  dir.write("lib/values/v.xml", "<resources><color name='c'>" + color +
                                    "</color><attr name='tint' format='color'/><public "
                                    "type='attr' name='tint'/><public type='color' name='c'/>"
                                    "<style name='Theme'/><public type='style' name='Theme'/>"
                                    "</resources>");
}

constexpr uint8_t kLibId = 0x02;

// A table of com.lib and of com.example, which names what is in it.
struct Everything {
  Everything() {
    writeLib(dir);
    writeEverything(dir, "res");
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(lib.addPackage(dir.path() / "lib", "com.lib", kLibId, &errors)) << errorsOf(errors);
    table = lib;
    EXPECT_TRUE(table.addPackage(dir.path() / "res", "com.example", kAppPackageId, &errors))
        << errorsOf(errors);
  }

  const Package& app() const { return *table.package("com.example"); }

  // Writes `bytes` to a file, after which com.lib, and nothing else, is in `read`.
  std::filesystem::path file(std::string_view bytes) const {
    const std::filesystem::path path = dir.path() / "app.hrt";
    writeBytes(path, bytes);
    return path;
  }

  TempDir dir;
  ResourceTable lib;
  ResourceTable table;
};

TEST(Hrt, EveryKindReadsBackTheSame) {
  const Everything all;
  ASSERT_NE(all.table.package("com.example"), nullptr);
  const HrtTable read(all.table);
  ASSERT_NO_FATAL_FAILURE(
      expectSame(all.table, read.table, {"", "ko", "land-night", "ko-land-night-hdpi"}));

  // By a name, in the .hrt file as in the folder's.
  for (const TypeTable& type : all.app().types) {
    for (const Entry& entry : type.entries) {
      EXPECT_EQ(read.table.find("com.example", type.type, entry.name.view()),
                all.table.find("com.example", type.type, entry.name.view()))
          << entry.name;
    }
  }
  EXPECT_FALSE(read.table.find("com.example:string/"));
  EXPECT_FALSE(read.table.find("com.example:string/zzz"));
  EXPECT_EQ(read.table.nameOf(*read.table.find("com.example:string/s")), "com.example:string/s");

  // And a theme of it, whose parent is com.lib's.
  for (const ResourceTable* table : {&all.table, &read.table}) {
    const Resources resources(*table);
    Theme theme(resources);
    ASSERT_TRUE(theme.applyStyle(*table->find("com.example:style/OfLib"), true));
    const std::optional<ResolvedValue> tint = theme.attr(*table->find("com.lib:attr/tint"));
    ASSERT_TRUE(tint);
    EXPECT_EQ(tint->value, Value::color(0xffffffff, ColorFormat::Rgb4));
  }
}

// Of the same folder, options and packages before it, the bytes are the same: on each platform the
// ones whose hash is here. It changes with what the folder above holds, and else only with
// kHrtVersion.
TEST(Hrt, TheSameOnEveryPlatform) {
  const Everything all;
  ASSERT_NE(all.table.package("com.example"), nullptr);
  const Everything again;
  EXPECT_TRUE(toHrt(all.app()) == toHrt(again.app()));
  const std::string_view bytes = toHrt(all.app());
  const uint64_t hash = detail::xxh64(bytes.data(), bytes.size());
  EXPECT_EQ(hash, 0xb9877cb025424babu) << "0x" << std::hex << hash;
  EXPECT_EQ(detail::kHrtVersion, 2u);
}

// What textOf leaves out of `package`, as numbers: each that a file has, but for places in it.
std::string numbersOf(const Package& package) {
  std::ostringstream out;
  const auto value = [&](const Value& v) {
    out << ' ' << static_cast<int>(v.kind());
    if (v.kind() == ValueKind::Color) out << ':' << static_cast<int>(v.colorFormat());
    if (v.kind() == ValueKind::Int) out << ':' << static_cast<int>(v.intFormat());
    if (v.kind() == ValueKind::Dimension || v.kind() == ValueKind::Fraction) {
      out << ':' << v.complexData();
    }
  };
  for (const TypeTable& type : package.types) {
    out << static_cast<int>(type.type) << '\n';
    for (const Entry& entry : type.entries) {
      out << ' ' << entry.name << ' ' << entry.stagedId << ' ' << entry.isStaged;
      for (const Candidate& c : entry.candidates) value(c.value);
      out << '\n';
    }
  }
  for (const Style& style : package.styles) {
    out << "style";
    for (const Style::Item& item : style.items) value(item.value);
    out << '\n';
  }
  for (const Array& array : package.arrays) {
    out << "array";
    for (const Value& v : array.items) value(v);
    out << '\n';
  }
  for (const AttrDecl& attr : package.attrs) {
    out << "attr " << attr.formats << ' ' << attr.min << ' ' << attr.max;
    for (const AttrDecl::Symbol& s : attr.symbols) out << ' ' << static_cast<int>(s.format);
    out << '\n';
  }
  for (const XmlTree& tree : package.xmlTrees) {
    out << "xml";
    for (const XmlTree::Attribute& a : tree.attributes) value(a.value);
    out << '\n';
  }
  return out.str();
}

// Every 1.x reads the files of each one before it, from 1.2 on (README.md, "Compatibility").
// tests/hrt/ has those that the hydroid-rc of a version made of the folders beside them, which no
// later one makes again, and what is in each as text: a version that changes what a file has adds
// a folder of its own. app2 is a later version of app, where not all that the screen names is still
// public. In tests/hrt/1.2:
//   hydroid-rc compile android -o android.hrt android
//   hydroid-rc compile app -o app.hrt com.app
//   hydroid-rc compile app2 -o app2.hrt com.app
//   hydroid-rc compile screen -o screen.hrt --package-id 0x80 -I android.hrt -I app.hrt com.screen
//   hydroid-rc compile all -o all.hrt --package-id 0x81 com.all
//   hydroid-rc compile alone -o alone.hrt com.alone
TEST(Hrt, ReadsTheFilesOfEveryVersion) {
  const std::filesystem::path all = HYDROID_HRT_DIR;
  for (const std::string made : {"1.2"}) {
    const std::filesystem::path dir = all / made;
    // Until the version is another, the files are to be those that this one makes: a format that no
    // release has may still change, and the files with it.
    const bool now = std::string(version()) == made + ".0";
    std::set<ResType> types;
    std::set<ValueKind> kinds;
    const auto check = [&](const ResourceTable& table, const char* name) {
      const Package& package = table.packages().back();
      std::ifstream in(dir / (std::string(name) + ".txt"), std::ios::binary);
      const std::string expected{std::istreambuf_iterator<char>(in),
                                 std::istreambuf_iterator<char>()};
      const std::string text = textOf(package) + numbersOf(package);
      EXPECT_TRUE(text == expected) << name << ".txt should be:\n" << text << "(end)";
      for (const TypeTable& type : package.types) {
        types.insert(type.type);
        for (const Entry& entry : type.entries) {
          for (const Candidate& c : entry.candidates) kinds.insert(c.value.kind());
        }
      }
    };
    const auto compiled = [&](ResourceTable table, const Package& read, const char* folder) {
      if (!now) return;
      std::vector<Diagnostic> errors;
      ASSERT_TRUE(table.addPackage(dir / folder, read.name, read.id, &errors)) << errorsOf(errors);
      EXPECT_TRUE(toHrt(table.packages().back()) == toHrt(read)) << folder;
    };
    const auto add = [&](ResourceTable& table, const char* name) {
      SCOPED_TRACE(name);
      const ResourceTable before = table;
      ASSERT_EQ(whyNot(table, dir / (std::string(name) + ".hrt")), "");
      check(table, name);
      compiled(before, table.packages().back(), name);
    };
    ResourceTable table;
    for (const char* name : {"android", "app", "screen", "all"}) {
      add(table, name);
      if (HasFatalFailure()) return;
    }
    EXPECT_EQ(types.size(), static_cast<size_t>(ResType::Xml) + 1);
    EXPECT_EQ(kinds.size(), static_cast<size_t>(ValueKind::StyleableDecl) + 1);
    ResourceTable without;
    add(without, "alone");

    ResourceTable later;
    add(later, "android");
    add(later, "app2");
    HrtOptions options;
    options.relink = true;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(later.addHrt(dir / "screen.hrt", options, &errors)) << errorsOf(errors);
    check(later, "screen-with-app2");
  }
}

TEST(Hrt, HashIsXxh64) {
  const auto hash = [](std::string_view text) { return detail::xxh64(text.data(), text.size()); };
  EXPECT_EQ(hash(""), 0xef46db3751d8e999u);
  EXPECT_EQ(hash("a"), 0xd24ec4f1a98c6e5bu);
  EXPECT_EQ(hash("abc"), 0x44bc2cf5ad770999u);
  EXPECT_EQ(hash("Nobody inspects the spammish repetition"), 0xfbcea83c8a378bf1u);
}

// A pointer into the table is good while a table has the package, which a copy has too, though the
// file is replaced, as a new one is renamed to it.
TEST(Hrt, StaysWhileATableHasIt) {
  const Everything all;
  ASSERT_NE(all.table.package("com.example"), nullptr);
  const std::string before = textOf(all.app());
  const std::filesystem::path file = all.file(toHrt(all.app()));
  ResourceTable copy;
  const Package* package = nullptr;
  {
    ResourceTable read = all.lib;
    ASSERT_EQ(whyNot(read, file), "");
    package = read.package("com.example");
    copy = read;
  }
  EXPECT_EQ(copy.package("com.example"), package);

  const std::filesystem::path next = all.dir.path() / "next.hrt";
  writeBytes(next, "another");
  std::error_code refused;
  std::filesystem::rename(next, file, refused);
#ifndef _WIN32
  EXPECT_FALSE(refused) << refused.message();
#endif
  EXPECT_TRUE(textOf(*package) == before);
}

// Of more than the 259 characters that Windows takes as they are, as hydroid-rc compile writes one
// (#424).
TEST(Hrt, ReadsAFileAtALongPath) {
  const TempDir dir;
  dir.write("res/values/v.xml", "<resources><string name=\"s\">x</string></resources>");
  ResourceTable folder;
  ASSERT_TRUE(folder.addPackage(dir.path() / "res", "com.example", kAppPackageId));
  const std::string part(100, 'a');
  const std::filesystem::path in = dir.path() / part / part / part;
  const std::filesystem::path file = in / "a.hrt";
  // The standard library takes none so long, nor does TempDir, which removes with it.
  std::filesystem::create_directories(detail::extended(in));
  writeBytes(detail::extended(file), toHrt(folder.packages().front()));
  {
    ResourceTable table;
    EXPECT_EQ(whyNot(table, file), "");
    EXPECT_NE(table.package("com.example"), nullptr);
    EXPECT_EQ(whyNot(table, in / "missing.hrt"), "cannot read the file");
  }
#ifdef _WIN32
  {
    // With \\?\ the dot is part of the name.
    const std::filesystem::path dotted = detail::extended(in) / "b.";
    writeBytes(dotted, toHrt(folder.packages().front()));
    ResourceTable table;
    EXPECT_EQ(whyNot(table, dotted), "");
  }
#endif
  std::filesystem::remove_all(detail::extended(dir.path() / part));
}

TEST(Hrt, RejectsWhatIsNoHrtFile) {
  const TempDir dir;
  dir.write("folder.hrt/a", "");
  dir.write("empty.hrt", "");
  dir.write("short.hrt", "\x89HRT");
  dir.write("other.hrt", "PK\x03\x04 and more than the start of a header is long");
  ResourceTable table;
  EXPECT_EQ(whyNot(table, dir.path() / "missing.hrt"), "cannot read the file");
  EXPECT_EQ(whyNot(table, dir.path() / "folder.hrt"), "cannot read the file");
  EXPECT_EQ(whyNot(table, dir.path() / "empty.hrt"), "not a .hrt file");
  EXPECT_EQ(whyNot(table, dir.path() / "short.hrt"), "not a .hrt file");
  EXPECT_EQ(whyNot(table, dir.path() / "other.hrt"), "not a .hrt file");
  EXPECT_FALSE(table.addHrt(dir.path() / "missing.hrt"));
}

template <typename T>
void put(std::string& bytes, size_t at, T number) {
  std::memcpy(bytes.data() + at, &number, sizeof number);
}

const std::string kOfALaterVersion =
    std::string("a .hrt file of a later hydroid-res, which has what hydroid-res ") + version() +
    " does not know: compile it again with the hydroid-rc of this version, or load it with a later "
    "one";

TEST(Hrt, RejectsAnotherVersion) {
  const Everything all;
  std::string bytes(toHrt(all.app()));
  ResourceTable table = all.lib;
  // 1 is that of hydroid-res 1.0 and 1.1.
  for (const uint32_t before : {0u, 1u}) {
    put(bytes, offsetof(ImageHeader, version), before);
    EXPECT_EQ(whyNot(table, all.file(bytes)),
              "a .hrt file of the format " + std::to_string(before) +
                  ", from before hydroid-res 1.2, where hydroid-res " + version() +
                  " reads the format 2: compile it again with the hydroid-rc of this version");
  }
  put(bytes, offsetof(ImageHeader, version), 3u);
  EXPECT_EQ(whyNot(table, all.file(bytes)), kOfALaterVersion);
}

// What a later 1.x may put in a file of the same format: something that this version can do without
// it passes over, and it refuses a file with something that it must know (PackageImage.h).
TEST(Hrt, ReadsWhatALaterVersionAddsUnlessItMustKnowIt) {
  const Everything all;
  const std::string bytes(toHrt(all.app()));
  const uint32_t configs = [&] {
    int32_t offset = 0;
    std::memcpy(&offset, bytes.data() + offsetof(ImageHeader, configs), sizeof offset);
    return static_cast<uint32_t>(offset) + static_cast<uint32_t>(offsetof(ImageHeader, configs));
  }();
  for (const size_t room : {offsetof(ImageHeader, room), sizeof(ImageHeader) - 1}) {
    SCOPED_TRACE(room);
    EXPECT_EQ(bytes.at(room), '\0');
    std::string more = bytes;
    more[room] = 1;
    rehash(more);
    ResourceTable table = all.lib;
    EXPECT_EQ(whyNot(table, all.file(more)), "");
    EXPECT_TRUE(textOf(*table.package("com.example")) == textOf(all.app()));
  }
  for (const uint32_t flag : {2u, 0x8000u, 0x80010002u}) {
    SCOPED_TRACE(flag);
    std::string must = bytes;
    put(must, offsetof(ImageHeader, flags), flag);
    rehash(must);
    ResourceTable table = all.lib;
    EXPECT_EQ(whyNot(table, all.file(must)), kOfALaterVersion);
  }
  // A qualifier that this version does not know, whether the file says so or not: the value is not
  // one for every device.
  for (const size_t more : {size_t{0}, sizeof(detail::ConfigSlot::room) - 1}) {
    std::string qualified = bytes;
    qualified.at(configs + offsetof(detail::ConfigSlot, room) + more) = 1;
    rehash(qualified);
    ResourceTable table = all.lib;
    EXPECT_EQ(whyNot(table, all.file(qualified)), kOfALaterVersion);
  }
}

TEST(Hrt, RejectsWhatIsNotWhole) {
  const Everything all;
  const std::string bytes(toHrt(all.app()));
  ResourceTable table = all.lib;
  for (const size_t size : {size_t{16}, size_t{24}, sizeof(ImageHeader), bytes.size() - 1}) {
    EXPECT_EQ(whyNot(table, all.file(std::string_view(bytes).substr(0, size))),
              "the .hrt file is damaged: its size is wrong")
        << size;
  }
  EXPECT_EQ(whyNot(table, all.file(bytes + '\0')), "the .hrt file is damaged: its size is wrong");
  std::string changed = bytes;
  changed.back() = 'x';
  EXPECT_EQ(whyNot(table, all.file(changed)), "the .hrt file is damaged: its hash is wrong");
  // Cut to less than a header, and the size and hash as if made so.
  std::string cut = bytes.substr(0, 64);
  put(cut, offsetof(ImageHeader, size), static_cast<uint32_t>(cut.size()));
  rehash(cut);
  EXPECT_EQ(whyNot(table, all.file(cut)), "the .hrt file is damaged: its size is wrong");
  EXPECT_EQ(whyNot(table, all.file(bytes)), "");
}

size_t one(bool there) { return there ? 1 : 0; }

// Each function of `array`, of each of its values.
size_t readArray(const TypedArray& array, const Theme& theme) {
  const DisplayMetrics metrics = DisplayMetrics::forDensity(240);
  size_t read = array.indices().size();
  for (size_t i = 0; i < array.size(); i++) {
    read += array.getString(i).value_or("").size();
    read += one(array.getBoolean(i).has_value()) + one(array.getInt(i).has_value()) +
            one(array.getInteger(i).has_value()) + one(array.getFloat(i).has_value()) +
            one(array.getColor(i).has_value()) + one(array.getColor(i, theme).has_value()) +
            one(array.getColorStateList(i, theme).has_value()) +
            one(array.getDimension(i, metrics).has_value()) +
            one(array.getDimensionPixelOffset(i, metrics).has_value()) +
            one(array.getDimensionPixelSize(i, metrics).has_value()) +
            one(array.getLayoutDimension(i, metrics).has_value()) +
            one(array.getFraction(i, 1, 2).has_value()) + one(array.getResourceId(i).has_value());
  }
  return read;
}

size_t readFonts(const std::optional<FontFamily>& family) {
  if (!family) return 0;
  size_t read = family->fonts.size();
  for (const FontFamily::Font& font : family->fonts) {
    read += font.path.size() + font.variationSettings.value_or("").size();
    if (font.file != nullptr) read += std::string(font.file->source).size();
  }
  if (family->provider) read += family->provider->query.size();
  return read;
}

// The attributes of each <declare-styleable> of `package`.
std::vector<std::vector<ResId>> styleablesOf(const Package& package) {
  std::vector<std::vector<ResId>> out;
  for (const StyleableDecl& s : package.styleables)
    out.emplace_back(s.attrs.begin(), s.attrs.end());
  return out;
}

// Reads all it can of the last package of `table`, which may say anything that Checker lets
// through.
size_t readAll(const ResourceTable& table) {
  const Package& package = table.packages().back();
  const std::vector<std::vector<ResId>> styleables = styleablesOf(package);
  size_t read = textOf(package).size();
  Resources resources(table);
  resources.setConfiguration(*parseConfig("ko-land-night-hdpi"));
  Theme styled(resources);  // of every style before
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      const ResId id = makeResId(package.id, type.id, entry.id);
      read += table.nameOf(id).value_or("").size();
      read += one(table.find(package.name, type.type, entry.name.view()).has_value());
      if (const std::optional<ResolvedValue> v = resources.getValue(id)) {
        read += textOf(*v).size();
      }
      read += one(resources.getQuantityText(id, 1).has_value());
      read += one(getColor(styled, id).has_value());
      if (const std::optional<ColorStateList> colors = getColorStateList(resources, id)) {
        read += colors->items().size() + one(colors->colorForState({id}, 0) != 0);
      }
      read += readFonts(getFontFamily(resources, id));
      const XmlNode root = xmlRoot(resources, id);
      for (XmlNode node = root; node; node = node.next(root)) {
        if (node.attributeCount() == 0) continue;
        const AttributeSet set = attributeSet(node, id);
        read += set.attributes.size();
        for (const std::vector<ResId>& attrs : styleables) {
          read += readArray(obtainStyledAttributes(styled, &set, attrs), styled);
        }
      }
      Theme theme(resources);
      if (theme.applyStyle(id, true)) {
        styled.applyStyle(id, true);
        for (const std::vector<ResId>& attrs : styleables) {
          for (const ResId attr : attrs) read += one(theme.attr(attr).has_value());
          read += readArray(obtainStyledAttributes(theme, nullptr, attrs, 0, id), theme);
        }
      }
    }
  }
  return read;
}

template <typename T>
using Handle = std::unique_ptr<T, void (*)(T*)>;

// The functions of the C API, of `files` of the same packages, the last of which is `package`. None
// says that it failed, as one does that caught an exception.
class CReader {
 public:
  size_t read(const std::vector<std::filesystem::path>& files, const Package& package) {
    const Handle<hydroid_res_table> table(hydroid_res_table_create(), hydroid_res_table_destroy);
    for (const std::filesystem::path& file : files) {
      EXPECT_EQ(hydroid_res_table_add_hrt(table.get(), file.u8string().c_str()), 1)
          << hydroid_res_table_error(table.get());
    }
    const Handle<hydroid_res_resources> resources(hydroid_res_resources_create(table.get()),
                                                  hydroid_res_resources_destroy);
    const Handle<hydroid_res_theme> theme(hydroid_res_theme_create(resources.get()),
                                          hydroid_res_theme_destroy);
    table_ = table.get();
    resources_ = resources.get();
    theme_ = theme.get();
    styleables_ = styleablesOf(package);
    for (const TypeTable& type : package.types) {
      for (const Entry& entry : type.entries) {
        readEntry(makeResId(package.id, type.id, entry.id));
      }
    }
    return read_;
  }

 private:
  // Whether there is something, which `result` says of a function that did not fail.
  bool there(int result) {
    EXPECT_GE(result, 0);
    read_ += one(result == 1);
    return result == 1;
  }

  void text(const char* s, size_t size) {
    if (s != nullptr) read_ += size + static_cast<size_t>(std::count(s, s + size, 'e'));
  }

  void value(const hydroid_res_value& v) {
    text(v.string, v.string_length);
    text(v.source, v.source_length);
    if (v.kind == HYDROID_RES_VALUE_STYLED_STRING) return spans(v);
    for (size_t i = 0; i < v.inlined_count; i++) read_ += v.inlined[i];
  }

  // The UTF-16 units of the first `size` bytes of `s`, which may be no UTF-8: a character is a byte
  // and those after it that go on with one.
  static size_t unitsOf(const char* s, size_t size) {
    size_t units = 0;
    for (size_t i = 0; i < size; i++) {
      const auto c = static_cast<unsigned char>(s[i]);
      if (i == 0 || (c & 0xc0) != 0x80) units += c >= 0xf0 ? 2 : 1;
    }
    return units;
  }

  // Whatever a file says of them, they are within the text, and between its characters, at the same
  // place in both units.
  void spans(const hydroid_res_value& v) {
    for (size_t i = 0; i < hydroid_res_value_span_count(&v); i++) {
      hydroid_res_span span{};
      if (!there(hydroid_res_value_span(&v, i, &span))) continue;
      EXPECT_LE(span.utf16_start, span.utf16_end);
      EXPECT_LE(span.utf8_start, span.utf8_end);
      EXPECT_LE(span.utf8_end, v.string_length);
      for (const size_t at : {span.utf8_start, span.utf8_end}) {
        EXPECT_TRUE(at == 0 || (static_cast<unsigned char>(v.string[at]) & 0xc0) != 0x80) << at;
      }
      if (span.utf8_end <= v.string_length) {
        EXPECT_EQ(span.utf16_start, unitsOf(v.string, span.utf8_start));
        EXPECT_EQ(span.utf16_end, unitsOf(v.string, span.utf8_end));
      }
      text(span.name, span.name_length);
      text(span.tag, span.tag_length);
      for (size_t j = 0; j < span.attribute_count; j++) {
        hydroid_res_span_attribute attribute{};
        if (!there(hydroid_res_value_span_attribute(&v, i, j, &attribute))) continue;
        text(attribute.name, attribute.name_length);
        text(attribute.value, attribute.value_length);
      }
    }
  }

  void colors(hydroid_res_color_state_list* list) {
    const Handle<hydroid_res_color_state_list> owned(list, hydroid_res_color_state_list_destroy);
    read_ += one(hydroid_res_color_state_list_default_color(list) != 0);
    for (size_t i = 0; i < hydroid_res_color_state_list_count(list); i++) {
      uint32_t color = 0;
      const int32_t* states = nullptr;
      size_t count = 0;
      if (!there(hydroid_res_color_state_list_item(list, i, &color, &states, &count))) continue;
      read_ += static_cast<size_t>(std::count(states, states + count, 0));
    }
  }

  void fonts(hydroid_res_font_family* family) {
    const Handle<hydroid_res_font_family> owned(family, hydroid_res_font_family_destroy);
    for (size_t i = 0; i < hydroid_res_font_family_count(family); i++) {
      hydroid_res_font font{};
      if (!there(hydroid_res_font_family_font(family, i, &font))) continue;
      text(font.path, font.path_length);
      text(font.source, font.source_length);
      text(font.variation_settings, font.variation_settings_length);
    }
    hydroid_res_font_provider provider{};
    if (!there(hydroid_res_font_family_provider(family, &provider))) return;
    text(provider.authority, provider.authority_length);
    text(provider.package, provider.package_length);
    text(provider.query, provider.query_length);
    text(provider.system_font_family, provider.system_font_family_length);
  }

  void array(hydroid_res_typed_array* given) {
    const Handle<hydroid_res_typed_array> owned(given, hydroid_res_typed_array_destroy);
    ASSERT_NE(given, nullptr);
    const hydroid_res_display_metrics metrics = {1.5f, 1.5f, 240};
    for (size_t i = 0; i < hydroid_res_typed_array_length(given); i++) {
      hydroid_res_value v{};
      int32_t number = 0;
      uint32_t color = 0;
      int boolean = 0;
      float real = 0;
      if (there(hydroid_res_typed_array_value(given, i, &v, nullptr, nullptr))) value(v);
      there(hydroid_res_typed_array_int(given, i, &number));
      there(hydroid_res_typed_array_integer(given, i, &number));
      there(hydroid_res_typed_array_bool(given, i, &boolean));
      there(hydroid_res_typed_array_float(given, i, &real));
      there(hydroid_res_typed_array_color(given, i, &color));
      there(hydroid_res_typed_array_theme_color(given, i, theme_, &color));
      there(hydroid_res_typed_array_dimension(given, i, &metrics, &real));
      there(hydroid_res_typed_array_dimension_pixel_offset(given, i, &metrics, &number));
      there(hydroid_res_typed_array_dimension_pixel_size(given, i, &metrics, &number));
      there(hydroid_res_typed_array_layout_dimension(given, i, &metrics, &number));
      there(hydroid_res_typed_array_fraction(given, i, 1, 2, &real));
      hydroid_res_color_state_list* list = nullptr;
      if (there(hydroid_res_typed_array_color_state_list(given, i, theme_, &list))) colors(list);
    }
  }

  // `node` and what is in it, which is no deeper than what the test writes.
  void xml(hydroid_res_xml_node node, uint32_t id) {
    hydroid_res_xml_info info{};
    hydroid_res_xml_node_info(node, &info);
    text(info.name, info.name_length);
    text(info.text, info.text_length);
    for (size_t i = 0; i < info.attribute_count; i++) {
      hydroid_res_xml_attribute attribute{};
      if (!there(hydroid_res_xml_node_attribute(node, i, &attribute))) continue;
      text(attribute.ns, attribute.ns_length);
      text(attribute.name, attribute.name_length);
      value(attribute.value);
    }
    for (size_t i = 0; i < info.namespace_count; i++) {
      hydroid_res_xml_namespace ns{};
      if (there(hydroid_res_xml_node_namespace(node, i, &ns))) text(ns.uri, ns.uri_length);
    }
    for (const std::vector<ResId>& attrs : styleables_) {
      array(hydroid_res_obtain_styled_attributes_of_xml(theme_, node, id, attrs.data(),
                                                        attrs.size(), 0, 0, nullptr));
    }
    hydroid_res_color_state_list* list = nullptr;
    if (there(hydroid_res_xml_color_state_list(theme_, node, &list, nullptr))) colors(list);
    hydroid_res_xml_node child{};
    for (bool more = there(hydroid_res_xml_node_first_child(node, &child)); more;
         more = there(hydroid_res_xml_node_next_sibling(child, &child))) {
      xml(child, id);
    }
  }

  void readEntry(uint32_t id) {
    hydroid_res_value v{};
    uint32_t color = 0;
    const uint32_t* attrs = nullptr;
    size_t count = 0;
    if (there(hydroid_res_table_styleable(table_, id, &attrs, &count))) {
      read_ += static_cast<size_t>(std::count(attrs, attrs + count, 0u));
    }
    if (there(hydroid_res_resources_value(resources_, id, &v, nullptr))) value(v);
    if (there(hydroid_res_resources_resolved_value(resources_, id, 0, &v, nullptr, nullptr))) {
      value(v);
    }
    if (there(hydroid_res_resources_quantity_text(resources_, id, 1, &v, nullptr, nullptr))) {
      value(v);
    }
    there(hydroid_res_resources_color(resources_, id, &color, nullptr));
    there(hydroid_res_theme_color(theme_, id, &color, nullptr));
    hydroid_res_color_state_list* list = nullptr;
    if (there(hydroid_res_resources_color_state_list(resources_, id, &list, nullptr))) {
      colors(list);
    }
    if (there(hydroid_res_theme_color_state_list(theme_, id, &list, nullptr))) colors(list);
    hydroid_res_font_family* family = nullptr;
    if (there(hydroid_res_resources_font_family(resources_, id, &family, nullptr))) fonts(family);
    hydroid_res_xml_node root{};
    if (there(hydroid_res_resources_xml(resources_, id, 0, &root, nullptr, nullptr))) xml(root, id);
    if (!there(hydroid_res_theme_apply_style(theme_, id, 1))) return;
    for (const std::vector<ResId>& styleable : styleables_) {
      for (const ResId attr : styleable) {
        if (there(hydroid_res_theme_value(theme_, attr, 1, &v, nullptr, nullptr))) value(v);
      }
      array(hydroid_res_obtain_styled_attributes(theme_, nullptr, styleable.data(),
                                                 styleable.size(), 0, id, nullptr));
    }
  }

  const hydroid_res_table* table_ = nullptr;
  const hydroid_res_resources* resources_ = nullptr;
  hydroid_res_theme* theme_ = nullptr;
  std::vector<std::vector<ResId>> styleables_;
  size_t read_ = 0;
};

// A tag that starts and ends between the two UTF-16 units of an emoji, as aapt2 makes none: in the
// C API it does at the start of each.
TEST(Hrt, NoTagIsWithinACharacter) {
  const TempDir dir;
  dir.write("res/values/v.xml", "<resources><string name='s'>한😀<b>글😀</b></string></resources>");
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(dir.path() / "res", "com.example", kAppPackageId));
  const Package& package = *table.package("com.example");
  ASSERT_EQ(package.styledStrings.size(), 1u);
  ASSERT_EQ(package.styledStrings[0].spans.size(), 1u);
  const Span& bold = package.styledStrings[0].spans[0];
  ASSERT_EQ(bold.firstChar, 3u);
  ASSERT_EQ(bold.lastChar, 5u);

  std::string bytes(toHrt(package));
  const auto at = [&](const uint32_t& number) {
    return static_cast<size_t>(reinterpret_cast<const char*>(&number) - toHrt(package).data());
  };
  put(bytes, at(bold.firstChar), uint32_t{2});
  put(bytes, at(bold.lastChar), uint32_t{4});
  rehash(bytes);
  const std::filesystem::path file = dir.path() / "app.hrt";
  writeBytes(file, bytes);

  const Handle<hydroid_res_table> read(hydroid_res_table_create(), hydroid_res_table_destroy);
  ASSERT_EQ(hydroid_res_table_add_hrt(read.get(), file.u8string().c_str()), 1)
      << hydroid_res_table_error(read.get());
  const Handle<hydroid_res_resources> resources(hydroid_res_resources_create(read.get()),
                                                hydroid_res_resources_destroy);
  hydroid_res_value value{};
  ASSERT_EQ(hydroid_res_resources_value(resources.get(), *table.find("com.example:string/s"),
                                        &value, nullptr),
            1);
  hydroid_res_span span{};
  ASSERT_EQ(hydroid_res_value_span(&value, 0, &span), 1);
  EXPECT_EQ(span.utf16_start, 1u);
  EXPECT_EQ(span.utf16_end, 4u);
  EXPECT_EQ(span.utf8_start, 3u);
  EXPECT_EQ(span.utf8_end, 10u);
}

// Files made to be wrong, their hash right: with each byte changed in turn, in ways that make a
// number a little off, very large, and none, each is an error or reads as something. The sanitizers
// see that nothing out of it is read. In parts, for ctest to run at the same time.
class HrtBytes : public testing::TestWithParam<size_t> {
 public:
  static constexpr size_t kParts = 8;

  // Calls `check` with each file of this part that `bytes` are changed to: with each byte in every
  // way, or in one, by turns, for a `check` that takes long.
  template <typename Check>
  static void change(const std::string& bytes, bool everyWay, Check check) {
    for (size_t i = detail::kHashedFrom + GetParam(); i < bytes.size(); i += kParts) {
      for (const size_t way : {0u, 1u, 2u}) {
        if (!everyWay && way != i % 3) continue;
        std::string changed = bytes;
        char& c = changed[i];
        c = way == 0 ? static_cast<char>(c + 1) : way == 1 ? static_cast<char>(c ^ 0x80) : '\0';
        if (changed == bytes) continue;
        SCOPED_TRACE("byte " + std::to_string(i) + ", way " + std::to_string(way));
        rehash(changed);
        check(changed);
        if (HasFatalFailure()) return;
      }
    }
  }
};
INSTANTIATE_TEST_SUITE_P(Parts, HrtBytes, testing::Range(size_t{0}, HrtBytes::kParts));

// Nor does a LocaleConfig in one, which the C API reads of it.
TEST_P(HrtBytes, NoneBreaksALocaleConfig) {
  const TempDir dir;
  dir.write("res/xml/a.xml",
            "<locale-config xmlns:android='http://schemas.android.com/apk/res/android' "
            "android:defaultLocale='@string/s'><locale android:name='fr'/>"
            "<locale android:name='@string/s'/></locale-config>");
  dir.write("res/values/v.xml",
            "<resources><string name='s'>@string/t</string><string name='t'>ko-KR</string>"
            "</resources>");
  ResourceTable app;
  ASSERT_TRUE(app.addPackage(dir.path() / "res", "com.example", kAppPackageId));
  const uint32_t id = app.find("com.example:xml/a").value_or(0);
  const std::string file = (dir.path() / "app.hrt").u8string();
  const Handle<hydroid_res_locale_config> config(hydroid_res_locale_config_create(),
                                                 hydroid_res_locale_config_destroy);
  size_t loaded = 0;
  size_t read = 0;
  size_t languages = 0;
  change(std::string(toHrt(*app.package("com.example"))), /*everyWay=*/true,
         [&](const std::string& changed) {
           writeBytes(dir.path() / "app.hrt", changed);
           const Handle<hydroid_res_table> table(hydroid_res_table_create(),
                                                 hydroid_res_table_destroy);
           if (hydroid_res_table_add_hrt(table.get(), file.c_str()) != 1) return;
           loaded++;
           const Handle<hydroid_res_resources> resources(hydroid_res_resources_create(table.get()),
                                                         hydroid_res_resources_destroy);
           if (hydroid_res_locale_config_read_resource(config.get(), resources.get(), id) != 1) {
             EXPECT_STRNE(hydroid_res_locale_config_error(config.get()), "");
             EXPECT_STRNE(hydroid_res_locale_config_error(config.get()), "out of memory\n");
             return;
           }
           read++;
           for (size_t i = 0; i < hydroid_res_locale_config_count(config.get()); i++) {
             languages += std::strlen(hydroid_res_locale_config_locale(config.get(), i)) > 1;
           }
         });
  EXPECT_GT(read, 0u);
  EXPECT_LT(read, loaded);
  EXPECT_GT(languages, 0u);
}

TEST_P(HrtBytes, NoneBreaksTheReader) {
  const Everything all;
  size_t rejected = 0;
  size_t accepted = 0;
  size_t read = 0;
  change(std::string(toHrt(all.app())), /*everyWay=*/true, [&](const std::string& changed) {
    ResourceTable table = all.lib;
    std::vector<Diagnostic> errors;
    const bool added = table.addHrt(all.file(changed), &errors);
    // What reads past the bytes of a block is seen, and what reads past a mapped file may not be.
    Given given(changed);
    ResourceTable ofBytes = all.lib;
    std::vector<Diagnostic> told;
    ASSERT_EQ(ofBytes.addHrt(given.give(), given.size(), &told), added);
    ASSERT_EQ(told.size(), errors.size());
    if (added) {
      accepted++;
      ASSERT_TRUE(given.has(ofBytes.packages().back()));
      read += readAll(ofBytes);
    } else {
      rejected++;
      ASSERT_EQ(errors.size(), 1u);
      ASSERT_EQ(told[0].message, errors[0].message);
      ASSERT_EQ(given.released(), 1);
    }
  });
  EXPECT_GT(accepted, 100u);  // of the letters of its strings, and its numbers
  EXPECT_GT(rejected, 100u);
  EXPECT_GT(read, 0u);
}

// A library, com.lib, with colors and fonts of files, and an app that names what is in it, whose
// res/ folder is `app`. The package android has the attributes that those files are read by.
struct Library {
  Library() {
    dir.write("android/values/v.xml", R"(<resources>
  <attr name="color" format="color"/><public type="attr" name="color" id="0x010101a5"/>
  <attr name="alpha" format="float"/><public type="attr" name="alpha" id="0x0101031f"/>
  <attr name="lStar" format="float"/><public type="attr" name="lStar" id="0x01010647"/>
  <attr name="state_on" format="boolean"/><public type="attr" name="state_on" id="0x010100a7"/>
  <attr name="font" format="reference"/><public type="attr" name="font" id="0x01010532"/>
  <attr name="weight" format="integer"/><public type="attr" name="weight" id="0x01010533"/>
  <attr name="axes" format="string"/><public type="attr" name="axes" id="0x01010570"/>
  <attr name="authority" format="string"/><public type="attr" name="authority" id="0x01010550"/>
  <attr name="query" format="string"/><public type="attr" name="query" id="0x01010551"/>
  <attr name="package" format="string"/><public type="attr" name="package" id="0x01010557"/>
</resources>)");
    dir.write("lib/values/v.xml", R"(<resources>
  <attr name="tint" format="color"/><public type="attr" name="tint"/>
  <attr name="size" format="dimension"/>
  <attr name="mode"><enum name="off" value="0"/><enum name="on" value="1"/></attr>
  <public type="attr" name="mode"/>
  <attr name="edge"><flag name="top" value="1"/><flag name="left" value="2"/></attr>
  <public type="attr" name="edge"/>
  <declare-styleable name="V"><attr name="tint"/><attr name="size"/><attr name="mode"/>
  </declare-styleable>
  <style name="T"><item name="tint">@color/b</item><item name="size">2dp</item></style>
  <public type="style" name="T"/>
  <color name="c">#123</color>
  <public type="color" name="a"/>
  <string name="styled">😀<b></b><font size="3">한<i>😀</i></font></string>
</resources>)");
    const std::string xmlns = " xmlns:android='http://schemas.android.com/apk/res/android'";
    dir.write("lib/color/a.xml", "<selector" + xmlns +
                                     "><item android:state_on='true' android:color='?attr/tint' "
                                     "android:lStar='50'/><item android:color='@color/b' "
                                     "android:alpha='0.5'/></selector>");
    dir.write("lib/color/b.xml",
              "<selector" + xmlns + "><item android:color='@color/c'/></selector>");
    dir.write("lib/font/f.xml", "<font-family" + xmlns +
                                    "><font android:font='@font/s' android:weight='700' "
                                    "android:axes='x'/></font-family>");
    dir.write("lib/font/p.xml", "<font-family" + xmlns +
                                    " android:authority='a' android:query='q' "
                                    "android:package='p'/>");
    dir.write("lib/font/s.ttf", "ttf");
    dir.write("lib/layout/l.xml",
              "<V xmlns:app='http://schemas.android.com/apk/res-auto' app:tint='@color/a' "
              "app:mode='on'/>");
    dir.write("app/values/v.xml", R"(<resources>
  <style name="A" parent="com.lib:T"><item name="com.lib:mode">on</item>
    <item name="com.lib:edge">top|left</item><item name="com.lib:tint">@com.lib:color/a</item>
  </style>
  <declare-styleable name="V"><attr name="com.lib:tint"/><attr name="com.lib:mode"/>
  </declare-styleable>
  <color name="c">@com.lib:color/a</color>
</resources>)");
    dir.write("app/layout/l.xml",
              "<V xmlns:lib='http://schemas.android.com/apk/res/com.lib' lib:mode='off' "
              "lib:edge='left' lib:tint='@color/c'/>");
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(android.addPackage(dir.path() / "android", "android", kFrameworkPackageId, &errors))
        << errorsOf(errors);
    ResourceTable table = android;
    EXPECT_TRUE(table.addPackage(dir.path() / "lib", "com.lib", kLibId, &errors))
        << errorsOf(errors);
    bytes = toHrt(table.packages().back());
    writeBytes(androidFile(), toHrt(table.packages().front()));
  }

  std::filesystem::path androidFile() const { return dir.path() / "android.hrt"; }
  std::filesystem::path file() const { return dir.path() / "lib.hrt"; }

  // Adds the app to `table`, which has com.lib.
  bool addApp(ResourceTable& table, std::vector<Diagnostic>* errors = nullptr) const {
    return table.addPackage(dir.path() / "app", "com.example", kAppPackageId, errors);
  }

  TempDir dir;
  ResourceTable android;
  std::string bytes;  // the .hrt file of com.lib
};

// What the test below reads of each file is there in the one that is not changed, and is that of
// the folder.
TEST(Hrt, ColorsAndFontsReadBackTheSame) {
  const Library library;
  writeBytes(library.file(), library.bytes);
  std::vector<Diagnostic> errors;
  ResourceTable direct = library.android;
  ASSERT_TRUE(direct.addPackage(library.dir.path() / "lib", "com.lib", kLibId));
  ResourceTable table = library.android;
  ASSERT_EQ(whyNot(table, library.file()), "");
  EXPECT_EQ(readAll(table), readAll(direct));
  EXPECT_GT(CReader().read({library.androidFile(), library.file()}, table.packages().back()), 0u);
  ASSERT_TRUE(library.addApp(direct, &errors)) << errorsOf(errors);
  ASSERT_TRUE(library.addApp(table, &errors)) << errorsOf(errors);
  EXPECT_EQ(readAll(table), readAll(direct));

  const Resources resources(table);
  EXPECT_EQ(getColor(resources, table.find("com.example:color/c").value()), 0x80112233u);
  const auto family = [&](const char* name) {
    return getFontFamily(resources, table.find(name).value());
  };
  ASSERT_TRUE(family("com.lib:font/f"));
  EXPECT_EQ(family("com.lib:font/f")->fonts.size(), 1u);
  ASSERT_TRUE(family("com.lib:font/p"));
  EXPECT_TRUE(family("com.lib:font/p")->provider);
  Theme theme(resources);
  ASSERT_TRUE(theme.applyStyle(table.find("com.example:style/A").value(), true));
  const std::optional<ResolvedValue> edge = theme.attr(table.find("com.lib:attr/edge").value());
  ASSERT_TRUE(edge);
  EXPECT_EQ(edge->value, Value::integer(3, IntFormat::Hex));
}

#ifdef HYDROID_RC
std::string quoted(const std::filesystem::path& path) { return "\"" + path.string() + "\""; }

// What `hydroid-rc compile` of `res` to `out`, with `with` after that, exits with.
int runCompile(const std::filesystem::path& res, const std::filesystem::path& out,
               const std::string& with) {
  std::string command =
      quoted(HYDROID_RC) + " compile " + quoted(res) + " -o " + quoted(out) + " " + with;
#ifdef _WIN32
  command = "\"" + command + "\"";  // cmd takes the first and the last quote off
#endif
  return std::system(command.c_str());
}

// The files of two screens that an app downloads, each to a folder of its own: where one is does
// not say which screen it is of, but the package that the value is of does (README.md).
TEST(Hrt, TheImagesOfAScreenAreInTheFolderOfItsPackage) {
  const TempDir dir;
  const auto in = [&](const std::string& name) { return dir.path() / name; };
  dir.write("app/values/v.xml", "<resources><public type='drawable' name='icon'/></resources>");
  dir.write("app/drawable-hdpi/icon.png", "app");
  for (const std::string name : {"one", "two"}) {
    dir.write(name + "/drawable-hdpi/icon.png", name);
    dir.write(name + "/font/f.ttf", "font of " + name);
    dir.write(name + "/values/v.xml",
              "<resources><drawable name='own'>@drawable/icon</drawable>"
              "<drawable name='app'>@com.app:drawable/icon</drawable></resources>");
  }
  ASSERT_EQ(runCompile(in("app"), in("app.hrt"), "--files " + quoted(in("app-files")) + " com.app"),
            0);
  for (const std::string name : {"one", "two"}) {
    ASSERT_EQ(runCompile(in(name), in(name + ".hrt"),
                         "--package-id 0x80 -I " + quoted(in("app.hrt")) + " --files " +
                             quoted(in(name + "-files")) + " com." + name),
              0);
  }
  ResourceTable table;
  HrtOptions options;
  options.relink = true;
  for (const char* file : {"app.hrt", "one.hrt", "two.hrt"}) {
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addHrt(in(file), options, &errors)) << errorsOf(errors);
  }
  const Resources resources(table);
  const auto read = [&](const char* name) -> std::string {
    const std::optional<ResolvedValue> v = resources.getValue(table.find(name).value());
    if (!v || v->value.kind() != ValueKind::File) return "no file";
    const std::string folder = std::string(v->package->name).substr(4) + "-files";
    const FileRef& file = v->package->files[v->value.index()];
    std::ifstream bytes(in(folder) / std::string(file.path), std::ios::binary);
    return {std::istreambuf_iterator<char>(bytes), std::istreambuf_iterator<char>()};
  };
  EXPECT_EQ(read("com.one:drawable/own"), "one");
  EXPECT_EQ(read("com.two:drawable/own"), "two");
  EXPECT_EQ(read("com.one:drawable/app"), "app");
  EXPECT_EQ(read("com.two:drawable/app"), "app");
  EXPECT_EQ(read("com.one:font/f"), "font of one");
  EXPECT_EQ(read("com.two:font/f"), "font of two");
}

// The framework, a library with an id of its own and an app that names what is in both, made by
// hydroid-rc and nothing else, are the packages that addFramework and addPackage make of the
// folders, whole (#428).
TEST(Hrt, MadeByHydroidRcAloneIsTheSame) {
  const TempDir dir;
  dir.write("lib/values/v.xml", R"(<resources>
  <attr name="tint" format="color"/><public type="attr" name="tint"/>
  <style name="T" parent="@android:style/Theme"><item name="tint">@android:color/white</item>
    <item name="android:textColor">?attr/tint</item></style><public type="style" name="T"/>
  <string name="s">lib</string><public type="string" name="s"/><string name="hidden">h</string>
</resources>)");
  dir.write("lib/values-ko/v.xml", "<resources><string name='s'>ko</string></resources>");
  dir.write("lib/raw/data.bin", "bytes");
  dir.write("app/values/v.xml", R"(<resources>
  <style name="A" parent="com.lib:T"><item name="com.lib:tint">#123</item></style>
  <string name="a">@com.lib:string/s</string><string name="b">@*com.lib:string/hidden</string>
  <string name="ok">@android:string/ok</string>
</resources>)");
  dir.write("app/layout/l.xml",
            "<V xmlns:android='http://schemas.android.com/apk/res/android' "
            "xmlns:lib='http://schemas.android.com/apk/res/com.lib' android:text='@string/a' "
            "lib:tint='?com.lib:attr/tint'/>");
  const auto in = [&](const char* name) { return dir.path() / name; };
  const auto compile = [&](const std::filesystem::path& res, const char* to,
                           const std::string& with) { return runCompile(res, in(to), with); };
  const std::string framework = "-I " + quoted(in("framework.hrt"));
  ASSERT_EQ(compile(HYDROID_FRAMEWORK_RES_DIR, "framework.hrt", "android"), 0);
  ASSERT_EQ(compile(in("lib"), "lib.hrt", "--package-id 0x80 " + framework + " com.lib"), 0);
  ASSERT_EQ(compile(in("app"), "app.hrt", framework + " -I " + quoted(in("lib.hrt")) + " com.app"),
            0);

  std::vector<Diagnostic> errors;
  ResourceTable folders = frameworkTable();
  ASSERT_TRUE(folders.addPackage(in("lib"), "com.lib", 0x80, &errors)) << errorsOf(errors);
  ASSERT_TRUE(folders.addPackage(in("app"), "com.app", kAppPackageId, &errors)) << errorsOf(errors);
  ResourceTable files;
  for (const char* file : {"framework.hrt", "lib.hrt", "app.hrt"}) {
    ASSERT_EQ(whyNot(files, in(file)), "") << file;
  }
  ASSERT_EQ(files.packages().size(), folders.packages().size());
  for (size_t i = 0; i < files.packages().size(); i++) {
    // Not by EXPECT_EQ, which would print the framework.
    EXPECT_TRUE(toHrt(files.packages()[i]) == toHrt(folders.packages()[i])) << i;
  }
  std::ostringstream ofFiles;
  std::ostringstream ofFolders;
  dump(ofFiles, files);
  dump(ofFolders, folders);
  EXPECT_TRUE(ofFiles.str() == ofFolders.str());
  EXPECT_NE(ofFiles.str().find("\nPackage name=com.lib id=80\n"), std::string::npos);
  EXPECT_EQ(files.nameOf(0x80010000), "com.lib:attr/tint");
}
#endif

// As NoneBreaksTheReader, of a file with colors and fonts, by the C API too, and of a library: an
// app compiled with it looks up the attributes it says there are.
TEST_P(HrtBytes, NoneBreaksWhatIsCompiledWithIt) {
  const Library library;
  size_t rejected = 0;
  size_t accepted = 0;
  size_t compiled = 0;
  size_t read = 0;
  change(library.bytes, /*everyWay=*/false, [&](const std::string& changed) {
    writeBytes(library.file(), changed);
    ResourceTable table = library.android;
    if (!table.addHrt(library.file())) {
      rejected++;
      return;
    }
    accepted++;
    read += readAll(table);
    read += CReader().read({library.androidFile(), library.file()}, table.packages().back());
    if (library.addApp(table)) {
      compiled++;
      read += readAll(table);
    }
  });
  EXPECT_GT(rejected, 50u);
  EXPECT_GT(accepted, 50u);
  EXPECT_GT(compiled, 50u);
  EXPECT_LT(compiled, accepted);
  EXPECT_GT(read, 0u);
}

// Two versions of an app, com.app, with the framework of each, and screens that name what is in
// them, which are compiled with one version and loaded into the other, as an app downloads them. In
// version 2 every id is another, and the attrs are in another order by them.
struct Versions {
  Versions() {
    dir.write("android1/values/v.xml", R"(<resources>
  <attr name="color" format="color"/><public type="attr" name="color" id="0x010101a5"/>
  <attr name="text" format="string"/><public type="attr" name="text" id="0x010101a6"/>
  <attr name="secret" format="integer"/><attr name="hidden" format="integer"/>
  <string name="ok">OK</string><public type="string" name="ok" id="0x01040000"/>
</resources>)");
    dir.write("android2/values/v.xml", R"(<resources>
  <attr name="color" format="color"/><public type="attr" name="color" id="0x010101b5"/>
  <attr name="text" format="string"/><public type="attr" name="text" id="0x010101a6"/>
  <attr name="secret" format="integer"/><attr name="a" format="integer"/><attr name="b"/>
  <string name="ok">OK</string><public type="string" name="ok" id="0x01050003"/>
</resources>)");
    dir.write("app1/values/v.xml", R"(<resources>
  <attr name="edge"><flag name="left" value="2"/><flag name="top" value="1"/></attr>
  <attr name="mode"><enum name="off" value="0"/><enum name="on" value="1"/></attr>
  <attr name="size" format="dimension"/><attr name="tint" format="color|reference"/>
  <color name="c">#123456</color><color name="d">#111</color>
  <string name="s">one</string><string name="hidden">h</string>
  <style name="Theme"><item name="tint">#fff</item></style>
</resources>)");
    dir.write("app1/values/z.xml", kPublic);
    dir.write("app2/values/v.xml", R"(<resources>
  <public type="attr" name="tint" id="0x7f030000"/><public type="attr" name="size" id="0x7f030001"/>
  <public type="attr" name="mode" id="0x7f030002"/><public type="attr" name="edge" id="0x7f030003"/>
  <attr name="edge"><flag name="left" value="0x2"/><flag name="right" value="4"/>
    <flag name="top" value="0x1"/></attr>
  <attr name="mode"><enum name="auto" value="2"/><enum name="off" value="0"/>
    <enum name="on" value="1"/></attr>
  <attr name="size" format="dimension"/><attr name="tint" format="color|reference"/>
  <bool name="more">true</bool><color name="b">#222</color>
  <color name="c">#654321</color><color name="d">#111</color>
  <string name="a">new</string><string name="s">two</string><string name="hidden">h2</string>
  <style name="Base"/><style name="Theme" parent="Base"><item name="tint">#000</item></style>
</resources>)");
    // Read last, so that the ids above stay.
    dir.write("app2/values/z.xml", kPublic);
    dir.write("screen/values/v.xml", R"(<resources>
  <attr name="own" format="reference|string"/>
  <attr name="which"><enum name="first" value="1"/><enum name="last" value="9"/></attr>
  <string name="alias">@com.app:string/s</string><string name="mine">@string/alias</string>
  <string name="private">@*com.app:string/hidden</string><string name="ok">@android:string/ok</string>
  <color name="c">@com.app:color/c</color><color name="of">?com.app:attr/tint</color>
  <array name="all"><item>@com.app:color/d</item><item>@color/c</item><item>3</item></array>
  <plurals name="n"><item quantity="one">@com.app:string/s</item><item quantity="other">x</item>
  </plurals>
  <style name="S" parent="com.app:Theme">
    <item name="com.app:tint">@com.app:color/c</item><item name="own">a</item>
    <item name="com.app:edge">top|left</item><item name="com.app:mode">on</item>
    <item name="com.app:size">2dp</item><item name="which">last</item>
    <item name="android:color">?com.app:attr/tint</item><item name="*android:secret">7</item>
  </style>
  <style name="S.Child"><item name="own">@com.app:string/s</item></style>
  <declare-styleable name="V"><attr name="com.app:tint"/><attr name="own"/>
    <attr name="com.app:edge"/><attr name="android:color"/></declare-styleable>
</resources>)");
    dir.write("screen/values-ko/v.xml",
              "<resources><string name='alias'>ko</string><color name='c'>@com.app:color/d</color>"
              "</resources>");
    dir.write("screen/layout/main.xml", R"(<V plain="x" id="@+id/root"
    xmlns:android="http://schemas.android.com/apk/res/android"
    xmlns:app="http://schemas.android.com/apk/res/com.app"
    xmlns:own="http://schemas.android.com/apk/res-auto"
    app:size="1dp" app:edge="left" app:mode="off" app:tint="@com.app:color/c"
    android:text="@string/alias" android:color="#fff" own:own="t" another="y">
  text <W app:tint="?com.app:attr/tint" own:which="first" app:mode="on"/> <X/>
</V>)");
    // Which names a screen too.
    dir.write("part/values/v.xml", R"(<resources>
  <string name="p">@*com.screen:string/alias</string><color name="q">@com.app:color/d</color>
  <style name="P" parent="*com.screen:S"><item name="*com.screen:which">first</item>
    <item name="com.app:mode">off</item></style>
</resources>)");
  }

  static constexpr const char* kPublic = R"(<resources>
  <public type="attr" name="tint"/><public type="attr" name="size"/>
  <public type="attr" name="mode"/><public type="attr" name="edge"/>
  <public type="color" name="c"/><public type="color" name="d"/>
  <public type="string" name="s"/><public type="style" name="Theme"/>
</resources>)";

  void add(ResourceTable& table, const std::string& folder, const char* name, uint8_t id) const {
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(dir.path() / folder, name, id, &errors)) << errorsOf(errors);
  }

  // The framework and the app of `version`, each time read again.
  ResourceTable app(const std::string& version) const {
    ResourceTable table;
    add(table, "android" + version, "android", kFrameworkPackageId);
    add(table, "app" + version, "com.app", kAppPackageId);
    return table;
  }

  // Writes `package` to a file named for it.
  std::filesystem::path file(const Package& package) const {
    const std::filesystem::path path = dir.path() / (std::string(package.name) + ".hrt");
    writeBytes(path, toHrt(package));
    return path;
  }

  TempDir dir;
};

constexpr uint8_t kScreenId = 0x80;

HrtOptions relinking() {
  HrtOptions options;
  options.relink = true;
  return options;
}

// The errors of adding `file` to `table` by its names, which stays as it was if there are any. Its
// bytes do the same.
std::vector<std::string> unlinked(ResourceTable& table, const std::filesystem::path& file) {
  std::vector<Diagnostic> errors;
  const ResourceTable before = table;
  const size_t packages = table.packages().size();
  const uint64_t revision = table.revision();
  const bool added = table.addHrt(file, relinking(), &errors);
  expectTheSameOfBytes(before, table, file, relinking(), /*replace=*/false, errors);
  EXPECT_EQ(added, errors.empty());
  EXPECT_EQ(table.packages().size(), packages + (added ? 1 : 0));
  EXPECT_EQ(table.revision() != revision, added);
  std::vector<std::string> out;
  for (const Diagnostic& d : errors) {
    EXPECT_EQ(d.file, file);
    EXPECT_EQ(d.line, 0);
    out.push_back(d.message);
  }
  return out;
}

using Texts = std::vector<std::string>;

// What is wrong with replacing the package of `file` in `table`, which stays as it was, each
// package where it was, if anything is. Its bytes do the same.
Texts unreplaced(ResourceTable& table, const std::filesystem::path& file,
                 const HrtOptions& options = {}) {
  const ResourceTable copy = table;
  std::vector<const Package*> before;
  for (const Package& p : table.packages()) before.push_back(&p);
  const uint64_t revision = table.revision();
  std::vector<Diagnostic> errors;
  const bool replaced = table.replaceHrt(file, options, &errors);
  expectTheSameOfBytes(copy, table, file, options, /*replace=*/true, errors);
  EXPECT_EQ(replaced, errors.empty());
  EXPECT_EQ(table.packages().size(), before.size());
  EXPECT_EQ(table.revision() != revision, replaced);
  if (!replaced) {
    size_t i = 0;
    for (const Package& p : table.packages()) EXPECT_EQ(&p, before.at(i++));
  }
  Texts out;
  for (const Diagnostic& d : errors) {
    EXPECT_EQ(d.file, file);
    EXPECT_EQ(d.line, 0);
    out.push_back(d.message);
  }
  return out;
}

// What was compiled with version 1 of an app is, linked again, what version 2 makes of the same
// folder, to the byte.
TEST(Hrt, LinkedAgainIsAsCompiledAgain) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  versions.add(one, "part", "com.part", 0x81);
  ResourceTable two = versions.app("2");
  versions.add(two, "screen", "com.screen", kScreenId);
  versions.add(two, "part", "com.part", 0x81);
  // As the test means them to be: the order of the ids is another one.
  EXPECT_LT(*one.find("com.app:attr/mode"), *one.find("com.app:attr/tint"));
  EXPECT_GT(*two.find("com.app:attr/mode"), *two.find("com.app:attr/tint"));
  EXPECT_LT(*one.find("android:attr/color"), *one.find("android:attr/text"));
  EXPECT_GT(*two.find("android:attr/color"), *two.find("android:attr/text"));
  EXPECT_NE(one.find("android:attr/secret"), two.find("android:attr/secret"));
  EXPECT_NE(typeId(*one.find("com.app:string/s")), typeId(*two.find("com.app:string/s")));

  const std::filesystem::path screen = versions.file(*one.package("com.screen"));
  const std::filesystem::path part = versions.file(*one.package("com.part"));
  ResourceTable read = versions.app("2");
  EXPECT_EQ(whyNot(read, screen),
            "it was compiled with another package android than the one that is loaded: compile it "
            "again with that");
  ASSERT_EQ(unlinked(read, screen), Texts());
  ASSERT_EQ(unlinked(read, part), Texts());
  expectSame(two, read, {"", "ko"});

  for (const ResourceTable* table : {&two, &read}) {
    const Resources resources(*table);
    Theme theme(resources);
    ASSERT_TRUE(theme.applyStyle(*table->find("com.screen:style/S"), true));
    const auto valueOf = [&](const char* attr) {
      const std::optional<ResolvedValue> v = theme.attr(*table->find(attr));
      return v ? describe(*v->package, ResType::Style, v->value) : "none";
    };
    EXPECT_EQ(valueOf("com.app:attr/tint"), "#ff654321");
    EXPECT_EQ(valueOf("com.app:attr/mode"), "1");
    EXPECT_EQ(valueOf("com.app:attr/edge"), "0x00000003");
    EXPECT_EQ(valueOf("com.app:attr/size"), "2.000000dp");
    EXPECT_EQ(valueOf("android:attr/color"), "#ff654321");
    EXPECT_EQ(valueOf("android:attr/secret"), "7");
  }

  // The file is as it was, for the app that it was compiled with, and one that was linked again can
  // be written and linked back.
  ResourceTable first = versions.app("1");
  EXPECT_EQ(whyNot(first, screen), "");
  const std::filesystem::path again = versions.dir.path() / "again.hrt";
  writeBytes(again, toHrt(*read.package("com.screen")));
  ResourceTable back = versions.app("1");
  ASSERT_EQ(unlinked(back, again), Texts());
  EXPECT_TRUE(toHrt(*back.package("com.screen")) == toHrt(*one.package("com.screen")));
}

// With the packages it was compiled with, there is nothing to link again.
TEST(Hrt, LinkedAgainWithTheSamePackagesIsAsItWas) {
  const Versions versions;
  ResourceTable table = versions.app("1");
  versions.add(table, "screen", "com.screen", kScreenId);
  const std::filesystem::path file = versions.file(*table.package("com.screen"));
  ResourceTable read = versions.app("1");
  ASSERT_EQ(unlinked(read, file), Texts());
  EXPECT_TRUE(toHrt(*read.package("com.screen")) == toHrt(*table.package("com.screen")));
  // A name that is taken is one with relink too, and no file is another's.
  EXPECT_EQ(unlinked(read, file),
            Texts{"cannot load com.screen with the package id 0x80: com.screen with the package id "
                  "0x80 is already loaded"});
  EXPECT_EQ(unlinked(read, versions.dir.path() / "missing.hrt"), Texts{"cannot read the file"});
}

// Screens are compiled each by itself, and so may have one id.
TEST(Hrt, LinkedAgainTakesAnIdThatIsFree) {
  const Versions versions;
  const TempDir empty;
  std::filesystem::create_directories(empty.path() / "res");
  ResourceTable table = versions.app("1");
  versions.add(table, "screen", "com.screen", kScreenId);
  const std::filesystem::path file = versions.file(*table.package("com.screen"));

  ResourceTable read = versions.app("1");
  ASSERT_TRUE(read.addPackage(empty.path() / "res", "com.other", kScreenId));
  EXPECT_EQ(whyNot(read, file),
            "cannot load com.screen with the package id 0x80: com.other with the package id 0x80 "
            "is already loaded");
  ASSERT_EQ(unlinked(read, file), Texts());
  ResourceTable direct = versions.app("1");
  ASSERT_TRUE(direct.addPackage(empty.path() / "res", "com.other", kScreenId));
  versions.add(direct, "screen", "com.screen", kScreenId + 1);
  expectSame(direct, read, {"", "ko"});
  EXPECT_EQ(packageId(*read.find("com.screen:string/alias")), kScreenId + 1);

  ResourceTable full = versions.app("1");
  for (int id = 0x80; id <= 0xff; id++) {
    ASSERT_TRUE(
        full.addPackage(empty.path() / "res", "p" + std::to_string(id), static_cast<uint8_t>(id)));
  }
  ResourceTable low = full;
  ASSERT_EQ(unlinked(low, file), Texts());
  EXPECT_EQ(low.package("com.screen")->id, 0x02);
  for (int id = 0x02; id < 0x7f; id++) {
    ASSERT_TRUE(
        full.addPackage(empty.path() / "res", "p" + std::to_string(id), static_cast<uint8_t>(id)));
  }
  EXPECT_EQ(
      unlinked(full, file),
      Texts{"cannot load com.screen with the package id 0x80: p128 with the package id 0x80 is "
            "already loaded"});

  // The framework is that by its id.
  ResourceTable taken;
  ASSERT_TRUE(taken.addPackage(empty.path() / "res", "com.other", kFrameworkPackageId));
  EXPECT_EQ(
      unlinked(taken, versions.file(*table.package("android"))),
      Texts{"cannot load android with the package id 0x01: com.other with the package id 0x01 "
            "is already loaded"});
}

// What each attribute of the app with libraries is in the style Theme.Screen of com.screen.
std::string themeOf(const ResourceTable& table) {
  const Resources resources(table);
  Theme theme(resources);
  EXPECT_TRUE(theme.applyStyle(*table.find("com.screen:style/Theme.Screen"), true));
  const Package& app = *table.package(kLibrariesPackage);
  std::ostringstream out;
  for (const TypeTable& type : app.types) {
    if (type.type != ResType::Attr) continue;
    for (const Entry& entry : type.entries) {
      const std::optional<ResolvedValue> v = theme.attr(makeResId(app.id, type.id, entry.id));
      if (!v) continue;
      out << entry.name << ' ' << table.nameOf(v->id).value_or("") << ' '
          << describe(*v->package, ResType::Style, v->value) << '\n';
    }
  }
  return out.str();
}

// A screen that names what is private in the app with libraries, which the table `app` has. Linked
// again with a version of the app that has a library more, and so other ids, and kept as that
// version replaces the app, it is as compiled with that version.
void checkScreenOfLibraries(const ResourceTable& app) {
  const TempDir dir;
  dir.write("more/values/v.xml", R"(<resources>
  <attr name="aaa" format="string"/><color name="aaa">#111</color><dimen name="aaa">1dp</dimen>
  <string name="aaa">a</string><style name="Aaa"/>
</resources>)");
  const std::string package = kLibrariesPackage;
  const std::string xmlns = " xmlns:app='http://schemas.android.com/apk/prv/res/" + package + "'";
  dir.write("screen/values/v.xml", "<resources" + xmlns + R"(>
  <string name="up">@app:string/abc_action_bar_up_description</string>
  <style name="Theme.Screen" parent="@app:style/Theme.Golden.Material3">
    <item name="app:colorPrimary">@app:color/mtrl_btn_text_color_selector</item>
    <item name="app:materialButtonStyle">@style/Button</item>
  </style>
  <style name="Button" parent="@app:style/Widget.Material3.Button.OutlinedButton">
    <item name="app:cornerRadius">5dp</item><item name="app:iconGravity">textEnd</item>
    <item name="android:textColor">?app:attr/colorError</item>
  </style>
  <declare-styleable name="Screen"><attr name="*app:cornerRadius"/><attr name="android:text"/>
  </declare-styleable>
  <color name="c">@*)" + package + ":color/golden_primary</color></resources>");
  dir.write("screen/layout/main.xml",
            "<com.google.android.material.button.MaterialButton" + xmlns + R"(
    xmlns:android="http://schemas.android.com/apk/res/android"
    style="?app:attr/materialButtonOutlinedStyle" android:text="@string/up"
    android:textColor="?app:attr/colorPrimary" app:cornerRadius="4dp" app:iconGravity="textTop"/>)");
  const auto addScreen = [&](ResourceTable& table) {
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addPackage(dir.path() / "screen", "com.screen", kScreenId, &errors))
        << errorsOf(errors);
  };
  const auto fileOf = [&](const ResourceTable& table, const std::string& name) {
    const std::filesystem::path file = dir.path() / (name + ".hrt");
    writeBytes(file, toHrt(*table.package(name)));
    return file;
  };
  ResourceTable one = app;
  ASSERT_NO_FATAL_FAILURE(addScreen(one));
  LoadOptions options = androidLibraries();
  options.libraries.push_back(dir.path() / "more");
  ResourceTable read = frameworkTable();
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(
      read.addPackage(HYDROID_LIBRARIES_APP_RES_DIR, package, kAppPackageId, options, &errors))
      << errorsOf(errors);
  ResourceTable two = read;
  ASSERT_NO_FATAL_FAILURE(addScreen(two));
  for (const char* name :
       {":attr/colorPrimary", ":color/mtrl_btn_text_color_selector",
        ":string/abc_action_bar_up_description", ":style/Widget.Material3.Button.OutlinedButton"}) {
    const std::optional<ResId> id = two.find(package + name);
    ASSERT_TRUE(id) << name;
    EXPECT_NE(one.find(package + name), id) << name;
    EXPECT_FALSE(two.entry(*id)->isPublic) << name;
  }
  const std::string theme = themeOf(two);
  EXPECT_NE(theme.find("colorPrimary " + package + ":color/mtrl_btn_text_color_selector "),
            std::string::npos);
  EXPECT_NE(theme.find("materialButtonStyle com.screen:style/Button "), std::string::npos);

  ASSERT_EQ(unlinked(read, fileOf(one, "com.screen")), Texts());
  EXPECT_TRUE(toHrt(*read.package("com.screen")) == toHrt(*two.package("com.screen")));
  EXPECT_TRUE(themeOf(read) == theme);

  ASSERT_EQ(unreplaced(one, fileOf(two, package)), Texts());
  for (const std::string& name : {package, std::string("com.screen")}) {
    EXPECT_TRUE(toHrt(*one.package(name)) == toHrt(*two.package(name))) << name;
  }
  EXPECT_TRUE(themeOf(one) == theme);
}

// The large ones of golden/, with an id that is taken.
TEST(Hrt, GoldenTablesLinkedAgainAreAsCompiledAgain) {
  const TempDir dir;
  std::filesystem::create_directories(dir.path() / "res");
  std::vector<GoldenApp> apps = {
      {HYDROID_TEST_RES_DIR, "com.itechnika.hydroid.golden"},
      {HYDROID_TREES_RES_DIR, "com.itechnika.hydroid.trees"},
  };
  addLibrariesTo(apps);
  for (const auto& [res, name, options] : apps) {
    SCOPED_TRACE(name);
    ResourceTable table = frameworkTable();
    ASSERT_TRUE(table.addPackage(res, name, kAppPackageId, options));
    const std::filesystem::path file = dir.path() / "golden.hrt";
    writeBytes(file, toHrt(*table.package(name)));
    ResourceTable direct = frameworkTable();
    ASSERT_TRUE(direct.addPackage(dir.path() / "res", "com.other", kAppPackageId));
    ResourceTable read = direct;
    ASSERT_TRUE(direct.addPackage(res, name, 0x80, options));
    ASSERT_EQ(unlinked(read, file), Texts());
    EXPECT_TRUE(toHrt(*read.package(name)) == toHrt(*direct.package(name)));
    if (name == std::string_view(kLibrariesPackage)) checkScreenOfLibraries(table);
  }
}

// Each thing that is not there any more, or means another thing, is told of, and the table is as it
// was.
TEST(Hrt, LinkedAgainNeedsAllThatItNames) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const std::filesystem::path file = versions.file(*one.package("com.screen"));
  versions.dir.write("app3/values/v.xml", R"(<resources>
  <attr name="edge"><flag name="left" value="4"/><flag name="top" value="1"/></attr>
  <attr name="mode"><enum name="off" value="0x0"/></attr>
  <attr name="size" format="dimension|integer"/>
  <item name="tint" type="attr">@null</item>
  <color name="d">#111</color><drawable name="c">#123456</drawable>
  <string name="s">one</string>
</resources>)");
  ResourceTable table;
  versions.add(table, "android1", "android", kFrameworkPackageId);
  versions.add(table, "app3", "com.app", kAppPackageId);
  const std::string in = " in the package com.app that is loaded";
  const std::string was = " in the one it was compiled with";
  EXPECT_EQ(
      unlinked(table, file),
      (Texts{"\"left\" of com.app:attr/edge, which it names, is 4" + in + ", and was 2" + was,
             "\"off\" of com.app:attr/mode, which it names, is 0x0" + in + ", and was 0" + was,
             "\"on\" of com.app:attr/mode, which it names, is not" + in,
             "com.app:attr/size, which it names, takes integer|dimension" + in +
                 ", and took dimension" + was,
             "com.app:attr/tint, which it names, takes no value" + in +
                 ", and took reference|color" + was,
             "com.app:color/c, which it names, is not" + in,
             "com.app:string/hidden, which it names, is not" + in,
             "com.app:style/Theme, which it names, is not" + in}));

  ResourceTable none;
  EXPECT_EQ(unlinked(none, file),
            (Texts{"it was compiled with the package android, which must be loaded before it",
                   "it was compiled with the package com.app, which must be loaded before it"}));
  EXPECT_FALSE(none.addHrt(file, relinking()));
}

// What was public as the file was compiled need not be.
TEST(Hrt, LinkedAgainMayNameWhatIsPrivate) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const std::filesystem::path file = versions.file(*one.package("com.screen"));
  versions.dir.write("app2/values/z.xml", "<resources/>");
  ResourceTable two = versions.app("2");
  ASSERT_FALSE(two.entry(*two.find("com.app:string/s"))->isPublic);
  ASSERT_EQ(unlinked(two, file), Texts());
  const Resources resources(two);
  const std::optional<ResolvedValue> v = resources.getValue(*two.find("com.screen:string/mine"));
  ASSERT_TRUE(v);
  EXPECT_EQ(textOf(*v), "\"two\"");
}

// Of the XML files, only the text of what they name in android is there.
TEST(Hrt, CompiledWithoutTheFrameworkIsNotLinkedAgain) {
  const TempDir dir;
  dir.write("res/layout/a.xml",
            "<a xmlns:android='http://schemas.android.com/apk/res/android' android:angle='1'/>");
  ResourceTable alone;
  ASSERT_TRUE(alone.addPackage(dir.path() / "res", "com.example", kAppPackageId));
  const std::filesystem::path file = dir.path() / "a.hrt";
  writeBytes(file, toHrt(*alone.package("com.example")));
  const Versions versions;
  ResourceTable table;
  versions.add(table, "android1", "android", kFrameworkPackageId);
  EXPECT_EQ(unlinked(table, file),
            Texts{"it was compiled without the package android, which is loaded, and its XML files "
                  "name something in that: compile it again with it"});
}

// A text that is given an <attr> of any text is a number once the <attr> has an <enum> or <flag> of
// that name.
TEST(Hrt, LinkedAgainSaysWhichTextsAreNamesNow) {
  const TempDir dir;
  const auto app = [&](const std::string& mode, const std::string& edge) {
    dir.write("app/values/v.xml",
              "<resources><attr name='mode' format='string'><enum name='on' value='1'/>" + mode +
                  "</attr><attr name='edge' format='string'><flag name='left' value='1'/>" + edge +
                  "</attr><attr name='text' format='string'/><public type='attr' name='mode'/>"
                  "<public type='attr' name='edge'/><public type='attr' name='text'/></resources>");
    ResourceTable table;
    EXPECT_TRUE(table.addPackage(dir.path() / "app", "com.app", kAppPackageId));
    return table;
  };
  dir.write("screen/values/v.xml", R"(<resources>
  <style name="A"><item name="com.app:mode">auto</item><item name="com.app:edge">left | top</item>
    <item name="com.app:text">auto</item></style>
  <style name="B"><item name="com.app:mode">auto</item><item name="com.app:edge">top|other</item>
  </style>
</resources>)");
  dir.write("screen/layout/main.xml",
            "<V xmlns:app='http://schemas.android.com/apk/res/com.app' app:mode=' later ' "
            "app:edge='top' app:text='top' plain='auto'/>");
  ResourceTable one = app("", "");
  ASSERT_TRUE(one.addPackage(dir.path() / "screen", "com.screen", kScreenId));
  const std::filesystem::path file = dir.path() / "screen.hrt";
  writeBytes(file, toHrt(*one.package("com.screen")));

  ResourceTable two = app("<enum name='auto' value='2'/><enum name='later' value='3'/>",
                          "<flag name='top' value='2'/>");
  const std::string in = " in the package com.app that is loaded";
  const auto is = [&](const std::string& text, const std::string& attr) {
    return "the text \"" + text + "\", which it gives com.app:attr/" + attr +
           ", is the name of a value of that" + in;
  };
  Texts found = unlinked(two, file);
  std::sort(found.begin(), found.end());
  ASSERT_EQ(found.size(), 4u);
  EXPECT_EQ(found[0], is(" later ", "mode"));
  EXPECT_EQ(found[1], is("auto", "mode"));
  EXPECT_EQ(found[2], is("left | top", "edge"));
  EXPECT_EQ(found[3], is("top", "edge"));

  // Of other names, it is as it is compiled again.
  two = app("<enum name='a' value='2'/>", "<flag name='b' value='2'/>");
  ResourceTable direct = app("<enum name='a' value='2'/>", "<flag name='b' value='2'/>");
  ASSERT_TRUE(direct.addPackage(dir.path() / "screen", "com.screen", kScreenId));
  ASSERT_EQ(unlinked(two, file), Texts());
  expectSame(direct, two, {""});
}

// A file that a later version made to have something that is to be linked again with the rest: it
// is read with the packages it was compiled with, and with no others.
TEST(Hrt, LinkedAgainMustKnowAllThatIsToBeLinked) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  for (const uint32_t flag : {0x00010000u, 0x80000000u}) {
    SCOPED_TRACE(flag);
    std::string bytes(toHrt(*one.package("com.screen")));
    put(bytes, offsetof(ImageHeader, flags), flag);
    rehash(bytes);
    const std::filesystem::path file = versions.dir.path() / "later.hrt";
    writeBytes(file, bytes);
    ResourceTable same = versions.app("1");
    EXPECT_EQ(whyNot(same, file), "");
    ResourceTable linked = versions.app("1");
    EXPECT_EQ(unlinked(linked, file), Texts());
    ResourceTable two = versions.app("2");
    EXPECT_EQ(unlinked(two, file),
              Texts{std::string("a .hrt file of a later hydroid-res, which has what hydroid-res ") +
                    version() +
                    " cannot link again: compile it again with the packages that are loaded, or "
                    "load it with a later hydroid-res"});
  }
}

// Where `field`, of the image of `package`, is in its bytes.
size_t placeOf(const Package& package, const void* field) {
  return static_cast<size_t>(static_cast<const char*>(field) -
                             reinterpret_cast<const char*>(&detail::headerOf(package)));
}

// Makes the list, or the text, at `field` of `bytes` one that starts at `to`.
void pointTo(std::string& bytes, size_t field, size_t to) {
  put(bytes, field,
      static_cast<int32_t>(static_cast<ptrdiff_t>(to) - static_cast<ptrdiff_t>(field)));
}

// Made so, as no compiler does: with a list where another thing is, to write an id to one is to
// change the other. It is read, but not linked again.
TEST(Hrt, LinkedAgainHasEachListInAPlaceOfItsOwn) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const Package& package = *one.package("com.screen");
  const auto place = [&](const void* field) { return placeOf(package, field); };
  const size_t attrs = place(&package.styleables[0].attrs);
  const std::pair<size_t, size_t> made[] = {
      {attrs, place(&package.id)},                        // the header
      {attrs, place(package.styles[0].items.data())},     // another list
      {attrs, place(package.strings[0].data()) / 4 * 4},  // a string
      {place(&package.styles[1].items), place(package.styles[0].items.data())},
  };
  for (const auto& [field, to] : made) {
    SCOPED_TRACE(std::to_string(field) + " to " + std::to_string(to));
    std::string bytes(toHrt(package));
    pointTo(bytes, field, to);
    rehash(bytes);
    const std::filesystem::path file = versions.dir.path() / "made.hrt";
    writeBytes(file, bytes);
    ResourceTable same = versions.app("1");
    EXPECT_EQ(whyNot(same, file), "");
    ResourceTable two = versions.app("2");
    EXPECT_EQ(
        unlinked(two, file),
        Texts{"the .hrt file is damaged: a string or a list that is of another too is wrong"});
  }
}

// What a file names is there once, in order, so that none is looked for again and again.
TEST(Hrt, NamesEachThingOnceInOrder) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const Package& package = *one.package("com.screen");
  const ImageHeader& header = detail::headerOf(package);
  ASSERT_EQ(header.dependencies.size(), 2u);
  const detail::Dependency& android = header.dependencies[0];
  const detail::Dependency& app = header.dependencies[1];
  const detail::Needed& edge = app.needs[0];
  ASSERT_EQ(std::string(edge.name), "edge");
  ASSERT_EQ(edge.symbols.size(), 2u);
  const auto place = [&](const void* field) { return placeOf(package, field); };
  const auto with = [&](size_t at, auto number) {
    std::string bytes(toHrt(package));
    put(bytes, at, number);
    rehash(bytes);
    const std::filesystem::path file = versions.dir.path() / "made.hrt";
    writeBytes(file, bytes);
    ResourceTable table = versions.app("1");
    return whyNot(table, file);
  };
  const auto wrong = [](const std::string& what) {
    return "the .hrt file is damaged: " + what + " is wrong";
  };
  EXPECT_EQ(with(place(android.name.data()), 'z'), wrong("the order of the packages it names"));
  EXPECT_EQ(with(place(&app.id), kFrameworkPackageId), wrong("the id of a package it names"));
  EXPECT_EQ(with(place(&app.id), kScreenId), wrong("the id of a package it names"));
  EXPECT_EQ(with(place(edge.name.data()), 'z'), wrong("the order of the resources it names"));
  EXPECT_EQ(with(place(&edge.type), ResType::Xml), wrong("the order of the resources it names"));
  EXPECT_EQ(with(place(&edge.id), android.needs[0].id), wrong("the id of a resource it names"));
  // "left" of "left" and "top".
  EXPECT_EQ(with(place(edge.symbols[0].name.data()), 'x'),
            wrong("the order of the enums it names"));
}

// Made so, as no compiler does: relink() puts an item of no attr last, where strict reading wants
// it first, so no file has one.
TEST(Hrt, AnItemOfAStyleHasAnAttr) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const Package& package = *one.package("com.screen");
  std::string bytes(toHrt(package));
  put(bytes, placeOf(package, &package.styles[0].items[0].attr), ResId{0});
  rehash(bytes);
  const std::filesystem::path file = versions.dir.path() / "made.hrt";
  writeBytes(file, bytes);
  const std::string wrong = "the .hrt file is damaged: the attr of an item of a style is wrong";
  ResourceTable same = versions.app("1");
  EXPECT_EQ(whyNot(same, file), wrong);
  ResourceTable two = versions.app("2");
  EXPECT_EQ(unlinked(two, file), Texts{wrong});
}

// A later version has a flag for each new number (PackageImage.h). Without it, the number is
// refused too, and not read as something else.
TEST(Hrt, RefusesAUnitAndAFormatThatItDoesNotKnow) {
  const Everything all;
  const Package& package = all.app();
  const auto with = [&](const void* field, uint32_t number) {
    std::string bytes(toHrt(package));
    put(bytes, placeOf(package, field), number);
    rehash(bytes);
    ResourceTable table = all.lib;
    return whyNot(table, all.file(bytes));
  };
  const auto data = [&](std::string_view name) {
    const Value& v = all.table.entry(*all.table.find(name))->candidates[0].value;
    return std::pair{static_cast<const void*>(reinterpret_cast<const char*>(&v) + 4),
                     v.complexData()};
  };
  const std::string value = "the .hrt file is damaged: a value is wrong";
  const auto [dimension, size] = data("com.example:dimen/d");
  const auto [fraction, part] = data("com.example:fraction/p");
  for (const uint32_t unit : {0u, 1u, 2u, 5u, 6u, 15u}) {
    SCOPED_TRACE(unit);
    EXPECT_EQ(with(dimension, (size & ~kComplexUnitMask) | unit), unit <= 5 ? "" : value);
    EXPECT_EQ(with(fraction, (part & ~kComplexUnitMask) | unit), unit <= 1 ? "" : value);
  }
  const std::string format = "the .hrt file is damaged: a format of an attr is wrong";
  const uint32_t* const formats = &package.attrs[0].formats;
  const uint32_t* const needed = &detail::headerOf(package).dependencies[0].needs[0].formats;
  for (const uint32_t bit : {1u << 18, 1u << 30, 1u << 31}) {
    SCOPED_TRACE(bit);
    EXPECT_EQ(with(formats, *formats | bit), format);
    EXPECT_EQ(with(needed, *needed | bit), format);
  }
  EXPECT_EQ(with(formats, kFormatAny | kFormatEnum | kFormatFlags), "");
}

// Made so, as no compiler does: the file names something that it does not say the name of.
TEST(Hrt, LinkedAgainSaysAllThatItNames) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  std::string bytes(toHrt(*one.package("com.screen")));
  const ImageHeader& header = detail::headerOf(*one.package("com.screen"));
  put(bytes, placeOf(*one.package("com.screen"), &header.dependencies[1].needs[0].id),
      ResId{0x7f7f7f7f});
  rehash(bytes);
  const std::filesystem::path file = versions.dir.path() / "made.hrt";
  writeBytes(file, bytes);
  ResourceTable table = versions.app("2");
  EXPECT_EQ(unlinked(table, file),
            Texts{"the .hrt file is damaged: it does not say what a resource that it names is"});
}

// As NoneBreaksTheReader, linked again.
TEST_P(HrtBytes, NoneBreaksLinkingAgain) {
  const Versions versions;
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  const std::string bytes(toHrt(*one.package("com.screen")));
  const ResourceTable two = versions.app("2");
  const std::filesystem::path file = versions.dir.path() / "changed.hrt";
  size_t rejected = 0;
  size_t accepted = 0;
  size_t read = 0;
  change(bytes, /*everyWay=*/true, [&](const std::string& changed) {
    writeBytes(file, changed);
    ResourceTable table = two;
    std::vector<Diagnostic> errors;
    const bool added = table.addHrt(file, relinking(), &errors);
    // Of bytes it is a copy that is linked again, so they are as they were, which Given checks.
    // They are used themselves if the changed ones say that they name no other package.
    Given given(changed);
    ResourceTable ofBytes = two;
    std::vector<Diagnostic> told;
    ASSERT_EQ(ofBytes.addHrt(given.give(), given.size(), relinking(), &told), added);
    ASSERT_EQ(told.size(), errors.size());
    ASSERT_EQ(given.released(), added && given.has(ofBytes.packages().back()) ? 0 : 1);
    if (!added) {
      rejected++;
      ASSERT_FALSE(errors.empty());
      ASSERT_EQ(table.packages().size(), 2u);
      return;
    }
    accepted++;
    const Package& linked = table.packages().back();
    ASSERT_EQ(toHrt(linked).size(), changed.size());
    ASSERT_TRUE(toHrt(ofBytes.packages().back()) == toHrt(linked));
    for (size_t i = 0; i < 2; i++) ASSERT_NE(table.packages()[i].id, linked.id);
    ASSERT_EQ(table.package(linked.id), &linked);
    read += readAll(table);
    // It is a file as good as any, compiled with those of version 2.
    const std::filesystem::path written = versions.dir.path() / "linked.hrt";
    writeBytes(written, toHrt(linked));
    ResourceTable again = two;
    ASSERT_TRUE(again.addHrt(written, &errors)) << errorsOf(errors);
  });
  EXPECT_GT(rejected, 100u);
  EXPECT_GT(accepted, 100u);
  EXPECT_GT(read, 0u);
}

// What is wrong with removing `name`, as unreplaced says it.
Texts unremoved(ResourceTable& table, std::string_view name) {
  const size_t packages = table.packages().size();
  const uint64_t revision = table.revision();
  std::vector<Diagnostic> errors;
  const bool removed = table.removePackage(name, &errors);
  EXPECT_EQ(removed, errors.empty());
  EXPECT_EQ(table.packages().size(), packages - (removed ? 1 : 0));
  EXPECT_EQ(table.revision() != revision, removed);
  Texts out;
  for (const Diagnostic& d : errors) {
    EXPECT_TRUE(d.file.empty());
    out.push_back(d.message);
  }
  return out;
}

// com.app of two strings and a color, com.one, which names them, com.two, which names a string, and
// com.part, which names com.one alone: for what the large ones of Versions do not show.
struct Chain {
  Chain() {
    app("app",
        "<string name='s'>one</string><string name='t'>t</string><color name='c'>#111</color>");
    app("one",
        "<string name='s'>@*com.app:string/s</string><string name='t'>@*com.app:string/t</string>"
        "<color name='c'>@*com.app:color/c</color>");
    app("two", "<string name='s'>@*com.app:string/s</string>");
    app("part", "<string name='s'>@*com.one:string/s</string>");
  }

  // The res/ folder `folder` of `resources`.
  void app(const std::string& folder, const std::string& resources) const {
    dir.write(folder + "/values/v.xml", "<resources>" + resources + "</resources>");
  }

  void add(ResourceTable& table, const std::string& folder, const char* name, uint8_t id) const {
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(dir.path() / folder, name, id, &errors)) << errorsOf(errors);
  }

  // com.app of the folder `app` with the id `id`, and the three after it.
  ResourceTable with(const std::string& app, uint8_t id = kAppPackageId) const {
    ResourceTable table;
    add(table, app, "com.app", id);
    add(table, "one", "com.one", 0x80);
    add(table, "two", "com.two", 0x81);
    add(table, "part", "com.part", 0x82);
    return table;
  }

  // Writes `package` to a file `name`.
  std::filesystem::path file(const Package& package, const std::string& name) const {
    writeBytes(dir.path() / name, toHrt(package));
    return dir.path() / name;
  }

  // The file of com.app of the folder `folder`, with the id `id`.
  std::filesystem::path appFile(const std::string& folder, uint8_t id = kAppPackageId) const {
    ResourceTable table;
    add(table, folder, "com.app", id);
    return file(*table.package("com.app"), folder + std::to_string(id) + ".hrt");
  }

  TempDir dir;
};

// A table that has the framework and the app replaced is, to the byte, the one that is made with
// the new ones from nothing: with the screens that name what is in them, and the one that names a
// screen, from folders and from .hrt files. A table that has the packages of before keeps them.
TEST(Hrt, ReplacedIsAsMadeFromNothing) {
  const Versions versions;
  const auto made = [&](const char* version) {
    ResourceTable table = versions.app(version);
    versions.add(table, "screen", "com.screen", kScreenId);
    versions.add(table, "part", "com.part", 0x81);
    return table;
  };
  const ResourceTable one = made("1");
  const ResourceTable two = made("2");
  const HrtTable files(one);
  const std::filesystem::path android = versions.file(*two.package("android"));
  const std::filesystem::path app = versions.file(*two.package("com.app"));
  Texts before;
  for (const Package& p : one.packages()) before.emplace_back(toHrt(p));
  for (const ResourceTable* from : {&one, &files.table}) {
    SCOPED_TRACE(from == &one ? "folders" : "files");
    ResourceTable table = *from;
    EXPECT_EQ(unreplaced(table, android), Texts());
    EXPECT_EQ(unreplaced(table, app), Texts());
    expectSame(two, table, {"", "ko"});
    for (size_t i = 0; i < before.size(); i++) {
      EXPECT_TRUE(toHrt(from->packages()[i]) == before[i]) << i;
    }
  }
}

// So is one with the res/ folders of libraries merged in, and what a <macro> holds in place of its
// name: as the app is replaced, which a screen names by both, and as such a screen is.
TEST(Hrt, ReplacedWithLibrariesAndMacrosIsAsMadeFromNothing) {
  const Versions versions;
  const TempDir& dir = versions.dir;
  dir.write("high1/values/v.xml", R"(<resources>
  <macro name="paint">#111111</macro><string name="both">high 1</string>
  <style name="Lib"><item name="tint">@macro/paint</item><item name="mode">on</item></style>
</resources>)");
  dir.write("low1/values/v.xml", R"(<resources>
  <macro name="paint">#999999</macro><string name="both">low 1</string>
  <color name="painted">@macro/paint</color><string name="low">low 1</string>
</resources>)");
  // With more in it, so that the ids are others, the style from the other library, and the macro
  // of a reference.
  dir.write("high2/values/v.xml", R"(<resources>
  <macro name="paint">@color/c</macro><string name="aa">a</string><color name="aa">#222</color>
  <string name="both">high 2</string><style name="Aa"/>
</resources>)");
  dir.write("low2/values/v.xml", R"(<resources>
  <color name="painted">@macro/paint</color><string name="low">low 2</string>
  <style name="Lib"><item name="tint">@macro/paint</item><item name="mode">off</item></style>
</resources>)");
  dir.write("lib/values/v.xml", R"(<resources>
  <macro name="text">@*com.app:string/low</macro><string name="a">@macro/text</string>
</resources>)");
  dir.write("uses/values/v.xml", R"(<resources>
  <string name="b">@*com.app:string/both</string><color name="p">@*com.app:color/painted</color>
  <style name="S" parent="*com.app:Lib"><item name="com.app:tint">@*com.app:color/painted</item>
  </style>
</resources>)");
  const auto add = [&](ResourceTable& table, const std::string& folder, const char* name,
                       uint8_t id, const std::vector<std::string>& libraries) {
    LoadOptions options;
    for (const std::string& library : libraries) options.libraries.push_back(dir.path() / library);
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(dir.path() / folder, name, id, options, &errors))
        << errorsOf(errors);
  };
  const auto made = [&](const std::string& version) {
    ResourceTable table;
    versions.add(table, "android1", "android", kFrameworkPackageId);
    add(table, "app" + version, "com.app", kAppPackageId, {"high" + version, "low" + version});
    add(table, "uses", "com.uses", kScreenId, {"lib"});
    return table;
  };
  const ResourceTable one = made("1");
  const ResourceTable two = made("2");
  const auto valueOf = [](const ResourceTable& table, const char* name) {
    const Resources resources(table);
    const std::optional<ResId> id = table.find(name);
    const std::optional<ResolvedValue> v = id ? resources.getValue(*id) : std::nullopt;
    return v ? textOf(*v) : "none";
  };
  EXPECT_EQ(valueOf(one, "com.uses:string/a"), "\"low 1\"");
  EXPECT_EQ(valueOf(one, "com.uses:string/b"), "\"high 1\"");
  EXPECT_EQ(valueOf(one, "com.uses:color/p"), "#ff111111");
  EXPECT_NE(one.find("com.app:string/both"), two.find("com.app:string/both"));

  const std::filesystem::path app = versions.file(*two.package("com.app"));
  const std::filesystem::path uses = versions.file(*two.package("com.uses"));
  const HrtTable files(one);
  for (const ResourceTable* from : {&one, &files.table}) {
    SCOPED_TRACE(from == &one ? "folders" : "files");
    ResourceTable table = *from;
    ASSERT_EQ(unreplaced(table, app), Texts());
    expectSame(two, table, {""});
    EXPECT_EQ(valueOf(table, "com.uses:string/a"), "\"low 2\"");
    EXPECT_EQ(valueOf(table, "com.uses:string/b"), "\"high 2\"");
    EXPECT_EQ(valueOf(table, "com.uses:color/p"), "#ff654321");

    // The screen that was compiled with the other app, in place of that of this one.
    table = *from;
    EXPECT_EQ(unreplaced(table, uses).size(), 1u);
    ASSERT_EQ(unreplaced(table, uses, relinking()), Texts());
    expectSame(made("1"), table, {""});
  }
}

// Each Resources and Theme of a table gives what the new packages have at the next call, and those
// of a copy that was not changed what they gave.
TEST(Hrt, ResourcesAndThemesTakeInWhatIsReplaced) {
  const Versions versions;
  ResourceTable table = versions.app("1");
  versions.add(table, "screen", "com.screen", kScreenId);
  const ResourceTable two = versions.app("2");
  const std::filesystem::path app = versions.file(*two.package("com.app"));
  const ResourceTable copy = table;

  const Resources resources(table);
  const Resources ofCopy(copy);
  Theme theme(resources);
  Theme themeOfCopy(ofCopy);
  const ResId style = *table.find("com.screen:style/S");
  ASSERT_TRUE(theme.applyStyle(style, true));
  ASSERT_TRUE(themeOfCopy.applyStyle(style, true));
  const auto tint = [](const ResourceTable& of, const Theme& with) {
    const std::optional<ResolvedValue> v = with.attr(*of.find("com.app:attr/tint"));
    return v ? describe(*v->package, ResType::Style, v->value) : "none";
  };
  const auto mine = [](const ResourceTable& of, const Resources& with) {
    const std::optional<ResolvedValue> v = with.getValue(*of.find("com.screen:string/mine"));
    return v ? textOf(*v) : "none";
  };
  EXPECT_EQ(tint(table, theme), "#ff123456");
  EXPECT_EQ(mine(table, resources), "\"one\"");
  const uint32_t generation = resources.generation();
  const uint32_t generationOfCopy = ofCopy.generation();
  const std::optional<ResolvedValue> kept = ofCopy.getValue(*copy.find("com.app:color/c"));

  ASSERT_EQ(unreplaced(table, app), Texts());
  EXPECT_NE(resources.generation(), generation);
  EXPECT_EQ(tint(table, theme), "#ff654321");
  EXPECT_EQ(mine(table, resources), "\"two\"");
  const TypedArray array =
      obtainStyledAttributes(theme, nullptr, {*table.find("com.app:attr/tint")});
  EXPECT_EQ(array.getColor(0), 0xff654321u);
  // The style of the app itself has another id, by which it is to be applied again.
  const ResId before = *copy.find("com.app:style/Theme");
  const ResId now = *table.find("com.app:style/Theme");
  EXPECT_NE(before, now);
  theme.clear();
  ASSERT_TRUE(theme.applyStyle(now, true));
  EXPECT_EQ(tint(table, theme), "#ff000000");

  EXPECT_EQ(ofCopy.generation(), generationOfCopy);
  EXPECT_EQ(tint(copy, themeOfCopy), "#ff123456");
  EXPECT_EQ(mine(copy, ofCopy), "\"one\"");
  ASSERT_TRUE(kept);
  EXPECT_EQ(textOf(*kept), "#ff123456");

  // And what is taken out is there no more.
  const ResId gone = *table.find("com.screen:string/mine");
  const uint32_t withIt = resources.generation();
  ASSERT_EQ(unremoved(table, "com.screen"), Texts());
  EXPECT_NE(resources.generation(), withIt);
  EXPECT_FALSE(resources.getValue(gone));
  EXPECT_EQ(mine(copy, ofCopy), "\"one\"");
}

// What is kept by the revision or the generation of a table is never taken for that of another,
// though the same was done to both (an app that goes on from a table to a changed copy).
TEST(Hrt, CopiesThatChangeAlikeHaveRevisionsOfTheirOwn) {
  const Chain chain;
  chain.app("app2",
            "<string name='s'>2</string><string name='t'>t</string><color name='c'>#222</color>");
  chain.app("app3",
            "<string name='s'>3</string><string name='t'>t</string><color name='c'>#333</color>");
  const ResourceTable table = chain.with("app");
  ResourceTable second = table;
  ResourceTable third = table;
  EXPECT_EQ(second.revision(), table.revision());
  ASSERT_EQ(unreplaced(second, chain.appFile("app2")), Texts());
  ASSERT_EQ(unreplaced(third, chain.appFile("app3")), Texts());
  const std::set<uint64_t> revisions = {table.revision(), second.revision(), third.revision()};
  EXPECT_EQ(revisions.size(), 3u);
  const Resources of(table);
  const Resources ofSecond(second);
  const Resources ofThird(third);
  const std::set<uint32_t> generations = {of.generation(), ofSecond.generation(),
                                          ofThird.generation()};
  EXPECT_EQ(generations.size(), 3u);
}

// One that others name resources of stays, and each of those is told of.
TEST(Hrt, RemovesAPackageThatNoneNames) {
  const Versions versions;
  const ResourceTable apps = versions.app("1");
  ResourceTable table = apps;
  versions.add(table, "screen", "com.screen", kScreenId);
  versions.add(table, "part", "com.part", 0x81);
  const ResourceTable all = table;
  const std::filesystem::path screen = versions.file(*table.package("com.screen"));
  EXPECT_EQ(unremoved(table, "com.app"),
            (Texts{"cannot remove com.app: com.screen, which is loaded, names resources of it",
                   "cannot remove com.app: com.part, which is loaded, names resources of it"}));
  EXPECT_EQ(unremoved(table, "com.screen"),
            Texts{"cannot remove com.screen: com.part, which is loaded, names resources of it"});
  EXPECT_EQ(unremoved(table, "com.none"), Texts{"cannot remove com.none: it is not loaded"});
  EXPECT_FALSE(table.removePackage("com.app"));

  // By a name that goes with it.
  EXPECT_EQ(unremoved(table, table.package("com.part")->name), Texts());
  EXPECT_EQ(unremoved(table, "com.screen"), Texts());
  ASSERT_EQ(table.packages().size(), 2u);
  for (size_t i = 0; i < 2; i++) EXPECT_EQ(&table.packages()[i], &apps.packages()[i]);
  EXPECT_FALSE(table.find("com.screen:string/mine"));
  EXPECT_EQ(unremoved(table, "com.screen"), Texts{"cannot remove com.screen: it is not loaded"});
  EXPECT_EQ(all.packages().size(), 4u);

  // And it can be added again, with the id that is free again.
  EXPECT_EQ(whyNot(table, screen), "");
  // The first of a table too, whose place the next takes.
  ResourceTable last = Chain().with("app");
  EXPECT_EQ(unremoved(last, "com.part"), Texts());
  EXPECT_EQ(unremoved(last, "com.two"), Texts());
  EXPECT_EQ(unremoved(last, "com.one"), Texts());
  EXPECT_EQ(unremoved(last, "com.app"), Texts());
  EXPECT_TRUE(last.packages().empty());
}

// Where a package that is loaded names what the new one has not, or has as another thing, all of
// it is told of, and nothing changes.
TEST(Hrt, ReplacesNothingThatOthersStillName) {
  const Chain chain;
  ResourceTable table = chain.with("app");
  const auto cannot = [](const std::string& package, const std::string& why) {
    return "with this file in place of com.app, " + package + " cannot be linked again: " + why;
  };
  const std::string in = ", which it names, is not in the package com.app that is loaded";
  chain.app("less", "<integer name='s'>1</integer><string name='t'>t</string>");
  EXPECT_EQ(
      unreplaced(table, chain.appFile("less")),
      (Texts{cannot("com.one", "com.app:color/c" + in), cannot("com.one", "com.app:string/s" + in),
             cannot("com.two", "com.app:string/s" + in)}));
  // com.one and com.part are not in the way then, which goes by what is left.
  EXPECT_EQ(unremoved(table, "com.part"), Texts());
  EXPECT_EQ(unremoved(table, "com.one"), Texts());
  EXPECT_EQ(unremoved(table, "com.two"), Texts());
  EXPECT_EQ(unreplaced(table, chain.appFile("less")), Texts());
  EXPECT_TRUE(table.find("com.app:integer/s"));
  EXPECT_FALSE(table.find("com.app:string/s"));
}

// A file that cannot be read, or is of a package that is not there, replaces nothing.
TEST(Hrt, ReplacesOnlyAPackageThatIsThere) {
  const Chain chain;
  ResourceTable table = chain.with("app");
  EXPECT_EQ(unreplaced(table, chain.dir.path() / "missing.hrt"), Texts{"cannot read the file"});
  writeBytes(chain.dir.path() / "not.hrt", "not one");
  EXPECT_EQ(unreplaced(table, chain.dir.path() / "not.hrt"), Texts{"not a .hrt file"});
  ResourceTable other;
  chain.add(other, "app", "com.other", 0x90);
  const std::filesystem::path file = chain.file(*other.package("com.other"), "other.hrt");
  EXPECT_EQ(unreplaced(table, file), Texts{"cannot replace com.other: it is not loaded"});
  EXPECT_EQ(unreplaced(table, file, relinking()),
            Texts{"cannot replace com.other: it is not loaded"});
  ResourceTable none;
  EXPECT_EQ(unreplaced(none, file), Texts{"cannot replace com.other: it is not loaded"});
  EXPECT_FALSE(none.replaceHrt(file));
}

// The same package again leaves those that name it alone, and where they are.
TEST(Hrt, ReplacedByTheSameLeavesTheOthersWhereTheyAre) {
  const Chain chain;
  ResourceTable table = chain.with("app");
  const ResourceTable before = table;
  ASSERT_EQ(unreplaced(table, chain.appFile("app")), Texts());
  EXPECT_NE(&table.packages()[0], &before.packages()[0]);
  for (size_t i = 1; i < 4; i++) EXPECT_EQ(&table.packages()[i], &before.packages()[i]) << i;
}

// The options are for the new package: a screen that was compiled with another app than the one
// there is replaced with relink alone.
TEST(Hrt, ReplacesAScreenByOneThatIsLinkedAgain) {
  const Versions versions;
  ResourceTable two = versions.app("2");
  versions.add(two, "screen", "com.screen", kScreenId);
  versions.add(two, "part", "com.part", 0x81);
  const std::filesystem::path screen = versions.file(*two.package("com.screen"));
  versions.dir.write("old/values/v.xml", R"(<resources>
  <attr name="which"><enum name="first" value="1"/></attr>
  <string name="alias">old</string><style name="S"/>
</resources>)");
  ResourceTable table = versions.app("1");
  versions.add(table, "old", "com.screen", kScreenId);
  versions.add(table, "part", "com.part", 0x81);
  EXPECT_EQ(unreplaced(table, screen),
            Texts{"it was compiled with another package android than the one that is loaded: "
                  "compile it again with that"});
  ASSERT_EQ(unreplaced(table, screen, relinking()), Texts());
  ResourceTable one = versions.app("1");
  versions.add(one, "screen", "com.screen", kScreenId);
  versions.add(one, "part", "com.part", 0x81);
  expectSame(one, table, {"", "ko"});
}

// The new one has its own id, or with relink one that is free, which goes into all that names it.
TEST(Hrt, ReplacedMayHaveAnotherId) {
  const Chain chain;
  const ResourceTable before = chain.with("app");
  ResourceTable table = before;
  ASSERT_EQ(unreplaced(table, chain.appFile("app", 0x7e)), Texts());
  expectSame(chain.with("app", 0x7e), table, {""});
  EXPECT_FALSE(table.package(kAppPackageId));

  table = before;
  const std::filesystem::path taken = chain.appFile("app", 0x81);
  EXPECT_EQ(unreplaced(table, taken),
            Texts{"cannot load com.app with the package id 0x81: com.two with the package id 0x81 "
                  "is already loaded"});
  ASSERT_EQ(unreplaced(table, taken, relinking()), Texts());
  expectSame(chain.with("app", 0x83), table, {""});
}

// One that names resources of a package after it goes behind that, with what names it behind it in
// turn, and one that would have to go both before and behind another replaces nothing.
TEST(Hrt, ReplacedGoesAfterWhatItNames) {
  const Chain chain;
  chain.app("lib", "<string name='l'>lib</string>");
  chain.app("needs",
            "<string name='s'>@*com.lib:string/l</string><string name='t'>t</string>"
            "<color name='c'>#222</color>");
  ResourceTable direct;
  chain.add(direct, "lib", "com.lib", 0x90);
  chain.add(direct, "needs", "com.app", kAppPackageId);
  const std::filesystem::path file = chain.file(*direct.package("com.app"), "needs.hrt");
  chain.add(direct, "one", "com.one", 0x80);
  ResourceTable table;
  chain.add(table, "app", "com.app", kAppPackageId);
  chain.add(table, "one", "com.one", 0x80);
  chain.add(table, "lib", "com.lib", 0x90);
  const ResourceTable before = table;
  ASSERT_EQ(unreplaced(table, file), Texts());
  expectSame(direct, table, {""});

  table = before;
  EXPECT_EQ(unremoved(table, "com.lib"), Texts());
  EXPECT_EQ(unreplaced(table, file),
            Texts{"it was compiled with the package com.lib, which must be loaded before it"});

  // com.lib names com.one now, which names com.app.
  chain.app("around", "<string name='l'>@*com.one:string/s</string>");
  chain.add(table, "around", "com.lib", 0x90);
  for (const HrtOptions& options : {HrtOptions(), relinking()}) {
    EXPECT_EQ(
        unreplaced(table, file, options),
        Texts{"it was compiled with the package com.lib, which names resources of com.app, or "
              "of a package that does: neither can be loaded before the other"});
  }
}

// A package that is replaced goes with its memory, and its file, of which nothing is mapped or open
// any more: Windows deletes no file that is mapped.
TEST(Hrt, ReplacingAgainAndAgainKeepsNothing) {
  const Chain chain;
  chain.app("app2",
            "<string name='s'>two</string><string name='t'>t</string><color name='c'>#222</color>");
  const std::string bytes[] = {std::string(toHrt(*chain.with("app").package("com.app"))),
                               std::string(toHrt(*chain.with("app2").package("com.app")))};
  // The files of the test that are mapped, and all that are open, where the system says.
  const auto inUse = [&] {
    std::pair<size_t, size_t> out;
#if defined(__linux__)
    std::ifstream maps("/proc/self/maps");
    std::set<std::string> files;
    for (std::string line; std::getline(maps, line);) {
      const size_t at = line.find("/replaced-");
      if (at != std::string::npos) files.insert(line.substr(at));
    }
    out.first = files.size();
    for ([[maybe_unused]] const auto& file : std::filesystem::directory_iterator("/proc/self/fd")) {
      out.second++;
    }
#elif defined(_WIN32)
    DWORD handles = 0;
    EXPECT_TRUE(GetProcessHandleCount(GetCurrentProcess(), &handles));
    out.second = handles;
#endif
    return out;
  };
  ResourceTable table = chain.with("app");
  const Resources resources(table);
  std::filesystem::path last;
  std::pair<size_t, size_t> early;
  constexpr int kTimes = 200;
  for (int i = 0; i < kTimes; i++) {
    SCOPED_TRACE(i);
    const std::filesystem::path file =
        chain.dir.path() / ("replaced-" + std::to_string(i) + ".hrt");
    writeBytes(file, bytes[i % 2 == 0 ? 1 : 0]);
    ASSERT_EQ(unreplaced(table, file), Texts());
    const std::optional<ResolvedValue> v = resources.getValue(*table.find("com.part:string/s"));
    ASSERT_TRUE(v);
    EXPECT_EQ(textOf(*v), i % 2 == 0 ? "\"two\"" : "\"one\"");
    if (!last.empty()) {
      std::error_code error;
      EXPECT_TRUE(std::filesystem::remove(last, error)) << error.message();
    }
    last = file;
    if (i == 9) early = inUse();
  }
  const std::pair<size_t, size_t> late = inUse();
#if defined(__linux__)
  EXPECT_EQ(early.first, 1u);
  EXPECT_EQ(late.first, 1u);
#endif
  // A few that the system opens for itself are none of these.
  EXPECT_LE(late.second, early.second + 20);
  ASSERT_EQ(unremoved(table, "com.part"), Texts());
  ASSERT_EQ(unremoved(table, "com.two"), Texts());
  ASSERT_EQ(unremoved(table, "com.one"), Texts());
  ASSERT_EQ(unremoved(table, "com.app"), Texts());
  std::error_code error;
  EXPECT_TRUE(std::filesystem::remove(last, error)) << error.message();
}

// An app that reads on as it replaces a package: in a copy, which then takes the place of the table
// with a Resources of its own. Each reader has one of the two whole, for as long as it holds it.
TEST(Hrt, IsReplacedInACopyAsOthersRead) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  GTEST_SKIP() << "WebAssembly has no threads unless it is built with -pthread";
#endif
  struct Loaded {
    explicit Loaded(ResourceTable t) : table(std::move(t)), resources(table) {}
    const ResourceTable table;
    const Resources resources;
  };
  const Versions versions;
  const ResourceTable apps[] = {versions.app("1"), versions.app("2")};
  std::filesystem::path files[2];
  for (size_t i = 0; i < 2; i++) {
    files[i] = versions.dir.path() / ("app" + std::to_string(i) + ".hrt");
    writeBytes(files[i], toHrt(*apps[i].package("com.app")));
  }
  ResourceTable first = apps[0];
  versions.add(first, "screen", "com.screen", kScreenId);

  std::mutex mutex;
  std::shared_ptr<const Loaded> current = std::make_shared<Loaded>(std::move(first));
  const auto now = [&] {
    const std::lock_guard<std::mutex> lock(mutex);
    return current;
  };
  constexpr int kReaders = 3;
  constexpr int kReads = 300;
  std::atomic<int> started{0};
  std::atomic<int> reads{0};
  std::atomic<int> wrong{0};
  std::atomic<int> failed{0};
  std::atomic<bool> done{false};
  std::thread changer([&] {
    while (started < kReaders) std::this_thread::yield();
    for (size_t i = 1; i <= 100 || reads < kReads; i++) {
      ResourceTable next = now()->table;
      if (!next.replaceHrt(files[i % 2])) failed++;
      std::shared_ptr<const Loaded> loaded = std::make_shared<Loaded>(std::move(next));
      const std::lock_guard<std::mutex> lock(mutex);
      current.swap(loaded);
    }
    done = true;
  });
  std::vector<std::thread> readers;
  for (int t = 0; t < kReaders; t++) {
    readers.emplace_back([&] {
      started++;
      // What was read at each generation, as an app keeps what it makes of the values.
      std::map<uint32_t, std::string> kept;
      while (!done) {
        const std::shared_ptr<const Loaded> with = now();
        const ResourceTable& table = with->table;
        uint32_t generation = 0;
        const std::optional<ResolvedValue> text =
            with->resources.getValue(*table.find("com.screen:string/mine"), 0, &generation);
        Theme theme(with->resources);
        theme.applyStyle(*table.find("com.screen:style/S"), true);
        const std::optional<ResolvedValue> tint = theme.attr(*table.find("com.app:attr/tint"));
        const std::string read =
            (text ? textOf(*text) : "none") + " " +
            (tint ? describe(*tint->package, ResType::Style, tint->value) : "none");
        if (read != "\"one\" #ff123456" && read != "\"two\" #ff654321") wrong++;
        if (kept.emplace(generation, read).first->second != read) wrong++;
        reads++;
      }
    });
  }
  changer.join();
  for (std::thread& reader : readers) reader.join();
  EXPECT_EQ(wrong.load(), 0);
  EXPECT_EQ(failed.load(), 0);
  EXPECT_GE(reads.load(), kReads);
}

// What `package` names something of must be there, and be what it was compiled with.
TEST(Hrt, NeedsThePackagesItWasCompiledWith) {
  const Everything all;
  const std::filesystem::path app = all.file(toHrt(all.app()));
  const std::filesystem::path lib = all.dir.path() / "lib.hrt";
  writeBytes(lib, toHrt(*all.lib.package("com.lib")));

  ResourceTable table;
  EXPECT_EQ(whyNot(table, app),
            "it was compiled with the package com.lib, which must be loaded before it");
  EXPECT_EQ(whyNot(table, lib), "");  // names nothing of another
  EXPECT_EQ(whyNot(table, app), "");
  EXPECT_EQ(
      whyNot(table, app),
      "cannot load com.example with the package id 0x7f: com.example with the package id 0x7f "
      "is already loaded");

  // From its folder it is the same, wherever the folder is.
  const TempDir moved;
  writeLib(moved);
  ResourceTable fromFolder;
  ASSERT_TRUE(fromFolder.addPackage(moved.path() / "lib", "com.lib", kLibId));
  EXPECT_EQ(whyNot(fromFolder, app), "");

  const std::string another =
      "it was compiled with another package com.lib than the one that is loaded: compile it again "
      "with that";
  const TempDir changed;
  writeLib(changed, "#ff0001");
  ResourceTable ofAnother;
  ASSERT_TRUE(ofAnother.addPackage(changed.path() / "lib", "com.lib", kLibId));
  EXPECT_EQ(whyNot(ofAnother, app), another);
  ResourceTable ofAnotherId;
  ASSERT_TRUE(ofAnotherId.addPackage(moved.path() / "lib", "com.lib", 0x03));
  EXPECT_EQ(whyNot(ofAnotherId, app), another);
  ResourceTable idTaken;
  ASSERT_TRUE(idTaken.addPackage(moved.path() / "lib", "com.other", kAppPackageId));
  EXPECT_EQ(whyNot(idTaken, app),
            "cannot load com.example with the package id 0x7f: com.other with the package id 0x7f "
            "is already loaded");
}

// A layout that names what is in android, compiled without it, has no ids for that, so that it is
// not what it would be with android in the table. One that names nothing of it is the same.
TEST(Hrt, CompiledWithoutTheFrameworkGoesWithNone) {
  const TempDir dir;
  dir.write("android/values/v.xml",
            "<resources><attr name='angle' format='float'/><public type='attr' name='angle'/>"
            "</resources>");
  dir.write("names/layout/a.xml",
            "<a xmlns:android='http://schemas.android.com/apk/res/android' android:angle='1'/>");
  dir.write("not/layout/a.xml", "<a b='1'/>");
  ResourceTable framework;
  ASSERT_TRUE(framework.addPackage(dir.path() / "android", "android", kFrameworkPackageId));
  for (const bool names : {true, false}) {
    SCOPED_TRACE(names);
    const std::filesystem::path res = dir.path() / (names ? "names" : "not");
    ResourceTable alone;
    ASSERT_TRUE(alone.addPackage(res, "com.example", kAppPackageId));
    const std::filesystem::path file = dir.path() / (names ? "names.hrt" : "not.hrt");
    writeBytes(file, toHrt(*alone.package("com.example")));
    ResourceTable none;
    EXPECT_EQ(whyNot(none, file), "");
    ResourceTable with = framework;
    EXPECT_EQ(whyNot(with, file),
              names ? "it was compiled without the package android, which is loaded, and its XML "
                      "files name something in that: compile it again with it"
                    : "");
  }
  // And one compiled with it needs it.
  ResourceTable with = framework;
  ASSERT_TRUE(with.addPackage(dir.path() / "names", "com.example", kAppPackageId));
  const std::filesystem::path file = dir.path() / "with.hrt";
  writeBytes(file, toHrt(*with.package("com.example")));
  ResourceTable none;
  EXPECT_EQ(whyNot(none, file),
            "it was compiled with the package android, which must be loaded before it");
  ResourceTable again = framework;
  EXPECT_EQ(whyNot(again, file), "");
}

// The framework and an app that names it, whole, and a package with a value of every kind, of bytes
// in memory, give what the folders give.
TEST(Hrt, OfBytesIsAsOfTheFolder) {
  ResourceTable golden = frameworkTable();
  ASSERT_TRUE(golden.addPackage(HYDROID_TABLE_RES_DIR, "com.itechnika.hydroid.table", 0x7f));
  const Everything all;
  for (const ResourceTable* const from : {&std::as_const(golden), &all.table}) {
    SCOPED_TRACE(from == &golden ? "golden" : "every kind");
    Given first(toHrt(from->packages()[0]));
    Given second(toHrt(from->packages()[1]));
    ResourceTable read;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(read.addHrt(first.give(), first.size(), &errors)) << errorsOf(errors);
    ASSERT_TRUE(read.addHrt(second.give(), second.size(), &errors)) << errorsOf(errors);
    EXPECT_TRUE(first.has(read.packages()[0]));
    EXPECT_TRUE(second.has(read.packages()[1]));
    expectSame(*from, read, {"ko-rKR-land-night-xhdpi"});
  }
}

// The bytes stay for as long as a table uses them, and no longer.
TEST(Hrt, BytesAreReleasedWithTheLastTableThatHasThem) {
  const Chain chain;
  ResourceTable made = chain.with("app");
  Given app(toHrt(*made.package("com.app")));
  Given one(toHrt(*made.package("com.one")));
  Given two(toHrt(*made.package("com.two")));
  {
    ResourceTable table;
    ASSERT_TRUE(table.addHrt(app.give(), app.size()));
    ASSERT_TRUE(table.addHrt(one.give(), one.size()));
    ASSERT_TRUE(table.addHrt(two.give(), two.size(), relinking()));
    EXPECT_TRUE(app.has(table.packages()[0]));
    EXPECT_TRUE(one.has(table.packages()[1]));
    // With the packages it was compiled with there is nothing to link again, nor to copy.
    EXPECT_TRUE(two.has(table.packages()[2]));

    ResourceTable copy = table;
    ASSERT_TRUE(table.removePackage("com.two"));
    EXPECT_EQ(two.released(), 0);
    ASSERT_TRUE(copy.removePackage("com.two"));
    EXPECT_EQ(two.released(), 1);

    copy = ResourceTable();
    EXPECT_EQ(app.released(), 0);
    // The same one again leaves com.one where it is.
    ASSERT_TRUE(table.replaceHrt(app.give(), app.size(), relinking()));
    EXPECT_EQ(app.released(), 1);
    EXPECT_TRUE(app.has(table.packages()[0]));
    EXPECT_TRUE(one.has(table.packages()[1]));

    // Another one has com.one linked again, in memory of its own.
    chain.app("next",
              "<bool name='b'>true</bool><string name='s'>two</string>"
              "<string name='t'>t</string><color name='c'>#222</color>");
    ASSERT_TRUE(table.replaceHrt(chain.appFile("next")));
    EXPECT_EQ(app.released(), 2);
    EXPECT_EQ(one.released(), 1);
    const Resources resources(table);
    EXPECT_EQ(textOf(*resources.getValue(*table.find("com.one:string/s"))), "\"two\"");

    // So it is as bytes that were compiled with another app are added, or replace a package.
    ASSERT_FALSE(table.addHrt(two.give(), two.size()));
    EXPECT_EQ(two.released(), 2);
    ASSERT_TRUE(table.addHrt(two.give(), two.size(), relinking()));
    EXPECT_EQ(two.released(), 3);
    ASSERT_TRUE(table.replaceHrt(two.give(), two.size(), relinking()));
    EXPECT_EQ(two.released(), 4);
    EXPECT_EQ(textOf(*resources.getValue(*table.find("com.two:string/s"))), "\"two\"");

    // Without errors to tell, and with the table that has them gone.
    ASSERT_TRUE(table.replaceHrt(app.give(), app.size()));
    EXPECT_EQ(app.released(), 2);
  }
  EXPECT_EQ(app.released(), 3);
}

TEST(Hrt, RejectsBytesThatAreNone) {
  ResourceTable table;
  const auto why = [&](const char* data, size_t size) {
    int released = 0;
    std::string out;
    for (const bool replace : {false, true}) {
      std::vector<Diagnostic> errors;
      const std::shared_ptr<const void> given(data, [&](const void*) { released++; });
      EXPECT_FALSE(replace ? table.replaceHrt(given, size, &errors)
                           : table.addHrt(given, size, &errors));
      EXPECT_EQ(given.use_count(), 1);
      EXPECT_EQ(errors.size(), 1u);
      const std::string told = errorsOf(errors);
      if (replace) {
        EXPECT_EQ(told, out);
      }
      out = told;
    }
    EXPECT_EQ(released, 2);
    return out;
  };
  const std::string text = "no such file";
  EXPECT_EQ(why(nullptr, 0), "not a .hrt file\n");
  EXPECT_EQ(why(nullptr, 100), "not a .hrt file\n");
  EXPECT_EQ(why(text.data(), 0), "not a .hrt file\n");
  EXPECT_EQ(why(text.data(), text.size()), "not a .hrt file\n");
  // 2 GB or more, of which nothing is read, as no file is so large.
  EXPECT_EQ(why(text.data(), size_t{1} << 31), "the .hrt file is damaged: its size is wrong\n");
  EXPECT_EQ(why(text.data() + 1, ~size_t{0}), "the .hrt file is damaged: its size is wrong\n");
  EXPECT_FALSE(table.addHrt(nullptr, 0));
  EXPECT_FALSE(table.replaceHrt(nullptr, 0));
}

// What was written for the functions of a path alone is still of those.
TEST(Hrt, TakesAPathInEveryWayThatItDid) {
  ResourceTable table;
  std::vector<Diagnostic> errors;
  const std::string text = "missing.hrt";
  const std::filesystem::path path = text;
  EXPECT_FALSE(table.addHrt("missing.hrt"));
  EXPECT_FALSE(table.addHrt("missing.hrt", nullptr));
  EXPECT_FALSE(table.addHrt("missing.hrt", &errors));
  EXPECT_FALSE(table.addHrt(text, &errors));
  EXPECT_FALSE(table.addHrt(std::string_view(text), &errors));
  EXPECT_FALSE(table.addHrt(path));
  EXPECT_FALSE(table.addHrt(path, &errors));
  EXPECT_FALSE(table.addHrt({"missing.hrt"}, &errors));
  EXPECT_FALSE(table.addHrt({path}, nullptr));
  EXPECT_FALSE(table.addHrt(path, {}, &errors));
  EXPECT_FALSE(table.replaceHrt("missing.hrt", &errors));
  EXPECT_FALSE(table.replaceHrt("missing.hrt", {}, &errors));
  EXPECT_EQ(errors.size(), 8u);
  for (const Diagnostic& d : errors) EXPECT_EQ(d.file, path);
}

// Resources that are read see a package that is added from a file, as one from a folder.
TEST(Hrt, ResourcesTakeItIn) {
  const Everything all;
  ResourceTable table = all.lib;
  Resources resources(table);
  resources.setConfiguration(*parseConfig("ko"));
  const ResId id = *all.table.find("com.example:string/s");
  EXPECT_FALSE(resources.getValue(id));
  ASSERT_EQ(whyNot(table, all.file(toHrt(all.app()))), "");
  const std::optional<ResolvedValue> value = resources.getValue(id);
  ASSERT_TRUE(value);
  EXPECT_EQ(value->package->strings.at(value->value.index()), "ko");
}

// A package with nothing in it, and one with no type a name is of.
TEST(Hrt, AnEmptyPackageReadsBack) {
  const TempDir dir;
  std::filesystem::create_directories(dir.path() / "res");
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(dir.path() / "res", "com.example", kAppPackageId));
  const HrtTable read(table);
  ASSERT_EQ(read.table.packages().size(), 1u);
  EXPECT_TRUE(read.table.packages()[0].types.empty());
  EXPECT_FALSE(read.table.find("com.example:string/s"));
}

}  // namespace
}  // namespace hydroid::res
