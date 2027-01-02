// The framework made smaller by hydroid-rc (tools/hydroid-rc/Shrink.h): what is in it is as it is
// in the whole one, and so is what an app makes of it. What the command does with files is for
// CheckRcShrink.cmake to say.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Framework.h"
#include "HrtFile.h"
#include "Shrink.h"
#include "TempDir.h"
#include "core/PackageImage.h"
#include "hydroid/res/Config.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::rc {
namespace {

using res::Candidate;
using res::Config;
using res::Diagnostic;
using res::Entry;
using res::Package;
using res::ResId;
using res::ResourceTable;
using res::ResType;
using res::TypeTable;
using res::Value;
using res::ValueKind;
using res::XmlTree;
using res::test::addThroughHrt;
using res::test::frameworkTable;
using res::test::rehash;
using res::test::TempDir;
using res::test::writeBytes;

std::string errorsOf(const std::vector<Diagnostic>& errors) {
  std::ostringstream out;
  for (const Diagnostic& d : errors) out << d << '\n';
  return out.str();
}

// That all in `some` is in `all`, with the same id, name and values.
void expectTheSame(const Package& some, const Package& all) {
  EXPECT_EQ(some.id, all.id);
  EXPECT_EQ(some.name, all.name);
  for (const TypeTable& type : some.types) {
    const TypeTable* const typeOfAll = all.typeWithId(type.id);
    ASSERT_TRUE(typeOfAll);
    EXPECT_EQ(type.type, typeOfAll->type);
    EXPECT_FALSE(type.entries.empty());
    for (const Entry& entry : type.entries) {
      SCOPED_TRACE(std::string(toString(type.type)) + "/" + std::string(entry.name));
      const Entry* const of = all.entry(res::makeResId(all.id, type.id, entry.id));
      ASSERT_TRUE(of);
      EXPECT_EQ(entry.name, of->name);
      EXPECT_EQ(entry.isPublic, of->isPublic);
      EXPECT_EQ(entry.isStaged, of->isStaged);
      EXPECT_EQ(entry.stagedId, of->stagedId);
      ASSERT_EQ(entry.candidates.size(), of->candidates.size());
      for (size_t i = 0; i < entry.candidates.size(); i++) {
        const Value& value = entry.candidates[i].value;
        const Value& valueOfAll = of->candidates[i].value;
        EXPECT_TRUE(entry.candidates[i].config.get() == of->candidates[i].config.get());
        ASSERT_EQ(value.kind(), valueOfAll.kind());
        EXPECT_EQ(describe(some, type.type, value), describe(all, type.type, valueOfAll));
        if (value.kind() == ValueKind::StyleableDecl) {
          const auto& attrs = some.styleables[value.index()].attrs;
          const auto& attrsOfAll = all.styleables[valueOfAll.index()].attrs;
          EXPECT_TRUE(std::equal(attrs.begin(), attrs.end(), attrsOfAll.begin(), attrsOfAll.end()));
        }
        if (value.kind() != ValueKind::File) continue;
        const res::FileRef& file = some.files[value.index()];
        const res::FileRef& fileOfAll = all.files[valueOfAll.index()];
        EXPECT_EQ(file.path, fileOfAll.path);
        EXPECT_EQ(file.source, fileOfAll.source);
        EXPECT_EQ(file.type, fileOfAll.type);
        EXPECT_TRUE(std::equal(file.inlined.begin(), file.inlined.end(), fileOfAll.inlined.begin(),
                               fileOfAll.inlined.end()));
        const res::XmlNode root = xmlRoot(some, value);
        const res::XmlNode rootOfAll = xmlRoot(all, valueOfAll);
        ASSERT_EQ(static_cast<bool>(root), static_cast<bool>(rootOfAll));
        if (!root) continue;
        std::ostringstream tree;
        std::ostringstream treeOfAll;
        dump(tree, root);
        dump(treeOfAll, rootOfAll);
        EXPECT_EQ(tree.str(), treeOfAll.str());
      }
    }
  }
}

// The ids that `package` names anywhere.
std::set<ResId> idsIn(const Package& package) {
  std::set<ResId> ids;
  const auto add = [&](const Value& v) {
    if (v.kind() == ValueKind::Reference || v.kind() == ValueKind::AttrRef) ids.insert(v.ref());
  };
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      for (const Candidate& c : entry.candidates) add(c.value);
    }
  }
  for (const res::Style& style : package.styles) {
    ids.insert(style.parent);
    for (const res::Style::Item& item : style.items) {
      ids.insert(item.attr);
      add(item.value);
    }
  }
  for (const res::Array& array : package.arrays) {
    for (const Value& v : array.items) add(v);
  }
  for (const res::Plurals& plurals : package.plurals) {
    for (const res::OptionalValue& v : plurals.items) {
      if (v) add(*v);
    }
  }
  for (const res::AttrDecl& attr : package.attrs) {
    for (const res::AttrDecl::Symbol& s : attr.symbols) ids.insert(s.id);
  }
  for (const res::StyleableDecl& styleable : package.styleables) {
    ids.insert(styleable.attrs.begin(), styleable.attrs.end());
  }
  for (const XmlTree& tree : package.xmlTrees) {
    for (const XmlTree::Attribute& a : tree.attributes) {
      ids.insert(a.attr);
      add(a.value);
    }
  }
  return ids;
}

