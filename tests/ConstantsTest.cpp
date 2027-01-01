// The constants of hydroid-rc (tools/hydroid-rc/Constants.h): those of aapt2's R.txt,
// golden/aapt2/r.txt by scripts/golden/gen_aapt2_r.py, and what each language makes of their names.
// That the files compile is for tests/constants/ to say.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "AndroidLibraries.h"
#include "Constants.h"
#include "Framework.h"
#include "HrtFile.h"
#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::rc {
namespace {

using res::Diagnostic;
using res::Package;
using res::ResId;
using res::ResourceTable;
using res::test::frameworkTable;
using res::test::HrtTable;
using res::test::TempDir;

constexpr Language kLanguages[] = {Language::Swift, Language::Cpp, Language::CSharp};

std::string hex(ResId id) {
  char text[16];
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(id));
  return text;
}

// The name that aapt2 has in R.txt for a resource or a package, which Java may not take.
std::string aapt2Name(std::string name) {
  std::replace_if(name.begin(), name.end(), [](char c) { return c == '.' || c == '-'; }, '_');
  return name;
}

// The lines of `constants` as aapt2 writes them to R.txt, sorted.
std::vector<std::string> rTxt(const Constants& constants) {
  std::vector<std::string> lines;
  for (const Constants::Type& type : constants.types) {
    for (const Constants::Resource& resource : type.resources) {
      lines.push_back(std::string("int ") + res::toString(type.type) + ' ' +
                      aapt2Name(resource.name) + ' ' + hex(resource.id));
    }
  }
  for (const Constants::Styleable& styleable : constants.styleables) {
    const std::string name = aapt2Name(styleable.name);
    std::string ids;
    for (size_t i = 0; i < styleable.attrs.size(); i++) {
      const Constants::Styleable::Attr& attr = styleable.attrs[i];
      ids += (i == 0 ? " " : ", ") + hex(attr.id);
      EXPECT_TRUE(attr.hasPlace) << name << ' ' << attr.name;
      lines.push_back("int styleable " + name + '_' +
                      (attr.package.empty() ? "" : aapt2Name(attr.package) + '_') +
                      aapt2Name(attr.name) + ' ' + std::to_string(i));
    }
    lines.push_back("int[] styleable " + name + " {" + ids + " }");
  }
  std::sort(lines.begin(), lines.end());
  return lines;
}

// Those that aapt2 wrote for `package`, sorted.
std::vector<std::string> goldenRTxt(const std::string& package) {
  std::ifstream in(HYDROID_AAPT2_R, std::ios::binary);
  EXPECT_TRUE(in) << "cannot open " << HYDROID_AAPT2_R;
  std::vector<std::string> lines;
  bool isOf = false;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("# ", 0) == 0) {
      isOf = line == "# " + package;
    } else if (isOf) {
      lines.push_back(line);
    }
  }
  std::sort(lines.begin(), lines.end());
  return lines;
}

// Adds the folder `res`, which must load.
void add(ResourceTable& table, const std::filesystem::path& res, const std::string& package) {
  std::vector<Diagnostic> errors;
  const bool added = package == "android"
                         ? table.addFramework(res, &errors)
                         : table.addPackage(res, package, res::kAppPackageId, &errors);
  std::ostringstream why;
  for (const Diagnostic& d : errors) why << "\n  " << d;
  ASSERT_TRUE(added) << why.str();
}

// The constants of `package` are those of aapt2, also of a .hrt file, which has the attributes of a
// styleable in the order written.
void expectLikeAapt2(const ResourceTable& table, const std::string& package) {
  const std::vector<std::string> expected = goldenRTxt(package);
  ASSERT_GT(expected.size(), 20U);
  EXPECT_EQ(rTxt(constantsOf(table, *table.package(package))), expected);
  const HrtTable read(table);
  EXPECT_EQ(rTxt(constantsOf(read.table, *read.table.package(package))), expected);
}

