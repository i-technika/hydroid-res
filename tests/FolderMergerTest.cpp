// The res/ folders of an app's libraries merged into its own (LoadOptions::libraries). What each
// test wants is what the Android Gradle plugin 9.5.1 made of the same folders, in two library
// modules of an app, as `aapt2 dump resources` showed; where the plugin fails, it is an error here.
// Aapt2TableTest merges AppCompat and Material Components.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "HrtFile.h"
#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.probe";

// The files of the three folders, low/, high/ and app/, each by its path in them. The body of a
// values file is written without its <resources>.
using Files = std::map<std::string, std::string>;

// The app, with high/ over low/ as its libraries.
class Merged {
 public:
  explicit Merged(const Files& files) {
    for (const char* folder : {"low", "high", "app"}) {
      std::filesystem::create_directories(dir_.path() / folder);
    }
    for (const auto& [path, text] : files) {
      const bool values = path.find("/values") != std::string::npos;
      dir_.write(path, values ? "<resources>" + text + "</resources>\n" : text);
    }
    LoadOptions options;
    options.libraries = {dir_.path() / "high", dir_.path() / "low"};
    loaded_ = table_.addPackage(dir_.path() / "app", kPackage, kAppPackageId, options, &errors_);
  }

  bool loaded() const { return loaded_; }
  const std::vector<Diagnostic>& errors() const { return errors_; }
  const Package& package() const { return *table_.package(kPackage); }
  const TempDir& dir() const { return dir_; }

  std::string messages() const {
    std::ostringstream out;
    for (const Diagnostic& d : errors_) out << d << "\n";
    return out.str();
  }

  // The values of a resource as aapt2 dumps them, "() #ff111111", one after another with " | "
  // between their lines; "none" if there is no such resource.
  std::string operator[](const std::string& name) const {
    if (!loaded_) return "not loaded: " + messages();
    return valuesOf(package(), name);
  }

  static std::string valuesOf(const Package& package, const std::string& name) {
    std::stringstream text;
    dump(text, package);
    std::optional<std::string> out;
    for (std::string line; std::getline(text, line);) {
      const size_t start = std::min(line.find_first_not_of(' '), line.size());
      if (line.compare(start, 11, "resource 0x") == 0) {
        if (out) break;
        // "resource 0x7f010000 string/a"
        const size_t at = line.find(' ', start + 11) + 1;
        if (line.substr(at, line.find(' ', at) - at) == name) out.emplace();
      } else if (out && line.compare(0, 6, "      ") == 0) {
        *out += (out->empty() ? "" : " | ") + line.substr(start);
      }
    }
    return out.value_or("none");
  }

  // The names of the attributes of a styleable, in their order.
  std::string attrsOf(const std::string& styleable) const {
    if (!loaded_) return "not loaded: " + messages();
    const std::optional<ResId> id = table_.find(kPackage, ResType::Styleable, styleable);
    if (!id) return "none";
    std::string out;
    const Value& value = package().entry(*id)->candidates.at(0).value;
    for (const ResId attr : package().styleables.at(value.index()).attrs) {
      const std::string name = table_.nameOf(attr).value_or("?");
      out += (out.empty() ? "" : " ") + name.substr(name.find('/') + 1);
    }
    return out;
  }

 private:
  TempDir dir_;
  ResourceTable table_;
  std::vector<Diagnostic> errors_;
  bool loaded_ = false;
};

std::string selector(const std::string& color) {
  return "<selector xmlns:android=\"http://schemas.android.com/apk/res/android\"><item "
         "android:color=\"" +
         color + "\"/></selector>";
}
// An element of the name `id`, with that id.
std::string withId(const std::string& id) {
  return "<" + id + " xmlns:android=\"http://schemas.android.com/apk/res/android\" " +
         "android:id=\"@+id/" + id + "\"/>";
}

