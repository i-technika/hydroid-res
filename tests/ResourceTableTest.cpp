// ResourceTable's API, which the aapt2 golden tests see only through its dump: names and ids,
// the values and pools a load fills, references into another package, errors, and the order of
// configurations.

#include <gtest/gtest.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "DecimalCommaLocale.h"
#include "TempDir.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res {
namespace {

using test::TempDir;

std::string errorsOf(const std::vector<Diagnostic>& errors) {
  std::ostringstream out;
  for (const Diagnostic& d : errors) out << "\n  " << d;
  return out.str();
}

// Loads `files`, paths under res/ and their text, as the package `name` with `id`.
bool load(ResourceTable& table, const TempDir& dir,
          const std::vector<std::pair<std::string, std::string>>& files,
          const std::string& name = "com.example", uint8_t id = 0x7f,
          std::vector<Diagnostic>* errors = nullptr) {
  const std::filesystem::path res = dir.path() / name;
  for (const auto& [path, text] : files) {
    const std::filesystem::path file = res / std::filesystem::u8path(path);
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
  }
  std::filesystem::create_directories(res);
  return table.addPackage(res, name, id, errors);
}

const Value& valueOf(const ResourceTable& table, const std::string& name) {
  const std::optional<ResId> id = table.find(name);
  EXPECT_TRUE(id) << name;
  static const Value kNone;
  if (!id) return kNone;
  return table.entry(*id)->candidates.at(0).value;
}

TEST(ResType, NamesReadBack) {
  for (int t = 0; t <= static_cast<int>(ResType::Xml); t++) {
    const auto type = static_cast<ResType>(t);
    EXPECT_EQ(parseResType(toString(type)), type) << toString(type);
  }
  EXPECT_EQ(parseResType("styleable"), ResType::Styleable);
  EXPECT_FALSE(parseResType("values"));
  EXPECT_FALSE(parseResType("Drawable"));
  EXPECT_FALSE(parseResType(""));
}

// ResTable_config::compare packs fields into integers, little-endian, so its order is not that of
// a folder name. golden/aapt2/table.txt pins it over many more.
TEST(ConfigOrder, ComparesPackedFields) {
  auto c = [](const char* q) { return *parseConfig(q); };
  EXPECT_EQ(compareConfigs(c(""), c("")), 0);
  EXPECT_EQ(compareConfigs(c("en-rUS"), c("en-rUS")), 0);
  EXPECT_LT(compareConfigs(c(""), c("hdpi")), 0);
  // The mnc is the high half of imsi: mcc311 comes before mcc310-mnc1.
  EXPECT_LT(compareConfigs(c("mcc311"), c("mcc310-mnc1")), 0);
  // The second letter of a language is the high byte: "ja" before "en".
  EXPECT_LT(compareConfigs(c("ja"), c("en")), 0);
  // The region is the high half of the locale.
  EXPECT_LT(compareConfigs(c("ko"), c("en-rUS")), 0);
  // The density is the high half of screenType, the orientation its low byte.
  EXPECT_LT(compareConfigs(c("land"), c("ldpi")), 0);
  // The version comes before the screen layout: ldrtl (no version) before small-v4.
  EXPECT_LT(compareConfigs(c("ldrtl"), c("small")), 0);
  // The version before the minor version, though Android packs the two in one union (#213).
  EXPECT_LT(compareConfigs(c("v36"), c("v36.1")), 0);
  EXPECT_LT(compareConfigs(c("v36.1"), c("v37")), 0);
  EXPECT_LT(compareConfigs(c("v36.2"), c("v37.1")), 0);
}

TEST(ConfigOrder, IsATotalOrder) {
  std::vector<Config> configs;
  for (const char* q :
       {"",     "en",      "en-rUS",   "b+sr+Latn",  "b+es+419", "fil",     "mcc310", "mnc260",
        "hdpi", "land",    "night",    "v21",        "v36.1",    "sw600dp", "ldrtl",  "round",
        "car",  "640x480", "feminine", "keyshidden", "dpad",     "widecg"}) {
    configs.push_back(*parseConfig(q));
  }
  for (const Config& a : configs) {
    for (const Config& b : configs) {
      const int ab = compareConfigs(a, b);
      EXPECT_EQ(ab, -compareConfigs(b, a)) << a << " " << b;
      EXPECT_EQ(ab == 0, a == b) << a << " " << b;
      for (const Config& x : configs) {
        if (ab < 0 && compareConfigs(b, x) < 0) {
          EXPECT_LT(compareConfigs(a, x), 0);
        }
      }
    }
  }
}

TEST(ResourceTable, FindsByName) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='b'>b</string>"
                     "<string name='a'>a</string><color name='c'>#fff</color>"
                     "</resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  // Types from 1 in the order of ResType, entries from 0 in the order of their names.
  EXPECT_EQ(table.find("com.example", ResType::Color, "c"), 0x7f010000u);
  EXPECT_EQ(table.find("com.example", ResType::String, "a"), 0x7f020000u);
  EXPECT_EQ(table.find("com.example", ResType::String, "b"), 0x7f020001u);
  EXPECT_EQ(table.find("com.example:string/a"), 0x7f020000u);
  EXPECT_EQ(table.find("@com.example:string/b"), 0x7f020001u);
  EXPECT_EQ(table.find("@string/b", "com.example"), 0x7f020001u);
  EXPECT_EQ(table.find("string/b", "com.example"), 0x7f020001u);
  EXPECT_FALSE(table.find("@string/b"));
  EXPECT_FALSE(table.find("@string/nope", "com.example"));
  EXPECT_FALSE(table.find("@+id/b", "com.example"));
  EXPECT_FALSE(table.find("other:string/b"));
  EXPECT_EQ(table.nameOf(0x7f020001), "com.example:string/b");
  EXPECT_FALSE(table.nameOf(0x7f020002));
  EXPECT_FALSE(table.nameOf(0x7e020001));
  EXPECT_EQ(table.entry(0x7f010000)->name, "c");
  EXPECT_EQ(table.entry(0x7f030000), nullptr);
  ASSERT_NE(table.package(0x7f), nullptr);
  EXPECT_EQ(table.package(0x7f), table.package("com.example"));
  EXPECT_EQ(table.package(0x7f)->type(ResType::String)->id, 2);
  EXPECT_EQ(table.package(0x7f)->type(ResType::Dimen), nullptr);
}

// The ids a <public> gives leave out others, which no lookup finds (#154).
TEST(ResourceTable, FindsAroundTheIdsAPublicGives) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='a'>a</string><string name='b'>b</string>"
                     "<color name='c'>#fff</color>"
                     "<public type='string' name='b' id='0x7f050003'/></resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& p = *table.package(0x7f);
  ASSERT_EQ(p.types.size(), 2u);
  EXPECT_EQ(p.types[0].id, 1);  // color, the lowest type id left
  EXPECT_EQ(p.types[1].id, 5);
  ASSERT_EQ(p.types[1].entries.size(), 2u);
  EXPECT_EQ(p.types[1].entries[0].id, 0);
  EXPECT_EQ(p.types[1].entries[1].id, 3);
  EXPECT_EQ(p.typeWithId(5), p.type(ResType::String));
  EXPECT_EQ(p.typeWithId(2), nullptr);
  EXPECT_EQ(table.find("com.example", ResType::String, "a"), 0x7f050000u);
  EXPECT_EQ(table.find("com.example", ResType::String, "b"), 0x7f050003u);
  EXPECT_EQ(table.entry(0x7f050003)->name, "b");
  EXPECT_EQ(table.nameOf(0x7f050003), "com.example:string/b");
  for (ResId none : {0x7f050001u, 0x7f050002u, 0x7f050004u, 0x7f020000u}) {
    EXPECT_EQ(table.entry(none), nullptr) << std::hex << none;
    EXPECT_FALSE(table.nameOf(none)) << std::hex << none;
  }
}

// The last entry id, 0xffff, is one as any other: a <public> can give it, and the 65536th entry
// of a type takes it. aapt2 37.0.0's IdAssigner gives it too, but aapt2 then stops on a check of
// its own as it writes the binary table ("TableFlattener.cpp:175 Check failed"), with no error
// to compare, so no golden case has such a folder (#190). It links one with --proto-format, and
// gives the ids expected here.
TEST(ResourceTable, GivesTheLastEntryId) {
  {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(load(table, dir,
                     {{"values/v.xml",
                       "<resources><string name='a'>a</string><string name='b'>b</string>"
                       "<public type='string' name='a' id='0x7f01ffff'/></resources>"}},
                     "com.example", 0x7f, &errors))
        << errorsOf(errors);
    EXPECT_EQ(table.find("com.example", ResType::String, "a"), 0x7f01ffffu);
    EXPECT_EQ(table.find("com.example", ResType::String, "b"), 0x7f010000u);
    EXPECT_EQ(table.nameOf(0x7f01ffff), "com.example:string/a");
  }

  // One more entry is one too many (NoDefinitionComesAtLink).
  std::string strings = "<resources>";
  for (int i = 0; i <= 0xffff; i++) {
    char name[16];
    std::snprintf(name, sizeof name, "n%05d", i);
    strings += "<string name='" + std::string(name) + "'>v</string>";
  }
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(
      load(table, dir, {{"values/v.xml", strings + "</resources>"}}, "com.example", 0x7f, &errors))
      << errorsOf(errors);
  ASSERT_NE(table.package(0x7f)->type(ResType::String), nullptr);
  EXPECT_EQ(table.package(0x7f)->type(ResType::String)->entries.size(), 0x10000u);
  EXPECT_EQ(table.find("com.example", ResType::String, "n00000"), 0x7f010000u);
  EXPECT_EQ(table.find("com.example", ResType::String, "n65535"), 0x7f01ffffu);
  EXPECT_EQ(table.nameOf(0x7f01ffff), "com.example:string/n65535");
}

// The tags in a string may be in one another to any depth, and nothing runs out of stack: aapt2
// 37.0.0 on Windows takes 10,000, and crashes at 20,000 (#334).
TEST(ResourceTable, DeepTagsInStrings) {
  for (const uint32_t depth : {10000u, 200000u}) {
    SCOPED_TRACE(depth);
    // `open` `depth` times, `body`, and as many `close`.
    const auto deep = [&](const std::string& open, const std::string& close,
                          const std::string& body = "") {
      std::string out;
      for (uint32_t i = 0; i < depth; i++) out += open;
      out += body;
      for (uint32_t i = 0; i < depth; i++) out += close;
      return out;
    };
    const std::string head =
        "<resources xmlns:u='urn:u' xmlns:xliff='urn:oasis:names:tc:xliff:document:1.2'>";
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(load(
        table, dir,
        {{"values/v.xml", head + "<string name='s'>" + deep("<b>x", "</b>") + "</string>" +
                              "<string name='kept'>" + deep("<u:b>x", "</u:b>") + "</string>" +
                              // Of no namespace, and of one, in turns: a span for each two tags.
                              "<string name='turns'>" +
                              deep("<b xmlns=''><b xmlns='urn:u'>", "</b></b>", "x") + "</string>" +
                              "<array name='a'><item>" + deep("<b>", "</b>", "x") +
                              "</item></array></resources>"}},
        "com.example", 0x7f, &errors))
        << errorsOf(errors);
    const Package& p = *table.package("com.example");

    const Value& s = valueOf(table, "com.example:string/s");
    ASSERT_EQ(s.kind(), ValueKind::StyledString);
    const StyledString& styled = p.styledStrings[s.index()];
    // The longer is too large for an APK, its spans as they were (#385).
    EXPECT_TRUE(styled.text == (depth > 32767 ? "STRING_TOO_LARGE" : std::string(depth, 'x')));
    ASSERT_EQ(styled.spans.size(), depth);
    size_t wrong = 0;
    for (uint32_t i = 0; i < depth; i++) {
      const Span& span = styled.spans[i];
      if (span.name != "b" || span.firstChar != i || span.lastChar != depth - 1) wrong++;
    }
    EXPECT_EQ(wrong, 0u);

    const Value& kept = valueOf(table, "com.example:string/kept");
    ASSERT_EQ(kept.kind(), ValueKind::String);
    EXPECT_TRUE(p.strings[kept.index()] == styled.text);
    const Value& turns = valueOf(table, "com.example:string/turns");
    ASSERT_EQ(turns.kind(), ValueKind::StyledString);
    EXPECT_EQ(p.styledStrings[turns.index()].spans.size(), depth);
    std::ostringstream out;
    dump(out, p);
    EXPECT_NE(out.str().find(" b:0,0]"), std::string::npos);

    // An error at the bottom.
    const std::pair<std::string, std::string> cases[] = {
        {deep("<b>", "</b>", "it's"), "unescaped apostrophe in string\n\"it's\""},
        {deep("<b>", "</b>", "<xliff:g><xliff:g/></xliff:g>"), "illegal nested XLIFF 'g' tag"},
    };
    for (const auto& [string, message] : cases) {
      TempDir bad;
      ResourceTable none;
      errors.clear();
      EXPECT_FALSE(
          load(none, bad,
               {{"values/v.xml", head + "<string name='s'>" + string + "</string></resources>"}},
               "com.example", 0x7f, &errors));
      ASSERT_FALSE(errors.empty());
      EXPECT_EQ(errors[0].message, message);
    }
  }
}

TEST(ResourceTable, FillsValuesAndPools) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(
      load(table, dir,
           {{"values/v.xml",
             "<resources>"
             "<string name='s1'>same</string><string name='s2'>  same </string>"
             "<string name='styled'>a <b>b</b></string>"
             "<color name='c'>#f80</color><dimen name='d'>16dp</dimen>"
             "<integer name='i'>0x10</integer><bool name='t'>true</bool>"
             "<attr name='mode'><enum name='on' value='1'/><enum name='off' value='0'/></attr>"
             "<attr name='size' format='dimension'/>"
             "<declare-styleable name='View'><attr name='size'/><attr name='mode'/>"
             "</declare-styleable>"
             "<style name='Base'/><style name='Base.Child'><item name='size'>2dp</item>"
             "<item name='mode'>off</item></style>"
             "<array name='a'><item>@color/c</item><item>3</item></array>"
             "<plurals name='p'><item quantity='other'>o</item><item quantity='one'>1</item>"
             "</plurals><id name='plain'/></resources>"},
            {"drawable-hdpi/icon.png", "not decoded"},
            {"values-land/v.xml", "<resources><dimen name='d'>24dp</dimen></resources>"}},
           "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& p = *table.package("com.example");

  const Value& s1 = valueOf(table, "com.example:string/s1");
  const Value& s2 = valueOf(table, "com.example:string/s2");
  ASSERT_EQ(s1.kind(), ValueKind::String);
  EXPECT_EQ(s1, s2);  // the pool holds each string once
  EXPECT_EQ(p.strings[s1.index()], "same");

  const Value& styled = valueOf(table, "com.example:string/styled");
  ASSERT_EQ(styled.kind(), ValueKind::StyledString);
  EXPECT_EQ(p.styledStrings[styled.index()].text, "a b");
  ASSERT_EQ(p.styledStrings[styled.index()].spans.size(), 1u);
  EXPECT_EQ(p.styledStrings[styled.index()].spans[0].name, "b");
  EXPECT_EQ(p.styledStrings[styled.index()].spans[0].firstChar, 2u);
  EXPECT_EQ(p.styledStrings[styled.index()].spans[0].lastChar, 2u);

  EXPECT_EQ(valueOf(table, "com.example:color/c"), Value::color(0xffff8800, ColorFormat::Rgb4));
  EXPECT_EQ(valueOf(table, "com.example:dimen/d"), *parseFloatValue("16dp"));
  EXPECT_EQ(valueOf(table, "com.example:integer/i"), Value::integer(16, IntFormat::Hex));
  EXPECT_EQ(valueOf(table, "com.example:bool/t"), Value::boolean(true));
  EXPECT_EQ(valueOf(table, "com.example:id/plain"), Value::id());

  // One candidate a configuration, in the order of compareConfigs.
  const Entry& d = *table.entry(*table.find("com.example:dimen/d"));
  ASSERT_EQ(d.candidates.size(), 2u);
  EXPECT_EQ(d.candidates[0].config, Config{});
  EXPECT_EQ(d.candidates[1].config, *parseConfig("land"));
  EXPECT_EQ(d.candidates[1].value, *parseFloatValue("24dp"));

  const Value& mode = valueOf(table, "com.example:attr/mode");
  ASSERT_EQ(mode.kind(), ValueKind::AttrDecl);
  const AttrDecl& attr = p.attrs[mode.index()];
  EXPECT_EQ(attr.formats, kFormatEnum);
  ASSERT_EQ(attr.symbols.size(), 2u);  // by name: off, on
  EXPECT_EQ(table.nameOf(attr.symbols[0].id), "com.example:id/off");
  EXPECT_EQ(attr.symbols[0].value, 0u);
  EXPECT_EQ(table.nameOf(attr.symbols[1].id), "com.example:id/on");

  const Value& view = valueOf(table, "com.example:styleable/View");
  ASSERT_EQ(view.kind(), ValueKind::StyleableDecl);
  EXPECT_EQ(p.styleables[view.index()].attrs,
            (std::vector<ResId>{*table.find("com.example:attr/size"),
                                *table.find("com.example:attr/mode")}));

  const Value& child = valueOf(table, "com.example:style/Base.Child");
  ASSERT_EQ(child.kind(), ValueKind::Style);
  const Style& style = p.styles[child.index()];
  EXPECT_EQ(style.parent, *table.find("com.example:style/Base"));
  ASSERT_EQ(style.items.size(), 2u);  // by attribute id: mode, then size
  EXPECT_EQ(style.items[0].attr, *table.find("com.example:attr/mode"));
  EXPECT_EQ(style.items[0].value, Value::integer(0));
  EXPECT_EQ(style.items[1].attr, *table.find("com.example:attr/size"));
  EXPECT_EQ(style.items[1].value, *parseFloatValue("2dp"));

  const Value& a = valueOf(table, "com.example:array/a");
  ASSERT_EQ(a.kind(), ValueKind::Array);
  EXPECT_EQ(p.arrays[a.index()].items,
            (std::vector<Value>{Value::reference(*table.find("com.example:color/c")),
                                Value::integer(3)}));

  const Value& plurals = valueOf(table, "com.example:plurals/p");
  ASSERT_EQ(plurals.kind(), ValueKind::Plurals);
  const Plurals& items = p.plurals[plurals.index()];
  EXPECT_FALSE(items.items[static_cast<size_t>(Quantity::Zero)]);
  ASSERT_TRUE(items.items[static_cast<size_t>(Quantity::One)]);
  EXPECT_EQ(p.strings[items.items[static_cast<size_t>(Quantity::One)]->index()], "1");
  EXPECT_EQ(p.strings[items.items[static_cast<size_t>(Quantity::Other)]->index()], "o");

  const Entry& icon = *table.entry(*table.find("com.example:drawable/icon"));
  ASSERT_EQ(icon.candidates.size(), 1u);
  EXPECT_EQ(icon.candidates[0].config, *parseConfig("hdpi"));
  const FileRef& file = p.files[icon.candidates[0].value.index()];
  EXPECT_EQ(file.path, "res/drawable-hdpi-v4/icon.png");
  EXPECT_EQ(file.type, FileType::Png);

  EXPECT_EQ(describe(p, ResType::Style, child),
            "(style) size=2 parent=style/Base (0x7f0b0000)\nmode(0x7f020000)=0\n"
            "size(0x7f020001)=2.000000dp");
}

// What code written for the std::vector, std::string and std::optional of v0.4.0 calls (#418).
TEST(ResourceTable, FieldsReadAsStandardContainers) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><integer-array name='a'><item>1</item><item>2</item>"
                     "<item>3</item></integer-array><integer-array name='empty'/>"
                     "<integer-array name='last'><item>1</item><item>2</item><item>4</item>"
                     "</integer-array><integer-array name='same'><item>1</item><item>2</item>"
                     "<item>3</item></integer-array><integer-array name='shorter'><item>1</item>"
                     "<item>2</item></integer-array><plurals name='p'>"
                     "<item quantity='other'>o</item></plurals></resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  ASSERT_EQ(table.packages().size(), 1u);
  EXPECT_EQ(&table.packages().at(0), table.package("com.example"));
  EXPECT_THROW(static_cast<void>(table.packages().at(1)), std::out_of_range);
  EXPECT_THROW(static_cast<void>(ResourceTable().packages().at(0)), std::out_of_range);

  const Package& p = table.packages().at(0);
  const auto array = [&](const std::string& name) -> const List<Value>& {
    return p.arrays.at(valueOf(table, "com.example:array/" + name).index()).items;
  };
  const List<Value>& a = array("a");
  EXPECT_EQ(std::vector<Value>(a.rbegin(), a.rend()),
            (std::vector<Value>{Value::integer(3), Value::integer(2), Value::integer(1)}));
  EXPECT_EQ(std::vector<Value>(a.cbegin(), a.cend()),
            (std::vector<Value>{Value::integer(1), Value::integer(2), Value::integer(3)}));
  EXPECT_TRUE(array("empty").rbegin() == array("empty").rend());
  EXPECT_TRUE(array("empty").cbegin() == array("empty").cend());
  EXPECT_TRUE(a == array("same"));
  EXPECT_FALSE(a != array("same"));
  EXPECT_TRUE(array("empty") == array("empty"));
  for (const char* other : {"last", "shorter", "empty"}) {
    EXPECT_FALSE(a == array(other)) << other;
    EXPECT_FALSE(array(other) == a) << other;
    EXPECT_TRUE(a != array(other)) << other;
  }

  const Plurals& plurals = p.plurals.at(valueOf(table, "com.example:plurals/p").index());
  const OptionalValue& other = plurals.items[static_cast<size_t>(Quantity::Other)];
  const OptionalValue& none = plurals.items[static_cast<size_t>(Quantity::One)];
  EXPECT_EQ(&other.value(), &*other);
  EXPECT_THROW(static_cast<void>(none.value()), std::bad_optional_access);
  EXPECT_EQ(other.value_or(Value::integer(7)), *other);
  EXPECT_EQ(none.value_or(Value::integer(7)), Value::integer(7));

  const List<Entry>& entries = p.type(ResType::Array)->entries;
  const Text& last = entries.at(2).name;
  const Text& same = entries.at(3).name;
  ASSERT_EQ(last, "last");
  ASSERT_EQ(same, "same");
  EXPECT_EQ(last.length(), 4u);
  EXPECT_EQ(last[0], 'l');
  EXPECT_EQ(last[3], 't');
  std::string letters;
  for (char c : last) letters.insert(letters.begin(), c);
  EXPECT_EQ(letters, "tsal");
  EXPECT_TRUE(last < same);
  EXPECT_FALSE(same < last);
  EXPECT_FALSE(last < last);
  EXPECT_TRUE(last < "lasts");
  EXPECT_FALSE(last < "last");
  EXPECT_TRUE("las" < last);
  EXPECT_FALSE(std::string("last") < last);
  EXPECT_TRUE(last < std::string("m"));
}