// That `some` has all that `all` has of what `some` names, and everything public in `all`.
void expectWhole(const Package& some, const Package& all) {
  for (const ResId id : idsIn(some)) {
    EXPECT_EQ(some.entry(id) != nullptr, all.entry(id) != nullptr) << std::hex << id;
  }
  for (const TypeTable& type : all.types) {
    for (const Entry& entry : type.entries) {
      if (!entry.isPublic) continue;
      EXPECT_TRUE(some.entry(res::makeResId(all.id, type.id, entry.id))) << entry.name;
    }
  }
}

// The names of what `package` has, as "string/ok", but for the attrs of ^attr-private.
std::set<std::string> namesOf(const Package& package) {
  std::set<std::string> names;
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      names.insert(std::string(toString(type.type)) + "/" + std::string(entry.name));
    }
  }
  return names;
}

// Each way to name another resource is there, from what is public and from what is not.
TEST(Shrink, KeepsWhatIsPublicAndWhatThatLeadsTo) {
  const TempDir dir;
  dir.write("res/values/v.xml", R"(<resources>
  <public type="string" name="shown"/><string name="shown">@string/behind</string>
  <string name="behind">behind</string><string name="alone">alone</string>
  <public type="string" name="styled"/><string name="styled">a <b>b</b> c</string>
  <string name="styled_alone">a <i>b</i> c</string>
  <public type="style" name="Shown"/>
  <style name="Shown" parent="Parent"><item name="by_style">?attr/by_value</item></style>
  <style name="Parent"><item name="by_style">@color/by_item</item></style>
  <style name="Alone"><item name="by_alone">1</item></style>
  <attr name="by_style" format="reference"/><attr name="by_value" format="reference"/>
  <attr name="by_alone" format="integer"/>
  <color name="by_item">#123456</color><color name="item_alone">#654321</color>
  <public type="array" name="all"/>
  <array name="all"><item>@dimen/of_array</item><item>7</item></array>
  <dimen name="of_array">7dp</dimen><dimen name="of_nothing">8dp</dimen>
  <array name="array_alone"><item>@dimen/of_nothing</item></array>
  <public type="plurals" name="many"/>
  <plurals name="many"><item quantity="one">1</item><item quantity="other">@string/of_many</item>
  </plurals>
  <string name="of_many">many</string>
  <plurals name="plurals_alone"><item quantity="other">x</item></plurals>
  <public type="attr" name="mode"/><attr name="mode"><enum name="mode_on" value="1"/></attr>
  <attr name="mode_alone"><enum name="mode_off" value="1"/></attr>
  <declare-styleable name="View"><attr name="by_view" format="string"/></declare-styleable>
  <public type="layout" name="main"/><public type="drawable" name="shape"/>
  <attr name="by_layout" format="string"/><attr name="label_alone" format="string"/>
  <string name="of_layout">of layout</string>
  <bool name="kept">true</bool><bool name="not_kept">false</bool>
</resources>)");
  dir.write("res/values-ko/v.xml", R"(<resources>
  <string name="behind">@string/behind_ko</string><string name="behind_ko">ko</string>
  <string name="alone">ko alone</string></resources>)");
  dir.write("res/layout/alone.xml", R"(<Alone xmlns:app="http://schemas.android.com/apk/res-auto"
  app:label_alone="text alone"/>)");
  dir.write("res/layout/main.xml", R"(<Main xmlns:app="http://schemas.android.com/apk/res-auto"
  xmlns:other="http://example.com/other" other:a="text" app:by_layout="@string/of_layout">
  <Child id="@+id/child"/>Some text</Main>)");
  dir.write("res/drawable/shape.xml", R"(<vector xmlns:aapt="http://schemas.android.com/aapt">
  <path><aapt:attr name="fill"><gradient><item a="@color/by_item"/></gradient></aapt:attr></path>
</vector>)");
  dir.write("res/drawable-hdpi/alone.png", "alone");
  dir.write("res/raw/alone.bin", "alone");
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(dir.path() / "res", "com.example", 0x7f, {}, &errors))
      << errorsOf(errors);
  const Package& all = table.packages().back();

  const std::optional<ResId> kept = table.find("com.example:bool/kept");
  ASSERT_TRUE(kept);
  const std::shared_ptr<const Package> some = shrunk(all, {*kept, 0, 0x7fffffff, 0x01010000});
  ASSERT_TRUE(some);
  EXPECT_EQ(namesOf(*some),
            (std::set<std::string>{
                "array/all",        "attr/by_layout",     "attr/by_style",  "attr/by_value",
                "attr/by_view",     "attr/mode",          "bool/kept",      "color/by_item",
                "dimen/of_array",   "drawable/$shape__0", "drawable/shape", "id/child",
                "id/mode_on",       "layout/main",        "plurals/many",   "string/behind",
                "string/behind_ko", "string/of_layout",   "string/of_many", "string/shown",
                "string/styled",    "style/Parent",       "style/Shown",    "styleable/View"}));
  expectTheSame(*some, all);
  expectWhole(*some, all);

  // Nothing of the others is left: each pool has what those above have, and no more.
  EXPECT_EQ(some->files.size(), 3u);
  EXPECT_EQ(some->xmlTrees.size(), 3u);
  EXPECT_EQ(some->styledStrings.size(), 1u);
  EXPECT_EQ(some->styles.size(), 2u);
  EXPECT_EQ(some->arrays.size(), 1u);
  EXPECT_EQ(some->plurals.size(), 1u);
  EXPECT_EQ(some->styleables.size(), 1u);
  const std::string_view bytes = toHrt(*some);
  EXPECT_EQ(bytes.find("alone"), bytes.npos);

  // It is a .hrt file as any other, and there is nothing more to take out of it.
  ResourceTable fromFile;
  ASSERT_NO_FATAL_FAILURE(addThroughHrt(fromFile, *some, dir));
  expectTheSame(fromFile.packages().back(), all);
  const std::shared_ptr<const Package> again = shrunk(fromFile.packages().back(), {*kept});
  ASSERT_TRUE(again);
  EXPECT_TRUE(toHrt(*again) == bytes);
}