// Every constant is what ResourceTable::find gives for the name, in the code of each language: its
// lines of an id have those, with the names, in the order of `constants`.
void expectFound(const ResourceTable& table, const Package& package) {
  struct Expected {
    std::string name;
    std::string id;
  };
  const Constants constants = constantsOf(table, package);
  std::vector<Expected> found;
  for (const Constants::Type& type : constants.types) {
    for (const Constants::Resource& resource : type.resources) {
      const std::optional<ResId> id = table.find(package.name, type.type, resource.name);
      ASSERT_TRUE(id) << res::toString(type.type) << '/' << resource.name;
      found.push_back({fieldName(resource.name), hex(*id)});
    }
  }
  const std::map<Language, std::string> declarations = {
      {Language::Swift, "static let "},
      {Language::Cpp, "inline constexpr ::std::uint32_t "},
      {Language::CSharp, "public const uint "},
  };
  for (const auto& [language, declaration] : declarations) {
    std::vector<std::string> errors;
    const std::optional<std::string> code = codeOf(constants, language, {}, errors);
    ASSERT_TRUE(code) << errors[0];
    std::istringstream lines(*code);
    size_t count = 0;
    for (std::string line; std::getline(lines, line);) {
      const size_t at = line.find(declaration);
      // In Swift a styleable and its places are declared so too.
      if (at == std::string::npos ||
          (language == Language::Swift && line.find(": Swift.UInt32 = ") == std::string::npos)) {
        continue;
      }
      ASSERT_LT(count, found.size()) << line;
      const Expected& expected = found[count++];
      const size_t start = at + declaration.size();
      const std::string name = line.substr(start, line.find_first_of(" :", start) - start);
      // With what makes an identifier of it: backticks, an @ or an underscore.
      EXPECT_NE(name.find(expected.name), std::string::npos) << line;
      EXPECT_LE(name.size(), expected.name.size() + 2) << line;
      EXPECT_EQ(line.substr(line.rfind("0x"), 10), expected.id) << line;
    }
    EXPECT_EQ(count, found.size()) << declaration;
  }
}

TEST(Constants, AreThoseOfAapt2) {
  ResourceTable table;
  ASSERT_NO_FATAL_FAILURE(add(table, HYDROID_TABLE_RES_DIR, "com.itechnika.hydroid.table"));
  expectLikeAapt2(table, "com.itechnika.hydroid.table");
  expectFound(table, table.packages().back());

  ResourceTable names;
  ASSERT_NO_FATAL_FAILURE(add(names, HYDROID_CONSTANTS_DIR "/framework", "android"));
  ASSERT_NO_FATAL_FAILURE(add(names, HYDROID_CONSTANTS_DIR "/res", "com.example"));
  expectLikeAapt2(names, "com.example");
  expectFound(names, names.packages().back());
  ASSERT_TRUE(names.addPackage(HYDROID_CONSTANTS_DIR "/files", "com.example.files", 0x80));
  expectFound(names, names.packages().back());
}

// Those of the framework are what is public there, as in android.R, and no two of them clash. A
// styleable has every one of its attributes, and a constant for the place of a public one alone.
TEST(Constants, OfTheFrameworkAndAnApp) {
  ResourceTable table = frameworkTable();
  const Package& android = table.packages().back();
  expectFound(table, android);
  const Constants constants = constantsOf(table, android);
  size_t count = 0;
  for (const Constants::Type& type : constants.types) {
    for (const Constants::Resource& resource : type.resources) {
      EXPECT_TRUE(android.entry(resource.id)->isPublic) << resource.name;
    }
    count += type.resources.size();
  }
  EXPECT_GT(count, 3000U);
  EXPECT_GT(constants.styleables.size(), 100U);
  size_t hidden = 0;
  for (const Constants::Styleable& styleable : constants.styleables) {
    for (const Constants::Styleable::Attr& attr : styleable.attrs) {
      EXPECT_EQ(attr.hasPlace, android.entry(attr.id)->isPublic) << styleable.name << attr.name;
      if (!attr.hasPlace) hidden++;
    }
  }
  EXPECT_GT(hidden, 100U);

  ASSERT_NO_FATAL_FAILURE(add(table, HYDROID_TEST_RES_DIR, "com.itechnika.hydroid.golden"));
  expectLikeAapt2(table, "com.itechnika.hydroid.golden");
}