// A file says where it is in res/, which its path in the APK does not (#254): its folder and name
// in UTF-8, the same however res/ was named, which opens the file joined to res/.
TEST(ResourceTable, FileSaysWhereItIsInRes) {
  namespace fs = std::filesystem;
  const TempDir dir;
  // Under a folder of a Unicode name, as are some files, which Windows gives in UTF-16.
  const fs::path app = fs::u8path("\xec\x95\xb1");  // 앱
  const fs::path res = dir.path() / app / "res";
  struct File {
    const char* name;    // of the resource
    const char* folder;  // and file in res/
    const char* apk;     // the path aapt2 link gives it
  };
  const std::vector<File> files = {
      {"raw/a.b", "raw/a.b.txt", "res/raw/a.b.b.txt"},
      {"drawable/icon", "drawable-hdpi/icon.png", "res/drawable-hdpi-v4/icon.png"},
      {"raw/x", "raw-b+sr+Latn/x.txt", "res/raw-b+sr+Latn/x.txt"},
      {"raw/\xea\xb0\x80", "raw/\xea\xb0\x80.txt", "res/raw/\xea\xb0\x80.txt"},  // 가
  };
  for (const File& f : files) {
    const fs::path file = res / fs::u8path(f.folder);
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << f.folder;
  }

  // Named by an absolute path, and by one relative to the current folder.
  const fs::path before = fs::current_path();
  for (const bool relative : {false, true}) {
    SCOPED_TRACE(relative ? "relative" : "absolute");
    ResourceTable table;
    std::vector<Diagnostic> errors;
    if (relative) fs::current_path(dir.path());
    const bool loaded =
        table.addPackage(relative ? app / "res" : res, "com.example", kAppPackageId, &errors);
    fs::current_path(before);
    ASSERT_TRUE(loaded) << (errors.empty() ? "" : errors[0].message);
    const Package& p = *table.package(kAppPackageId);
    for (const File& f : files) {
      SCOPED_TRACE(f.folder);
      const Entry& entry = *table.entry(*table.find(std::string("com.example:") + f.name));
      ASSERT_EQ(entry.candidates.size(), 1u);
      const FileRef& file = p.files[entry.candidates[0].value.index()];
      EXPECT_EQ(file.path, f.apk);
      EXPECT_EQ(file.source, f.folder);
      std::ifstream in(res / fs::u8path(file.source.view()), std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
      EXPECT_EQ(text, f.folder);
    }
  }
}

// A package may refer to one loaded before it, by its name, as an app does to android: to what
// that package makes <public> (#141).
TEST(ResourceTable, RefersIntoAnotherPackage) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><color name='accent'>#123</color>"
                     "<attr name='mode'><enum name='on' value='5'/></attr>"
                     "<attr name='text' format='string'/><style name='Theme'/>"
                     "<public type='color' name='accent'/><public type='attr' name='mode'/>"
                     "<public type='attr' name='text'/><public type='style' name='Theme'/>"
                     "</resources>"}},
                   "com.lib", 0x7e, &errors))
      << errorsOf(errors);
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources xmlns:lib='http://schemas.android.com/apk/res/com.lib'>"
                     "<color name='c'>@com.lib:color/accent</color>"
                     "<color name='d'>?lib:attr/mode</color>"
                     "<style name='App' parent='com.lib:Theme'>"
                     "<item name='com.lib:mode'>on</item><item name='lib:text'>  a   b </item>"
                     "</style></resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const ResId accent = *table.find("com.lib:color/accent");
  EXPECT_EQ(valueOf(table, "com.example:color/c"), Value::reference(accent));
  EXPECT_EQ(valueOf(table, "com.example:color/d"),
            Value::attrRef(*table.find("com.lib:attr/mode")));
  const Package& app = *table.package("com.example");
  const Style& style = app.styles[valueOf(table, "com.example:style/App").index()];
  EXPECT_EQ(style.parent, *table.find("com.lib:style/Theme"));
  ASSERT_EQ(style.items.size(), 2u);
  EXPECT_EQ(style.items[0].value, Value::integer(5));  // read with com.lib's enum
  EXPECT_EQ(app.strings[style.items[1].value.index()], "a b");

  // As aapt2 dumps an APK, which knows only its own names.
  EXPECT_EQ(describe(app, ResType::Color, valueOf(table, "com.example:color/c")), "@0x7e020000");
  std::ostringstream out;
  dump(out, table);
  EXPECT_NE(out.str().find("Package name=com.lib id=7e\n"), std::string::npos);
  EXPECT_NE(out.str().find("(style) size=2 parent=0x7e040000\n"), std::string::npos) << out.str();
}

// An <attr> with a format in a <declare-styleable> is defined in the package before its name, as
// aapt2 link merges it: the package being loaded keeps it, and another leaves it out, so that the
// styleable refers to that package's attr, or fails to find one (#109). The golden cases load no
// other package.
TEST(ResourceTable, StyleableDefinesAttrsOnlyInItsOwnPackage) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><attr name='a' format='color'/>"
                     "<public type='attr' name='a'/></resources>"}},
                   "com.lib", 0x7e, &errors))
      << errorsOf(errors);
  ASSERT_TRUE(
      load(table, dir,
           {{"values/v.xml",
             "<resources><declare-styleable name='S'>"
             "<attr name='com.lib:a' format='integer'/>"
             "<attr name='com.example:b' format='color'/></declare-styleable></resources>"}},
           "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& app = *table.package("com.example");
  EXPECT_EQ(app.styleables[valueOf(table, "com.example:styleable/S").index()].attrs,
            (std::vector<ResId>{*table.find("com.lib:attr/a"), *table.find("com.example:attr/b")}));
  EXPECT_FALSE(table.find("com.example:attr/a"));

  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<resources><declare-styleable name='S'>"
                      "<attr name='com.lib:c' format='color'/></declare-styleable></resources>"}},
                    "com.other", 0x7d, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].message, "resource com.lib:attr/c not found");
  EXPECT_FALSE(table.package("com.other"));
}

// aapt2 compile resolves the collisions of a file before link leaves out what it defines in
// another package (#88): two <attr> of another package that disagree fail in one file, as they do
// in this package, and are both left out from two.
TEST(ResourceTable, StyleableDefinesAttrsOfAFileBeforeLeavingOtherPackagesOut) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><attr name='a' format='color'/>"
                     "<public type='attr' name='a'/></resources>"}},
                   "com.lib", 0x7e, &errors))
      << errorsOf(errors);
  const std::string a =
      "<declare-styleable name='A'><attr name='com.lib:a' format='integer'/>"
      "</declare-styleable>";
  const std::string b =
      "<declare-styleable name='B'><attr name='com.lib:a' format='color'/>"
      "</declare-styleable>";

  EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + a + b + "</resources>"}},
                    "com.one", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].message, "duplicate value for resource 'com.lib:attr/a' with config ''");

  errors.clear();
  ASSERT_TRUE(load(table, dir,
                   {{"values/a.xml", "<resources>" + a + "</resources>"},
                    {"values/b.xml", "<resources>" + b + "</resources>"}},
                   "com.two", 0x7f, &errors))
      << errorsOf(errors);
  EXPECT_FALSE(table.find("com.two:attr/a"));
  for (const char* styleable : {"com.two:styleable/A", "com.two:styleable/B"}) {
    const Package& app = *table.package("com.two");
    EXPECT_EQ(app.styleables[valueOf(table, styleable).index()].attrs,
              std::vector<ResId>{*table.find("com.lib:attr/a")})
        << styleable;
  }
}

TEST(ResourceTable, PackageMustBeLoaded) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(
      table, dir,
      {{"values/v.xml", "<resources><color name='c'>@android:color/black</color></resources>"}},
      "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_NE(errors[0].message.find("android"), std::string::npos) << errors[0];
}

TEST(ResourceTable, FailureLeavesTheTableAsItWas) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(
      load(table, dir, {{"values/v.xml", "<resources><id name='x'/></resources>"}}, "com.a", 0x7e));
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<resources><color name='c'>red</color>"
                      "</resources>"}},
                    "com.b", 0x7f, &errors));
  EXPECT_FALSE(errors.empty());
  const uint64_t revision = table.revision();
  EXPECT_FALSE(load(table, dir, {}, "com.c", 0x7e));  // the id is taken
  EXPECT_FALSE(load(table, dir, {}, "com.a", 0x7d));  // and the name
  EXPECT_FALSE(load(table, dir, {}, "com.d", 0));
  EXPECT_FALSE(load(table, dir, {}, "", 0x7c));
  ASSERT_EQ(table.packages().size(), 1u);
  EXPECT_EQ(table.packages()[0].name, "com.a");
  EXPECT_FALSE(table.find("com.b:color/c"));
  EXPECT_EQ(table.revision(), revision);
  EXPECT_TRUE(load(table, dir, {}, "com.e", 0x7f));
  EXPECT_NE(table.revision(), revision);
}

// The folder above the framework's res/ has none of its resources, nor any (#311).
TEST(ResourceTable, FrameworkWithNoResourcesFails) {
  TempDir dir;
  dir.write("framework/NOTICE", "x");
  dir.write("framework/res/values/v.xml",
            "<resources><color name='white'>#fff</color>"
            "<public type='color' name='white'/></resources>");
  dir.write("nothing/values/v.xml", "<resources/>");
  std::filesystem::create_directories(dir.path() / "empty");
  ResourceTable table;
  const uint64_t revision = table.revision();
  for (const char* name : {"framework", "nothing", "empty"}) {
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(table.addFramework(dir.path() / name, &errors)) << name;
    ASSERT_EQ(errors.size(), 1u) << name << errorsOf(errors);
    EXPECT_EQ(errors[0].file, dir.path() / name);
    EXPECT_EQ(errors[0].message, "no resources; expected the framework's res/ folder");
    EXPECT_FALSE(table.addFramework(dir.path() / name)) << name;
  }
  EXPECT_TRUE(table.packages().empty());
  EXPECT_EQ(table.revision(), revision);

  // Which leaves the name and the id to the folder meant.
  std::vector<Diagnostic> errors;
  EXPECT_TRUE(table.addFramework(dir.path() / "framework" / "res", &errors)) << errorsOf(errors);
  EXPECT_EQ(table.find("@android:color/white"), makeResId(kFrameworkPackageId, 1, 0));

  // addPackage takes one with nothing in it, as aapt2 does, by the name android too.
  ResourceTable other;
  EXPECT_TRUE(other.addPackage(dir.path() / "framework", "android", kFrameworkPackageId));
  EXPECT_EQ(other.packages().size(), 1u);
}

// The revision of a table changes with what it holds, and never comes back to one it had (#205).
TEST(ResourceTable, RevisionChangesWithWhatItHolds) {
  TempDir dir;
  ResourceTable table;
  std::vector<uint64_t> seen = {table.revision()};
  const auto changed = [&] {
    const bool isNew = std::find(seen.begin(), seen.end(), table.revision()) == seen.end();
    seen.push_back(table.revision());
    return isNew;
  };
  ASSERT_TRUE(load(table, dir, {}, "com.a", 0x7e));
  EXPECT_TRUE(changed());

  // A copy holds what the table does, and takes its revision.
  ResourceTable copy = table;
  EXPECT_EQ(copy.revision(), table.revision());
  ASSERT_TRUE(load(copy, dir, {}, "com.b", 0x7f));
  EXPECT_EQ(table.packages().size(), 1u);

  // Assigned what it held before, or a table of as many packages, it changes all the same.
  table = copy;
  EXPECT_TRUE(changed());
  ResourceTable other;
  ASSERT_TRUE(load(other, dir, {}, "com.c", 0x7e));
  ASSERT_TRUE(load(other, dir, {}, "com.d", 0x7f));
  const uint64_t otherRevision = other.revision();
  table = std::move(other);
  EXPECT_TRUE(changed());
  EXPECT_NE(other.revision(), otherRevision);  // moved from
  EXPECT_EQ(table.packages()[0].name, "com.c");

  // Moved from, it may have lost what it held.
  ResourceTable taken = std::move(table);
  EXPECT_TRUE(changed());
  EXPECT_EQ(taken.packages()[0].name, "com.c");
  ResourceTable empty;
  table = std::move(empty);
  EXPECT_TRUE(changed());
  ASSERT_TRUE(load(table, dir, {}, "com.a", 0x7e));
  EXPECT_TRUE(changed());
}

TEST(ResourceTable, ErrorsSayWhere) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<resources>\n<string name='a'>a</string>\n"
                      "<integer name='b'>x</integer>\n</resources>\n"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].file.filename(), "v.xml");
  EXPECT_EQ(errors[0].line, 3);
  std::ostringstream out;
  out << errors[0];
  EXPECT_NE(out.str().find("v.xml:3: "), std::string::npos) << out.str();

  errors.clear();
  EXPECT_FALSE(table.addPackage(dir.path() / "missing", "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].line, 0);
  out.str("");
  out << Diagnostic{{}, 0, "plain"};
  EXPECT_EQ(out.str(), "plain");
}

// The tree comes from expat, which gives the line of each element and text, past a DTD over
// several lines and the entities it expands, as aapt2 says (#104).
TEST(ResourceTable, ErrorsSayWherePastADtd) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<!DOCTYPE resources [\n<!ENTITY n '1'>\n]>\n<resources>\n"
                      "<integer name='a'>&n;</integer>\n<integer name='b'>&n;x</integer>\n"
                      "<!-- c -->\n\ntext</resources>\n"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 2u);
  EXPECT_EQ(errors[0].line, 6) << errors[0];
  EXPECT_EQ(errors[0].message, "invalid integer");
  EXPECT_EQ(errors[1].line, 9) << errors[1];
  EXPECT_EQ(errors[1].message, "plain text not allowed here");

  // What an entity over several lines holds, element or text, is on the line that refers to it.
  const std::vector<std::pair<std::string, int>> entities = {
      {"<!DOCTYPE resources [\n<!ENTITY s \"<integer name='a'>\n\nx</integer>\">\n]>\n"
       "<resources>\n\n&s;\n</resources>\n",
       8},
      {"<!DOCTYPE resources [\n<!ENTITY s \"\n<foo name='a'>x</foo>\">\n]>\n"
       "<resources>\n\n&s;\n</resources>\n",
       7},
      {"<!DOCTYPE resources [\n<!ENTITY s \"\n\ntext\">\n]>\n"
       "<resources>\n\n&s;\n</resources>\n",
       8},
  };
  int package = 0;
  for (const auto& [xml, line] : entities) {
    errors.clear();
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", xml}}, "com.e" + std::to_string(package++),
                      0x7f, &errors));
    ASSERT_EQ(errors.size(), 1u) << xml;
    EXPECT_EQ(errors[0].line, line) << errors[0];
  }
}

// Plain text between resources is an error for each piece of text expat reports, on its line, as
// XmlPullParser makes a text event of each: a line, an entity or character reference, and the
// text on either side of a comment or processing instruction.
TEST(ResourceTable, PlainTextIsAnErrorForEachPiece) {
  const std::vector<std::pair<std::string, std::vector<int>>> cases = {
      {"<resources>\n\n\ntext</resources>\n", {4}},
      {"<resources>\n a\n b\n</resources>\n", {2, 3}},
      {"<resources>a&amp;b</resources>\n", {1, 1, 1}},
      {"<resources>z<?pi?>w<!-- c -->\nv</resources>\n", {1, 1, 2}},
  };
  TempDir dir;
  int package = 0;
  for (const auto& [xml, lines] : cases) {
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", xml}}, "com.p" + std::to_string(package++),
                      0x7f, &errors));
    std::vector<int> got;
    for (const Diagnostic& e : errors) {
      EXPECT_EQ(e.message, "plain text not allowed here") << e;
      got.push_back(e.line);
    }
    EXPECT_EQ(got, lines) << xml;
  }
}

// What is not well-formed XML fails with expat's message and the line expat stops at (#78).
// aapt2 gives the same message, but without "xml parser error: " for an XML file, and line 0 for
// a values file, as XmlPullParser keeps no line for the error.
TEST(ResourceTable, XmlErrorsAreExpats) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<resources>\n<string name='a'>Tom & Jerry</string>\n"
                      "</resources>\n"}},
                    "com.a", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].message, "xml parser error: not well-formed (invalid token)");
  EXPECT_EQ(errors[0].line, 2);

  // An XML file is read to its end, past the root element.
  errors.clear();
  EXPECT_FALSE(load(table, dir, {{"layout/l.xml", "<a/>\n\n<a/>\n"}}, "com.b", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].message, "xml parser error: junk after document element");
  EXPECT_EQ(errors[0].line, 3);
}