TEST(FolderMerger, TakesTheValueOfTheAppThenOfTheFirstLibrary) {
  const Merged m({
      {"low/values/v.xml",
       "<string name=\"all\">low</string><string name=\"both\">low</string>"
       "<string name=\"one\">low</string><string name=\"land\">low</string>"},
      {"low/values-land/v.xml", "<string name=\"all\">low land</string>"},
      {"high/values/other.xml",
       "<string name=\"all\">high</string>"
       "<string name=\"both\">high</string>"},
      {"high/values-land/v.xml", "<string name=\"land\">high land</string>"},
      {"app/values/v.xml", "<string name=\"all\">app</string>"},
  });
  // Each configuration for itself.
  EXPECT_EQ(m["string/all"], "() \"app\" | (land) \"low land\"");
  EXPECT_EQ(m["string/both"], "() \"high\"");
  EXPECT_EQ(m["string/one"], "() \"low\"");
  EXPECT_EQ(m["string/land"], "() \"low\" | (land) \"high land\"");
}

TEST(FolderMerger, ReplacesStylesPluralsAndArraysAsAWhole) {
  const Merged m({
      {"low/values/v.xml",
       "<attr name=\"n\" format=\"integer\"/><attr name=\"r\" format=\"reference\"/>"
       "<style name=\"P\"/>"
       "<style name=\"S\" parent=\"P\"><item name=\"n\">1</item>"
       "<item name=\"r\">@+id/of_low</item></style>"
       "<plurals name=\"pl\"><item quantity=\"one\">1</item><item quantity=\"other\">2</item>"
       "</plurals>"
       "<string-array name=\"ar\"><item>1</item><item>2</item></string-array>"
       "<string name=\"p\" product=\"tablet\">lt</string><string name=\"p\">ld</string>"},
      {"high/values/v.xml",
       "<style name=\"S\"><item name=\"n\">2</item></style>"
       "<plurals name=\"pl\"><item quantity=\"other\">3</item></plurals>"
       "<string-array name=\"ar\"><item>3</item></string-array>"
       "<string name=\"p\">h</string>"},
  });
  const std::string style = m["style/S"];
  EXPECT_NE(style.find("size=1"), std::string::npos) << style;
  EXPECT_EQ(style.find("parent"), std::string::npos) << style;
  EXPECT_NE(style.find("=2"), std::string::npos) << style;
  EXPECT_EQ(m["plurals/pl"], "() (plurals) size=1 | other=\"3\"");
  EXPECT_NE(m["array/ar"].find("size=1"), std::string::npos) << m["array/ar"];
  EXPECT_EQ(m["string/p"], "() \"h\"");
  // The id is written only in the style that is gone.
  EXPECT_EQ(m["id/of_low"], "none");
}

// The plugin keeps a macro as any other value, and aapt2 reads it where it is named.
TEST(FolderMerger, TakesTheMacroOfTheFolderOverTheOthers) {
  const Merged m({
      {"low/values/v.xml",
       "<macro name=\"all\">#111</macro><macro name=\"low\">#111</macro>"
       "<color name=\"all\">@macro/all</color><color name=\"low\">@macro/low</color>"},
      {"high/values/v.xml", "<macro name=\"all\">#222</macro>"},
      {"app/values/v.xml", "<macro name=\"all\">#333</macro>"},
  });
  EXPECT_EQ(m["color/all"], "() #ff333333");
  EXPECT_EQ(m["color/low"], "() #ff111111");
}

TEST(FolderMerger, TakesAValueOfALibraryOverAFileOfAnother) {
  const Merged m({
      {"low/values/v.xml",
       "<color name=\"value_low\">#111</color>"
       "<color name=\"app_file\">#111</color>"},
      {"high/color/value_low.xml", selector("#222")},
      {"low/color/value_high.xml", selector("#111")},
      {"high/values/v.xml", "<color name=\"value_high\">#222</color>"},
      {"app/color/app_file.xml", selector("#333")},
      {"high/color/app_value.xml", selector("#222")},
      {"app/values/v.xml", "<color name=\"app_value\">#333</color>"},
  });
  EXPECT_EQ(m["color/value_low"], "() #ff111111");
  EXPECT_EQ(m["color/value_high"], "() #ff222222");
  EXPECT_EQ(m["color/app_file"], "() (file) res/color/app_file.xml type=XML");
  EXPECT_EQ(m["color/app_value"], "() #ff333333");
}