TEST(Shrink, ReadsTheNamesToKeep) {
  const TempDir dir;
  dir.write("res/values/v.xml", R"(<resources><string name="a">a</string><string name="b">b</string>
  <style name="A.B" parent=""/><attr name="c"/></resources>)");
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(dir.path() / "res", "com.example", 0x7f, {}, &errors))
      << errorsOf(errors);
  const Package& package = table.packages().back();
  std::map<int, std::string> wrong;
  const auto named = [&](std::string_view text) {
    wrong.clear();
    std::vector<std::string> names;
    for (const ResId id : namedIn(text, table, package, [&](int line, const std::string& why) {
           EXPECT_TRUE(wrong.emplace(line, why).second) << line;
         })) {
      names.push_back(table.nameOf(id).value_or("none"));
    }
    return names;
  };
  using Names = std::vector<std::string>;

  EXPECT_EQ(named(""), Names());
  EXPECT_EQ(named("com.example:string/a"), Names{"com.example:string/a"});
  // As `hydroid-rc needs` prints them, from a file that Windows wrote too.
  EXPECT_EQ(named("\xef\xbb\xbf"
                  "android:attr/text PUBLIC type=string\r\n"
                  "com.example:attr/c type=string|enum\r\n"
                  "  compact=1\r\n"
                  "  \"com.example:string/b\"\r\n"
                  "com.example:style/A.B PUBLIC\r\n"),
            (Names{"com.example:attr/c", "com.example:style/A.B"}));
  EXPECT_EQ(named("# com.example:string/a\n\n@com.example:string/b\n@*com.example:string/a\t# why"),
            (Names{"com.example:string/b", "com.example:string/a"}));
  EXPECT_TRUE(wrong.empty());

  EXPECT_EQ(named("string/a\ncom.example:string/b\ncom.example:string/none\n\ncom.example:a/b\n"
                  ":string/a\nstring/com.example:a\na\n@\ncom.example:string/\n"),
            Names{"com.example:string/b"});
  EXPECT_EQ(wrong, (std::map<int, std::string>{
                       {1, "'string/a' is not the name of a resource, as com.example:string/ok"},
                       {3, "there is no com.example:string/none"},
                       {5,
                        "'com.example:a/b' is not the name of a resource, as "
                        "com.example:string/ok"},
                       {6, "':string/a' is not the name of a resource, as com.example:string/ok"},
                       {7,
                        "'string/com.example:a' is not the name of a resource, as "
                        "com.example:string/ok"},
                       {8, "'a' is not the name of a resource, as com.example:string/ok"},
                       {9, "'@' is not the name of a resource, as com.example:string/ok"},
                       {10, "there is no com.example:string/"}}));
}