// aapt2 gives the errors of what comes before the place where the XML of a values file breaks off,
// and of the elements it breaks off in as if they ended there, before that of the XML, which is
// then the last one of the file (#350). The golden cases see only the first of these errors.
TEST(ResourceTable, ErrorsBeforeBrokenXml) {
  const LoadOptions options{{{"com.example.off", false}}};
  const std::string start =
      "<resources xmlns:android='http://schemas.android.com/apk/res/android' "
      "xmlns:xliff='urn:oasis:names:tc:xliff:document:1.2'>";
  const std::string mismatched = "xml parser error: mismatched tag";
  const std::string invalid = "xml parser error: not well-formed (invalid token)";
  const std::string none = "xml parser error: no element found";
  const auto named = [](const std::string& where, const std::string& name,
                        const std::string& entry) {
    return where + ": resource '" + name + "' has invalid entry name '" + entry + "'";
  };
  struct Case {
    std::vector<std::pair<std::string, std::string>> files;
    std::vector<std::string> errors;
  };
  const std::vector<Case> cases = {
      // Between elements: those of reading, of the table of the file and of plain text, in order.
      {{{"values/v.xml", start + "<dimen name='d'>x</dimen>\n<string name='-a'>s</string>\n"
                                 "<string name='s'>s</string>\n<string name='s'>t</string>\n"
                                 "<string name='n'>@+id/-b</string>\ntext</b>"}},
       {"v.xml:1: invalid dimen", named("v.xml:2", "string/-a", "-a"),
        "v.xml:4: duplicate value for resource 'string/s' with config ''",
        named("v.xml:5", "id/-b", "-b"), "v.xml:6: plain text not allowed here",
        "v.xml:6: " + mismatched}},
      // In an element, of each kind of error.
      {{{"values/v.xml", start + "\n<string name='-a'>s</b>"}},
       {named("v.xml:2", "string/-a", "-a"), "v.xml:2: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>s</string>\n<string name='s'>t</b>"}},
       {"v.xml:2: duplicate value for resource 'string/s' with config ''",
        "v.xml:2: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>@+id/-a\n</b>"}},
       {named("v.xml:1", "id/-a", "-a"), "v.xml:2: " + mismatched}},
      {{{"values/v.xml", start + "<dimen name='d'>x\n"}},
       {"v.xml:1: invalid dimen", "v.xml:2: " + none}},
      // The text since the last tag is no part of a string, but is what other values are read from.
      {{{"values/v.xml", start + "<string name='s'>it's</b>"}}, {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>s<i>i</i>it's</b>"}},
       {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>it's<i>i</i>s</b>"}},
       {"v.xml:1: unescaped apostrophe in string\n\"it's\"", "v.xml:1: not a valid string",
        "v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>%s %s</b>"}}, {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<item type='id' name='i'>foo</b>"}}, {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<dimen name='d'></b>"}}, {"v.xml:1: " + mismatched}},
      // The one error that names its element once the value is read, when aapt2 is at none.
      {{{"values/v.xml", start + "<id name='i'>@string/s</id>\n<id name='j'>@string/s</b>"}},
       {"v.xml:1: <id> inner element must either be a resource reference or empty",
        "v.xml:2: <> inner element must either be a resource reference or empty",
        "v.xml:2: " + mismatched}},
      {{{"values/v.xml", start + "<item type='id' name='i'>@empty</item>\n"
                                 "<item type='id' name='j'>@empty</b>"}},
       {"v.xml:1: <item> inner element must either be a resource reference or empty",
        "v.xml:2: <> inner element must either be a resource reference or empty",
        "v.xml:2: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>s<xliff:g>g<xliff:g>h</b>"}},
       {"v.xml:1: illegal nested XLIFF 'g' tag", "v.xml:1: not a valid string",
        "v.xml:1: " + mismatched}},
      // aapt2 ends with a crash in a tag that is no nested <xliff:g>; it fails here.
      {{{"values/v.xml", start + "<string name='s'>s<i>i<b>b</c>"}}, {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<string name='s'>s<xliff:g>g</b>"}}, {"v.xml:1: " + mismatched}},
      // In a bag: the items before, and the one it breaks off in.
      {{{"values/v.xml", start + "<string-array name='-a'>\n<item>it's</item>\n"
                                 "<item>it's</b>"}},
       {"v.xml:2: unescaped apostrophe in string\n\"it's\"", "v.xml:2: could not parse array item",
        "v.xml:3: " + mismatched}},
      {{{"values/v.xml", start + "<string-array name='-a'>\n<item>s</item>\n<item>it's</b>"}},
       {named("v.xml:1", "array/-a", "-a"), "v.xml:3: " + mismatched}},
      {{{"values/v.xml", start + "<attr name='a'>\n<enum name='x' value='1'/>\n"
                                 "<enum name='x' value='2'/>\n<flag name='y' value='1'></b>"}},
       {"v.xml:3: duplicate symbol 'x'",
        "v.xml:4: can not define a <flag>; already defined an <enum>", "v.xml:4: " + mismatched}},
      {{{"values/v.xml", start + "<declare-styleable name='V'>\n<attr name='a' format='enum'>\n"
                                 "<enum name='-x' value='1'></b>"}},
       {named("v.xml:3", "id/-x", "-x"), "v.xml:3: " + mismatched}},
      // What is skipped has none.
      {{{"values/v.xml", start + "<skip><dimen name='d'>x</b>"}}, {"v.xml:1: " + mismatched}},
      {{{"values/v.xml", start + "<xliff:g><dimen name='d'>x</b>"}}, {"v.xml:1: " + mismatched}},
      // Of a flag that is off, one with no value, and other products.
      {{{"values/v.xml", start +
                             "<dimen name='d' android:featureFlag='com.example.off'>x</dimen>\n"
                             "<string name='s' android:featureFlag='com.example.off'>s</string>\n"
                             "<string name='s' android:featureFlag='com.example.no'>s</string>\n"
                             "<string name='s' product='tablet'>s</string>\n"
                             "<string name='s' product='tablet'>t</string>\n"
                             "<string name='s' android:featureFlag='com.example.off'>s</b>"}},
       {"v.xml:1: invalid dimen", "v.xml:3: Resource flag value undefined: 'com.example.no'",
        "v.xml:5: duplicate value for resource 'string/s' with config ''",
        "v.xml:6: duplicate flag disabled value for resource 'string/s' with config '' and flag "
        "'com.example.off'",
        "v.xml:6: " + mismatched}},
      // Bytes that are not UTF-8, an entity that is not declared, and one that breaks off.
      {{{"values/v.xml", start + "<dimen name='d'>x\xff</dimen></resources>"}},
       {"v.xml:1: invalid dimen", "v.xml:1: " + invalid}},
      {{{"values/v.xml", start + "<dimen name='d'>\xff</dimen></resources>"}},
       {"v.xml:1: " + invalid}},
      {{{"values/v.xml", start + "<dimen name='d'>x</dimen>\n<string name='\xff'/></resources>"}},
       {"v.xml:1: invalid dimen", "v.xml:2: " + invalid}},
      {{{"values/v.xml", start + "<dimen name='d'>x\xec\xb0"}},
       {"v.xml:1: invalid dimen", "v.xml:1: xml parser error: partial character"}},
      {{{"values/v.xml", start + "<dimen name='d'>x&nope;</dimen></resources>"}},
       {"v.xml:1: invalid dimen", "v.xml:1: xml parser error: undefined entity"}},
      {{{"values/v.xml", "<!DOCTYPE resources [<!ENTITY a \"<dimen name='e'>x\">]>\n" + start +
                             "\n&a;</dimen></resources>"}},
       {"v.xml:3: invalid dimen", "v.xml:3: xml parser error: asynchronous entity"}},
      // The root: a wrong one alone, one whose own tag is broken, and what follows its end tag.
      {{{"values/v.xml", "<foo>\n<dimen name='d'>x</b>"}},
       {"v.xml:1: root element must be <resources>"}},
      {{{"values/v.xml", "<resources x='1' x='2'>text"}},
       {"v.xml:1: xml parser error: duplicate attribute"}},
      {{{"values/v.xml", start + "<dimen name='d'>x</dimen></resources></b>"}},
       {"v.xml:1: invalid dimen"}},
      // Each file by itself: what the broken one has is no duplicate of what another has.
      {{{"layout/l.xml", "<a x='@+id/1'/>"},
        {"values/a.xml", start + "<string name='s'>s</string><dimen name='d'>x</dimen>\n</b>"},
        {"values/v.xml", start + "<string name='s'>t</string>\n<string name='s'>u</string>"
                                 "</resources>"},
        {"values/w.xml", start + "<string name='s'>@string/no</string></resources>"}},
       {"l.xml:1: id 'id/1' has an invalid entry name", "a.xml:1: invalid dimen",
        "a.xml:2: " + mismatched,
        "v.xml:2: duplicate value for resource 'string/s' with config ''"}},
      {{{"values/a.xml", start + "<string name='s'>s</string></resources>"},
        {"values/v.xml", start + "<string name='s'>t</string></b>"}},
       {"v.xml:1: " + mismatched}},
  };
  for (const auto& [files, expected] : cases) {
    SCOPED_TRACE(files.back().second);
    TempDir dir;
    for (const auto& [path, text] : files) dir.write("res/" + path, text);
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(table.addPackage(dir.path() / "res", "com.example", 0x7f, options, &errors));
    std::vector<std::string> got;
    for (const Diagnostic& d : errors) {
      got.push_back(d.file.filename().string() + ":" + std::to_string(d.line) + ": " + d.message);
    }
    EXPECT_EQ(got, expected) << errorsOf(errors);
  }
}

// Text that is not UTF-8 fails the whole file, as aapt2 rejects it, rather than reading as some
// other text (#79).
TEST(ResourceTable, RejectsWhatIsNotUtf8) {
  // A lead byte 0xf8-0xff, C0 and F5-F7, overlong, a surrogate, past U+10FFFF.
  const std::vector<std::string> cases = {"\xf8\x80\x80", "\xc0\xa0",     "\xf5\x80\x80\x80",
                                          "\xe0\x80\xa0", "\xed\xa0\x80", "\xf4\x90\x80\x80"};
  TempDir dir;
  int package = 0;
  for (const std::string& bytes : cases) {
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(
        load(table, dir,
             {{"values/v.xml", "<resources><string name='s'>a" + bytes + "b</string></resources>"}},
             "com.p" + std::to_string(package++), 0x7f, &errors));
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].message, "xml parser error: not well-formed (invalid token)");
  }
}

// An attr named in a style item or a declare-styleable keeps a leading * unless a package follows
// it, and is its whole text when nothing follows the ':', with the package before the ':' kept,
// as ParseXmlAttributeName names it: the error names what aapt2 looks for (#84). The golden cases
// see only that each one fails, and an error leaves out the package being loaded, so android:
// shows that the package is kept.
TEST(ResourceTable, AttrNameIsParseXmlAttributeNames) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"<attr name='n' format='integer'/><style name='S'><item name='*n'>3</item></style>",
       "'attr/*n' not found"},
      {"<attr name='n' format='integer'/><style name='S'><item "
       "name='com.example:'>3</item></style>",
       "'attr/com.example:' not found"},
      {"<style name='S'><item name='android:'>3</item></style>", "android:attr/android:"},
      {"<declare-styleable name='S'><attr name='*a' format='color'/></declare-styleable>",
       "invalid entry name '*a'"},
  };
  for (const auto& [body, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + body + "</resources>"}},
                      "com.example", 0x7f, &errors))
        << body;
    ASSERT_EQ(errors.size(), 1u) << body << errorsOf(errors);
    EXPECT_NE(errors[0].message.find(expected), std::string::npos) << errors[0];
  }
}

// The ids of the <enum>s and <flag>s of an <attr> go in after it, as AddResourcesToTable adds a
// resource's children, and not at all if it is not read or its name is not valid, nor is any
// error given of their names then (#156). The golden cases compare only the first error.
TEST(ResourceTable, ChildrenOfAFailedResourceAreLeftOut) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"<attr name='1a'><enum name='2x' value='1'/></attr>", "invalid entry name '1a'"},
      {"<declare-styleable name='s'><attr name='1a'><enum name='2x' value='1'/></attr>"
       "</declare-styleable>",
       "invalid entry name '1a'"},
      {"<declare-styleable name='1s'><attr name='2a' format='string'/></declare-styleable>",
       "invalid entry name '1s'"},
      // More than one child, and grandchildren, all left out (#159).
      {"<attr name='1a'><enum name='2x' value='1'/><enum name='3y' value='2'/></attr>",
       "invalid entry name '1a'"},
      {"<declare-styleable name='1s'><attr name='a'><enum name='2x' value='1'/></attr>"
       "<attr name='3b' format='string'/></declare-styleable>",
       "invalid entry name '1s'"},
      {"<attr name='a'><enum name='2x' value='1'/><enum name='y' value='z'/></attr>",
       "invalid value 'z' for <enum>"},
  };
  for (const auto& [body, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + body + "</resources>"}},
                      "com.example", 0x7f, &errors))
        << body;
    ASSERT_EQ(errors.size(), 1u) << body << errorsOf(errors);
    EXPECT_NE(errors[0].message.find(expected), std::string::npos) << errors[0];
  }
}

// Nor are they added when it is a duplicate, which compile finds, and the children of one that
// fails give no errors, though those of the others do (#159). Every error aapt2 37.0.0 compile
// gives of each, in order, but its "resource previously defined here", and with no package where
// it names the one being loaded, which compile does not know (#161). Some that fail have more
// than one child, all of which are left out.
TEST(ResourceTable, ChildrenOfADuplicateAreLeftOut) {
  const std::vector<std::pair<std::string, std::vector<std::string>>> cases = {
      {"<attr name='e' format='string'/><attr name='e'><enum name='1x' value='1'/></attr>",
       {"duplicate value for resource 'attr/e' with config ''"}},
      // All the children of one that fails, and their own: none of their names is checked.
      {"<attr name='e' format='string'/><attr name='e'><enum name='1x' value='1'/>"
       "<enum name='2y' value='2'/></attr>",
       {"duplicate value for resource 'attr/e' with config ''"}},
      {"<declare-styleable name='s'/><declare-styleable name='s'><attr name='a'>"
       "<enum name='1x' value='1'/></attr><attr name='1b' format='string'/></declare-styleable>",
       {"duplicate value for resource 'styleable/s' with config ''"}},
      // The attr/b of the styleable that fails is not there for the <attr> after it.
      {"<declare-styleable name='s'><attr name='a' format='string'/></declare-styleable>"
       "<declare-styleable name='s'><attr name='b' format='integer'/></declare-styleable>"
       "<attr name='b' format='string'/>",
       {"duplicate value for resource 'styleable/s' with config ''"}},
      // An <attr> of a styleable that fails, and not the styleable: the next <attr> goes in.
      {"<attr name='a' format='integer'/><declare-styleable name='s'><attr name='a'>"
       "<enum name='1x' value='1'/></attr><attr name='2b' format='string'/></declare-styleable>",
       {"duplicate value for resource 'attr/a' with config ''",
        "resource 'attr/2b' has invalid entry name '2b'"}},
      {"<declare-styleable name='s'><attr name='1a' format='string'/>"
       "<attr name='2b' format='string'/></declare-styleable>",
       {"resource 'attr/1a' has invalid entry name '1a'",
        "resource 'attr/2b' has invalid entry name '2b'"}},
      {"<attr name='e'><enum name='1x' value='1'/><enum name='2y' value='2'/></attr>",
       {"resource 'id/1x' has invalid entry name '1x'",
        "resource 'id/2y' has invalid entry name '2y'"}},
      {"<integer name='i'>1</integer><integer name='i'>2</integer><integer name='1j'>3</integer>",
       {"duplicate value for resource 'integer/i' with config ''",
        "resource 'integer/1j' has invalid entry name '1j'"}},
      // A name that is not valid is given with the package written before it, as a duplicate is,
      // unless that is the one being loaded (#161).
      {"<declare-styleable name='s'><attr name='android:1x' format='string'/>"
       "<attr name='com.example:2y' format='string'/><attr name='com.other:3z' format='string'/>"
       "</declare-styleable>",
       {"resource 'android:attr/1x' has invalid entry name '1x'",
        "resource 'attr/2y' has invalid entry name '2y'",
        "resource 'com.other:attr/3z' has invalid entry name '3z'"}},
      {"<declare-styleable name='s'><attr name='com.example:a' format='string'/>"
       "</declare-styleable><declare-styleable name='t'>"
       "<attr name='com.example:a' format='integer'/></declare-styleable>",
       {"duplicate value for resource 'attr/a' with config ''"}},
  };
  for (const auto& [body, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + body + "</resources>"}},
                      "com.example", 0x7f, &errors))
        << body;
    std::vector<std::string> messages;
    for (const Diagnostic& d : errors) messages.push_back(d.message);
    EXPECT_EQ(messages, expected) << body << errorsOf(errors);
  }
}

// The name of a <public>, <java-symbol> or <symbol> is checked as that of a resource with a value,
// where it is written among them, and one that is not valid is not declared (#162). Every error
// aapt2 37.0.0 compile gives of each, in order. aapt2 gives no file or line of those of a symbol
// with no value, which are given where it is written.
TEST(ResourceTable, SymbolNamesAreChecked) {
  const std::vector<std::pair<std::string, std::vector<std::pair<int, std::string>>>> cases = {
      {"<java-symbol type='string' name='1x'/><string name='s'>a</string>",
       {{1, "resource 'string/1x' has invalid entry name '1x'"}}},
      {"<public type='string' name='1x'/>\n<string name='1x'>a</string>",
       {{1, "resource 'string/1x' has invalid entry name '1x'"},
        {2, "resource 'string/1x' has invalid entry name '1x'"}}},
      {"<string name='1s'>a</string>\n<symbol type='string' name='1x'/>\n"
       "<symbol type='string' name='2y'/>",
       {{1, "resource 'string/1s' has invalid entry name '1s'"},
        {2, "resource 'string/1x' has invalid entry name '1x'"},
        {3, "resource 'string/2y' has invalid entry name '2y'"}}},
      // Before its id is looked at.
      {"<public type='string' name='1x' id='0x7f010000'/>"
       "<public type='string' name='1x' id='0x7f010001'/>",
       {{1, "resource 'string/1x' has invalid entry name '1x'"},
        {1, "resource 'string/1x' has invalid entry name '1x'"}}},
      // A <public type="id"> is its id too, which aapt2 adds with it: one error of each, which
      // aapt2 gives on its line.
      {"<public type='id' name='1x'/>", {{1, "resource 'id/1x' has invalid entry name '1x'"}}},
      {"<public type='id' name='1x'/>\n<java-symbol type='id' name='1x'/>",
       {{1, "resource 'id/1x' has invalid entry name '1x'"},
        {2, "resource 'id/1x' has invalid entry name '1x'"}}},
      {"<public type='id' name='1x' id='0x7f010000'/>\n"
       "<public type='id' name='1x' id='0x7f010001'/>",
       {{1, "resource 'id/1x' has invalid entry name '1x'"},
        {2, "resource 'id/1x' has invalid entry name '1x'"}}},
      {"<public type='id' name='1x'/>\n<id name='1x'/>",
       {{1, "resource 'id/1x' has invalid entry name '1x'"},
        {2, "resource 'id/1x' has invalid entry name '1x'"}}},
  };
  for (const auto& [body, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + body + "</resources>"}},
                      "com.example", 0x7f, &errors))
        << body;
    std::vector<std::pair<int, std::string>> got;
    for (const Diagnostic& d : errors) {
      got.emplace_back(d.line, d.message);
      EXPECT_EQ(d.file, dir.path() / "com.example" / "values" / "v.xml") << d;
    }
    EXPECT_EQ(got, expected) << body << errorsOf(errors);
  }
}