// The XML of the layout `name`, as aapt2 dumps it.
std::string treeOf(const Package& package, const std::string& name) {
  for (const Entry& entry : package.type(ResType::Layout)->entries) {
    if (entry.name != name) continue;
    std::ostringstream out;
    dump(out, xmlRoot(package, entry.candidates.at(0).value));
    return out.str();
  }
  return "none";
}

TEST(FolderMerger, TakesTheFileOfTheFirstLibraryAndKeepsTheIdsOfAll) {
  const Merged m({
      {"low/layout/a.xml", withId("a_low")},
      {"high/layout/a.xml", withId("a_high")},
      {"low/layout/b.xml", withId("b_low")},
      {"app/layout/b.xml", withId("b_app")},
      {"low/raw/r.txt", "low"},
      {"high/raw/r.bin", "high"},
      {"low/layout/one.xml", withId("one")},
  });
  EXPECT_EQ(m["layout/a"], "() (file) res/layout/a.xml type=XML");
  EXPECT_EQ(m["raw/r"], "() (file) res/raw/r.bin");
  for (const char* id : {"id/a_low", "id/a_high", "id/b_low", "id/b_app", "id/one"}) {
    EXPECT_NE(m[id], "none") << id;
  }
  ASSERT_TRUE(m.loaded());
  // The tree is of the file that is taken, not of the one of the same name.
  const std::string a = treeOf(m.package(), "a");
  EXPECT_NE(a.find("E: a_high"), std::string::npos) << a;
  const std::string b = treeOf(m.package(), "b");
  EXPECT_NE(b.find("E: b_app"), std::string::npos) << b;
}

TEST(FolderMerger, AddsTheAttrsOfAStyleable) {
  const Merged m({
      {"low/values/v.xml",
       "<declare-styleable name=\"V\"><attr name=\"l\" format=\"integer\"/>"
       "<attr name=\"b\" format=\"string\"/></declare-styleable>"},
      {"high/values/v.xml",
       "<declare-styleable name=\"V\"><attr name=\"b\"/><attr name=\"h\" format=\"color\"/>"
       "</declare-styleable>"
       // A view of one library that uses what another defines finds it as its own.
       "<declare-styleable name=\"W\"><attr name=\"l\"/><attr name=\"a\"/></declare-styleable>"},
      {"app/values/v.xml",
       "<declare-styleable name=\"V\"><attr name=\"a\" format=\"boolean\"/></declare-styleable>"},
  });
  EXPECT_EQ(m.attrsOf("V"), "l b h a");
  EXPECT_EQ(m.attrsOf("W"), "l a");
  EXPECT_EQ(m["attr/l"], "() (attr) type=integer");
  EXPECT_EQ(m["attr/b"], "() (attr) type=string");
  EXPECT_EQ(m["attr/a"], "() (attr) type=boolean");
}

std::string styleable(const std::string& name, const std::string& attr) {
  return "<declare-styleable name=\"" + name + "\">" + attr + "</declare-styleable>";
}

// Only those of values/ are merged by folder. Of values-land/ the last folder's is taken, and the
// <attr>s of the others are gone with it.
TEST(FolderMerger, ReplacesAStyleableOfAFolderWithQualifiers) {
  const std::string l = "<attr name=\"l\" format=\"integer\"/>";
  const std::string h = "<attr name=\"h\" format=\"integer\"/>";
  for (const char* over : {"high", "app"}) {
    SCOPED_TRACE(over);
    const Merged m({{"low/values-land/v.xml", styleable("V", l)},
                    {std::string(over) + "/values-land/v.xml", styleable("V", h)}});
    EXPECT_EQ(m.attrsOf("V"), "h");
    EXPECT_EQ(m["attr/l"], "none");
  }
  // What names one of those gone has an attr of any format.
  const Merged m(
      {{"low/values-land/v.xml", styleable("V", l) + styleable("W", "<attr name=\"l\"/>")},
       {"high/values-land/v.xml", styleable("V", h)}});
  EXPECT_EQ(m.attrsOf("V"), "h");
  EXPECT_EQ(m.attrsOf("W"), "l");
  EXPECT_EQ(m["attr/l"], "() (attr) type=any");
}

std::string attrs(const std::string& names) {
  std::string out;
  for (const char name : names) {
    out += "<attr name=\"" + std::string(1, name) + "\" format=\"integer\"/>";
  }
  return out;
}

