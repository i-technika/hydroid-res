// Step 9 completion check: a table read from .hrt files is the one loaded from the res/ folders
// they were compiled from, which the other tests hold to aapt2 and to Android. And a .hrt file that
// is not whole, not of this version or not of these packages is an error, whatever is in it.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "Framework.h"
#include "HrtFile.h"
#include "TempDir.h"
#include "core/Hash.h"
#include "core/PackageImage.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

using detail::ImageHeader;
using test::addThroughHrt;
using test::frameworkTable;
using test::HrtTable;
using test::TempDir;
using test::writeBytes;

std::string errorsOf(const std::vector<Diagnostic>& errors) {
  std::ostringstream out;
  for (const Diagnostic& d : errors) out << d << '\n';
  return out.str();
}

// The one error of adding `file` to `table`, without the path of the file, which it must name; ""
// if it loads.
std::string whyNot(ResourceTable& table, const std::filesystem::path& file) {
  std::vector<Diagnostic> errors;
  const size_t packages = table.packages().size();
  const uint64_t revision = table.revision();
  if (table.addHrt(file, &errors)) {
    EXPECT_TRUE(errors.empty()) << errorsOf(errors);
    EXPECT_EQ(table.packages().size(), packages + 1);
    EXPECT_EQ(table.revision(), revision + 1);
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

// The framework, and what each app of golden/ has after it.
TEST(Hrt, GoldenTablesReadBackTheSame) {
  const HrtTable framework(frameworkTable());
  ASSERT_FALSE(testing::Test::HasFatalFailure());
  {
    SCOPED_TRACE("framework");
    expectSame(frameworkTable(), framework.table, {"ko-rKR-land-night-xhdpi"});
  }
  const std::pair<const char*, const char*> apps[] = {
      {HYDROID_TEST_RES_DIR, "com.itechnika.hydroid.golden"},
      {HYDROID_TABLE_RES_DIR, "com.itechnika.hydroid.table"},
      {HYDROID_TREES_RES_DIR, "com.itechnika.hydroid.trees"},
      {HYDROID_LOCALECONFIG_RES_DIR, "com.itechnika.hydroid.localeconfig"},
      {HYDROID_NOLOCALE_RES_DIR, "com.itechnika.hydroid.nolocale"},
  };
  for (const auto& [res, name] : apps) {
    SCOPED_TRACE(name);
    std::vector<Diagnostic> errors;
    ResourceTable direct = frameworkTable();
    ASSERT_TRUE(direct.addPackage(res, name, kAppPackageId, &errors)) << errorsOf(errors);
    // Compiled with the framework of a .hrt file, it is the same file.
    ResourceTable compiled = framework.table;
    ASSERT_TRUE(compiled.addPackage(res, name, kAppPackageId, &errors)) << errorsOf(errors);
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
  EXPECT_EQ(hash, 0x5f3f7d2aa9e1eef4u) << "0x" << std::hex << hash;
  EXPECT_EQ(detail::kHrtVersion, 1u);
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

// Sets the hash of `bytes` to that of what they are now.
void rehash(std::string& bytes) {
  const uint64_t hash =
      detail::xxh64(bytes.data() + detail::kHashedFrom, bytes.size() - detail::kHashedFrom);
  std::memcpy(bytes.data() + offsetof(ImageHeader, hash), &hash, sizeof hash);
}

template <typename T>
void put(std::string& bytes, size_t at, T number) {
  std::memcpy(bytes.data() + at, &number, sizeof number);
}

TEST(Hrt, RejectsAnotherVersion) {
  const Everything all;
  std::string bytes(toHrt(all.app()));
  for (const uint32_t other : {0u, detail::kHrtVersion + 1}) {
    put(bytes, offsetof(ImageHeader, version), other);
    ResourceTable table = all.lib;
    EXPECT_EQ(whyNot(table, all.file(bytes)),
              "a .hrt file of the format " + std::to_string(other) + ", where hydroid-res " +
                  version() +
                  " reads the format 1: compile it again with the hydroid-rc of this version");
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

// Reads all it can of `table`, whose packages may say anything that Checker lets through.
size_t readAll(const ResourceTable& table) {
  const Package& package = table.packages().back();
  size_t read = textOf(package).size();
  Resources resources(table);
  resources.setConfiguration(*parseConfig("ko-land-night-hdpi"));
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      const ResId id = makeResId(package.id, type.id, entry.id);
      read += table.nameOf(id).value_or("").size();
      read += table.find(package.name, type.type, entry.name.view()).has_value() ? 1 : 0;
      if (const std::optional<ResolvedValue> v = resources.getValue(id)) {
        read += textOf(*v).size();
      }
      read += resources.getQuantityText(id, 1).has_value() ? 1 : 0;
      if (const XmlNode root = xmlRoot(resources, id)) {
        read += attributeSet(root, id).attributes.size();
      }
      Theme theme(resources);
      if (theme.applyStyle(id, true)) {
        for (const StyleableDecl& styleable : package.styleables) {
          for (const ResId attr : styleable.attrs) read += theme.attr(attr).has_value() ? 1 : 0;
        }
      }
    }
  }
  return read;
}

// A file made to be wrong, its hash right: with each byte changed in turn, in ways that make a
// number a little off, very large, and none, it is an error or reads as something. The sanitizers
// see that nothing out of it is read. In parts, for ctest to run at the same time.
class HrtBytes : public testing::TestWithParam<size_t> {
 public:
  static constexpr size_t kParts = 8;
};
INSTANTIATE_TEST_SUITE_P(Parts, HrtBytes, testing::Range(size_t{0}, HrtBytes::kParts));

TEST_P(HrtBytes, NoneBreaksTheReader) {
  const Everything all;
  const std::string bytes(toHrt(all.app()));
  size_t rejected = 0;
  size_t accepted = 0;
  size_t read = 0;
  for (size_t i = detail::kHashedFrom + GetParam(); i < bytes.size(); i += kParts) {
    for (const int way : {0, 1, 2}) {
      std::string changed = bytes;
      char& c = changed[i];
      c = way == 0 ? static_cast<char>(c + 1) : way == 1 ? static_cast<char>(c ^ 0x80) : '\0';
      if (changed == bytes) continue;
      SCOPED_TRACE("byte " + std::to_string(i) + ", way " + std::to_string(way));
      rehash(changed);
      ResourceTable table = all.lib;
      std::vector<Diagnostic> errors;
      if (table.addHrt(all.file(changed), &errors)) {
        accepted++;
        read += readAll(table);
      } else {
        rejected++;
        ASSERT_EQ(errors.size(), 1u);
      }
    }
  }
  EXPECT_GT(accepted, 100u);  // of the letters of its strings, and its numbers
  EXPECT_GT(rejected, 100u);
  EXPECT_GT(read, 0u);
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
  EXPECT_EQ(whyNot(table, app), "a package named com.example or with the id 127 is already loaded");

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
            "a package named com.example or with the id 127 is already loaded");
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