// Nor does a name start with '-' or '.' (#336), wherever it is checked. Every error aapt2 37.0.0
// compile gives of each, in order.
TEST(ResourceTable, NamesDoNotStartWithADashOrADot) {
  using Files = std::vector<std::pair<std::string, std::string>>;
  const auto values = [](const std::string& body) {
    return Files{{"values/v.xml", "<resources>" + body + "</resources>"}};
  };
  const std::vector<std::pair<Files, std::vector<std::pair<int, std::string>>>> cases = {
      {values("<string name='-a'>x</string>\n<public type='string' name='.b'/>\n"
              "<item type='id' name='-'/>\n<attr name='.c'><enum name='-d' value='1'/></attr>\n"
              "<java-symbol type='id' name='-e'/>\n<id name='.'/>"),
       {{1, "resource 'string/-a' has invalid entry name '-a'"},
        {2, "resource 'string/.b' has invalid entry name '.b'"},
        {3, "resource 'id/-' has invalid entry name '-'"},
        {4, "resource 'attr/.c' has invalid entry name '.c'"},
        {5, "resource 'id/-e' has invalid entry name '-e'"},
        {6, "resource 'id/.' has invalid entry name '.'"}}},
      {values("<attr name='a'>\n<enum name='-x' value='1'/>\n<enum name='.y' value='2'/></attr>"),
       {{2, "resource 'id/-x' has invalid entry name '-x'"},
        {3, "resource 'id/.y' has invalid entry name '.y'"}}},
      {{{"layout/l.xml", "<a x='@+id/-b'>\n<b x='@+id/.c'/></a>"}},
       {{1, "id 'id/-b' has an invalid entry name"}, {2, "id 'id/.c' has an invalid entry name"}}},
  };
  for (const auto& [files, expected] : cases) {
    SCOPED_TRACE(files[0].second);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, files, "com.example", 0x7f, &errors));
    std::vector<std::pair<int, std::string>> got;
    for (const Diagnostic& d : errors) got.emplace_back(d.line, d.message);
    EXPECT_EQ(got, expected) << errorsOf(errors);
  }
}

// A string too large for an APK is STRING_TOO_LARGE, as aapt2 writes it, and an error that is given
// though the folder loads (#385): where each is, once for a file, those of the XML files first. The
// golden cases have what else aapt2 does it to.
TEST(ResourceTable, StringTooLarge) {
  const std::string most(32767, 'a');
  const std::string more(32768, 'b');
  const std::string message =
      "string too large to encode using UTF-8 written instead as 'STRING_TOO_LARGE': ";
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  errors.push_back({{}, 0, "one before"});
  ASSERT_TRUE(load(
      table, dir,
      {{"values/v.xml",
        "<resources>\n<string name='most'>" + most + "</string>\n<string name='more'>" + more +
            "</string>\n<string name='same'>" + more + "</string>\n<string name='styled'>x<b>" +
            more + "</b></string>\n<bool name='" + more + "'>true</bool></resources>"},
       {"values-ko/v.xml", "<resources><string name='more'>" + more + "</string></resources>"},
       {"xml/a.xml", "<a>\n<b x='" + more + "'/>\n<b x='" + more + "'/></a>"}},
      "com.example", 0x7f, &errors))
      << errorsOf(errors);
  std::vector<std::string> got;
  for (const Diagnostic& d : errors) {
    got.push_back(d.file.parent_path().filename().string() + ":" + std::to_string(d.line) + ": " +
                  d.message);
  }
  EXPECT_EQ(got,
            (std::vector<std::string>{
                ":0: one before",
                "xml:2: " + message + "it has 32768 bytes, more than 32767",
                "values:3: " + message + "it has 32768 bytes, more than 32767",
                "values-ko:1: " + message + "it has 32768 bytes, more than 32767",
                "values:5: " + message + "it has 32769 bytes, more than 32767",
                "values:6: " + message + "the name of the bool has 32768 bytes, more than 32767",
            }));
  const Package& p = table.packages()[0];
  EXPECT_EQ(p.strings[valueOf(table, "com.example:string/most").index()], most);
  EXPECT_EQ(p.strings[valueOf(table, "com.example:string/more").index()], "STRING_TOO_LARGE");
  EXPECT_EQ(p.strings[valueOf(table, "com.example:string/same").index()], "STRING_TOO_LARGE");
  const StyledString& styled = p.styledStrings[valueOf(table, "com.example:string/styled").index()];
  EXPECT_EQ(styled.text, "STRING_TOO_LARGE");
  ASSERT_EQ(styled.spans.size(), 1u);
  EXPECT_EQ(styled.spans[0].name, "b");
  EXPECT_EQ(styled.spans[0].firstChar, 1u);
  EXPECT_EQ(styled.spans[0].lastChar, 32768u);
  EXPECT_TRUE(table.find("com.example:bool/STRING_TOO_LARGE"));
  EXPECT_FALSE(table.find("com.example:bool/" + more));
}

// All after the first NUL of a string is NUL, as in the APK aapt2 makes, a byte for each the text
// has there: 6 for U+1F600. The spans stay (#396). The golden cases have where else one can be.
TEST(ResourceTable, StringWithNul) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(
      load(table, dir,
           {{"values/v.xml",
             "<resources><string name='s'>\xf0\x9f\x98\x80x\\u0000y\xf0\x9f\x98\x80</string>"
             "<string name='styled'>a\\u0000\xea\xb0\x80<b>c</b></string></resources>"}}));
  const Package& p = table.packages()[0];
  EXPECT_EQ(p.strings[valueOf(table, "com.example:string/s").index()],
            "\xf0\x9f\x98\x80x" + std::string(8, '\0'));
  const StyledString& styled = p.styledStrings[valueOf(table, "com.example:string/styled").index()];
  EXPECT_EQ(styled.text, "a" + std::string(5, '\0'));
  ASSERT_EQ(styled.spans.size(), 1u);
  EXPECT_EQ(styled.spans[0].firstChar, 3u);
  EXPECT_EQ(styled.spans[0].lastChar, 3u);
}

// With a folder that fails it is given where aapt2 link has come to it: of an XML file that links,
// among the errors of the others, but not of one that does not, nor of the table, which link writes
// last. Without `errors` a folder with one loads all the same (#385).
TEST(ResourceTable, StringTooLargeAmongErrors) {
  const std::string more(32768, 'b');
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(
      load(table, dir,
           {{"values/v.xml", "<resources><string name='s'>" + more + "</string></resources>"},
            {"xml/a.xml", "<a x='" + more + "'/>"},
            {"xml/b.xml", "<a x='" + more + "' y='@string/no'/>"},
            {"xml/c.xml", "<a x='" + more + "'/>"}},
           "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 3u) << errorsOf(errors);
  EXPECT_EQ(errors[0].file.filename(), "a.xml");
  EXPECT_EQ(errors[0].message.rfind("string too large", 0), 0u) << errors[0];
  EXPECT_EQ(errors[1].file.filename(), "b.xml");
  EXPECT_EQ(errors[1].message, "resource string/no not found");
  EXPECT_EQ(errors[2].file.filename(), "c.xml");
  EXPECT_EQ(errors[2].message.rfind("string too large", 0), 0u) << errors[2];
  EXPECT_TRUE(
      load(table, dir,
           {{"values/v.xml", "<resources><string name='s'>" + more + "</string></resources>"}},
           "com.other"));
}

// The name of @+id/-a in a values file is an error that fails nothing: the text is then no
// reference, which fails only where text cannot be. It is given with any error that fails the
// folder, of compile or of link (#339). Every error aapt2 37.0.0 gives of each, in order, but for
// those that only say what failed.
TEST(ResourceTable, InvalidNameOfANewIdInAValuesFile) {
  const LoadOptions options{{{"com.example.off", false}}};
  const auto values = [](const std::string& body) {
    return "<resources xmlns:android='http://schemas.android.com/apk/res/android'>" + body +
           "</resources>";
  };
  const auto named = [](const std::string& where, const std::string& name,
                        const std::string& entry) {
    return where + ": resource '" + name + "' has invalid entry name '" + entry + "'";
  };
  struct Case {
    std::vector<std::pair<std::string, std::string>> files;
    std::vector<std::string> errors;
  };
  const std::vector<Case> cases = {
      // Each kind of value.
      {{{"values/v.xml",
         values("<string name='s'>@+id/-a</string>\n<dimen name='d'>@+id/-b</dimen>\n"
                "<item type='id' name='i'>@+id/-c</item>\n<integer-array name='n'>\n"
                "<item>@+id/-d</item></integer-array>\n<plurals name='p'>\n"
                "<item quantity='one'>@+id/-e</item></plurals>\n<style name='S'>\n"
                "<item name='a'>@+id/-f</item></style>\n"
                "<item type='layout' name='l'>@+id/-g</item>")}},
       {named("v.xml:1", "id/-a", "-a"), named("v.xml:2", "id/-b", "-b"), "v.xml:2: invalid dimen",
        named("v.xml:3", "id/-c", "-c"),
        "v.xml:3: <item> inner element must either be a resource reference or empty",
        named("v.xml:5", "id/-d", "-d"), "v.xml:5: could not parse array item",
        named("v.xml:7", "id/-e", "-e"), named("v.xml:9", "id/-f", "-f"),
        named("v.xml:10", "id/-g", "-g"),
        "v.xml:10: invalid value for type 'layout'. Expected a reference"}},
      // A package and a type of its own, in the type or the name.
      {{{"values/v.xml",
         values("<string name='r'>@+foo:id/-a</string>\n<string name='s'>@+id.x/-a</string>\n"
                "<string name='t'>@+id/string/com.example:-a</string>\n"
                "<string name='u'>@+com.example:id/-a</string>\n<dimen name='d'>x</dimen>")}},
       {named("v.xml:1", "foo:id/-a", "-a"), named("v.xml:2", "id.x/-a", "-a"),
        named("v.xml:3", "string/com.example:id/-a", "-a"), named("v.xml:4", "id/-a", "-a"),
        "v.xml:5: invalid dimen"}},
      // Among the errors of the table of the file.
      {{{"values/v.xml",
         values("<string name='s'>s</string>\n<string name='s'>@+id/-a</string>\n"
                "<string name='-t'>@+id/-b</string>\n<public type='id' name='-c'/>\n"
                "<string name='u'>@+id/-d</string>")}},
       {named("v.xml:2", "id/-a", "-a"),
        "v.xml:2: duplicate value for resource 'string/s' with config ''",
        named("v.xml:3", "id/-b", "-b"), named("v.xml:3", "string/-t", "-t"),
        named("v.xml:4", "id/-c", "-c"), named("v.xml:5", "id/-d", "-d")}},
      // Of a flag that is off, of another product, and before and after a flag with no value.
      {{{"values/v.xml",
         values("<string name='s' android:featureFlag='com.example.off'>@+id/-a</string>\n"
                "<dimen name='d' android:featureFlag='com.example.off'>@+id/-b</dimen>\n"
                "<string name='t' product='tablet'>@+id/-c</string>\n<array name='x'>\n"
                "<item android:featureFlag='com.example.no'>@+id/-d</item></array>\n"
                "<string name='u' android:featureFlag='com.example.no'>@+id/-e</string>")}},
       {named("v.xml:1", "id/-a", "-a"), named("v.xml:2", "id/-b", "-b"), "v.xml:2: invalid dimen",
        named("v.xml:3", "id/-c", "-c"), named("v.xml:5", "id/-d", "-d"),
        "v.xml:5: Resource flag value undefined: 'com.example.no'",
        "v.xml:6: Resource flag value undefined: 'com.example.no'"}},
      // Of other files, the XML file of which has an id that does fail it.
      {{{"layout/l.xml", "<a x='@+id/-b'/>"},
        {"values/a.xml", values("<dimen name='d'>x</dimen>")},
        {"values/v.xml", values("<string name='s'>@+id/-a</string>")},
        {"values/w.xml", values("<dimen name='e'>x</dimen>")}},
       {"l.xml:1: id 'id/-b' has an invalid entry name", "a.xml:1: invalid dimen",
        named("v.xml:1", "id/-a", "-a"), "w.xml:1: invalid dimen"}},
      // With the errors of link: of values, of XML files, of merging, and of products.
      {{{"values/a.xml", values("<string name='r'>@string/no</string>")},
        {"values/v.xml",
         values("<string name='s'>@+id/-a</string>\n<string name='t'>@string/no</string>")}},
       {named("v.xml:1", "id/-a", "-a"), "a.xml:1: resource string/no not found",
        "v.xml:2: resource string/no not found"}},
      {{{"layout/l.xml", "<a x='@string/no'/>"},
        {"values/v.xml", values("<string name='s'>@+id/-a</string>")}},
       {named("v.xml:1", "id/-a", "-a"), "l.xml:1: resource string/no not found"}},
      {{{"values/a.xml", values("<string name='s'>@+id/-a</string>")},
        {"values/v.xml", values("<string name='s'>@+id/-b</string>")}},
       {named("a.xml:1", "id/-a", "-a"), named("v.xml:1", "id/-b", "-b"),
        "v.xml:1: resource 'string/s' has a conflicting value for configuration ()"}},
      {{{"values/v.xml", values("<string name='s' product='tablet'>@+id/-a</string>")}},
       {named("v.xml:1", "id/-a", "-a"),
        "v.xml:1: no default product defined for resource string/s"}},
      // Alone, in text: no error at all.
      {{{"values/v.xml",
         values("<string name='s'>@+id/-a</string><string name='t'>@+foo:id/-a</string>"
                "<string name='u' android:featureFlag='com.example.off'>@+id/-a</string>"
                "<string name='s' product='tablet'>@+id/-b</string>")}},
       {}},
  };
  for (const auto& [files, expected] : cases) {
    SCOPED_TRACE(files.back().second);
    TempDir dir;
    for (const auto& [path, text] : files) dir.write("res/" + path, text);
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_EQ(table.addPackage(dir.path() / "res", "com.example", 0x7f, options, &errors),
              expected.empty());
    std::vector<std::string> got;
    for (const Diagnostic& d : errors) {
      got.push_back(d.file.filename().string() + ":" + std::to_string(d.line) + ": " + d.message);
    }
    EXPECT_EQ(got, expected) << errorsOf(errors);
    EXPECT_FALSE(table.find("com.example:id/-a"));
  }
}

// Those of `codePoints` that no name can have after `before`: the names that fail of an id for
// each.
std::vector<uint32_t> refusedAfter(const std::string& before,
                                   const std::vector<uint32_t>& codePoints) {
  std::string text = "<resources>";  // of the first id, on line 2
  for (uint32_t c : codePoints) {
    text += "\n<item type='id' name='" + before;
    if (c < 0x800) {
      text += static_cast<char>(0xc0 | c >> 6);
    } else {
      if (c < 0x10000) {
        text += static_cast<char>(0xe0 | c >> 12);
      } else {
        text += static_cast<char>(0xf0 | c >> 18);
        text += static_cast<char>(0x80 | (c >> 12 & 0x3f));
      }
      text += static_cast<char>(0x80 | (c >> 6 & 0x3f));
    }
    text += static_cast<char>(0x80 | (c & 0x3f));
    text += "'/>";
  }
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  load(table, dir, {{"values/v.xml", text + "</resources>"}}, "com.example", 0x7f, &errors);
  std::vector<uint32_t> refused;
  for (const Diagnostic& d : errors) {
    EXPECT_NE(d.message.find("' has invalid entry name '"), std::string::npos) << d;
    if (d.line < 2 || static_cast<size_t>(d.line) - 2 >= codePoints.size()) {
      ADD_FAILURE() << d;
      break;
    }
    refused.push_back(codePoints[static_cast<size_t>(d.line) - 2]);
  }
  return refused;
}

// The characters past ASCII a name can start with, and have after that (#338), at the ends of
// ranges of aapt2's table and next to them. Each is as aapt2 37.0.0 has it.
TEST(ResourceTable, NamesHaveTheCharactersAapt2Takes) {
  struct Character {
    uint32_t codePoint;
    bool first;
    bool after;
  };
  const std::vector<Character> characters = {
      {0x80, false, false},    {0xa9, false, false},    {0xaa, true, true},
      {0xab, false, false},    {0xb2, false, false},    {0xb5, true, true},
      {0xb6, false, false},    {0xb7, false, true},     {0xb8, false, false},
      {0xba, true, true},      {0xbd, false, false},    {0xbf, false, false},
      {0xc0, true, true},      {0xd6, true, true},      {0xd7, false, false},
      {0xd8, true, true},      {0xf6, true, true},      {0xf7, false, false},
      {0xf8, true, true},      {0x2c1, true, true},     {0x2c2, false, false},
      {0x2ff, false, false},   {0x300, false, true},    {0x36f, false, true},
      {0x370, true, true},     {0x374, true, true},     {0x375, false, false},
      {0x65f, false, true},    {0x663, false, true},    {0x20ac, false, false},
      {0x2177, true, true},    {0x4dff, false, false},  {0x4e00, true, true},
      {0xabff, false, false},  {0xac00, true, true},    {0xd7a3, true, true},
      {0xd7a4, false, false},  {0xffd9, false, false},  {0xffda, true, true},
      {0xffdc, true, true},    {0xffdd, false, false},  {0xfffd, false, false},
      {0x10000, false, false}, {0x1d400, false, false}, {0x20000, false, false},
      {0x10ffff, false, false}};
  std::vector<uint32_t> codePoints;
  std::vector<uint32_t> notFirst;
  std::vector<uint32_t> notAfter;
  for (const Character& c : characters) {
    codePoints.push_back(c.codePoint);
    if (!c.first) notFirst.push_back(c.codePoint);
    if (!c.after) notAfter.push_back(c.codePoint);
  }
  EXPECT_EQ(refusedAfter("", codePoints), notFirst);
  EXPECT_EQ(refusedAfter("a", codePoints), notAfter);
}

struct XidRange {
  uint32_t first;
  uint32_t last;
};

#include "core/XidTables.inc"

// And every other up to U+FFFF is as the table says, both ends of each range too.
TEST(ResourceTable, NamesHaveTheCharactersOfTheTable) {
  std::vector<bool> first(0x10000);
  std::vector<bool> after(0x10000);
  for (const XidRange& r : kXidStart) {
    for (uint32_t c = r.first; c <= r.last; c++) first[c] = after[c] = true;
  }
  for (const XidRange& r : kXidContinueOnly) {
    for (uint32_t c = r.first; c <= r.last; c++) after[c] = true;
  }
  std::vector<uint32_t> codePoints;
  std::vector<uint32_t> notFirst;
  std::vector<uint32_t> notAfter;
  for (uint32_t c = 0x80; c < 0xfffe; c++) {  // U+FFFE and U+FFFF are not XML's
    if (c >= 0xd800 && c < 0xe000) continue;
    codePoints.push_back(c);
    if (!first[c]) notFirst.push_back(c);
    if (!after[c]) notAfter.push_back(c);
  }
  // Not EXPECT_EQ, which prints them all.
  EXPECT_TRUE(refusedAfter("", codePoints) == notFirst);
  EXPECT_TRUE(refusedAfter("a", codePoints) == notAfter);
}

// The elements that ResourceTable.h says are not read yet fail the load, each where it starts, in a
// folder with qualifiers too, and what is around them does not. aapt2 37.0.0 takes them all, and so
// the golden cases cannot have them.
TEST(ResourceTable, ElementsNotReadYetAreErrors) {
  const std::string body =
      "<resources><string name='s'>x</string>\n"
      "<overlayable name='O'>\n<policy type='public'>\n"
      "<item type='string' name='s'/></policy></overlayable>\n"
      "<skip/>\n"
      "<add-resource type='string' name='s'/>\n"
      "<configVarying name='c'>1</configVarying>\n"
      "<skip/>\n"
      "<item type='configVarying' name='d'>1</item>\n"
      "<string name='t'>x</string></resources>";
  const std::vector<std::pair<int, std::string>> expected = {
      {2, "<overlayable> is not supported yet"},
      {6, "<add-resource> is not supported yet"},
      {7, "<configVarying> is not supported yet"},
      {9, "<configVarying> is not supported yet"},
  };
  for (const char* folder : {"values", "values-land"}) {
    SCOPED_TRACE(folder);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(
        load(table, dir, {{std::string(folder) + "/v.xml", body}}, "com.example", 0x7f, &errors));
    std::vector<std::pair<int, std::string>> got;
    for (const Diagnostic& d : errors) {
      got.emplace_back(d.line, d.message);
      EXPECT_EQ(d.file, dir.path() / "com.example" / folder / "v.xml") << d;
    }
    EXPECT_EQ(got, expected) << errorsOf(errors);
  }
}

// aapt2 37.0.0 runs out of stack on the first two, and takes the last in compile but fails later.
TEST(ResourceTable, MacrosNotReadAreErrors) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"<macro name='m'>@macro/m</macro><string name='s'>@macro/m</string>",
       "macro/m refers to itself"},
      {"<macro name='m'>@macro/n</macro><macro name='n'>@macro/m</macro><attr name='a'/>"
       "<style name='S'><item name='a'>@macro/m</item></style>",
       "macro/m refers to itself"},
      {"<macro name='m' product='tablet'>x</macro>", "<macro> with a product is not supported yet"},
  };
  for (const auto& [body, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>" + body + "</resources>"}},
                      "com.example", 0x7f, &errors))
        << body;
    ASSERT_EQ(errors.size(), 1u) << body << errorsOf(errors);
    EXPECT_EQ(errors[0].message, expected);
    EXPECT_EQ(errors[0].line, 1);
  }
}