// A styleable has no configuration, and aapt2 merges what is left of each, by name.
TEST(FolderMerger, AddsTheAttrsOfStyleablesOfOtherQualifiers) {
  const auto of = [](const Files& files) { return Merged(files).attrsOf("V"); };
  EXPECT_EQ(of({{"low/values/v.xml", styleable("V", attrs("lc"))},
                {"high/values-land/v.xml", styleable("V", attrs("h"))}}),
            "c h l");
  EXPECT_EQ(of({{"low/values-land/v.xml", styleable("V", attrs("l"))},
                {"high/values/v.xml", styleable("V", attrs("h"))}}),
            "h l");
  EXPECT_EQ(of({{"app/values/v.xml", styleable("V", attrs("z"))},
                {"app/values-land/v.xml", styleable("V", attrs("a"))}}),
            "a z");
  EXPECT_EQ(of({{"low/values/v.xml", styleable("V", attrs("b"))},
                {"low/values-land/v.xml", styleable("V", attrs("a"))},
                {"high/values/v.xml", styleable("V", attrs("z"))}}),
            "a b z");
  EXPECT_EQ(of({{"low/values-land/v.xml", styleable("V", attrs("mb"))},
                {"high/values-port/v.xml", styleable("V", attrs("ca"))}}),
            "a b c m");
  // Of values-land/ only that of high is left, so that no <attr> gives x a format.
  const Merged m({{"low/values-land/v.xml", styleable("V", attrs("x"))},
                  {"high/values-land/v.xml", styleable("V", attrs("y"))},
                  {"app/values/v.xml", styleable("V", attrs("z") + "<attr name=\"x\"/>")}});
  EXPECT_EQ(m.attrsOf("V"), "x y z");
  EXPECT_EQ(m["attr/x"], "() (attr) type=any");
}

// The plugin fails on two in one configuration of one folder, of the app or of a library, whether
// or not they are alike or another folder has one too.
TEST(FolderMerger, FailsOnTwoStyleablesOfAFolder) {
  const std::string a = styleable("V", attrs("a"));
  const std::string b = styleable("V", attrs("b"));
  const std::vector<std::pair<Files, std::string>> cases = {
      {{{"app/values/v.xml", a}, {"app/values/w.xml", b}}, "app/values/w.xml"},
      {{{"app/values/v.xml", a}, {"app/values/w.xml", a}}, "app/values/w.xml"},
      {{{"app/values/v.xml", a + b}}, "app/values/v.xml"},
      {{{"app/values-land/v.xml", a}, {"app/values-land/w.xml", b}}, "app/values-land/w.xml"},
      {{{"low/values/v.xml", a}, {"low/values/w.xml", b}}, "low/values/w.xml"},
      {{{"low/values/v.xml", a}, {"low/values/w.xml", b}, {"high/values/v.xml", b}},
       "low/values/w.xml"},
      {{{"low/values/v.xml", b}, {"app/values/v.xml", a}, {"app/values/w.xml", b}},
       "app/values/w.xml"},
  };
  for (size_t i = 0; i < cases.size(); i++) {
    SCOPED_TRACE(i);
    const Merged m(cases[i].first);
    EXPECT_FALSE(m.loaded());
    ASSERT_EQ(m.errors().size(), 1u) << m.messages();
    EXPECT_EQ(m.errors()[0].file, m.dir().path() / cases[i].second);
    EXPECT_EQ(m.errors()[0].message, "duplicate value for resource 'styleable/V' with config ''");
  }
}

