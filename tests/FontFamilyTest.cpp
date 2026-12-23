// The fonts of a font resource (FontFamily.h), in tables the tests write, with a package android of
// the attributes they take.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/FontFamily.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.example";

struct App {
  using Files = std::vector<std::pair<std::string, std::string>>;
  // `library`, if any, are those of a package com.lib that `files` may name.
  explicit App(const Files& files, const Files& library = {}) : resources(table) {
    framework.write("values/attrs.xml",
                    "<resources><attr name='font' format='reference'/>"
                    "<attr name='fontWeight' format='integer'/>"
                    "<attr name='fontStyle'><enum name='normal' value='0'/>"
                    "<enum name='italic' value='1'/></attr>"
                    "<attr name='ttcIndex' format='integer'/>"
                    "<attr name='fontVariationSettings' format='string'/>"
                    "<attr name='fontProviderAuthority' format='string'/>"
                    "<attr name='fontProviderPackage' format='string'/>"
                    "<attr name='fontProviderQuery' format='string'/>"
                    "<attr name='fontProviderCerts' format='reference'/>"
                    "<attr name='fontProviderSystemFontFamily' format='string'/>"
                    "<public type='attr' name='font' id='0x01010532'/>"
                    "<public type='attr' name='fontWeight' id='0x01010533'/>"
                    "<public type='attr' name='fontStyle' id='0x0101053f'/>"
                    "<public type='attr' name='ttcIndex' id='0x0101056f'/>"
                    "<public type='attr' name='fontVariationSettings' id='0x01010570'/>"
                    "<public type='attr' name='fontProviderAuthority' id='0x01010550'/>"
                    "<public type='attr' name='fontProviderQuery' id='0x01010551'/>"
                    "<public type='attr' name='fontProviderPackage' id='0x01010557'/>"
                    "<public type='attr' name='fontProviderCerts' id='0x0101055d'/>"
                    "<public type='attr' name='fontProviderSystemFontFamily' id='0x01010622'/>"
                    "</resources>");
    for (const auto& [path, text] : files) dir.write(path, text);
    std::vector<Diagnostic> errors;
    for (const auto& [path, text] : library) lib.write(path, text);
    EXPECT_TRUE(table.addPackage(framework.path(), "android", kFrameworkPackageId, &errors) &&
                (library.empty() || table.addPackage(lib.path(), "com.lib", 0x02, &errors)) &&
                table.addPackage(dir.path(), kPackage, kAppPackageId, &errors))
        << (errors.empty() ? "" : errors[0].message);
  }

  std::optional<FontFamily> family(const std::string& name) const {
    const std::optional<ResId> id = table.find("@" + name, kPackage);
    EXPECT_TRUE(id) << name;
    return getFontFamily(resources, id.value_or(0));
  }

  TempDir framework;
  TempDir lib;
  TempDir dir;
  ResourceTable table;
  Resources resources;
};

std::string family(const std::string& attributes, const std::string& fonts) {
  return "<font-family xmlns:android='http://schemas.android.com/apk/res/android'"
         " xmlns:app='http://schemas.android.com/apk/res-auto' " +
         attributes + ">" + fonts + "</font-family>";
}

TEST(FontFamily, HasTheFontsOfTheFile) {
  App app(
      {{"font/sans.ttf", "1"},
       {"font/bold.otf", "2"},
       {"font-ko/bold.otf", "3"},
       {"values/v.xml",
        "<resources><item name='alias' type='font'>@font/bold</item>"
        "<string name='axes'>\\'wght\\' 700</string><integer name='w'>650</integer></resources>"},
       {"font/f.xml", family("",
                             "<font android:font='@font/sans'/>"
                             "<font android:font='@font/alias' android:fontWeight='700'"
                             " android:fontStyle='italic' android:ttcIndex='2'"
                             " android:fontVariationSettings='@string/axes'/>"
                             "<other android:font='@font/sans'/>"
                             "<font android:fontWeight='100'/>"
                             "<font android:font='@font/sans' android:fontWeight='@integer/w'"
                             " android:fontStyle='normal'/>")}});
  std::optional<FontFamily> f = app.family("font/f");
  ASSERT_TRUE(f);
  EXPECT_FALSE(f->provider);
  ASSERT_EQ(f->fonts.size(), 3u);
  EXPECT_EQ(f->fonts[0].path, "res/font/sans.ttf");
  ASSERT_NE(f->fonts[0].file, nullptr);
  EXPECT_EQ(f->fonts[0].file->source, "font/sans.ttf");
  EXPECT_EQ(f->fonts[0].weight, FontFamily::kByFontTable);
  EXPECT_EQ(f->fonts[0].italic, FontFamily::kByFontTable);
  EXPECT_EQ(f->fonts[0].ttcIndex, 0);
  EXPECT_FALSE(f->fonts[0].variationSettings);
  EXPECT_EQ(f->fonts[1].path, "res/font/bold.otf");
  EXPECT_EQ(f->fonts[1].weight, 700);
  EXPECT_EQ(f->fonts[1].italic, 1);
  EXPECT_EQ(f->fonts[1].ttcIndex, 2);
  EXPECT_EQ(f->fonts[1].variationSettings, "'wght' 700");
  EXPECT_EQ(f->fonts[2].weight, 650);
  EXPECT_EQ(f->fonts[2].italic, 0);

  app.resources.setConfiguration(parseConfig("ko").value());
  f = app.family("font/f");
  ASSERT_TRUE(f);
  EXPECT_EQ(f->fonts[1].file->source, "font-ko/bold.otf");
}