// A file aapt2 fails with "invalid file path 'res/...'" fails with what is wrong with its path,
// on the file. Aapt2Table.CasesLikeAapt2 compares only aapt2's words, "invalid file path".
TEST(ResourceTable, InvalidFilePathSaysWhy) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"foo/x.png", "invalid file path: no resource type 'foo'"},
      {"Raw/x.txt", "invalid file path: no resource type 'Raw'"},
      {"values/a.txt", "invalid file path: not an .xml file in values"},
  };
  for (const auto& [path, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{path, "x"}}, "com.example", 0x7f, &errors)) << path;
    ASSERT_EQ(errors.size(), 1u) << path << errorsOf(errors);
    EXPECT_EQ(errors[0].message, expected);
    EXPECT_EQ(errors[0].file, dir.path() / "com.example" / std::filesystem::u8path(path));
    EXPECT_EQ(errors[0].line, 0);
  }
}

// Keeps everyone from listing `dir` while it lives, and lets them again after: by an ACL on
// Windows, where permissions() only sets the read-only flag, and by its mode elsewhere.
class Unlistable {
 public:
  explicit Unlistable(std::filesystem::path dir) : dir_(std::move(dir)) {
#ifdef _WIN32
    icacls("/deny *S-1-1-0:(RX)");  // S-1-1-0 is Everyone
#else
    std::filesystem::permissions(dir_, std::filesystem::perms::none);
#endif
  }
  ~Unlistable() {
#ifdef _WIN32
    icacls("/remove:d *S-1-1-0");
#else
    std::error_code ec;
    std::filesystem::permissions(dir_, std::filesystem::perms::owner_all, ec);
#endif
  }
  // Whether it took: a user who may list any folder, as root, still lists this one.
  bool works() const {
    std::error_code ec;
    std::filesystem::directory_iterator(dir_, ec);
    return static_cast<bool>(ec);
  }

 private:
#ifdef _WIN32
  void icacls(const std::string& args) const {
    std::system(("icacls \"" + dir_.string() + "\" " + args + " >nul").c_str());
  }
#endif
  std::filesystem::path dir_;
};

// A folder of res/ that cannot be opened fails the load, rather than leaving its values out as
// aapt2 37.0.0 on Windows does without a word (#85).
TEST(ResourceTable, FolderThatCannotBeOpenedFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  for (const char* folder : {"values", "values-fr"}) {
    std::filesystem::create_directories(res / folder);
    std::ofstream(res / folder / "v.xml") << "<resources><string name='s'>x</string></resources>";
  }
  const Unlistable fr(res / "values-fr");  // after the TempDir, so that it goes first
  if (!fr.works()) GTEST_SKIP() << "this user may list a folder that denies it";
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "failed to open directory");
  EXPECT_EQ(errors[0].file.filename(), "values-fr");
}

// Makes `link` a link to the folder `target`: a junction on Windows, which needs no privilege as
// a symbolic link does there, and a symbolic link elsewhere.
bool linkFolder(const std::filesystem::path& link, const std::filesystem::path& target) {
#ifdef _WIN32
  const std::string mklink = "mklink /J \"" + link.string() + "\" \"" + target.string() + "\" >nul";
  return std::system(mklink.c_str()) == 0;
#else
  std::error_code ec;
  std::filesystem::create_directory_symlink(target, link, ec);
  return !ec;
#endif
}

// So does a link to a folder that cannot be opened, whose kind cannot be told on Windows, and
// which fails to open elsewhere.
TEST(ResourceTable, FolderLinkThatCannotBeOpenedFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  const std::filesystem::path target = dir.path() / "fr";
  std::filesystem::create_directories(res / "values");
  std::filesystem::create_directories(target);
  std::ofstream(res / "values" / "v.xml") << "<resources><string name='s'>x</string></resources>";
  std::ofstream(target / "v.xml") << "<resources><string name='s'>y</string></resources>";
  ASSERT_TRUE(linkFolder(res / "values-fr", target));
  const Unlistable fr(target);
  if (!fr.works()) GTEST_SKIP() << "this user may list a folder that denies it";
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "failed to open directory");
  EXPECT_EQ(errors[0].file.filename(), "values-fr");
}

// But a link to nothing is left out, as aapt2 leaves it: nothing is behind it to lack.
TEST(ResourceTable, FolderLinkToNothingIsLeftOut) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  const std::filesystem::path target = dir.path() / "fr";
  std::filesystem::create_directories(res / "values");
  std::filesystem::create_directories(target);
  std::ofstream(res / "values" / "v.xml") << "<resources><string name='s'>x</string></resources>";
  ASSERT_TRUE(linkFolder(res / "values-fr", target));
  std::filesystem::remove(target);
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_TRUE(table.addPackage(res, "com.example", 0x7f, &errors)) << errorsOf(errors);
  EXPECT_TRUE(table.find("com.example:string/s"));
}

// Loads `res` and expects it to fail on res/raw/data.bin alone, which cannot be opened (#86).
void expectDataBinFails(const std::filesystem::path& res) {
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "failed to open file");
  EXPECT_EQ(errors[0].file.filename(), "data.bin");
}

// In a type folder, though, a link to a file that is not there fails the load, as aapt2 fails to
// open it, rather than leaving raw/data.bin out (#86). Windows lets only a privileged user make
// the link.
TEST(ResourceTable, FileLinkToNothingFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  std::filesystem::create_directories(res / "raw");
  std::ofstream(res / "raw" / "ok.bin") << "ok";
  std::error_code ec;
  std::filesystem::create_symlink(dir.path() / "gone.bin", res / "raw" / "data.bin", ec);
  if (ec) GTEST_SKIP() << "cannot make a symbolic link: " << ec.message();
  expectDataBinFails(res);
}

// So does a link there to a folder that is not there, which cannot be told from a link to a file
// elsewhere than Windows. aapt2 on Windows leaves it out, taking it by its attributes for a folder,
// which hydroid does not, so that a load never quietly lacks what such a name meant to bring.
TEST(ResourceTable, FolderLinkToNothingInATypeFolderFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  const std::filesystem::path target = dir.path() / "gone";
  std::filesystem::create_directories(res / "raw" / "sub");  // a folder is still left out
  std::filesystem::create_directories(target);
  ASSERT_TRUE(linkFolder(res / "raw" / "data.bin", target));
  std::filesystem::remove(target);
  expectDataBinFails(res);
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)  // whose mkfifo makes a file
// A pipe is not opened, which would wait until something wrote to it.
TEST(ResourceTable, PipeFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  std::filesystem::create_directories(res / "raw");
  ASSERT_EQ(mkfifo((res / "raw" / "data.bin").c_str(), 0600), 0);
  expectDataBinFails(res);
}
#endif

#ifdef _WIN32
// A file that opens but cannot be read, as another holds a lock on its bytes, fails the load
// rather than being taken for an empty file.
TEST(ResourceTable, FileThatCannotBeReadFails) {
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  const std::filesystem::path file = res / "raw" / "data.bin";
  std::filesystem::create_directories(file.parent_path());
  std::ofstream(file) << "data";
  struct Locked {
    HANDLE handle;
    OVERLAPPED at{};
    ~Locked() {
      UnlockFileEx(handle, 0, 1, 0, &at);
      CloseHandle(handle);
    }
  };
  const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, 0, nullptr);
  ASSERT_NE(handle, INVALID_HANDLE_VALUE);
  Locked locked{handle};  // after the TempDir, so that it goes first
  ASSERT_TRUE(
      LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &locked.at));
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "failed to read file");
  EXPECT_EQ(errors[0].file.filename(), "data.bin");
}
#endif

#ifdef __linux__
// So does one on Linux, here a link to /proc/self/mem: a regular file that opens, whose byte 0,
// unmapped, cannot be read. Through an ifstream, libstdc++ threw out of addPackage on it.
TEST(ResourceTable, FileThatCannotBeReadFailsOnLinux) {
  {
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> mem(std::fopen("/proc/self/mem", "rb"),
                                                        std::fclose);
    char byte;
    if (!mem || std::fread(&byte, 1, 1, mem.get()) != 0 || !std::ferror(mem.get())) {
      GTEST_SKIP() << "/proc/self/mem does not fail to read here";
    }
  }
  TempDir dir;
  const std::filesystem::path res = dir.path() / "res";
  std::filesystem::create_directories(res / "raw");
  std::filesystem::create_symlink("/proc/self/mem", res / "raw" / "data.bin");
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "failed to read file");
  EXPECT_EQ(errors[0].file.filename(), "data.bin");
}
#endif

// A '.' in the name of a file that is compiled fails the load with aapt2's message, one for each
// such file, while a file that is copied as it is may have one (#121).
TEST(ResourceTable, DotInTheNameOfACompiledFileFails) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/a.b.xml", "<resources/>"},
                     {"layout/a.b.xml", "<a/>"},
                     {"drawable/n.b.9.png", "x"},
                     {"drawable/a.b.jpg", "x"},
                     {"raw/a.b.txt", "x"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 3u) << errorsOf(errors);
  for (const Diagnostic& e : errors) {
    EXPECT_EQ(e.message, "file name cannot contain '.' other than for specifying the extension");
  }
  EXPECT_EQ(errors[0].file.filename(), "n.b.9.png");
  EXPECT_EQ(errors[1].file.filename(), "a.b.xml");
  EXPECT_EQ(errors[2].file.filename(), "a.b.xml");
}

// Two files that aapt2 compiles to one name, as a folder that ends in '-' and the folder without
// it give, fail the load, on the second of them by folder/name (#122).
TEST(ResourceTable, FilesOfOneCompiledNameFail) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values-/a.xml", "<resources><string name='s'>s</string></resources>"},
                     {"values/a.xml", "<resources><string name='t'>t</string></resources>"},
                     {"raw-/x.txt", "x"},
                     {"raw/x.txt", "y"},
                     {"raw/y.txt", "y"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 2u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message,
            "Duplicate entries in archive: compiles to raw_x.txt.flat, as raw-/x.txt does");
  EXPECT_EQ(errors[1].message,
            "Duplicate entries in archive: compiles to values_a.arsc.flat, as values-/a.xml does");
}

// aapt2 compiles both files of one compiled name, and link, which fails on them, only runs if
// compile gave no error (#158): compile's errors, of the second file too, come alone, and the one
// of the name comes before any other of link.
TEST(ResourceTable, FilesOfOneCompiledNameFailAtLink) {
  const std::string s = "<resources><string name='s'>s</string></resources>";
  const std::string duplicate =
      "Duplicate entries in archive: compiles to values_a.arsc.flat, as values-/a.xml does";
  using Files = std::vector<std::pair<std::string, std::string>>;
  const std::vector<std::pair<Files, std::vector<std::string>>> cases = {
      {{{"values-/a.xml", s},
        {"values/a.xml", s},
        {"values/b.xml",
         "<resources><string name='q'>1</string><string name='q'>2</string></resources>"}},
       {"duplicate value for resource 'string/q' with config ''"}},
      {{{"values-/a.xml", s},
        {"values/a.xml", "<resources><attr name='a' format='colour'/></resources>"}},
       {"invalid attribute format 'colour'"}},
      {{{"layout-/l.xml", "<a/>"}, {"layout/l.xml", "<a"}}, {"xml parser error"}},
      // Not the value that the two files of one name give, nor a reference that is not found, nor
      // a symbol of no value.
      {{{"values-/a.xml", "<resources><string name='s'>@string/missing</string></resources>"},
        {"values/a.xml",
         "<resources><string name='s'>t</string><public type='string' name='nope'/></resources>"}},
       {duplicate}},
  };
  for (const auto& [files, expected] : cases) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, files, "com.example", 0x7f, &errors)) << files.back().second;
    ASSERT_EQ(errors.size(), expected.size()) << files.back().second << errorsOf(errors);
    for (size_t i = 0; i < expected.size(); i++) {
      EXPECT_EQ(errors[i].message.substr(0, expected[i].size()), expected[i]) << errors[i];
    }
  }
}

// A folder of no configuration and an @+id/ of no valid name fail with aapt2's words, then what
// hydroid adds (#149). aapt2 names the qualifiers, all that follows the first '-', and the id as
// written, its package too, which hydroid leaves out where it is the one being loaded, as the
// golden cases take it out of aapt2's words (#172). CasesLikeAapt2 sees only that hydroid's words
// take in aapt2's, not the folder name after them.
TEST(ResourceTable, BadFolderAndIdNamesSayWhatAapt2Says) {
  using Files = std::vector<std::pair<std::string, std::string>>;
  const std::vector<std::pair<Files, std::string>> cases = {
      {{{"raw-land-hdpi-port/x.txt", "x"}},
       "invalid configuration 'land-hdpi-port' in folder name 'raw-land-hdpi-port'"},
      {{{"values-foo-bar/v.xml", "<resources/>"}},
       "invalid configuration 'foo-bar' in folder name 'values-foo-bar'"},
      {{{"layout/l.xml",
         "<a xmlns:android='http://schemas.android.com/apk/res/android' "
         "android:id='@+id/1bad'/>"}},
       "id 'id/1bad' has an invalid entry name"},
      {{{"layout/l.xml",
         "<a xmlns:android='http://schemas.android.com/apk/res/android' "
         "android:id='@+com.foo:id/1bad'/>"}},
       "id 'com.foo:id/1bad' has an invalid entry name"},
      {{{"layout/l.xml",
         "<a xmlns:android='http://schemas.android.com/apk/res/android' "
         "android:id='@+com.example:id/1bad'/>"}},
       "id 'id/1bad' has an invalid entry name"},
      {{{"layout/l.xml",
         "<a xmlns:android='http://schemas.android.com/apk/res/android' "
         "android:id='@+android:id/1bad'/>"}},
       "id 'android:id/1bad' has an invalid entry name"},
  };
  for (const auto& [files, message] : cases) {
    SCOPED_TRACE(message);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, files, "com.example", 0x7f, &errors));
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
  }
}

// An id @+pkg:id/ makes in an XML file is the package's own when pkg is its name, fails the load
// in another package, and is left out in android, which aapt2 only warns of (#83).
TEST(ResourceTable, IdOfAnotherPackageInAnXmlFile) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(load(table, dir,
                   {{"layout/l.xml",
                     "<a xmlns:android='http://schemas.android.com/apk/res/android' "
                     "android:id='@+com.example:id/own' x='@+android:id/text1'/>"}}));
  EXPECT_TRUE(table.find("com.example:id/own"));
  EXPECT_FALSE(table.find("com.example:id/text1"));

  // @+id/b before @+app:id/b, which is another id; an error for each id of another package, not
  // for each file that makes it, from the first that does, in the order of their packages, as
  // bytes ('A' before 'a'), then of their names.
  TempDir other;
  ResourceTable failed;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(
      load(failed, other,
           {{"layout/l.xml", "<a\n x='@+id/b' y='@+app:id/b' z='@+app:id/a' w='@+Ab:id/b'/>"},
            {"layout/m.xml", "<a y='@+app:id/b'/>"}},
           "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 3u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "defined resource 'Ab:id/b' for external package 'Ab'");
  EXPECT_EQ(errors[1].message, "defined resource 'app:id/a' for external package 'app'");
  EXPECT_EQ(errors[2].message, "defined resource 'app:id/b' for external package 'app'");
  EXPECT_EQ(errors[2].file.filename(), "l.xml");
  EXPECT_EQ(errors[2].line, 1);
}

// An id @+pkg:id/ makes in a values file is the package's own when pkg, as written, is its name.
// In another package it is left out with no error of its own, unlike one an XML file makes, and
// the reference to it then fails (#131).
TEST(ResourceTable, IdOfAPackageInAValuesFile) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='s'>@+com.example:id/own</string>"
                     "<string-array name='a'><item>@+com.example:id/in_array</item></string-array>"
                     "</resources>"}}));
  EXPECT_TRUE(table.find("com.example:id/own"));
  EXPECT_TRUE(table.find("com.example:id/in_array"));

  TempDir other;
  ResourceTable failed;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(
      load(failed, other,
           {{"values/v.xml", "<resources><string name='s'>@+app:id/v</string></resources>"}},
           "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "resource app:id/v not found: no package 'app' is loaded");

  // x of xmlns:x names the package itself in the reference, but not in the id it makes.
  TempDir prefix;
  ResourceTable prefixed;
  errors.clear();
  EXPECT_FALSE(load(prefixed, prefix,
                    {{"values/v.xml",
                      "<resources xmlns:x='http://schemas.android.com/apk/res/com.example'>"
                      "<string name='s'>@+x:id/v</string></resources>"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "resource id/v not found");
}

// A reference of a type aapt2 has and no ResType stands for, as macro, or of ^attr-private, which
// only the framework has, names nothing, though an
// anim, the ResType a ResName holds by default, has the name, in the package itself or in another
// (#142), in a value, a style item and an attribute of an XML file. aapt2 says so of a macro in
// its own words, also in a package not loaded. The golden cases load no other package, have no
// anim of the name and do not compare errors.
TEST(ResourceTable, ReferenceOfATypeWithNoResTypeIsNotFound) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir, {{"anim/a.xml", "<set/>"}}, "com.lib", 0x7e, &errors))
      << errorsOf(errors);
  const std::pair<const char*, const char*> cases[] = {
      {"@macro/a", "failed to find definition for macro/a"},
      {"@configVarying/a", "resource configVarying/a not found"},
      {"@^attr-private/a", "resource ^attr-private/a not found"},
      {"@com.lib:macro/a", "failed to find definition for com.lib:macro/a"},
      {"@*com.lib:configVarying/a", "resource com.lib:configVarying/a not found"},
      {"@com.lib:^attr-private/a", "resource com.lib:^attr-private/a not found"},
      {"@com.none:macro/a", "failed to find definition for com.none:macro/a"},
      {"@com.none:configVarying/a",
       "resource com.none:configVarying/a not found: no package 'com.none' is loaded"},
  };
  for (const auto& [written, expected] : cases) {
    const std::string ref = written;
    const std::string values = "<resources><attr name='t' format='string'/>";
    for (const auto& [v, layout] : std::vector<std::pair<std::string, std::string>>{
             {values + "<string name='s'>" + ref + "</string></resources>", "<a/>"},
             {values + "<style name='S'><item name='t'>" + ref + "</item></style></resources>",
              "<a/>"},
             {values + "</resources>", "<a x='" + ref + "'/>"}}) {
      errors.clear();
      EXPECT_FALSE(load(table, dir,
                        {{"anim/a.xml", "<set/>"}, {"values/v.xml", v}, {"layout/l.xml", layout}},
                        "com.example", 0x7f, &errors))
          << v << layout;
      ASSERT_EQ(errors.size(), 1u) << v << layout << errorsOf(errors);
      EXPECT_EQ(errors[0].message, expected) << v << layout;
    }
  }
  EXPECT_FALSE(table.find("com.lib:macro/a"));
  EXPECT_FALSE(table.find("@configVarying/a", "com.lib"));
  EXPECT_TRUE(table.find("@anim/a", "com.lib"));
}

// A type with a name of its own, as string.x, is read in a reference, which finds nothing: the
// golden cases "ref-named-type-..." have what aapt2 says. What makes a resource of one, or declares
// it, aapt2 takes, and hydroid does not read yet: an error, and not text or nothing at all (#293).
TEST(ResourceTable, TypeWithANameOfItsOwnIsNotReadYet) {
  const std::string newId = "@+id.x/ is not supported yet";
  const std::vector<std::tuple<std::string, std::string, std::string>> cases = {
      {"<item type='string.x' name='r'>@null</item>", "", "unknown resource type 'string.x'"},
      {"<item type='id.x' name='r'/>", "", "unknown resource type 'id.x'"},
      {"<string.x name='r'>@null</string.x>", "", "unknown resource type 'string.x'"},
      {"<public type='string.x' name='r'/>", "", "invalid resource type 'string.x' in <public>"},
      {"<java-symbol type='string.x' name='r'/>", "",
       "invalid resource type 'string.x' in <java-symbol>"},
      {"<public-group type='string.x' first-id='0x7f010000'/>", "",
       "invalid resource type 'string.x' in <public-group>"},
      {"<string name='r'>@+id.x/i</string>", "", newId},
      {"<string name='r'>@+com.example:id.x/i</string>", "", newId},
      {"<id name='i'/><id name='r'>@+id.x/i</id>", "", newId},
      {"<attr name='a'/><style name='S'><item name='a'>@+id.x/i</item></style>", "", newId},
      {"<id name='i'/>", "x='@+id.x/i'", newId},
      // Where nothing looks for it: a value left out, and what link leaves alone.
      {"<attr name='a'/><style name='S'><item name='a' android:featureFlag='off'>@+id.x/i</item>"
       "</style>",
       "", newId},
      {"<string name='r' android:featureFlag='off'>@+id.x/i</string><string name='r'>r</string>",
       "", newId},
      {"<id name='i'/>", "tools:x='@+id.x/i'", newId},
      {"<id name='i'/>", "tools:x='@+com.example:id.x/i'", newId},
      // The package an XML file's id is in is known once its name is read again, as is the type.
      {"<id name='i'/>", "tools:x='@+id.x/*com.example:i'", newId},
      {"<id name='i'/>", "tools:x='@+id/id.x/com.example:i'", newId},
      {"<id name='i'/>", "tools:x='@+id/configVarying/com.example:i'",
       "@+configVarying/ is not supported yet"},
      // After an id of the same name and another type.
      {"<id name='i'/>", "tools:x='@+id/i' tools:y='@+id.x/i'", newId},
  };
  for (const auto& [values, attributes, message] : cases) {
    SCOPED_TRACE(values + attributes);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    dir.write("res/values/v.xml",
              "<resources xmlns:android='http://schemas.android.com/apk/res/android'>" + values +
                  "</resources>");
    dir.write("res/layout/l.xml",
              "<a xmlns:tools='http://schemas.android.com/tools' " + attributes + "/>");
    EXPECT_FALSE(table.addPackage(dir.path() / "res", "com.example", 0x7f,
                                  LoadOptions{{{"off", false}}}, &errors));
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
  }

  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(
      load(table, dir, {{"values/v.xml", "<resources><string name='s'>s</string></resources>"}}));
  EXPECT_TRUE(table.find("com.example:string/s"));
  EXPECT_FALSE(table.find("com.example:string.x/s"));
}

// The errors of a style, in the order aapt2 37.0.0 gives them: of the references of its items, of
// its parent, then of each item's attribute and other values, but for that of a reference, which
// aapt2 gives a second time there (#330). The golden cases compare only the first.
TEST(ResourceTable, StyleErrorsAreInTheOrderOfLink) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml",
                      "<resources><attr name='a' format='integer'/><style name='S' parent='nope'>"
                      "<item name='a'>x</item><item name='nosuch'>@string/m1</item>"
                      "<item name='a'>?attr/m2</item></style></resources>"}},
                    "com.example", 0x7f, &errors));
  std::vector<std::string> messages;
  for (const Diagnostic& d : errors) messages.push_back(d.message);
  const std::vector<std::string> expected = {
      "resource string/m1 not found", "resource attr/m2 not found", "resource style/nope not found",
      "expected integer but got (raw string) x", "style attribute 'attr/nosuch' not found"};
  EXPECT_EQ(messages, expected) << errorsOf(errors);
}