// android:text is no attr of the app, whose own text is then defined by no <attr> with a format.
TEST(FolderMerger, DefinesNoAttrOfAnotherPackage) {
  for (const char* format : {" format=\"string\"", ""}) {
    SCOPED_TRACE(format);
    TempDir dir;
    dir.write("low/values/v.xml",
              "<resources>" +
                  styleable("V", "<attr name=\"android:text\"" + std::string(format) + "/>") +
                  "</resources>");
    dir.write("app/values/v.xml",
              "<resources>" + styleable("W", "<attr name=\"text\"/>") + "</resources>");
    LoadOptions options;
    options.libraries = {dir.path() / "low"};
    dir.write("android/values/v.xml",
              "<resources><attr name=\"text\" format=\"string\"/>"
              "<public type=\"attr\" name=\"text\"/></resources>");
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addPackage(dir.path() / "android", "android", kFrameworkPackageId, &errors))
        << errors[0];
    ASSERT_TRUE(table.addPackage(dir.path() / "app", kPackage, kAppPackageId, options, &errors))
        << errors[0];
    EXPECT_EQ(Merged::valuesOf(*table.package(kPackage), "attr/text"), "() (attr) type=any");
    const auto attrOf = [&](const char* name) {
      const std::optional<ResId> id = table.find(kPackage, ResType::Styleable, name);
      const Package& package = *table.package(kPackage);
      const Value& value = package.entry(id.value())->candidates.at(0).value;
      return package.styleables.at(value.index()).attrs.at(0);
    };
    EXPECT_EQ(attrOf("V"), table.find("android", ResType::Attr, "text").value());
    EXPECT_EQ(attrOf("W"), table.find(kPackage, ResType::Attr, "text").value());
  }
}

// Where a styleable is in both, the <attr> of the last library stays, with its format or without.
TEST(FolderMerger, KeepsTheFirstFormatOfAnAttrInAStyleable) {
  const std::string integer = "<attr name=\"x\" format=\"integer\"/>";
  const std::string string = "<attr name=\"x\" format=\"string\"/>";
  const std::string bare = "<attr name=\"x\"/>";
  EXPECT_EQ(Merged({{"low/values/v.xml", styleable("V", integer)},
                    {"high/values/v.xml", styleable("V", string)}})["attr/x"],
            "() (attr) type=integer");
  EXPECT_EQ(Merged({{"low/values/v.xml", styleable("V", bare)},
                    {"high/values/v.xml", styleable("V", integer)}})["attr/x"],
            "() (attr) type=any");
  EXPECT_EQ(Merged({{"low/values/v.xml", styleable("V", bare) + integer},
                    {"high/values/v.xml", styleable("V", integer)}})["attr/x"],
            "() (attr) type=integer");
}

// Of two that go together, the one in the styleable that comes last by its name.
TEST(FolderMerger, TakesTheAttrOfTheLastStyleable) {
  const std::string reference = "<attr name=\"x\" format=\"integer|reference\"/>";
  const std::string integer = "<attr name=\"x\" format=\"integer\"/>";
  EXPECT_EQ(Merged({{"low/values/v.xml", styleable("X2", reference)},
                    {"high/values/v.xml", styleable("X1", integer)}})["attr/x"],
            "() (attr) type=reference|integer");
  EXPECT_EQ(Merged({{"low/values/v.xml", styleable("X1", reference)},
                    {"high/values/v.xml", styleable("X2", integer)}})["attr/x"],
            "() (attr) type=integer");
}

// An <attr> of values-land/ is of the default configuration too, but of another file to compile,
// of which that of values/ comes last.
TEST(FolderMerger, TakesTheAttrOfTheDefaultFolder) {
  const std::string integer = "<attr name=\"x\" format=\"integer\"/>";
  const std::string string = "<attr name=\"x\" format=\"string\"/>";
  for (const char* over : {"high", "app"}) {
    EXPECT_EQ(Merged({{"low/values-land/v.xml", integer},
                      {std::string(over) + "/values/v.xml", string}})["attr/x"],
              "() (attr) type=string")
        << over;
  }
  // So it is in one folder, where they conflict without a library.
  const Files one = {{"app/values-land/v.xml", integer}, {"app/values/v.xml", string}};
  EXPECT_EQ(Merged(one)["attr/x"], "() (attr) type=string");
  EXPECT_EQ(Merged({{"app/values-land/v.xml", styleable("V", string)},
                    {"app/values/v.xml", styleable("V", integer)}})["attr/x"],
            "() (attr) type=integer");
}

TEST(FolderMerger, FailsOnAFileAndAValueOfAFolder) {
  const Merged m({{"app/color/x.xml", selector("#222")},
                  {"app/values-land/v.xml", "<color name=\"y\">#111</color>"},
                  {"app/values/v.xml", "<color name=\"x\">#111</color>"}});
  EXPECT_FALSE(m.loaded());
}