// A table of one values file, as the package com.example.
ResourceTable tableOf(const std::string& body) {
  const TempDir dir;
  dir.write("values/v.xml", "<resources>" + body + "</resources>");
  ResourceTable table;
  add(table, dir.path(), "com.example");
  return table;
}

std::string codeOf(const ResourceTable& table, Language language, const CodeOptions& options = {}) {
  std::vector<std::string> errors;
  const std::optional<std::string> code =
      codeOf(constantsOf(table, table.packages().back()), language, options, errors);
  for (const std::string& error : errors) ADD_FAILURE() << error;
  return code.value_or("");
}

// One R has what is of the app and of every library merged into it, with no two of a name, and the
// styleables that aapt2 wrote to the R.txt of that app.
TEST(Constants, OfAnAppWithLibraries) {
  if (res::test::androidLibraries().libraries.empty()) GTEST_SKIP() << "no library is fetched";
  ResourceTable table = frameworkTable();
  ASSERT_NO_FATAL_FAILURE(res::test::addLibrariesApp(table, res::kAppPackageId));
  ASSERT_NE(table.package(res::test::kLibrariesPackage), nullptr);
  const Package& app = table.packages().back();
  expectFound(table, app);
  const std::string code = codeOf(table, Language::Cpp);
  for (const char* name : {" Theme_AppCompat = ", " Theme_Material3_DayNight = ",
                           " MaterialButton = ", " MaterialButton_android_insetLeft = "}) {
    EXPECT_NE(code.find(name), std::string::npos) << name;
  }

  std::ifstream in(HYDROID_LIBRARIES_STYLEABLES, std::ios::binary);
  std::vector<std::string> expected;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("# ", 0) != 0) expected.push_back(line);
  }
  ASSERT_GT(expected.size(), 150U);
  std::sort(expected.begin(), expected.end());
  std::vector<std::string> styleables;
  for (const std::string& line : rTxt(constantsOf(table, app))) {
    if (line.rfind("int[] ", 0) == 0) styleables.push_back(line);
  }
  EXPECT_EQ(styleables, expected);
}