// Each attr a <declare-styleable> names and link does not find is an error of its own <attr>, as in
// aapt2 37.0.0, not of the <declare-styleable> (#332). The golden cases do not compare lines.
TEST(ResourceTable, MissingAttrOfAStyleableIsWhereItIsNamed) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(
      load(table, dir,
           {{"values/v.xml",
             "<resources>\n<declare-styleable name='V'>\n<attr name='a' format='string'/>\n"
             "<attr\n name='m'/>\n<attr name='n'/>\n</declare-styleable>\n</resources>"}},
           "com.example", 0x7f, &errors));
  std::vector<std::pair<int, std::string>> got;
  for (const Diagnostic& d : errors) {
    got.emplace_back(d.line, d.message);
    EXPECT_EQ(d.file, dir.path() / "com.example" / "values" / "v.xml") << d;
  }
  const std::vector<std::pair<int, std::string>> expected = {{4, "resource attr/m not found"},
                                                             {6, "resource attr/n not found"}};
  EXPECT_EQ(got, expected) << errorsOf(errors);
}

// What another package does not make <public> only a private reference names: @*, * before a
// style parent or an attribute's name, or a prefix of an .../apk/prv/res/ namespace. Any other
// fails as private, in a values file and an XML file alike, as aapt2 37.0.0 links each case
// against com.other's apk (#141). Its own resources a package names freely. The golden cases load
// no other package.
TEST(ResourceTable, AnotherPackagesPrivateResourceNeedsAPrivateReference) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='pub'>p</string><string name='priv'>q</string>"
                     "<attr name='pa' format='string'/><attr name='qa' format='string'/>"
                     "<style name='PS'/><style name='QS'/>"
                     "<string name='own'>@string/priv</string>"
                     "<public type='string' name='pub'/><public type='attr' name='pa'/>"
                     "<public type='style' name='PS'/></resources>"}},
                   "com.other", 0x7e, &errors))
      << errorsOf(errors);

  const std::string ns =
      " xmlns:o='http://schemas.android.com/apk/res/com.other'"
      " xmlns:q='http://schemas.android.com/apk/prv/res/com.other'";
  // A values file's resources, or an XML file's attributes, and the error, if any.
  const std::vector<std::tuple<std::string, std::string, std::string>> cases = {
      {"<string name='s'>@com.other:string/priv</string>", "",
       "resource com.other:string/priv is private"},
      {"<string name='s'>?com.other:attr/qa</string>", "", "resource com.other:attr/qa is private"},
      {"<style name='S' parent='@com.other:style/QS'/>", "",
       "resource com.other:style/QS is private"},
      {"<style name='S'><item name='com.other:qa'>x</item></style>", "",
       "style attribute 'com.other:attr/qa' is private"},
      {"<declare-styleable name='D'><attr name='com.other:qa'/></declare-styleable>", "",
       "resource com.other:attr/qa is private"},
      {"", "x='@com.other:string/priv'", "resource com.other:string/priv is private"},
      {"", "x='?com.other:attr/qa'", "resource com.other:attr/qa is private"},
      {"", "o:qa='1'", "attribute com.other:qa is private"},
      {"<string name='s'>@*com.other:string/priv</string>", "", ""},
      {"<string name='s'>@q:string/priv</string>", "", ""},
      {"<string name='s'>@o:string/pub</string>", "", ""},
      {"<style name='S' parent='@*com.other:style/QS'/>", "", ""},
      {"<style name='S' parent='*com.other:style/QS'/>", "", ""},
      {"<style name='S' parent='*o:QS'/>", "", ""},
      {"<style name='S' parent='com.other:QS'/>", "", "resource com.other:style/QS is private"},
      {"<style name='S' parent='@q:style/QS'/>", "", ""},
      {"<style name='S' parent='@com.other:style/PS'/>", "", ""},
      {"<style name='S'><item name='*com.other:qa'>x</item></style>", "", ""},
      {"<style name='S'><item name='q:qa'>x</item><item name='o:pa'>x</item></style>", "", ""},
      // A public prefix leaves @* and * private.
      {"<string name='s'>@*o:string/priv</string>", "", ""},
      {"<style name='S' parent='@*o:style/QS'/>", "", ""},
      {"<style name='S'><item name='*o:qa'>x</item></style>", "", ""},
      {"<declare-styleable name='D'><attr name='*o:qa'/></declare-styleable>", "", ""},
      {"", "x='@*o:string/priv'", ""},
      {"<declare-styleable name='D'><attr name='*com.other:qa'/></declare-styleable>", "", ""},
      {"", "x='@*com.other:string/priv' y='@q:string/priv' z='?q:attr/qa' w='@o:string/pub'", ""},
      {"", "q:qa='1' o:pa='1'", ""},
  };
  uint8_t id = 0x7d;
  for (const auto& [values, attributes, message] : cases) {
    SCOPED_TRACE(values + attributes);
    errors.clear();
    const bool loaded = load(table, dir,
                             {{"values/v.xml", "<resources" + ns + ">" + values + "</resources>"},
                              {"layout/l.xml", "<a" + ns + " " + attributes + "/>"}},
                             "com.probe" + std::to_string(id), id, &errors);
    id--;
    if (message.empty()) {
      EXPECT_TRUE(loaded) << errorsOf(errors);
      continue;
    }
    EXPECT_FALSE(loaded);
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
  }
}

// A resource of type attr that is not an <attr>, as <item type='attr' name='r'> in values/, is one
// aapt2 37.0.0 does not find where a style item or an XML attribute names an <attr> (#166), nor by
// any reference (#175), in its own package and in another alike, <public> or not, as it links
// against com.other's apk. The golden cases have the own package's, with no other loaded, and its
// one with no value of the default configuration and no product, as in values-land/ only or of
// product='default', which a reference finds and a style item or an XML attribute is told is not
// an attribute.
TEST(ResourceTable, AttrItemIsNotFoundAsAnAttr) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  const std::string item = "<string name='s'>x</string><item type='attr' name='r'>@string/s</item>";
  const std::string other = "<resources>" + item +
                            "<item type='attr' name='p'>@string/s</item>"
                            "<public type='attr' name='r'/></resources>";
  ASSERT_TRUE(load(table, dir, {{"values/v.xml", other}}, "com.other", 0x7e, &errors))
      << errorsOf(errors);
  const std::string ns =
      " xmlns:app='http://schemas.android.com/apk/res-auto'"
      " xmlns:o='http://schemas.android.com/apk/res/com.other'";
  // A values file's resources, or an XML file's attributes, and the error. A values file that
  // fails to link stops link before the XML files (#165), so each case has one or the other.
  const std::vector<std::tuple<std::string, std::string, std::string>> cases = {
      {"<style name='S'><item name='r'>1</item></style>", "", "style attribute 'attr/r' not found"},
      {"<style name='S'><item name='com.other:r'>1</item></style>", "",
       "style attribute 'com.other:attr/r' not found"},
      {"", "app:r='1'", "attribute r not found"},
      {"", "o:r='1'", "attribute com.other:r not found"},
      {"<style name='S'><item name='com.other:p'>1</item></style>", "",
       "style attribute 'com.other:attr/p' not found"},
      {"", "o:p='1'", "attribute com.other:p not found"},
      {"<item type='string' name='t'>?com.other:attr/r</item>", "",
       "resource com.other:attr/r not found"},
      {"<item type='string' name='t'>@com.other:attr/r</item>", "",
       "resource com.other:attr/r not found"},
      {"<item type='string' name='t'>?com.other:attr/p</item>", "",
       "resource com.other:attr/p not found"},
      {"", "x='?o:attr/r'", "resource com.other:attr/r not found"},
  };
  uint8_t id = 0x7d;
  for (const auto& [values, attributes, message] : cases) {
    SCOPED_TRACE(values + attributes);
    errors.clear();
    EXPECT_FALSE(load(table, dir,
                      {{"values/v.xml", "<resources" + ns + ">" + item + values + "</resources>"},
                       {"layout/l.xml", "<a" + ns + " " + attributes + "/>"}},
                      "com.probe" + std::to_string(id), id, &errors));
    id--;
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
  }
}

// aapt2 37.0.0 links every value, in the order of configuration and product, before ProductFilter
// leaves some out (#180), which the golden cases see only as the first error. What it leaves out
// is not in the pools; of two defaults, the error is of the second, here the one of 'default', a
// product after none. aapt2 gives the error of no default with no line; hydroid gives the first
// value's.
TEST(ResourceTable, ProductFilterComesAfterLink) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='p' product='tablet'>left out</string>"
                     "<string name='p'>kept</string>"
                     "<style name='S' product='tablet'/><style name='S'/></resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& p = *table.package("com.example");
  EXPECT_EQ(p.strings, std::vector<std::string>{"kept"});
  EXPECT_EQ(p.styles.size(), 1u);

  const std::vector<std::pair<std::string, std::vector<std::pair<int, std::string>>>> cases = {
      {"<string name='p' product='tablet'>@string/n1</string>\n<string "
       "name='p'>@string/n2</string>",
       {{3, "resource string/n2 not found"}, {2, "resource string/n1 not found"}}},
      {"<string name='p' product='default'>a</string>\n<string name='p'>b</string>",
       {{2, "multiple default products defined for resource string/p"}}},
      {"<string name='p'>b</string>\n<string name='p' product='default'>a</string>",
       {{3, "multiple default products defined for resource string/p"}}},
      {"<string name='p' product='tablet'>a</string>\n<string name='p' product='phone'>b</string>",
       {{3, "no default product defined for resource string/p"}}},
  };
  uint8_t id = 0x7e;
  for (const auto& [values, expected] : cases) {
    SCOPED_TRACE(values);
    errors.clear();
    EXPECT_FALSE(load(table, dir, {{"values/v.xml", "<resources>\n" + values + "\n</resources>"}},
                      "com.probe" + std::to_string(id), id, &errors));
    id--;
    std::vector<std::pair<int, std::string>> got;
    for (const Diagnostic& d : errors) got.emplace_back(d.line, d.message);
    EXPECT_EQ(got, expected) << errorsOf(errors);
  }
}

// What fails to merge stops link before ids are given and references linked, now that
// ProductFilter, which used to stop it, comes after link (#180). A conflict stops it before the
// ids made in another package are looked for, too (#183). aapt2 37.0.0, given the .flat files one
// by one, merges one at a time and stops at the first that fails, so every error of that file is
// given and none of a file after it (#185), but for an XML file, of which only one is.
TEST(ResourceTable, MergeErrorsStopBeforeLink) {
  const std::string missing = "<resources><string name='q'>@string/nothing</string></resources>";
  const auto conflictOf = [](const std::string& name) {
    return "resource '" + name + "' has a conflicting value for configuration ()";
  };
  const std::string conflictS = conflictOf("string/s");
  const std::string conflictT = conflictOf("string/t");
  const std::string inlined =
      "<a xmlns:aapt='http://schemas.android.com/aapt'><b><aapt:attr name='x'><c/></aapt:attr></b>"
      "<b><aapt:attr name='x'><c/></aapt:attr></b></a>";
  const auto strings = [](const std::string& value, const std::string& more = "") {
    return "<resources><string name='s'>" + value + "</string>" + more + "</resources>";
  };
  const auto publicS = [](const std::string& id) {
    return "<public type='string' name='s' id='" + id + "'/>";
  };
  struct Case {
    std::vector<std::pair<std::string, std::string>> files;
    // The file name and message of each error, in order.
    std::vector<std::pair<std::string, std::string>> errors;
  };
  const std::vector<Case> cases = {
      {{{"values/a.xml", strings("a")}, {"values/b.xml", strings("b")}, {"values/c.xml", missing}},
       {{"b.xml", conflictS}}},
      {{{"layout/l.xml", "<a y='@+app:id/b'/>"},
        {"values/a.xml", strings("a")},
        {"values/b.xml", strings("b")}},
       {{"b.xml", conflictS}}},
      {{{"layout/l.xml", "<a y='@+app:id/b'/>"}, {"values/c.xml", missing}},
       {{"l.xml", "defined resource 'app:id/b' for external package 'app'"}}},
      // A symbol nothing defines is an error of link (#182), which an id in another package
      // stops before.
      {{{"layout/l.xml", "<a y='@+app:id/b'/>"},
        {"values/a.xml", "<resources><public type='string' name='nodef'/></resources>"}},
       {{"l.xml", "defined resource 'app:id/b' for external package 'app'"}}},
      // Every file conflicts with the first: only the second one's error.
      {{{"values/a.xml", strings("a")},
        {"values/b.xml", strings("b")},
        {"values/c.xml", strings("c")}},
       {{"b.xml", conflictS}}},
      // The file after the one that fails has an error of another kind.
      {{{"values/a.xml", strings("a", publicS("0x7f010000"))},
        {"values/b.xml", strings("b")},
        {"values/c.xml", "<resources>" + publicS("0x7f010001") + "</resources>"}},
       {{"b.xml", conflictS}}},
      // Link reads a file before it merges it, and stops at the first reference in it that it
      // cannot read, in the order of type and name (#292).
      {{{"values/a.xml", strings("a")},
        {"values/b.xml", strings("b",
                                 "<string name='z'>?*:attr/z</string>"
                                 "<string name='c'>@**:color/c</string>")},
        {"values/c.xml", missing}},
       {{"b.xml",
         "failed to deserialize resource table: reference has invalid resource name "
         "'*:color/c'"}}},
      {{{"values/a.xml", strings("a")},
        {"values/b.xml", strings("b")},
        {"values/c.xml", strings("c", "<string name='z'>?*:attr/z</string>")}},
       {{"b.xml", conflictS}}},
      // Two conflicts in the file that fails: both, and not the one after it.
      {{{"values/a.xml", strings("a", "<string name='t'>a</string>")},
        {"values/b.xml", strings("b", "<string name='t'>b</string>")},
        {"values/c.xml", strings("c")}},
       {{"b.xml", conflictS}, {"b.xml", conflictT}}},
      // An XML file and what its <aapt:attr>s hold are merged one at a time, the file first: only
      // the first conflict of them (#302).
      {{{"xml/a.txt", inlined}, {"xml/a.xml", inlined}}, {{"a.xml", conflictOf("xml/a")}}},
      {{{"xml/$a__0.xml", "<a/>"}, {"xml/$a__1.xml", "<a/>"}, {"xml/a.xml", inlined}},
       {{"a.xml", conflictOf("xml/$a__0")}}},
  };
  for (size_t i = 0; i < cases.size(); i++) {
    const Case& c = cases[i];
    SCOPED_TRACE("case " + std::to_string(i) + ": " + c.files[0].first + " " + c.files[0].second);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, c.files, "com.example", 0x7f, &errors));
    std::vector<std::pair<std::string, std::string>> got;
    for (const Diagnostic& d : errors) got.emplace_back(d.file.filename().string(), d.message);
    EXPECT_EQ(got, c.errors) << errorsOf(errors);
  }
}

// Link merges the values of an entry in the order aapt2 keeps them in a file's table, not as they
// are written: two conflicts of one string come by product.
TEST(ResourceTable, MergeErrorsAreInTheOrderOfProducts) {
  const std::string given =
      "<string name='s'>s</string><string name='s' product='a'>1</string>"
      "<string name='s' product='z'>1</string>";
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir,
                    {{"values/a.xml", "<resources>" + given + "</resources>"},
                     {"values/b.xml",
                      "<resources>\n<string name='s' product='z'>2</string>\n"
                      "<string name='s' product='a'>2</string></resources>"}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 2u) << errorsOf(errors);
  EXPECT_EQ(errors[0].line, 3) << errorsOf(errors);
  EXPECT_EQ(errors[1].line, 2) << errorsOf(errors);
}

