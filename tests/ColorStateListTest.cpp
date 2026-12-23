// The <selector>s of colors (ColorStateList.h), in tables the tests write, with a package android
// of the few attributes they take. GoldenTreeTest checks them against what Android made of such
// files.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ColorStateList.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.example";
constexpr ResId kFocused = 0x0101009c;
constexpr ResId kEnabled = 0x0101009e;
constexpr ResId kPressed = 0x010100a7;

// What an <item> has around its attributes.
std::string selector(const std::string& items) {
  return "<selector xmlns:android='http://schemas.android.com/apk/res/android'"
         " xmlns:app='http://schemas.android.com/apk/res-auto'>" +
         items + "</selector>";
}

struct App {
  // The files of res/, by their paths.
  explicit App(const std::vector<std::pair<std::string, std::string>>& files) : resources(table) {
    framework.write("values/attrs.xml",
                    "<resources><attr name='color' format='color'/>"
                    "<attr name='angle' format='float'/>"
                    "<attr name='alpha' format='float'/><attr name='lStar' format='float'/>"
                    "<attr name='state_focused' format='boolean'/>"
                    "<attr name='state_enabled' format='boolean'/>"
                    "<attr name='state_pressed' format='boolean'/>"
                    "<public type='attr' name='angle' id='0x010101a0'/>"
                    "<public type='attr' name='color' id='0x010101a5'/>"
                    "<public type='attr' name='alpha' id='0x0101031f'/>"
                    "<public type='attr' name='lStar' id='0x01010647'/>"
                    "<public type='attr' name='state_focused' id='0x0101009c'/>"
                    "<public type='attr' name='state_enabled' id='0x0101009e'/>"
                    "<public type='attr' name='state_pressed' id='0x010100a7'/></resources>");
    for (const auto& [path, text] : files) dir.write(path, text);
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(framework.path(), "android", kFrameworkPackageId, &errors) &&
                table.addPackage(dir.path(), kPackage, kAppPackageId, &errors))
        << (errors.empty() ? "" : errors[0].message);
  }

  ResId id(const std::string& name) const {
    const std::optional<ResId> found = table.find("@" + name, kPackage);
    EXPECT_TRUE(found) << name;
    return found.value_or(0);
  }

  Theme theme(const char* style) const {
    Theme out(resources);
    EXPECT_TRUE(out.applyStyle(id(std::string("style/") + style), true)) << style;
    return out;
  }

  TempDir framework;
  TempDir dir;
  ResourceTable table;
  Resources resources;
};

std::vector<uint32_t> colorsOf(const std::optional<ColorStateList>& list) {
  EXPECT_TRUE(list);
  std::vector<uint32_t> out;
  if (!list) return out;
  for (const ColorStateList::Item& item : list->items()) out.push_back(item.color);
  return out;
}

using Colors = std::vector<uint32_t>;

TEST(ColorStateList, HasAnItemForTheStatesOfEach) {
  const App app(
      {{"values/v.xml", "<resources><attr name='state_open' format='boolean'/></resources>"},
       {"color/c.xml", selector("<item android:state_enabled='false' android:color='#111'/>"
                                "<item android:color='#222' android:state_pressed='true'"
                                " app:state_open='false'/>"
                                "<other android:color='#fff'/>"
                                "<item android:color='#333'/>"
                                "<item android:state_focused='true' android:color='#444'/>")}});
  const std::optional<ColorStateList> list = getColorStateList(app.resources, app.id("color/c"));
  ASSERT_TRUE(list);
  ASSERT_EQ(list->items().size(), 4u);
  const ResId open = app.id("attr/state_open");
  using States = std::vector<int32_t>;
  EXPECT_EQ(list->items()[0].states, States{-static_cast<int32_t>(kEnabled)});
  EXPECT_EQ(list->items()[1].states,
            (States{static_cast<int32_t>(kPressed), -static_cast<int32_t>(open)}));
  EXPECT_EQ(list->items()[2].states, States{});
  EXPECT_TRUE(list->isStateful());
  EXPECT_TRUE(list->isOpaque());
  EXPECT_EQ(list->defaultColor(), 0xff333333u);
  EXPECT_EQ(list->colorForState({}, 7), 0xff111111u);
  EXPECT_EQ(list->colorForState({kEnabled}, 7), 0xff333333u);
  EXPECT_EQ(list->colorForState({kEnabled, kPressed}, 7), 0xff222222u);
  EXPECT_EQ(list->colorForState({kEnabled, kPressed, open}, 7), 0xff333333u);
  // The one for every state comes before that of the focused.
  EXPECT_EQ(list->colorForState({kEnabled, kFocused}, 7), 0xff333333u);
}