// The whole file of each language, with a name that is a keyword of Java too, which no app of
// Android can have.
TEST(Constants, FileOfEachLanguage) {
  const ResourceTable table = tableOf(
      "<string name='title'>x</string><string name='default'>x</string><bool name='on'>true</bool>"
      "<style name='Theme.App' parent=''/><attr name='b'/><attr name='a'/>"
      "<declare-styleable name='MyView'><attr name='b'/><attr name='a'/></declare-styleable>");
  const std::string about =
      "// Made by hydroid-rc: do not edit. The ids are those of the .hrt file made of the same "
      "resources, and of no other. A file that is linked again as it loads (relink) may get "
      "others: its resources are found by name.\n\n";
  EXPECT_EQ(codeOf(table, Language::Swift), about + R"(enum R {
    enum attr {
        static let a: Swift.UInt32 = 0x7f010000
        static let b: Swift.UInt32 = 0x7f010001
    }
    enum bool {
        static let on: Swift.UInt32 = 0x7f020000
    }
    enum string {
        static let `default`: Swift.UInt32 = 0x7f030000
        static let title: Swift.UInt32 = 0x7f030001
    }
    enum style {
        static let Theme_App: Swift.UInt32 = 0x7f040000
    }
    enum styleable {
        static let MyView: [Swift.UInt32] = [0x7f010000, 0x7f010001]
        static let MyView_a: Swift.Int = 0
        static let MyView_b: Swift.Int = 1
    }
}
)");
  EXPECT_EQ(codeOf(table, Language::Cpp, {{"app", "views"}, true}), about + R"(#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace app::views::R {

// The attributes of a <declare-styleable>, as hydroid::res::obtainStyledAttributes takes them, and
// with data() and size() hydroid_res_obtain_styled_attributes.
template <::std::size_t N>
struct Styleable {
  ::std::array<::std::uint32_t, N> ids;

  constexpr const ::std::uint32_t* data() const { return ids.data(); }
  constexpr ::std::size_t size() const { return N; }
  operator ::std::vector<::std::uint32_t>() const { return {ids.begin(), ids.end()}; }
};

namespace attr {
inline constexpr ::std::uint32_t a = 0x7f010000;
inline constexpr ::std::uint32_t b = 0x7f010001;
}  // namespace attr

namespace bool_ {
inline constexpr ::std::uint32_t on = 0x7f020000;
}  // namespace bool_

namespace string {
inline constexpr ::std::uint32_t default_ = 0x7f030000;
inline constexpr ::std::uint32_t title = 0x7f030001;
}  // namespace string

namespace style {
inline constexpr ::std::uint32_t Theme_App = 0x7f040000;
}  // namespace style

namespace styleable {
inline constexpr ::app::views::R::Styleable<2> MyView = {{{0x7f010000, 0x7f010001}}};
inline constexpr ::std::size_t MyView_a = 0;
inline constexpr ::std::size_t MyView_b = 1;
}  // namespace styleable

}  // namespace app::views::R
)");
  EXPECT_EQ(codeOf(table, Language::CSharp, {{"App", "Views"}, true}),
            "// <auto-generated/>\n" + about + R"(#pragma warning disable 0108, 1591

namespace App.Views
{
    public static class R
    {
        public static class Attr
        {
            public const uint a = 0x7f010000;
            public const uint b = 0x7f010001;
        }
        public static class Bool
        {
            public const uint on = 0x7f020000;
        }
        public static class String
        {
            public const uint @default = 0x7f030000;
            public const uint title = 0x7f030001;
        }
        public static class Style
        {
            public const uint Theme_App = 0x7f040000;
        }
        public static class Styleable
        {
            public static readonly uint[] MyView = { 0x7f010000, 0x7f010001 };
            public const int MyView_a = 0;
            public const int MyView_b = 1;
        }
    }
}
)");
  // Not public, and in Swift in an enum of the name.
  const std::string swift = codeOf(table, Language::Swift, {{"app"}, true});
  EXPECT_NE(swift.find("\npublic enum app {\n    public enum R {\n        public enum attr {\n"
                       "            public static let a: Swift.UInt32 = 0x7f010000\n"),
            std::string::npos)
      << swift;
  EXPECT_NE(codeOf(table, Language::CSharp).find("\ninternal static class R\n{\n"),
            std::string::npos);
}

// The attributes of another package have its name before theirs, and one given twice has the last
// of its places, as in R.java.
TEST(Constants, StyleableOfAttributesOfOthers) {
  const TempDir lib;
  lib.write("values/v.xml",
            "<resources><attr name='far'/><public type='attr' name='far'/>"
            "</resources>");
  const TempDir app;
  app.write("values/v.xml",
            "<resources><attr name='own'/><declare-styleable name='V'><attr name='own'/>"
            "<attr name='com.my_lib:far'/><attr name='own'/></declare-styleable></resources>");
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(lib.path(), "com.my_lib", 0x80, &errors)) << errors[0];
  ASSERT_TRUE(table.addPackage(app.path(), "com.example", 0x7f, &errors)) << errors[0];
  const std::string code = codeOf(table, Language::Cpp);
  EXPECT_NE(code.find("Styleable<3> V = {{{0x7f010000, 0x7f010000, 0x80010000}}};\n"
                      "inline constexpr ::std::size_t V_own = 1;\n"
                      "inline constexpr ::std::size_t V_com_my_lib_far = 2;\n}"),
            std::string::npos)
      << code;
}