// aapt2 37.0.0 gives "no definition for declared symbol" in ReferenceLinker, of each entry before
// it links its values (#182): after the errors of ids, which stop link, and among those of
// references in the order of type and name. It gives it once for an entry, where the first
// declaration of the visibility it ends up with is written, and stops before ProductFilter and
// the XML files. The golden cases see only the first error.
TEST(ResourceTable, NoDefinitionComesAtLink) {
  const auto resources = [](const std::vector<std::string>& lines) {
    std::string text = "<resources>";
    for (const std::string& line : lines) text += "\n" + line;
    return text + "\n</resources>";
  };
  const auto missing = [](const std::string& type, const std::string& name) {
    return "no definition for declared symbol '" + type + "/" + name + "'";
  };
  const std::string publicN = "<public type='string' name='n'/>";
  const std::string symbolN = "<java-symbol type='string' name='n'/>";
  struct Error {
    std::string file;
    int line;
    std::string message;
    bool operator==(const Error& o) const {
      return file == o.file && line == o.line && message == o.message;
    }
  };
  struct Case {
    std::vector<std::pair<std::string, std::string>> files;
    std::vector<Error> errors;
  };
  const std::vector<Case> cases = {
      // After the error of a reference of an entry before it, and before that of one after.
      {{{"values/v.xml",
         resources({"<string name='a'>@string/n1</string>", "<public type='string' name='m'/>",
                    "<string name='z'>@string/n2</string>"})}},
       {{"v.xml", 2, "resource string/n1 not found"},
        {"v.xml", 3, missing("string", "m")},
        {"v.xml", 4, "resource string/n2 not found"}}},
      // In the order of type, then name, not as written.
      {{{"values/v.xml",
         resources({"<public type='string' name='c'/>", "<public type='style' name='zz'/>",
                    "<java-symbol type='string' name='a'/>", "<public type='attr' name='zz'/>"})}},
       {{"v.xml", 5, missing("attr", "zz")},
        {"v.xml", 4, missing("string", "a")},
        {"v.xml", 2, missing("string", "c")},
        {"v.xml", 3, missing("style", "zz")}}},
      // The error of an id stops link before it, whether the id is of another entry or its own.
      {{{"values/v.xml",
         resources({"<public type='string' name='a'/>", "<string name='q'>q</string>",
                    "<public type='string' name='q' id='0x7e010000'/>"})}},
       {{"v.xml", 4,
         "can't assign ID 0x7e010000 to resource string/q because package already has ID 7e"}}},
      {{{"values/v.xml", resources({"<public type='string' name='nope' id='0x7f010000'/>",
                                    "<string name='a'>a</string>",
                                    "<public type='string' name='a' id='0x7f010000'/>"})}},
       {{"v.xml", 2,
         "can't assign ID 0x7f010000 to resource string/nope because entry ID is already assigned "
         "to string/a"}}},
      // Once for an entry: where it is first made public, or first declared if never public.
      {{{"values/v.xml", resources({symbolN, publicN, publicN})}},
       {{"v.xml", 3, missing("string", "n")}}},
      {{{"values/v.xml", resources({symbolN, symbolN})}}, {{"v.xml", 2, missing("string", "n")}}},
      {{{"values/a.xml", resources({symbolN})}, {"values/b.xml", resources({"", publicN})}},
       {{"b.xml", 3, missing("string", "n")}}},
      {{{"values/a.xml", resources({publicN})}, {"values/b.xml", resources({"", publicN})}},
       {{"a.xml", 2, missing("string", "n")}}},
      // A reference to it finds the entry, which has an id, and what reads it as an <attr> finds
      // that it is none.
      {{{"values/v.xml",
         resources({"<public type='string' name='m'/>", "<string name='a'>@string/m</string>"})}},
       {{"v.xml", 2, missing("string", "m")}}},
      {{{"values/v.xml", resources({"<public type='attr' name='x'/>",
                                    "<style name='s'><item name='x'>1</item></style>"})}},
       {{"v.xml", 2, missing("attr", "x")},
        {"v.xml", 3, "style attribute 'attr/x' is not an attribute"}}},
      // ProductFilter and the XML files come after link, which has failed.
      {{{"values/v.xml", resources({"<public type='string' name='z'/>",
                                    "<string name='p' product='tablet'>a</string>",
                                    "<string name='p' product='phone'>b</string>"})}},
       {{"v.xml", 2, missing("string", "z")}}},
      {{{"layout/l.xml", "<a y='@string/nothing'/>"},
        {"values/v.xml", resources({"<public type='string' name='z'/>"})}},
       {{"v.xml", 2, missing("string", "z")}}},
  };
  const auto expectErrors = [](const Case& c) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, c.files, "com.example", 0x7f, &errors));
    std::vector<Error> got;
    for (const Diagnostic& d : errors) {
      got.push_back({d.file.filename().string(), d.line, d.message});
    }
    EXPECT_TRUE(got == c.errors) << errorsOf(errors);
  };
  for (size_t i = 0; i < cases.size(); i++) {
    SCOPED_TRACE("case " + std::to_string(i) + ": " + cases[i].files.back().second);
    expectErrors(cases[i]);
  }

  // An entry with no value takes an id as any other, so one more of them than a type has ids
  // fails where the ids are given, on the last by name, before any "no definition". The error is
  // in aapt2 37.0.0's words (#188); no golden case has it, as it would be 2 MB of names. aapt2
  // gives it no file or line: it is given where the entry has its first value, or is declared if
  // it has none.
  const auto symbol = [](int i) {
    char name[16];
    std::snprintf(name, sizeof name, "n%05d", i);
    return "\n<java-symbol type='string' name='" + std::string(name) + "'/>";
  };
  const auto noIdFor = [](const std::string& name) {
    return "can't assign resource ID to resource string/" + name +
           " because resource type ID has exceeded the maximum number of resource entries (65536)";
  };
  std::string symbols = "<resources>";
  for (int i = 0; i < 0xffff; i++) symbols += symbol(i);
  const std::vector<Case> tooMany = {
      {{{"values/v.xml", symbols + symbol(0xffff) + symbol(0x10000) + "\n</resources>"}},
       {{"v.xml", 0x10000 + 2, noIdFor("n65536")}}},
      // The last id of the type is the one a <public> gives, and the entry left with none is
      // declared here and has a value in a later file.
      {{{"values/v.xml", symbols + "\n<string name='a'>a</string>"
                                   "<public type='string' name='a' id='0x7f01ffff'/>"
                                   "<public type='string' name='zz'/>\n</resources>"},
        {"values/z.xml", resources({"", "<string name='zz'>z</string>"})}},
       {{"z.xml", 3, noIdFor("zz")}}},
  };
  for (size_t i = 0; i < tooMany.size(); i++) {
    SCOPED_TRACE("too many, case " + std::to_string(i));
    expectErrors(tooMany[i]);
  }
}

// What an XML file names in android is linked once a package android is loaded, as aapt2 links
// it against android.jar, and left alone while none is, for an app that names nothing else of the
// framework to need none of it (#132). The golden cases of the framework itself, "framework-...",
// have more of what is linked.
TEST(ResourceTable, XmlFileLinksIntoAndroidOnceLoaded) {
  const std::string head =
      "<?xml version='1.0'?>\n<a xmlns:android='http://schemas.android.com/apk/res/android' "
      "xmlns:p='http://schemas.android.com/apk/prv/res/android'\n";
  const std::vector<std::string> intoAndroid = {
      "android:id='@+android:id/gen'", "android:nosuch='1'",         "android:layout_width='foo'",
      "p:layout_width='foo'",          "x='@android:string/nosuch'", "x='?android:attr/nosuch'",
      "x='@*android:string/nosuch'",
  };
  for (const std::string& attribute : intoAndroid) {
    SCOPED_TRACE(attribute);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(
        load(table, dir, {{"layout/l.xml", head + attribute + "/>"}}, "com.example", 0x7f, &errors))
        << errorsOf(errors);
  }

  // Public, as what another package names in android must be for aapt2.
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><attr name='layout_width' format='dimension'>"
                     "<enum name='match_parent' value='-1'/></attr><attr name='text'/>"
                     "<attr name='id' format='reference'/>"
                     "<item type='id' name='text1'/><string name='ok'>ok</string>"
                     "<public type='attr' name='layout_width'/><public type='attr' name='text'/>"
                     "<public type='attr' name='id'/><public type='id' name='text1'/>"
                     "<public type='string' name='ok'/></resources>"}},
                   "android", 0x01, &errors))
      << errorsOf(errors);
  ASSERT_TRUE(load(table, dir,
                   {{"layout/l.xml",
                     head + "android:id='@+android:id/text1' android:layout_width='match_parent' "
                            "android:text='@android:string/ok' p:layout_width=' 10dp '/>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const std::vector<std::pair<std::string, std::string>> rejected = {
      {intoAndroid[0], "resource android:id/gen not found"},
      {intoAndroid[1], "attribute android:nosuch not found"},
      // With no package, as aapt2 names it, where "not found" gives one (#167).
      {intoAndroid[2],
       "'foo' is incompatible with attribute layout_width (attr) dimension|enum "
       "[match_parent=4294967295]"},
      {intoAndroid[3],
       "'foo' is incompatible with attribute layout_width (attr) dimension|enum "
       "[match_parent=4294967295]"},
      {intoAndroid[4], "resource android:string/nosuch not found"},
      {intoAndroid[5], "resource android:attr/nosuch not found"},
      {intoAndroid[6], "resource android:string/nosuch not found"},
  };
  uint8_t id = 0x7e;
  for (const auto& [attribute, message] : rejected) {
    SCOPED_TRACE(attribute);
    errors.clear();
    EXPECT_FALSE(load(table, dir, {{"layout/l.xml", head + attribute + "/>"}},
                      "com.example" + std::to_string(id), id, &errors));
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
    EXPECT_EQ(errors[0].file.filename(), "l.xml");
    EXPECT_EQ(errors[0].line, 2);  // of the element, not of the attribute, as aapt2 gives it
    id--;
  }
}

// An XML attribute's value the <attr> does not take names the <attr> as aapt2's Attribute::Print
// does: its symbols in the order of their names, each value a uint32_t, then min and max, and no
// [weak] for one of a <declare-styleable> (#149). The golden cases have one symbol at most, and
// no min or max; these are what aapt2 37.0.0 says.
TEST(ResourceTable, IncompatibleXmlAttributeNamesTheAttrAsAapt2Does) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"<attr name='foo'><enum name='y' value='2'/><enum name='x' value='-1'/></attr>",
       "(attr) enum [x=4294967295, y=2]"},
      {"<attr name='foo'><flag name='y' value='0x2'/><flag name='x' value='0x1'/></attr>",
       "(attr) flags [x=1, y=2]"},
      {"<attr name='foo' format='integer' min='0' max='3'/>", "(attr) integer min=0 max=3"},
      {"<declare-styleable name='S'><attr name='foo' format='integer'/></declare-styleable>",
       "(attr) integer"},
  };
  for (const auto& [attr, printed] : cases) {
    SCOPED_TRACE(attr);
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(
        table, dir,
        {{"values/v.xml", "<resources>" + attr + "</resources>"},
         {"layout/l.xml", "<a xmlns:app='http://schemas.android.com/apk/res-auto' app:foo='z'/>"}},
        "com.example", 0x7f, &errors));
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, "'z' is incompatible with attribute foo " + printed);
  }
}

// Link reads each <attr> once, of this package or another, for all the style items and XML
// attributes that name it (#92): each reads it as the first did, an <attr> of the name of another
// package's as its own, and each that gives what the <attr> does not take fails on its own.
TEST(ResourceTable, EachItemReadsTheAttrItNames) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><attr name='mode'><enum name='on' value='5'/></attr>"
                     "<public type='attr' name='mode'/></resources>"}},
                   "com.lib", 0x7e, &errors))
      << errorsOf(errors);
  const std::string layout =
      "<a xmlns:app='http://schemas.android.com/apk/res-auto' "
      "xmlns:lib='http://schemas.android.com/apk/res/com.lib' ";
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><attr name='mode'><enum name='on' value='7'/></attr>"
                     "<attr name='size'><flag name='a' value='1'/><flag name='b' value='2'/></attr>"
                     "<style name='A'><item name='com.lib:mode'>on</item>"
                     "<item name='mode'>on</item><item name='size'>a</item></style>"
                     "<style name='B'><item name='mode'>on</item>"
                     "<item name='com.lib:mode'>on</item><item name='size'>a|b</item></style>"
                     "</resources>"},
                    {"layout/l.xml", layout + "app:size='b' app:mode='on' lib:mode='on'/>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& app = *table.package("com.example");
  for (const auto& [style, size] : {std::pair{"A", 1}, std::pair{"B", 3}}) {
    SCOPED_TRACE(style);
    const Style& s = app.styles[valueOf(table, std::string("com.example:style/") + style).index()];
    ASSERT_EQ(s.items.size(), 3u);
    // In the order of the <attr>s' ids, com.lib's first; aapt2 reads the two modes as 5 and 7.
    EXPECT_EQ(s.items[0].value, Value::integer(5));
    EXPECT_EQ(s.items[1].value, Value::integer(7));
    EXPECT_EQ(s.items[2].value, Value::integer(size, IntFormat::Hex));
  }

  // What aapt2 37.0.0 says, which links the XML files only once the values have linked.
  const auto messagesOf = [&](const std::vector<std::pair<std::string, std::string>>& files,
                              const std::string& name, uint8_t id) {
    errors.clear();
    EXPECT_FALSE(load(table, dir, files, name, id, &errors));
    std::vector<std::string> messages;
    for (const Diagnostic& d : errors) messages.push_back(d.message);
    return messages;
  };
  const std::string n = "expected integer but got (raw string) z";
  const std::string mode = "expected enum but got (raw string) off";
  EXPECT_EQ(messagesOf({{"values/v.xml",
                         "<resources><attr name='n' format='integer'/>"
                         "<style name='A'><item name='n'>z</item>"
                         "<item name='com.lib:mode'>off</item></style>"
                         "<style name='B'><item name='n'>z</item>"
                         "<item name='com.lib:mode'>off</item></style></resources>"}},
                       "com.other", 0x7d),
            (std::vector<std::string>{n, mode, n, mode}))
      << errorsOf(errors);
  const std::string incompatible = "'z' is incompatible with attribute n (attr) integer";
  EXPECT_EQ(
      messagesOf({{"values/v.xml", "<resources><attr name='n' format='integer'/></resources>"},
                  {"layout/l.xml", layout + "app:n='z'><b app:n='z'/></a>"}},
                 "com.another", 0x7c),
      (std::vector<std::string>{incompatible, incompatible}))
      << errorsOf(errors);
  // A value that fails to link stops link before the XML files (#165).
  EXPECT_EQ(messagesOf({{"values/v.xml",
                         "<resources><attr name='n' format='integer'/>"
                         "<style name='A'><item name='n'>z</item></style></resources>"},
                        {"layout/l.xml", layout + "app:n='z'/>"}},
                       "com.yet", 0x7b),
            (std::vector<std::string>{n}))
      << errorsOf(errors);
  // An <attr> of another app's package is named with no package too, where "not found" gives it
  // (#167).
  EXPECT_EQ(messagesOf({{"layout/l.xml", layout + "lib:mode='off'><b lib:nosuch='1'/></a>"}},
                       "com.more", 0x7a),
            (std::vector<std::string>{
                "'off' is incompatible with attribute mode (attr) enum [on=5]",
                "attribute com.lib:nosuch not found",
            }))
      << errorsOf(errors);
}

// The table gives a staged resource by its id, says which id one had while staged, and has each
// type id of a type by itself; the golden cases "staging-..." see what the dump shows of these.
TEST(ResourceTable, StagedResources) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><string name='a'>a</string><string name='s'>s</string>"
                     "<string name='f'>f</string>"
                     "<public-group type='string' first-id='0x7f010004'>"
                     "<public name='a'/></public-group>"
                     "<staging-public-group type='string' first-id='0x7fff0000'>"
                     "<public name='s'/></staging-public-group>"
                     "<staging-public-group-final type='string' first-id='0x7ffe0003'>"
                     "<public name='f'/></staging-public-group-final></resources>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& p = *table.package("com.example");
  ASSERT_EQ(p.types.size(), 2u);
  EXPECT_EQ(p.type(ResType::String), &p.types[0]);
  EXPECT_EQ(p.types[0].id, 1);
  EXPECT_EQ(p.types[1].type, ResType::String);
  EXPECT_EQ(p.typeWithId(0xff), &p.types[1]);

  EXPECT_EQ(table.find("com.example:string/a"), 0x7f010004u);
  EXPECT_FALSE(table.entry(0x7f010004)->isStaged);
  EXPECT_EQ(table.entry(0x7f010004)->stagedId, 0u);
  EXPECT_EQ(table.find("com.example:string/s"), 0x7fff0000u);
  EXPECT_TRUE(table.entry(0x7fff0000)->isStaged);
  EXPECT_TRUE(table.entry(0x7fff0000)->isPublic);
  const std::optional<ResId> final = table.find("com.example:string/f");
  ASSERT_TRUE(final);
  EXPECT_EQ(typeId(*final), 1);
  EXPECT_FALSE(table.entry(*final)->isStaged);
  EXPECT_EQ(table.entry(*final)->stagedId, 0x7ffe0003u);
  EXPECT_EQ(table.entry(0x7ffe0003), nullptr);
}