TEST(FolderMerger, FailsOnAttrsOfOtherFormats) {
  const std::string integer = "<attr name=\"x\" format=\"integer\"/>";
  const std::string string = "<attr name=\"x\" format=\"string\"/>";
  const std::string one = "<attr name=\"x\"><enum name=\"one\" value=\"1\"/></attr>";
  const std::vector<Files> cases = {
      {{"low/values/v.xml", styleable("X1", integer)},
       {"high/values/v.xml", styleable("X2", string)}},
      {{"low/values/v.xml", styleable("X1", integer)}, {"high/values/v.xml", string}},
      {{"low/values/v.xml", string}, {"high/values/v.xml", styleable("X1", integer)}},
      {{"low/values/v.xml", string}, {"app/values/v.xml", styleable("X1", integer)}},
      {{"low/values/v.xml", styleable("X1", integer)}, {"high/values/v.xml", "<attr name=\"x\"/>"}},
      {{"low/values/v.xml", styleable("X1", one)}, {"high/values/v.xml", styleable("X2", one)}},
  };
  for (size_t i = 0; i < cases.size(); i++) {
    const Merged m(cases[i]);
    EXPECT_FALSE(m.loaded()) << i;
    EXPECT_NE(m.messages().find("duplicate value for resource 'attr/x' with config ''"),
              std::string::npos)
        << i << ": " << m.messages();
  }
}

TEST(FolderMerger, TakesNoPublicOfALibrary) {
  const Merged m({
      {"low/values/v.xml",
       "<string name=\"s\">s</string><public type=\"string\" name=\"s\"/>"
       "<public type=\"id\" name=\"pub_low\"/><item type=\"id\" name=\"i\"/>"},
      {"high/values/v.xml", "<public type=\"string\" name=\"nowhere\"/>"},
      {"app/values/v.xml", "<string name=\"t\">t</string><public type=\"string\" name=\"t\"/>"},
  });
  ASSERT_TRUE(m.loaded()) << m.messages();
  std::ostringstream out;
  dump(out, m.package());
  EXPECT_EQ(out.str().find("string/s PUBLIC"), std::string::npos) << out.str();
  EXPECT_NE(out.str().find("string/t PUBLIC"), std::string::npos) << out.str();
  EXPECT_EQ(m["id/pub_low"], "none");
  EXPECT_NE(m["id/i"], "none");
}

// An error names the file in the folder of the library as it was given, by which one can tell the
// library.
TEST(FolderMerger, NamesTheFileOfALibraryInErrors) {
  const Merged broken({{"high/values/v.xml", "<string name=\"a\">\n"},
                       {"app/values/v.xml", "<string name=\"b\">b</string>"}});
  EXPECT_FALSE(broken.loaded());
  ASSERT_FALSE(broken.errors().empty());
  EXPECT_EQ(broken.errors()[0].file, broken.dir().path() / "high" / "values" / "v.xml");

  const Merged link({{"low/values/v.xml", "\n<string name=\"a\">@string/nowhere</string>"},
                     {"app/values/v.xml", "<string name=\"b\">b</string>"}});
  EXPECT_FALSE(link.loaded());
  ASSERT_FALSE(link.errors().empty());
  EXPECT_EQ(link.errors()[0].file, link.dir().path() / "low" / "values" / "v.xml");
  EXPECT_EQ(link.errors()[0].line, 2);

  const Merged layout(
      {{"high/layout/l.xml",
        "<a xmlns:app=\"http://schemas.android.com/apk/res-auto\" app:gone=\"1\"/>"},
       {"app/values/v.xml", "<string name=\"b\">b</string>"}});
  EXPECT_FALSE(layout.loaded());
  ASSERT_FALSE(layout.errors().empty());
  EXPECT_EQ(layout.errors()[0].file, layout.dir().path() / "high" / "layout" / "l.xml");

  const Merged twice({{"low/values/v.xml", "<string name=\"a\">1</string>"},
                      {"low/values/w.xml", "<string name=\"a\">2</string>"}});
  EXPECT_FALSE(twice.loaded()) << "two values in one folder";
  ASSERT_FALSE(twice.errors().empty());
  EXPECT_EQ(twice.errors()[0].file, twice.dir().path() / "low" / "values" / "w.xml");

  // One of two that is taken over is not looked at.
  const Merged over({{"low/values/v.xml", "<string name=\"a\">@string/nowhere</string>"},
                     {"app/values/v.xml", "<string name=\"a\">b</string>"}});
  EXPECT_TRUE(over.loaded()) << over.messages();
}