TEST(ColorStateList, IsThatOfAViewByTheFirstThatMatches) {
  const ColorStateList none;
  EXPECT_EQ(none.defaultColor(), 0xffff0000u);
  EXPECT_EQ(none.colorForState({kPressed}, 7), 7u);
  EXPECT_FALSE(none.isStateful());

  const ColorStateList one = ColorStateList::of(0x80112233u);
  EXPECT_EQ(one.defaultColor(), 0x80112233u);
  EXPECT_EQ(one.colorForState({kPressed}, 7), 0x80112233u);
  EXPECT_FALSE(one.isStateful());
  EXPECT_FALSE(one.isOpaque());

  // With none for every state the default is the first, and no state is the fallback.
  const ColorStateList some(
      {{{static_cast<int32_t>(kPressed)}, 1}, {{static_cast<int32_t>(kFocused)}, 2}});
  EXPECT_EQ(some.defaultColor(), 1u);
  EXPECT_EQ(some.colorForState({kEnabled}, 7), 7u);
  // With two for every state, the last.
  EXPECT_EQ(ColorStateList({{{}, 1}, {{}, 2}}).defaultColor(), 2u);
}

TEST(ColorStateList, ChangesTheAlphaAndTheLightness) {
  const App app(
      {{"values/v.xml",
        "<resources><item name='half' type='dimen' format='float'>0.5</item>"
        "</resources>"},
       {"color/c.xml", selector("<item android:color='#ff102030' android:alpha='0.5'/>"
                                "<item android:color='#80102030' android:alpha='@dimen/half'/>"
                                "<item android:color='#102030' android:alpha='2'/>"
                                "<item android:color='#102030' android:alpha='-1'/>"
                                "<item android:color='#80123456' android:lStar='0'/>"
                                "<item android:color='#123456' android:lStar='100'"
                                " android:alpha='0.5'/>"
                                "<item android:color='#123456' android:lStar='101'/>"
                                "<item android:color='#123456' android:lStar='-1'/>")}});
  EXPECT_EQ(colorsOf(getColorStateList(app.resources, app.id("color/c"))),
            (Colors{0x80102030u, 0x40102030u, 0xff102030u, 0x00102030u, 0x80000000u, 0x80ffffffu,
                    0xff123456u, 0xff123456u}));
}

// Colors that come out off by one in a channel if the compiler fuses a product and a sum, which
// src/CMakeLists.txt keeps it from (#382). Expected is what Android's Java makes of them in a JVM.
// They tell only where there is an instruction to fuse into, on arm64 or on x64 with AVX2 asked
// for, and with GCC only where it optimizes: of the CI's jobs, those on macos-15.
TEST(ColorStateList, KeepsTheFloatsOfJava) {
  struct Case {
    const char* color;
    const char* lStar;
    uint32_t expected;
  };
  const std::vector<Case> cases = {
      {"#190de9", "32.176", 0xff211becu}, {"#efefef", "33.971", 0xff4f5050u},
      {"#785588", "69.162", 0xffc39bd3u}, {"#7d49c1", "58.814", 0xffa874eeu},
      {"#a2a2a5", "25.572", 0xff3c3d3fu}, {"#171c95", "25.868", 0xff262ca0u},
      {"#2f1c34", "20.658", 0xff3f2b44u}, {"#fcfcfc", "33.096", 0xff4c4e4eu},
      {"#383838", "86.6", 0xffdbd8d8u},   {"#3d2420", "78.483", 0xffe2b9b3u},
      {"#34062a", "84.051", 0xffffbfe6u},
  };
  std::string items;
  for (const Case& c : cases) {
    items += std::string("<item android:color='") + c.color + "' android:lStar='" + c.lStar + "'/>";
  }
  const App app({{"color/c.xml", selector(items)}});
  const Colors colors = colorsOf(getColorStateList(app.resources, app.id("color/c")));
  ASSERT_EQ(colors.size(), cases.size());
  for (size_t i = 0; i < cases.size(); i++) {
    EXPECT_EQ(colors[i], cases[i].expected)
        << std::hex << colors[i] << " of " << cases[i].color << " at " << cases[i].lStar;
  }
}