// The ids of a group that runs on into the next package have the type id 0, which no resource is
// given: aapt2 37.0.0 leaves one out of a <public-group>, as the golden cases "...-past-package"
// have it, and has no result for one of a <staging-public-group-final> (#294).
TEST(ResourceTable, GroupIdPastThePackage) {
  const auto group = [](const std::string& element) {
    return "<resources><string name='s'>s</string><" + element +
           " type='string' first-id='0x7effffff'><public name='removed_a'/>"
           "<public name='s'/></" +
           element + "></resources>";
  };
  for (const char* element : {"public-group", "staging-public-group"}) {
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(load(table, dir, {{"values/v.xml", group(element)}}, "com.example", 0x7f, &errors))
        << element << errorsOf(errors);
    EXPECT_EQ(table.find("com.example:string/s"), 0x7f010000u) << element;
    ASSERT_NE(table.entry(0x7f010000), nullptr) << element;
    EXPECT_TRUE(table.entry(0x7f010000)->isPublic) << element;
  }
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(load(table, dir, {{"values/v.xml", group("staging-public-group-final")}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message,
            "can't assign ID 0x7f000000 to resource string/s because it has no type ID");
}

// The attrs of the framework that are not <public> are of a type of their own, which a name of an
// attr finds too.
TEST(ResourceTable, PrivateAttrsOfTheFramework) {
  const std::string values =
      "<resources><attr name='a'/><attr name='b'/><public type='attr' name='b'/>";
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir, {{"values/v.xml", values + "</resources>"}}, "android",
                   kFrameworkPackageId, &errors))
      << errorsOf(errors);
  EXPECT_EQ(table.find("android", ResType::Attr, "b"), 0x01010000u);
  EXPECT_EQ(table.find("android", ResType::Attr, "a"), 0x01020000u);
  EXPECT_EQ(table.find("android", ResType::AttrPrivate, "a"), 0x01020000u);
  EXPECT_EQ(table.find("android", ResType::AttrPrivate, "b"), std::nullopt);
  EXPECT_EQ(table.find("@android:attr/a"), 0x01020000u);
  EXPECT_EQ(table.nameOf(0x01020000), "android:^attr-private/a");

  // Where the folder has that type itself, aapt2 stops on a check of its own, which no golden case
  // can hold.
  ResourceTable taken;
  EXPECT_FALSE(
      load(taken, dir,
           {{"values/v.xml", values + "\n<item type='^attr-private' name='c'>@attr/b</item>"
                                      "</resources>"}},
           "android", kFrameworkPackageId, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message,
            "resource ^attr-private/c is of the type that the attrs that are not public take");
  EXPECT_EQ(errors[0].line, 2);
}

// Where the XML of a file that an <aapt:attr> holds is in its file, and what aapt2 takes or stops
// on and hydroid does not.
TEST(ResourceTable, XmlInAnAaptAttr) {
  const std::string head = "<v xmlns:aapt='http://schemas.android.com/aapt'>\n";
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(load(table, dir,
                   {{"drawable-land/d.xml",
                     head + "<aapt:attr name='x'><a/></aapt:attr>"
                            "<b><aapt:attr name='y'><c><aapt:attr name='z'><d/></aapt:attr></c>"
                            "</aapt:attr></b></v>"}},
                   "com.example", 0x7f, &errors))
      << errorsOf(errors);
  const Package& p = *table.package("com.example");
  const std::vector<std::pair<std::string, std::vector<uint32_t>>> expected = {
      {"$$d__1__0", {1, 0}}, {"$d__0", {0}}, {"$d__1", {1}}, {"d", {}}};
  const TypeTable& drawable = *p.type(ResType::Drawable);
  ASSERT_EQ(drawable.entries.size(), expected.size());
  for (size_t i = 0; i < expected.size(); i++) {
    const auto& [name, inlined] = expected[i];
    SCOPED_TRACE(name);
    EXPECT_EQ(drawable.entries[i].name, name);
    ASSERT_EQ(drawable.entries[i].candidates.size(), 1u);
    const FileRef& file = p.files.at(drawable.entries[i].candidates[0].value.index());
    EXPECT_EQ(file.path, "res/drawable-land/" + name + ".xml");
    EXPECT_EQ(file.type, FileType::Xml);
    EXPECT_EQ(file.source, "drawable-land/d.xml");
    EXPECT_EQ(file.inlined, inlined);
  }

  const std::pair<const char*, const char*> rejected[] = {
      // aapt2 crashes on it.
      {"<aapt:attr name='x'> </aapt:attr></v>", "inline XML resource has no root"},
      // aapt2 goes on, and leaves the inner one in the file it makes of the outer.
      {"<aapt:attr name='x'><a><aapt:attr name='y'>text</aapt:attr></a></aapt:attr></v>",
       "can't extract text into its own resource"},
  };
  for (const auto& [content, message] : rejected) {
    SCOPED_TRACE(content);
    TempDir bad;
    ResourceTable none;
    errors.clear();
    EXPECT_FALSE(
        load(none, bad, {{"drawable/d.xml", head + content}}, "com.example", 0x7f, &errors));
    ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
    EXPECT_EQ(errors[0].message, message);
    EXPECT_EQ(errors[0].line, 2);
  }
}

// Without LoadOptions a folder has no flags to name, and with them it has those alone.
TEST(ResourceTable, FeatureFlagsAreThoseGiven) {
  TempDir dir;
  dir.write("res/values/v.xml",
            "<resources xmlns:android='http://schemas.android.com/apk/res/android'>\n"
            "<string name='s'>no</string>"
            "<string name='s' android:featureFlag='com.flag'>yes</string></resources>");
  const auto res = dir.path() / "res";
  for (const bool on : {true, false}) {
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(
        table.addPackage(res, "com.example", 0x7f, LoadOptions{{{"com.flag", on}}}, &errors))
        << errorsOf(errors);
    const Entry& s = *table.entry(table.find("com.example:string/s").value());
    ASSERT_EQ(s.candidates.size(), 1u);
    EXPECT_EQ(table.package("com.example")->strings.at(s.candidates[0].value.index()),
              on ? "yes" : "no");
  }
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(res, "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 1u) << errorsOf(errors);
  EXPECT_EQ(errors[0].line, 2);
  EXPECT_NE(errors[0].message.find("com.flag"), std::string::npos) << errors[0].message;
}

// What aapt2 37.0.0 takes as --feature-flags and what it refuses, as each was given to it with a
// folder that names f. In aapt2 a flag without :ro is one the app reads as it runs, and one with no
// value and no :ro is no error on a string; hydroid has neither (#309).
TEST(ResourceTable, ParsesFeatureFlags) {
  using Flags = std::map<std::string, bool>;
  const std::pair<const char*, Flags> read[] = {
      {"", {}},
      {"f:ro=true", {{"f", true}}},
      {"f:ro=false,a.b=true", {{"f", false}, {"a.b", true}}},
      {"f:READ_ONLY=True,g:READ_WRITE=False", {{"f", true}, {"g", false}}},
      {"f=TRUE,g=FALSE", {{"f", true}, {"g", false}}},
      {"\tf:ro\n=\vtrue\f, g = false ", {{"f", true}, {"g", false}}},
      // Only the ends of a name with its suffix are trimmed, so that no file can name this one.
      {"f :ro=true", {{"f ", true}}},
      {":ro=true", {{"", true}}},
      {"!f=true", {{"!f", true}}},
      {"g=true,@f", {{"g", true}}},
      // The last counts, one with no value too.
      {"f:ro=true,f:ro=false", {{"f", false}}},
      {"f=false,f:ro=true", {{"f", true}}},
      {"f:ro=true,f", {}},
      {"f,g:ro,h=,i:ro= ", {}},
  };
  for (const auto& [text, expected] : read) {
    SCOPED_TRACE(text);
    Flags flags;
    std::string error;
    EXPECT_TRUE(parseFeatureFlags(text, flags, &error)) << error;
    EXPECT_EQ(flags, expected);
    EXPECT_EQ(error, "");
  }
  // On top of those of an earlier text.
  Flags flags = {{"f", true}, {"g", true}, {"h", true}};
  ASSERT_TRUE(parseFeatureFlags("g=false,h,i=true", flags));
  const Flags both = {{"f", true}, {"g", false}, {"i", true}};
  EXPECT_EQ(flags, both);

  const std::string noName = "No name given for one or more flags in: ";
  const auto invalid = [](const std::string& flag) {
    return "Invalid feature flag and optional value '" + flag +
           "'. Must be in the format 'flag_name[:ro|:READ_ONLY|:READ_WRITE][=true|false]'";
  };
  const auto noValue = [](const std::string& flag) {
    return "Invalid value for feature flag '" + flag + "'. Value must be 'true' or 'false'";
  };
  const std::pair<const char*, std::string> refused[] = {
      {" ", noName + " "},
      {",", noName + ","},
      {"f=true,", noName + "f=true,"},
      {",f=true", noName + ",f=true"},
      {"f=true,,g=true", noName + "f=true,,g=true"},
      {"g=true, =true", noName + "g=true, =true"},
      {"g=true,f=true=false", invalid("f=true=false")},
      {"f==", invalid("f==")},
      {"f:rw=true", invalid("f:rw=true")},
      {"f:RO=true", invalid("f:RO=true")},
      {"f:=true", invalid("f:=true")},
      {"f: ro=true", invalid("f: ro=true")},
      {"f:ro:ro=true", invalid("f:ro:ro=true")},
      {"f=tRUE", noValue("f=tRUE")},
      {"f=1", noValue("f=1")},
      {"f=t rue", noValue("f=t rue")},
      {"f=\"true\"", noValue("f=\"true\"")},
      // aapt2 reads the file.
      {"@flags.txt", "feature flags are not read from a file: @flags.txt"},
  };
  for (const auto& [text, expected] : refused) {
    SCOPED_TRACE(text);
    std::string error;
    EXPECT_FALSE(parseFeatureFlags(text, flags, &error));
    EXPECT_EQ(error, expected);
    EXPECT_FALSE(parseFeatureFlags(text, flags));
    EXPECT_EQ(flags, both);
  }
}

// Every error of the flags of the elements of an XML file is given, those of the children of an
// element before those in them, each with its line, and none of its attributes, as aapt2 link
// goes no further in that file (#298). It goes on with the next.
TEST(ResourceTable, FeatureFlagsOfXmlFiles) {
  TempDir dir;
  const std::string head = "<a xmlns:android='http://schemas.android.com/apk/res/android'>\n";
  dir.write("res/drawable/d.xml",
            head +
                "<b x='@string/m1'><c android:featureFlag='com.one'/></b>\n"
                "<d android:featureFlag='!com.two'><e android:featureFlag='com.three'/></d>\n"
                "<f android:featureFlag='com.flag'><g android:featureFlag='com.four'/></f></a>");
  dir.write("res/drawable/e.xml", "<a x='@string/m2'/>");
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(dir.path() / "res", "com.example", 0x7f,
                                LoadOptions{{{"com.flag", false}}}, &errors));
  const auto flag = [](const std::string& element, const std::string& name) {
    return "element '" + element + "' has flag '" + name +
           "' not found in flags from --feature_flags parameter";
  };
  ASSERT_EQ(errors.size(), 4u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, flag("d", "com.two"));
  EXPECT_EQ(errors[0].line, 3);
  EXPECT_EQ(errors[1].message, flag("c", "com.one"));
  EXPECT_EQ(errors[1].line, 2);
  EXPECT_EQ(errors[2].message, flag("e", "com.three"));
  EXPECT_EQ(errors[3].message, "resource string/m2 not found");
  EXPECT_EQ(errors[3].file.filename(), "e.xml");
}

// aapt2 link takes a$b.xml for a file of a package a, whose resources it may name with no package,
// <public> or not, where it is loaded (#301). The errors say so.
TEST(ResourceTable, XmlFileWithDollarInItsName) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  const std::string values = "<resources><string name='s'>s</string></resources>";
  const auto xml = [](const std::string& x) { return "<a x='" + x + "'/>"; };
  EXPECT_FALSE(load(table, dir,
                    {{"values/v.xml", values},
                     {"drawable/a$b.xml", xml("@string/s")},
                     {"drawable/a$c.xml", xml("@com.one:string/s")},
                     {"drawable/d.xml", xml("@string/s")}},
                    "com.one", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 2u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message,
            "resource string/s not found: no package 'a' is loaded, which the file is taken for "
            "one of by the '$' in its name");
  EXPECT_EQ(errors[1].message,
            "resource string/s is private to the file, taken for one of the package 'a' by the '$' "
            "in its name");

  ASSERT_TRUE(load(table, dir, {{"values/v.xml", values}, {"drawable/a$b.xml", xml("@string/s")}},
                   "a", 0x7e));
  EXPECT_TRUE(load(table, dir, {{"drawable/a$b.xml", xml("@string/s")}}, "com.two", 0x7d));
  EXPECT_FALSE(load(table, dir, {{"drawable/d.xml", xml("@a:string/s")}}, "com.three", 0x7c));
  // What a file taken for one of android names is not looked for with no package android, as what
  // any names in it is not.
  EXPECT_TRUE(load(table, dir, {{"drawable/android$b.xml", xml("@string/s")}}, "com.four", 0x7b));
}

// What is not in the package a file is taken for one of, which is loaded, is an error that names
// the package, as the project may well have the name (#343). aapt2 37.0.0 has errors of the same
// names, in the same order and on the same lines.
TEST(ResourceTable, XmlFileWithDollarInItsNameOfALoadedPackage) {
  TempDir dir;
  ResourceTable packages;
  ASSERT_TRUE(load(packages, dir, {{"values/v.xml", "<resources><attr name='text'/></resources>"}},
                   "android", kFrameworkPackageId));
  // The attr n is not an <attr>.
  ASSERT_TRUE(load(packages, dir,
                   {{"values/v.xml",
                     "<resources><attr name='b'/><string name='t'>t</string>"
                     "<item type='attr' name='n'>@null</item></resources>"}},
                   "a", 0x7e));

  // The errors of a file in an app that has attr/a and string/s, each after its line.
  const auto errorsIn = [&packages](const std::string& file, const std::string& rest) {
    TempDir app;
    ResourceTable table = packages;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, app,
                      {{"values/v.xml",
                        "<resources><attr name='a'/><string name='s'>s</string>"
                        "<public type='string' name='s'/></resources>"},
                       {"drawable/" + file,
                        "<x xmlns:app='http://schemas.android.com/apk/res-auto' "
                        "xmlns:android='http://schemas.android.com/apk/res/android' "
                        "xmlns:a='http://schemas.android.com/apk/res/a' "
                        "xmlns:aapt='http://schemas.android.com/aapt' " +
                            rest}},
                      "com.one", 0x7f, &errors));
    std::vector<std::string> out;
    for (const Diagnostic& e : errors) {
      EXPECT_EQ(e.file.filename(), file);
      out.push_back(std::to_string(e.line) + ": " + e.message);
    }
    return out;
  };
  using Errors = std::vector<std::string>;

  const std::string inAndroid =
      " in package 'android', which the file is taken for one of by the '$' in its name";
  EXPECT_EQ(
      errorsIn("android$b.xml",
               "app:a='x'\n p='@string/s'\n q='@com.one:string/s'>"
               "<y android:zz='1'\n app:zz='1'/></x>"),
      (Errors{"1: resource string/s not found" + inAndroid, "1: attribute a not found" + inAndroid,
              "3: attribute zz not found" + inAndroid, "3: attribute zz not found" + inAndroid}));
  // aapt2 looks for a macro in that package too (#345).
  EXPECT_EQ(errorsIn("android$b.xml", "p='@macro/m'\n q='@macro.x/m'/>"),
            (Errors{"1: failed to find definition for macro/m" + inAndroid,
                    "1: failed to find definition for macro.x/m" + inAndroid}));
  EXPECT_EQ(errorsIn("android$b.xml", "><aapt:attr name='android:text'><v/></aapt:attr></x>"),
            Errors{"1: resource drawable/$android$b__0 not found" + inAndroid});

  const std::string inA =
      " in package 'a', which the file is taken for one of by the '$' in its name";
  const std::pair<std::string, std::string> cases[] = {
      {"app:a='x'", "attribute a not found" + inA},
      {"a:zz='1'", "attribute zz not found" + inA},
      {"app:n='1'", "attribute n not found" + inA},
      {"p='?n'", "resource attr/n not found" + inA},
      {"p='@string/s'", "resource string/s not found" + inA},
      {"p='@a:string/s'", "resource string/s not found" + inA},
      {"p='@+id/i'", "resource id/i not found" + inA},
      {"p='@styleable/V'", "resource styleable/V not found" + inA},
      {"p='@macro/m'", "failed to find definition for macro/m" + inA},
      {"p='@a:macro/m'", "failed to find definition for macro/m" + inA},
      // Not of that package.
      {"p='@com.one:macro/m'", "failed to find definition for macro/m"},
      {"p='@com.no:macro/m'", "failed to find definition for com.no:macro/m"},
      {"p='@com.one:string/zz'", "resource string/zz not found"},
      {"android:zz='1'", "attribute android:zz not found"},
      {"p='@com.no:string/zz'",
       "resource com.no:string/zz not found: no package 'com.no' is loaded"},
  };
  for (const auto& [attribute, error] : cases) {
    EXPECT_EQ(errorsIn("a$b.xml", attribute + "/>"), Errors{"1: " + error}) << attribute;
  }

  // A file with no '$' in its name.
  EXPECT_EQ(errorsIn("d.xml", "app:zz='1' a:zz='1' p='@string/zz' q='@a:string/s' r='@macro/m'/>"),
            (Errors{"1: resource string/zz not found", "1: resource a:string/s not found",
                    "1: failed to find definition for macro/m", "1: attribute zz not found",
                    "1: attribute a:zz not found"}));
}

// `depth` times `open` and then `close`, with `body` in the middle.
std::string nested(int depth, const std::string& open, const std::string& close,
                   const std::string& body = "") {
  std::string out;
  for (int i = 0; i < depth; i++) out += open;
  out += body;
  for (int i = 0; i < depth; i++) out += close;
  return out;
}

// An XML file is an error past some depth, however deep it is: nothing runs out of stack, not even
// of the 1 MB of a thread on Windows (#300).
TEST(ResourceTable, DeepXmlFiles) {
  const std::string head =
      "<a xmlns:android='http://schemas.android.com/apk/res/android' "
      "xmlns:aapt='http://schemas.android.com/aapt'>";
  const std::string linked =
      "failed to parse proto XML: elements, and the text and xmlns in them, are nested more than "
      "50 deep";
  const std::string file = "elements are nested more than 2000 deep";
  const struct {
    std::string xml;
    std::string message;
  } cases[] = {
      {nested(51, "<a>", "</a>"), linked},
      {nested(2000, "<a>", "</a>"), linked},
      {nested(2000, "<a x='@+id/1b'>", "</a>"), "id 'id/1b' has an invalid entry name"},
      {nested(2001, "<a>", "</a>"), file},
      {nested(20000, "<a x='@+id/b'>", "</a>"), file},
      {nested(200000, "<a>", "</a>", "text"), file},
      {head + nested(1500, "<b>", "</b>", "<aapt:attr name='x'><b/></aapt:attr>") + "</a>", linked},
      {head + nested(20000, "<b><aapt:attr name='x'>", "</aapt:attr></b>", "<b/>") + "</a>", file},
      {head + nested(20000, "<b android:featureFlag='com.f'>", "</b>") + "</a>", file},
  };
  for (const auto& [xml, message] : cases) {
    SCOPED_TRACE(xml.substr(0, 100) + " " + std::to_string(xml.size()));
    TempDir dir;
    ResourceTable table;
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(load(table, dir, {{"drawable/d.xml", xml}}, "com.example", 0x7f, &errors));
    ASSERT_FALSE(errors.empty());
    EXPECT_EQ(errors[0].message, message);
  }

  // As many <aapt:attr>s in one another as aapt2 takes on Windows.
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(
      load(table, dir,
           {{"drawable/d.xml",
             head + nested(695, "<b><aapt:attr name='x'>", "</aapt:attr></b>", "<b/>") + "</a>"}},
           "com.example", 0x7f, &errors))
      << errorsOf(errors);
  EXPECT_EQ(table.package("com.example")->files.size(), 696u);
}

// Of the files of a type that are too deep, aapt2 link names the first by name, then by
// configuration, and links no file of the type, nor any after them.
TEST(ResourceTable, DeepXmlFileStopsTheLink) {
  TempDir dir;
  ResourceTable table;
  std::vector<Diagnostic> errors;
  const std::string deep = nested(50, "<a>\n", "</a>");
  const std::string missing = "<a x='@string/m'/>";
  EXPECT_FALSE(load(table, dir,
                    {{"anim/a.xml", missing},
                     {"drawable/a.xml", missing},
                     {"drawable/c.xml", deep},
                     {"drawable-land/b.xml", deep},
                     {"drawable-port/b.xml", deep},
                     {"layout/a.xml", missing}},
                    "com.example", 0x7f, &errors));
  ASSERT_EQ(errors.size(), 2u) << errorsOf(errors);
  EXPECT_EQ(errors[0].message, "resource string/m not found");
  EXPECT_EQ(errors[0].file.parent_path().filename(), "anim");
  EXPECT_NE(errors[1].message.find("failed to parse proto XML"), std::string::npos);
  EXPECT_EQ(errors[1].file.filename(), "b.xml");
  EXPECT_EQ(errors[1].file.parent_path().filename(), "drawable-port");
  EXPECT_EQ(errors[1].line, 50);
}

// The dump writes numbers as printf does in the C locale, whatever the host app set.
TEST(TableDump, NumbersIgnoreTheLocale) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(load(table, dir,
                   {{"values/v.xml",
                     "<resources><dimen name='d'>16.5dp</dimen>"
                     "<dimen name='f'>1.5</dimen><dimen name='z'>0</dimen>"
                     "<fraction name='p'>50%</fraction></resources>"}}));
  test::DecimalCommaLocale comma;
  HYDROID_NEED_DECIMAL_COMMA(comma);
  std::ostringstream out;
  dump(out, table);
  for (const char* number : {"16.500000dp", "() 1.5\n", "0.000000e+00", "0.500000%"}) {
    EXPECT_NE(out.str().find(number), std::string::npos) << number << " in\n" << out.str();
  }
}

// One package is dumped as it is in the dump of its table.
TEST(TableDump, OfOnePackage) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(
      load(table, dir,
           {{"values/v.xml",
             "<resources><bool name='b'>true</bool><public type='bool' name='b'/></resources>"}},
           "com.lib", 0x7e));
  ASSERT_TRUE(
      load(table, dir,
           {{"values/v.xml", "<resources><bool name='c'>@com.lib:bool/b</bool></resources>"}}));
  std::string each;
  for (const Package& p : table.packages()) {
    std::ostringstream one;
    dump(one, p);
    EXPECT_EQ(one.str().find("Package name=" + p.name + " "), 0u) << one.str();
    each += one.str();
  }
  std::ostringstream all;
  dump(all, table);
  EXPECT_EQ(all.str(), each);
}

TEST(TableDump, EmptyTableDumpsNothing) {
  ResourceTable table;
  std::ostringstream out;
  dump(out, table);
  EXPECT_EQ(out.str(), "");
}

}  // namespace
}  // namespace hydroid::res