// The place of an attribute that is not public is skipped, and that of the next one is its own.
TEST(Constants, StyleableOfPrivateAttributes) {
  const TempDir dir;
  dir.write("values/v.xml",
            "<resources><public type='attr' name='a' id='0x01010001'/>"
            "<public type='attr' name='c' id='0x01010003'/>"
            "<attr name='a'/><attr name='c'/><attr name='hidden'/>"
            "<declare-styleable name='V'><attr name='hidden'/><attr name='c'/><attr name='a'/>"
            "</declare-styleable></resources>");
  ResourceTable table;
  ASSERT_NO_FATAL_FAILURE(add(table, dir.path(), "android"));
  const ResId hidden = *table.find("android:attr/hidden");
  const Constants constants = constantsOf(table, table.packages().back());
  ASSERT_EQ(constants.styleables.size(), 1U);
  ASSERT_EQ(constants.styleables[0].attrs.size(), 3U);
  for (const Language language : kLanguages) {
    const std::string code = codeOf(table, language);
    EXPECT_NE(code.find(hex(hidden)), std::string::npos) << code;
    EXPECT_EQ(code.find("hidden"), std::string::npos) << code;
    for (size_t i = 0; i < 3; i++) {
      const Constants::Styleable::Attr& attr = constants.styleables[0].attrs[i];
      if (attr.id == hidden) continue;
      const std::string place = " V_" + attr.name +
                                (language == Language::Swift ? ": Swift.Int = " : " = ") +
                                std::to_string(i);
      EXPECT_NE(code.find(place), std::string::npos) << place << '\n' << code;
    }
  }
}

// A character that an identifier of one of the languages cannot have is one underscore, and so is
// each byte of what is no UTF-8, as the name of a file on Linux may be.
TEST(Constants, FieldNames) {
  const std::pair<const char*, const char*> names[] = {
      {"Theme.App", "Theme_App"},
      {"with-dash", "with_dash"},
      {"a b$c", "a_b_c"},
      {"1st", "1st"},
      {"\xed\x95\x9c\xea\xb8\x80", "\xed\x95\x9c\xea\xb8\x80"},  // U+D55C U+AE00
      {"\xc3\xa9\xd9\xa1", "\xc3\xa9\xd9\xa1"},                  // U+00E9 U+0661
      {"a\xe2\x80\x93z", "a_z"},                                 // U+2013
      {"\xf0\x9f\x98\x80", "_"},                                 // U+1F600
      {"\xf0\x90\x90\x80", "_"},                                 // U+10400, a letter
      // XID_Continue, and not in an identifier of C#: U+00B7, U+0387, U+1369, U+1371, U+19DA,
      // U+2118 and U+212E.
      {"\xc2\xb7z", "_z"},
      {"\xce\x87z", "_z"},
      {"\xe1\x8d\xa9z", "_z"},
      {"\xe1\x8d\xb1z", "_z"},
      {"\xe1\xa7\x9az", "_z"},
      {"\xe2\x84\x98z", "_z"},
      {"\xe2\x84\xaez", "_z"},
      // No UTF-8: 0xb5 alone is not U+00B5, and one cut short or too long is the bytes it has.
      {"\xb5z", "_z"},
      {"a\xff", "a_"},
      {"\xed\x95", "__"},
      {"\xc0\xae", "__"},
  };
  for (const auto& [name, field] : names) EXPECT_EQ(fieldName(name), field) << name;
}

// What an identifier can have, but not first, has an underscore before it: U+0661 is a digit, and
// U+1885 a letter to aapt2, and in C# a mark.
TEST(Constants, FirstCharacters) {
  const std::string digit = "\xd9\xa1";
  const std::string mark = "\xe1\xa2\x85";
  const std::string letter = "\xec\x95\x88";
  const TempDir dir;
  dir.write("values/v.xml", "<resources><string name='" + mark + "'>x</string></resources>");
  ResourceTable table;
  ASSERT_NO_FATAL_FAILURE(add(table, dir.path(), "com.example"));
  Constants constants = constantsOf(table, table.packages().back());
  ASSERT_EQ(constants.types.size(), 1U);
  for (const std::string& name : {digit, letter, std::string("1")}) {
    constants.types[0].resources.push_back({name, 0x7f010009});
  }
  for (const Language language : kLanguages) {
    std::vector<std::string> errors;
    const std::string code = codeOf(constants, language, {}, errors).value_or("");
    for (const std::string& name : {" _" + digit, " _" + mark, ' ' + letter, std::string(" _1")}) {
      EXPECT_NE(code.find(name + (language == Language::Swift ? ": " : " = ")), std::string::npos)
          << name << '\n'
          << code;
    }
  }
}