TEST(FolderMerger, FailsOnALibraryThatIsNotThere) {
  TempDir dir;
  dir.write("app/values/v.xml", "<resources><string name=\"a\">a</string></resources>");
  LoadOptions options;
  options.libraries = {dir.path() / "gone"};
  ResourceTable table;
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(table.addPackage(dir.path() / "app", kPackage, kAppPackageId, options, &errors));
  ASSERT_FALSE(errors.empty());
  EXPECT_EQ(errors[0].file, dir.path() / "gone");
}

// Also where it is written in two ways, and whether or not its files would conflict.
TEST(FolderMerger, FailsOnAFolderGivenTwice) {
  TempDir dir;
  dir.write("app/values/v.xml", "<resources><string name=\"a\">a</string></resources>");
  dir.write("values/values/v.xml", "<resources><string name=\"b\">b</string></resources>");
  dir.write("files/layout/l.xml", withId("x"));
  const std::filesystem::path app = dir.path() / "app";
  const auto errorsOf = [&](std::vector<std::filesystem::path> libraries) {
    LoadOptions options;
    options.libraries = std::move(libraries);
    ResourceTable table;
    std::vector<Diagnostic> errors;
    const bool loaded = table.addPackage(app, kPackage, kAppPackageId, options, &errors);
    EXPECT_EQ(loaded, errors.empty());
    return errors;
  };
  const char* const twice = "the folder is given twice as a library";
  const char* const own = "the folder is given as a library and as the app's own";
  for (const char* name : {"values", "files"}) {
    SCOPED_TRACE(name);
    const std::filesystem::path folder = dir.path() / name;
    for (const std::filesystem::path& again :
         {folder, folder / "", dir.path() / "app" / ".." / name}) {
      SCOPED_TRACE(again);
      const std::vector<Diagnostic> errors = errorsOf({folder, again});
      ASSERT_EQ(errors.size(), 1u);
      EXPECT_EQ(errors[0].file, again);
      EXPECT_EQ(errors[0].message, twice);
    }
  }
  for (const std::filesystem::path& again : {app, dir.path() / "files" / ".." / "app"}) {
    SCOPED_TRACE(again);
    const std::vector<Diagnostic> errors = errorsOf({dir.path() / "values", again});
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].file, again);
    EXPECT_EQ(errors[0].message, own);
  }
  EXPECT_TRUE(errorsOf({dir.path() / "values", dir.path() / "files"}).empty());
}

// A library with nothing in it changes nothing, and a .hrt file holds the merged package.
TEST(FolderMerger, GivesOnePackageAsAnyOther) {
  TempDir empty;
  LoadOptions options;
  options.libraries = {empty.path()};
  std::ostringstream alone;
  std::ostringstream merged;
  for (std::ostringstream* out : {&alone, &merged}) {
    ResourceTable table;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, "com.itechnika.hydroid.table",
                                 kAppPackageId, out == &merged ? options : LoadOptions(), &errors))
        << errors[0];
    dump(*out, table);
  }
  EXPECT_EQ(alone.str(), merged.str());

  const Merged m({{"low/values/v.xml", "<string name=\"a\">low</string>"},
                  {"high/layout/l.xml", withId("x")},
                  {"app/values/v.xml", "<string name=\"b\">@string/a</string>"}});
  ASSERT_TRUE(m.loaded()) << m.messages();
  ResourceTable read;
  ASSERT_NO_FATAL_FAILURE(test::addThroughHrt(read, m.package(), m.dir()));
  std::ostringstream before;
  std::ostringstream after;
  dump(before, m.package());
  dump(after, *read.package(kPackage));
  EXPECT_EQ(before.str(), after.str());
}

}  // namespace
}  // namespace hydroid::res