// What a later version may have more of in a file would be lost.
TEST(Shrink, RefusesAFileOfALaterVersion) {
  const TempDir dir;
  dir.write("res/values/v.xml", "<resources><string name='a'>a</string></resources>");
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(dir.path() / "res", "com.example", 0x7f));
  EXPECT_EQ(whyNotShrunk(table.packages().back()), "");
  const std::string bytes(toHrt(table.packages().back()));
  for (const size_t at :
       {offsetof(res::detail::ImageHeader, room), sizeof(res::detail::ImageHeader) - 1,
        offsetof(res::detail::ImageHeader, flags) + 3}) {
    SCOPED_TRACE(at);
    std::string later = bytes;
    later[at] = 1;
    rehash(later);
    const std::filesystem::path file = dir.path() / (std::to_string(at) + ".hrt");
    ASSERT_NO_FATAL_FAILURE(writeBytes(file, later));
    ResourceTable read;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(read.addHrt(file, &errors)) << errorsOf(errors);
    EXPECT_NE(whyNotShrunk(read.packages().back()).find("a later hydroid-res"), std::string::npos);
  }
}

// What `resources` read in, as a folder name has it.
std::string localeOf(const res::Resources& resources) {
  const Config configuration = resources.configuration();
  Config locale;
  locale.lang = configuration.lang;
  locale.region = configuration.region;
  locale.script = configuration.script;
  locale.variant = configuration.variant;
  return toString(locale);
}