// In C++ what is a macro with its underscore gets another.
TEST(Constants, Macros) {
  const std::string code =
      codeOf(tableOf("<string name='THIS'>x</string><string name='None'>x</string>"
                     "<string name='none'>x</string>"),
             Language::Cpp);
  for (const char* name : {" THIS__ = ", " None_ = ", " none = "}) {
    EXPECT_NE(code.find(name), std::string::npos) << code;
  }
}

// Two that would have one name are an error that has both, in the languages where they do.
TEST(Constants, OneNameOfTwoIsAnError) {
  const auto errorsOf = [](const std::string& body, Language language) {
    const ResourceTable table = tableOf(body);
    std::vector<std::string> errors;
    const bool isCode =
        codeOf(constantsOf(table, table.packages().back()), language, {}, errors).has_value();
    EXPECT_EQ(isCode, errors.empty());
    return errors;
  };
  using Errors = std::vector<std::string>;
  const std::string dots = "<string name='a.b'>x</string><string name='a_b'>x</string>";
  EXPECT_EQ(errorsOf(dots, Language::Swift),
            Errors{"string/a.b and string/a_b would both be R.string.a_b: rename one"});
  EXPECT_EQ(errorsOf(dots, Language::Cpp),
            Errors{"string/a.b and string/a_b would both be R::string::a_b: rename one"});
  EXPECT_EQ(errorsOf(dots, Language::CSharp),
            Errors{"string/a.b and string/a_b would both be R.String.a_b: rename one"});

  // Of two types they are two.
  const std::string types = "<string name='a.b'>x</string><bool name='a_b'>true</bool>";
  // A word that one language alone has.
  const std::string words = "<string name='delete'>x</string><string name='delete_'>x</string>";
  for (const Language language : kLanguages) {
    EXPECT_EQ(errorsOf(types, language), Errors{});
    const Errors of = errorsOf(words, language);
    if (language == Language::Cpp) {
      EXPECT_EQ(of, Errors{"string/delete and string/delete_ would both be R::string::delete_: "
                           "rename one"});
    } else {
      EXPECT_EQ(of, Errors{});
    }
  }

  // A styleable, and the place of an attribute of another.
  EXPECT_EQ(errorsOf("<attr name='c'/><declare-styleable name='A.B'><attr name='c'/>"
                     "</declare-styleable><declare-styleable name='A.B.c'/>",
                     Language::Swift),
            Errors{"c of styleable/A.B and styleable/A.B.c would both be R.styleable.A_B_c: "
                   "rename one"});
}

TEST(Constants, Namespaces) {
  using Parts = std::vector<std::string>;
  EXPECT_EQ(parseNamespace("app"), Parts{"app"});
  EXPECT_EQ(parseNamespace("App.My_Views.v2"), (Parts{"App", "My_Views", "v2"}));
  for (const char* no : {"", ".", "a.", ".a", "a..b", "a::b", "a-b", "a b", "1a", "a.1",
                         "\xf0\x9f\x98\x80", "a\xe2\x80\x93z", "\xd9\xa1z", "a\xff"}) {
    EXPECT_EQ(parseNamespace(no), std::nullopt) << no;
  }
  const std::string korean = "\xed\x95\x9c\xea\xb8\x80";
  EXPECT_EQ(parseNamespace("app." + korean), (Parts{"app", korean}));

  // The types of Swift are in the module Swift, which an enum of the name would hide.
  const ResourceTable table = tableOf("<string name='Swift'>x</string>");
  const Constants constants = constantsOf(table, table.packages().back());
  for (const Language language : kLanguages) {
    std::vector<std::string> errors;
    const bool isCode = codeOf(constants, language, {{"app", "Swift"}, false}, errors).has_value();
    EXPECT_EQ(isCode, language != Language::Swift);
    EXPECT_EQ(errors.size(), isCode ? 0U : 1U);
  }
}

}  // namespace
}  // namespace hydroid::rc