TEST(FontFamily, IsOfAFontAlone) {
  const App app({{"font/sans.ttf", "1"}});
  const std::optional<FontFamily> f = app.family("font/sans");
  ASSERT_TRUE(f);
  ASSERT_EQ(f->fonts.size(), 1u);
  EXPECT_EQ(f->fonts[0].path, "res/font/sans.ttf");
  EXPECT_EQ(f->fonts[0].file->source, "font/sans.ttf");
  EXPECT_EQ(f->fonts[0].weight, FontFamily::kByFontTable);
}

// Two packages may have a font of one name, and then all else of the two is the same.
TEST(FontFamily, SaysWhichResourceAFontIs) {
  const App app(
      {{"font/sans.ttf", "1"},
       {"values/v.xml",
        "<resources><item name='alias' type='font'>@com.lib:font/alias</item>"
        "<string name='path'>res/font/sans.ttf</string></resources>"},
       {"font/f.xml", family("xmlns:aapt='http://schemas.android.com/aapt'",
                             "<font android:font='@font/sans'/>"
                             "<font android:font='@com.lib:font/sans'/>"
                             "<font android:font='@font/alias'/>"
                             "<font android:font='@string/path'/>"
                             "<font><aapt:attr name='android:font'><font-family/></aapt:attr>"
                             "</font>")}},
      {{"font/sans.ttf", "2"},
       {"values/v.xml",
        "<resources><public type='font' name='sans' id='0x02010000'/>"
        "<public type='font' name='alias' id='0x02010001'/>"
        "<item name='alias' type='font'>@font/sans</item></resources>"}});
  const ResId ofApp = app.table.find("@font/sans", kPackage).value_or(0);
  const ResId ofLib = app.table.find("@com.lib:font/sans").value_or(0);
  const ResId part = app.table.find("@font/$f__0", kPackage).value_or(0);
  EXPECT_EQ(packageId(ofApp), kAppPackageId);
  EXPECT_EQ(ofLib, 0x02010000u);
  EXPECT_NE(part, 0u);

  const std::optional<FontFamily> f = app.family("font/f");
  ASSERT_TRUE(f);
  std::vector<ResId> ids;
  for (const FontFamily::Font& font : f->fonts) {
    SCOPED_TRACE(ids.size());
    ids.push_back(font.id);
    EXPECT_EQ(font.id != 0, font.file != nullptr);
    if (font.id == 0) continue;
    // Its value is the file itself, with no reference to follow, and of its package.
    const std::optional<ResolvedValue> value =
        app.resources.getValue(font.id, 0, nullptr, References::Keep);
    ASSERT_TRUE(value);
    ASSERT_EQ(value->value.kind(), ValueKind::File);
    EXPECT_EQ(value->package, app.table.package(packageId(font.id)));
    EXPECT_EQ(&value->package->files[value->value.index()], font.file);
  }
  EXPECT_EQ(ids, (std::vector<ResId>{ofApp, ofLib, ofLib, 0, part}));
  EXPECT_EQ(f->fonts[0].path, f->fonts[1].path);
  EXPECT_EQ(f->fonts[0].file->source, f->fonts[1].file->source);
  EXPECT_EQ(f->fonts[3].path, "res/font/sans.ttf");
  EXPECT_EQ(f->fonts[4].file->inlined, std::vector<uint32_t>{0});

  // Of a font asked for alone, that of the file too.
  const std::pair<const char*, ResId> alone[] = {
      {"font/sans", ofApp}, {"com.lib:font/sans", ofLib}, {"font/alias", ofLib}};
  for (const auto& [name, id] : alone) {
    const std::optional<FontFamily> one = app.family(name);
    ASSERT_TRUE(one && one->fonts.size() == 1) << name;
    EXPECT_EQ(one->fonts[0].id, id) << name;
  }
}