TEST(ColorStateList, TakesTheColorsOfTheTheme) {
  const App app(
      {{"values/v.xml",
        "<resources><attr name='a' format='color'/><attr name='b' format='color'/>"
        "<attr name='f' format='float'/>"
        "<style name='T'><item name='a'>#102030</item><item name='f'>0.5</item></style>"
        "<style name='U'><item name='a'>@color/inner</item><item name='b'>?attr/a</item>"
        "</style></resources>"},
       {"color/inner.xml", selector("<item android:state_pressed='true' android:color='#111'/>"
                                    "<item android:color='#222' android:alpha='0.5'/>")},
       {"color/c.xml", selector("<item android:color='?attr/a' android:alpha='?attr/f'/>"
                                "<item android:color='?attr/b'/>"
                                "<item android:color='@color/inner'/>"
                                "<item android:color='@null'/>"
                                "<item/>")}});
  const ResId c = app.id("color/c");
  constexpr uint32_t kMagenta = 0xffff00ffu;
  EXPECT_EQ(colorsOf(getColorStateList(app.theme("T"), c)),
            (Colors{0x80102030u, kMagenta, 0x80222222u, kMagenta, kMagenta}));
  EXPECT_EQ(colorsOf(getColorStateList(app.theme("U"), c)),
            (Colors{0x80222222u, 0x80222222u, 0x80222222u, kMagenta, kMagenta}));
  EXPECT_EQ(colorsOf(getColorStateList(app.resources, c)),
            (Colors{kMagenta, kMagenta, 0x80222222u, kMagenta, kMagenta}));
}

TEST(ColorStateList, IsOfTheConfigurationOfTheMoment) {
  App app({{"values/v.xml", "<resources><color name='a'>#111</color></resources>"},
           {"values-night/v.xml", "<resources><color name='a'>#222</color></resources>"},
           {"color/c.xml", selector("<item android:color='@color/a'/>")},
           {"color-land/c.xml", selector("<item android:color='#333'/>")}});
  const ResId c = app.id("color/c");
  uint32_t first = 0;
  EXPECT_EQ(getColorStateList(app.resources, c, &first)->defaultColor(), 0xff111111u);
  EXPECT_EQ(first, app.resources.generation());
  app.resources.setConfiguration(parseConfig("night").value());
  uint32_t second = 0;
  EXPECT_EQ(getColor(app.resources, c, &second), 0xff222222u);
  EXPECT_NE(first, second);
  app.resources.setConfiguration(parseConfig("land").value());
  EXPECT_EQ(getColor(Theme(app.resources), c), 0xff333333u);
}