TEST(Shrink, TheFrameworkIsTheSameToAnApp) {
  const ResourceTable& wholeTable = frameworkTable();
  const Package& whole = wholeTable.packages().back();
  const std::shared_ptr<const Package> some = shrunk(whole, {});
  ASSERT_TRUE(some);
  expectTheSame(*some, whole);
  expectWhole(*some, whole);
  // Of 22 MB. What makes it much larger is likely a private resource that something public names.
  EXPECT_LT(toHrt(*some).size(), 2'500'000u);

  const TempDir dir;
  ResourceTable table;
  ASSERT_NO_FATAL_FAILURE(addThroughHrt(table, *some, dir));
  ASSERT_TRUE(toHrt(*shrunk(table.packages().back(), {})) == toHrt(*some));

  // An app is the same of the one as of the other, but that it has the hash of that.
  dir.write("app/values/v.xml", R"(<resources>
  <string name="ok">@android:string/ok</string>
  <style name="App" parent="@android:style/Theme.Material.Light">
    <item name="android:colorPrimary">@android:color/holo_blue_dark</item></style>
  <style name="Dark" parent="@android:style/Theme.DeviceDefault"/></resources>)");
  dir.write("app/layout/main.xml", R"(<TextView
  xmlns:android="http://schemas.android.com/apk/res/android" android:text="@android:string/cancel"
  android:gravity="center|top" android:textAppearance="?android:attr/textAppearanceLarge"/>)");
  ResourceTable wholeWithApp = wholeTable;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(wholeWithApp.addPackage(dir.path() / "app", "com.example", 0x7f, {}, &errors))
      << errorsOf(errors);
  ResourceTable withApp = table;
  ASSERT_TRUE(withApp.addPackage(dir.path() / "app", "com.example", 0x7f, {}, &errors))
      << errorsOf(errors);
  expectTheSame(withApp.packages().back(), wholeWithApp.packages().back());

  // Compiled with the whole one, it is linked again with the smaller one to what that makes of it.
  res::HrtOptions relinking;
  relinking.relink = true;
  const std::filesystem::path file = dir.path() / "app.hrt";
  ASSERT_NO_FATAL_FAILURE(writeBytes(file, toHrt(wholeWithApp.packages().back())));
  {
    ResourceTable linked = table;
    EXPECT_FALSE(linked.addHrt(file));
    ASSERT_TRUE(linked.addHrt(file, relinking, &errors)) << errorsOf(errors);
    EXPECT_TRUE(toHrt(linked.packages().back()) == toHrt(withApp.packages().back()));
  }

  // Its themes have the same values, by themselves and where they name others.
  const res::Resources resources(withApp);
  const res::Resources resourcesOfWhole(wholeWithApp);
  for (const char* const name : {"com.example:style/App", "com.example:style/Dark"}) {
    SCOPED_TRACE(name);
    const std::optional<ResId> style = withApp.find(name);
    ASSERT_TRUE(style);
    res::Theme theme(resources);
    res::Theme themeOfWhole(resourcesOfWhole);
    theme.applyStyle(*style, true);
    themeOfWhole.applyStyle(*style, true);
    const TypeTable* const attrs = whole.type(ResType::Attr);
    ASSERT_TRUE(attrs);
    size_t found = 0;
    for (const Entry& attr : attrs->entries) {
      const ResId id = res::makeResId(whole.id, attrs->id, attr.id);
      const std::optional<res::ResolvedValue> value = theme.attr(id);
      const std::optional<res::ResolvedValue> valueOfWhole = themeOfWhole.attr(id);
      ASSERT_EQ(value.has_value(), valueOfWhole.has_value()) << attr.name;
      if (!value) continue;
      found++;
      EXPECT_EQ(value->id, valueOfWhole->id) << attr.name;
      EXPECT_EQ(describe(*value->package, ResType::Attr, value->value),
                describe(*valueOfWhole->package, ResType::Attr, valueOfWhole->value))
          << attr.name;
    }
    EXPECT_GT(found, 200u);
  }

  // A device of each language of the whole one reads both in the same: an app with no language of
  // its own has those of the framework (Resources.cpp).
  std::map<std::string, Config> locales;
  for (const TypeTable& type : whole.types) {
    for (const Entry& entry : type.entries) {
      for (const Candidate& c : entry.candidates) {
        Config locale;
        locale.lang = c.config->lang;
        locale.region = c.config->region;
        locale.script = c.config->script;
        locale.variant = c.config->variant;
        locales.emplace(toString(locale), locale);
      }
    }
  }
  EXPECT_GT(locales.size(), 100u);
  const TypeTable* const strings = some->type(ResType::String);
  ASSERT_TRUE(strings);
  res::Resources of(withApp);
  res::Resources ofWhole(wholeWithApp);
  for (const auto& [name, locale] : locales) {
    SCOPED_TRACE(name);
    for (const char* const second : {"", "ko", "zh"}) {
      std::vector<Config> wanted = {locale};
      if (*second != '\0') {
        Config other;
        std::memcpy(other.lang.data(), second, 2);
        wanted.push_back(other);
      }
      of.setConfiguration(Config(), wanted);
      ofWhole.setConfiguration(Config(), wanted);
      EXPECT_EQ(localeOf(of), localeOf(ofWhole));
      for (const Entry& entry : strings->entries) {
        const ResId id = res::makeResId(whole.id, strings->id, entry.id);
        const Candidate* const c = of.candidate(id);
        const Candidate* const cOfWhole = ofWhole.candidate(id);
        ASSERT_EQ(c != nullptr, cOfWhole != nullptr) << entry.name;
        if (c) {
          EXPECT_TRUE(c->config.get() == cOfWhole->config.get()) << entry.name;
        }
      }
    }
  }

  // What is left out is an error to name, and is there where it is asked for.
  std::string left;
  for (const Entry& entry : whole.type(ResType::String)->entries) {
    if (!table.find("android", ResType::String, entry.name)) {
      left = std::string(entry.name);
      break;
    }
  }
  ASSERT_NE(left, "");
  dir.write("private/values/v.xml",
            "<resources><string name='s'>@*android:string/" + left + "</string></resources>");
  ResourceTable wholeWithPrivate = wholeTable;
  ASSERT_TRUE(wholeWithPrivate.addPackage(dir.path() / "private", "com.example", 0x7f));
  ASSERT_NO_FATAL_FAILURE(writeBytes(file, toHrt(wholeWithPrivate.packages().back())));
  errors.clear();
  EXPECT_FALSE(ResourceTable(table).addHrt(file, relinking, &errors));
  EXPECT_NE(errorsOf(errors).find("android:string/" + left), std::string::npos) << errorsOf(errors);
  errors.clear();
  EXPECT_FALSE(
      ResourceTable(table).addPackage(dir.path() / "private", "com.example", 0x7f, {}, &errors));
  EXPECT_NE(errorsOf(errors).find("android:string/" + left + " not found"), std::string::npos)
      << errorsOf(errors);
  const std::vector<ResId> ids = namedIn("android:string/" + left, wholeTable, whole,
                                         [](int, const std::string& why) { ADD_FAILURE() << why; });
  const std::shared_ptr<const Package> more = shrunk(whole, ids);
  ASSERT_TRUE(more);
  expectTheSame(*more, whole);
  const TempDir withMore;
  ResourceTable moreTable;
  ASSERT_NO_FATAL_FAILURE(addThroughHrt(moreTable, *more, withMore));
  EXPECT_TRUE(moreTable.addPackage(dir.path() / "private", "com.example", 0x7f));
}

}  // namespace
}  // namespace hydroid::rc