TEST(FontFamily, IsOfAProvider) {
  const App app(
      {{"font/sans.ttf", "1"},
       {"values/v.xml",
        "<resources><string-array name='certs'><item>a</item></string-array></resources>"},
       {"font/p.xml", family("android:fontProviderAuthority='a.b' android:fontProviderPackage='c'"
                             " android:fontProviderQuery='Lobster'"
                             " android:fontProviderCerts='@array/certs'",
                             "<font android:font='@font/sans'/>")},
       {"font/q.xml", family("android:fontProviderAuthority='a.b' android:fontProviderPackage='c'"
                             " android:fontProviderQuery='Lobster'"
                             " android:fontProviderSystemFontFamily='sans-serif'",
                             "")},
       {"font/half.xml",
        family("android:fontProviderAuthority='a.b'", "<font android:font='@font/sans'/>")}});
  const std::optional<FontFamily> p = app.family("font/p");
  ASSERT_TRUE(p && p->provider);
  EXPECT_TRUE(p->fonts.empty());
  EXPECT_EQ(p->provider->authority, "a.b");
  EXPECT_EQ(p->provider->package, "c");
  EXPECT_EQ(p->provider->query, "Lobster");
  EXPECT_FALSE(p->provider->systemFontFamily);
  EXPECT_EQ(p->provider->certs, app.table.find("@array/certs", kPackage));
  const std::optional<FontFamily> q = app.family("font/q");
  ASSERT_TRUE(q && q->provider);
  EXPECT_EQ(q->provider->systemFontFamily, "sans-serif");
  EXPECT_EQ(q->provider->certs, 0u);
  // Without all three it is of its fonts.
  const std::optional<FontFamily> half = app.family("font/half");
  ASSERT_TRUE(half);
  EXPECT_FALSE(half->provider);
  EXPECT_EQ(half->fonts.size(), 1u);
}

// Its texts are those TypedArray gives, which end before the first NUL (#399).
TEST(FontFamily, ReadsATextUpToItsFirstNul) {
  const App app(
      {{"font/sans.ttf", "1"},
       {"values/v.xml", "<resources><string name='w'>700\\u0000x</string></resources>"},
       {"font/f.xml", family("",
                             "<font android:font='@font/sans' android:fontWeight='@string/w'"
                             " android:fontVariationSettings='axes\\u0000x'/>")},
       {"font/p.xml", family("android:fontProviderAuthority='a.b\\u0000x'"
                             " android:fontProviderPackage='c\\u0000x'"
                             " android:fontProviderQuery='\\u0000x'",
                             "")}});
  const std::optional<FontFamily> f = app.family("font/f");
  ASSERT_TRUE(f);
  ASSERT_EQ(f->fonts.size(), 1u);
  EXPECT_EQ(f->fonts[0].weight, 700);
  EXPECT_EQ(f->fonts[0].variationSettings, "axes");
  const std::optional<FontFamily> p = app.family("font/p");
  ASSERT_TRUE(p && p->provider);
  EXPECT_EQ(p->provider->authority, "a.b");
  EXPECT_EQ(p->provider->package, "c");
  EXPECT_EQ(p->provider->query, "");
}

TEST(FontFamily, IsNoneWhereAndroidHasNone) {
  const App app({{"values/v.xml",
                  "<resources><attr name='font' format='reference'/>"
                  "<string name='s'>res/font/a.ttf</string></resources>"},
                 {"font/sans.ttf", "1"},
                 {"font/empty.xml", family("", "")},
                 {"font/other.xml", "<fonts/>"},
                 {"font/of_app.xml", family("", "<font app:font='@font/sans'/>")}});
  for (const char* name : {"string/s", "font/empty", "font/other", "font/of_app"}) {
    EXPECT_FALSE(app.family(name)) << name;
  }
  EXPECT_FALSE(getFontFamily(app.resources, 0));
}

}  // namespace
}  // namespace hydroid::res