TEST(ColorStateList, IsNoneWhereAndroidThrows) {
  const App app(
      {{"values/v.xml",
        "<resources><color name='plain'>#123</color><color name='alias'>@color/list</color>"
        "<integer name='n'>5</integer><bool name='yes'>true</bool><string name='s'>#123</string>"
        "<drawable name='d'>#456</drawable><dimen name='w'>1dp</dimen></resources>"},
       {"color/list.xml", selector("<item android:color='#abc'/>")},
       {"color/itself.xml", selector("<item android:color='@color/other'/>")},
       {"color/other.xml", selector("<item android:color='#111'/>"
                                    "<item android:color='@color/itself'/>")},
       {"color/gradient.xml", "<gradient/>"},
       {"color/size.xml", selector("<item android:color='@dimen/w'/>")},
       {"color/alpha.xml", selector("<item android:color='#111' android:alpha='@string/s'/>")},
       {"color/string.xml", selector("<item android:color='@string/s'/>")},
       {"color/empty.xml", selector("")},
       {"drawable/p.png", ""}});
  for (const char* name : {"color/itself", "color/other", "color/gradient", "color/size",
                           "color/alpha", "color/string", "string/s", "drawable/p"}) {
    EXPECT_FALSE(getColorStateList(app.resources, app.id(name))) << name;
    EXPECT_FALSE(getColor(app.resources, app.id(name))) << name;
    EXPECT_FALSE(getColorStateList(Theme(app.resources), app.id(name))) << name;
  }
  EXPECT_FALSE(getColorStateList(app.resources, 0));
  EXPECT_FALSE(getColor(app.resources, 0x7f7f0001));

  EXPECT_EQ(colorsOf(getColorStateList(app.resources, app.id("color/plain"))), Colors{0xff112233u});
  EXPECT_EQ(colorsOf(getColorStateList(app.resources, app.id("color/alias"))), Colors{0xffaabbccu});
  EXPECT_EQ(colorsOf(getColorStateList(app.resources, app.id("drawable/d"))), Colors{0xff445566u});
  EXPECT_EQ(getColorStateList(app.resources, app.id("color/empty"))->defaultColor(), 0xffff0000u);
  // What is no color, but an int, is none of a list.
  EXPECT_FALSE(getColorStateList(app.resources, app.id("integer/n")));
  EXPECT_EQ(getColor(app.resources, app.id("integer/n")), 5u);
  EXPECT_EQ(getColor(app.resources, app.id("bool/yes")), 0xffffffffu);
}

TEST(ColorStateList, IsOfATypedArrayAndAnElement) {
  const App app(
      {{"values/v.xml",
        "<resources><attr name='a' format='color'/><attr name='b' format='color'/>"
        "<attr name='c' format='color'/><attr name='d' format='string'/>"
        "<style name='T'><item name='a'>#102030</item></style></resources>"},
       {"color/c.xml", selector("<item android:state_pressed='true' android:color='#111'/>"
                                "<item android:color='?attr/a'/>")},
       {"layout/v.xml",
        "<View xmlns:app='http://schemas.android.com/apk/res-auto' app:a='@color/c'"
        " app:b='?attr/a' app:d='text'/>"}});
  const Theme theme = app.theme("T");
  const AttributeSet set = attributeSet(xmlRoot(app.resources, app.id("layout/v")));
  const TypedArray array = obtainStyledAttributes(
      theme, &set, {app.id("attr/a"), app.id("attr/b"), app.id("attr/c"), app.id("attr/d")});
  EXPECT_EQ(colorsOf(array.getColorStateList(0, theme)), (Colors{0xff111111u, 0xff102030u}));
  EXPECT_EQ(array.getColor(0, theme), 0xff102030u);
  EXPECT_EQ(array.getColor(0), std::nullopt);
  EXPECT_EQ(colorsOf(array.getColorStateList(1, theme)), Colors{0xff102030u});
  EXPECT_EQ(array.getColor(1, theme), 0xff102030u);
  for (const size_t none : {2u, 3u}) {
    EXPECT_FALSE(array.getColorStateList(none, theme)) << none;
    EXPECT_FALSE(array.getColor(none, theme)) << none;
  }

  const XmlNode root = xmlRoot(app.resources, app.id("color/c"));
  EXPECT_EQ(colorsOf(getColorStateList(theme, root)), (Colors{0xff111111u, 0xff102030u}));
  EXPECT_FALSE(getColorStateList(theme, root.firstElement()));
  EXPECT_FALSE(getColorStateList(theme, XmlNode()));
}

}  // namespace
}  // namespace hydroid::res
