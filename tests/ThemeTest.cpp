// Theme, obtainStyledAttributes and obtainTypedArray (Theme.h), in tables the tests write: the
// order the values of an attribute are looked for in, what references and @null do on the way, and
// how the values convert. GoldenStyleTest checks them against what Android gave its own views.

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.example";

// A table of one package, whose values/v.xml has `xml`, and values-land/v.xml `land`.
struct App {
  explicit App(const std::string& xml, const std::string& land = "") : resources(table) {
    dir.write("values/v.xml", "<resources>" + xml + "</resources>");
    if (!land.empty()) dir.write("values-land/v.xml", "<resources>" + land + "</resources>");
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(dir.path(), kPackage, kAppPackageId, &errors))
        << (errors.empty() ? "" : errors[0].message);
  }

  ResId id(const std::string& name) const {
    const std::optional<ResId> found = table.find("@" + name, kPackage);
    EXPECT_TRUE(found) << name;
    return found.value_or(0);
  }

  void turn(const char* qualifiers) {
    resources.setConfiguration(parseConfig(qualifiers).value_or(Config{}));
  }

  Theme theme(const std::vector<const char*>& styles) const {
    Theme out(resources);
    for (const char* style : styles) {
      EXPECT_TRUE(out.applyStyle(id(std::string("style/") + style), false)) << style;
    }
    return out;
  }

  // What `value` is: "#ff112233", "text", "4", "@string/x", "?attr/x", "@null", "@empty", ...
  std::string show(const std::optional<ResolvedValue>& v) const {
    return v ? show(v->value, v->package) : "none";
  }
  std::string show(const Value& v, const Package* package) const {
    switch (v.kind()) {
      case ValueKind::Null: return "@null";
      case ValueKind::Empty: return "@empty";
      case ValueKind::Reference: return "@" + name(v.ref());
      case ValueKind::AttrRef: return "?" + name(v.ref());
      case ValueKind::Int: return std::to_string(v.intValue());
      case ValueKind::String:
        return package != nullptr ? std::string(package->strings.at(v.index())) : "of the set";
      default: return "kind " + std::to_string(static_cast<int>(v.kind()));
    }
  }
  std::string name(ResId of) const {
    for (const TypeTable& type : table.package(kPackage)->types) {
      for (const Entry& entry : type.entries) {
        if (makeResId(kAppPackageId, type.id, entry.id) == of) {
          return std::string(toString(type.type)) + "/" + entry.name;
        }
      }
    }
    return std::to_string(of);
  }

  std::string attr(const Theme& theme, const char* of,
                   References references = References::Follow) const {
    return show(theme.attr(id(std::string("attr/") + of), references));
  }

  // The values of attr/a, attr/b and so on, and the resource each is of and the style or the file
  // it is from: "4 of integer/four from style/S".
  std::vector<std::string> obtain(const Theme& theme, const AttributeSet* set,
                                  const std::vector<const char*>& attrs, ResId defStyleAttr = 0,
                                  ResId defStyleRes = 0) const {
    std::vector<ResId> ids;
    for (const char* a : attrs) ids.push_back(id(std::string("attr/") + a));
    const TypedArray array = obtainStyledAttributes(theme, set, ids, defStyleAttr, defStyleRes);
    EXPECT_EQ(array.size(), attrs.size());
    return show(array);
  }
  std::vector<std::string> show(const TypedArray& array) const {
    std::vector<std::string> out;
    for (size_t i = 0; i < array.size(); i++) {
      std::string s = show(array[i].value);
      if (array[i].value.value.kind() == ValueKind::String) {
        s = std::string(array.getString(i).value_or("no text"));
      }
      if (array[i].value.id != 0) s += " of " + name(array[i].value.id);
      if (array[i].source != 0) s += " from " + name(array[i].source);
      out.push_back(s);
    }
    return out;
  }

  Attribute write(const char* attr, const Value& value, const std::string& text = "") const {
    return {id(std::string("attr/") + attr), value, text};
  }

  TempDir dir;
  ResourceTable table;
  Resources resources;
};

using Strings = std::vector<std::string>;

TEST(Theme, GivesTheItemsOfAStyleAndItsParents) {
  const App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/>"
      "<style name='Base'><item name='a'>1</item><item name='b'>2</item></style>"
      "<style name='Base.Child'><item name='b'>3</item><item name='c'>4</item></style>"
      "<style name='Leaf' parent='Base.Child'><item name='a'>5</item></style>");
  const Theme theme = app.theme({"Leaf"});
  EXPECT_EQ(app.attr(theme, "a"), "5");
  EXPECT_EQ(app.attr(theme, "b"), "3");
  EXPECT_EQ(app.attr(theme, "c"), "4");
  EXPECT_EQ(app.attr(theme, "d"), "none");
  EXPECT_FALSE(theme.attr(0));
  EXPECT_EQ(&theme.resources(), &app.resources);
  EXPECT_EQ(app.attr(Theme(app.resources), "a"), "none");
}

TEST(Theme, AppliesAStyleOverOrUnderWhatItHas) {
  const App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/>"
      "<style name='One'><item name='b'>1</item></style>"
      "<style name='Two'><item name='a'>2</item><item name='b'>2</item><item name='c'>2</item>"
      "</style>"
      "<style name='Null'><item name='b'>@null</item></style>");
  Theme theme = app.theme({"One", "Two"});
  EXPECT_EQ(app.attr(theme, "a"), "2");
  EXPECT_EQ(app.attr(theme, "b"), "1");
  EXPECT_EQ(app.attr(theme, "c"), "2");
  EXPECT_TRUE(theme.applyStyle(app.id("style/Two"), true));
  EXPECT_EQ(app.attr(theme, "b"), "2");
  // aapt2 writes @null as a reference to 0, which is a value to ApplyStyle.
  EXPECT_TRUE(theme.applyStyle(app.id("style/Null"), true));
  EXPECT_EQ(app.attr(theme, "b"), "@null");
  EXPECT_TRUE(theme.applyStyle(app.id("style/One"), false));
  EXPECT_EQ(app.attr(theme, "b"), "@null");

  Theme copy = theme;
  EXPECT_TRUE(copy.applyStyle(app.id("style/One"), true));
  EXPECT_EQ(app.attr(copy, "b"), "1");
  EXPECT_EQ(app.attr(theme, "b"), "@null");
  theme = copy;
  EXPECT_EQ(app.attr(theme, "b"), "1");
  copy.clear();
  EXPECT_EQ(app.attr(copy, "b"), "none");
  EXPECT_TRUE(copy.applyStyle(app.id("style/One"), false));
  const Theme moved = std::move(copy);
  EXPECT_EQ(app.attr(moved, "b"), "1");
}

// The item of the parent that the style has its own for is no more, and so does not come after it.
TEST(Theme, ForcesTheItemOfAStyleAndNotThatOfItsParent) {
  const App app(
      "<attr name='a'/><style name='Under'><item name='a'>1</item></style>"
      "<style name='Base'><item name='a'>2</item></style>"
      "<style name='Child' parent='Base'><item name='a'>3</item></style>");
  Theme theme = app.theme({"Under"});
  EXPECT_TRUE(theme.applyStyle(app.id("style/Child"), true));
  EXPECT_EQ(app.attr(theme, "a"), "3");
}

// Android keeps the items of a style with an attribute twice as they are, and finds the first.
TEST(Theme, TakesTheFirstOfAnAttributeAStyleGivesTwice) {
  const App app(
      "<attr name='a'/><attr name='b'/>"
      "<style name='Twice'><item name='a'>1</item><item name='a'>2</item><item name='b'>3</item>"
      "</style><style name='Child' parent='Twice'><item name='a'>4</item></style>");
  EXPECT_EQ(app.attr(app.theme({"Twice"}), "a"), "1");
  EXPECT_EQ(app.attr(app.theme({"Twice"}), "b"), "3");
  EXPECT_EQ(app.attr(app.theme({"Child"}), "a"), "4");
  EXPECT_EQ(app.attr(app.theme({"Child"}), "b"), "3");
}

// Of a parent's two, the item of the child takes the place of the first alone, as in GetBag, so the
// second is left. It shows where a theme has the attribute and takes each item by force.
TEST(Theme, LeavesTheSecondOfAnAttributeAParentGivesTwice) {
  const App app(
      "<attr name='a'/><style name='Under'><item name='a'>0</item></style>"
      "<style name='Twice'><item name='a'>1</item><item name='a'>2</item></style>"
      "<style name='Child' parent='Twice'><item name='a'>3</item></style>");
  EXPECT_EQ(app.attr(app.theme({"Child"}), "a"), "3");
  Theme theme = app.theme({"Under"});
  EXPECT_TRUE(theme.applyStyle(app.id("style/Child"), true));
  EXPECT_EQ(app.attr(theme, "a"), "2");
}

TEST(Theme, IsMadeAgainForAnotherConfiguration) {
  App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/>"
      "<style name='S'><item name='a'>1</item><item name='b'>@integer/i</item></style>"
      "<style name='Child' parent='Land'><item name='c'>6</item></style>"
      "<style name='Later'><item name='a'>9</item></style><integer name='i'>5</integer>",
      "<style name='S'><item name='a'>2</item></style>"
      "<style name='Land'><item name='b'>7</item></style>");
  Theme theme = app.theme({"S"});
  // A style, or a parent, with no value for the configuration: Child has one of its own.
  EXPECT_FALSE(theme.applyStyle(app.id("style/Land"), false));
  EXPECT_FALSE(theme.applyStyle(app.id("style/Child"), false));
  EXPECT_TRUE(theme.applyStyle(app.id("style/Later"), false));
  const Theme copy = theme;
  uint32_t before = 0;
  ASSERT_TRUE(theme.attr(app.id("attr/a"), References::Follow, &before));
  EXPECT_EQ(before, app.resources.generation());
  EXPECT_EQ(app.attr(theme, "a"), "1");
  EXPECT_EQ(app.attr(theme, "b"), "5");
  EXPECT_EQ(app.attr(theme, "c"), "none");
  app.turn("land");
  uint32_t after = before;
  EXPECT_EQ(app.show(theme.attr(app.id("attr/a"), References::Follow, &after)), "2");
  EXPECT_NE(after, before);
  EXPECT_EQ(app.attr(theme, "b"), "7");
  EXPECT_EQ(app.attr(theme, "c"), "6");
  EXPECT_EQ(app.attr(copy, "b"), "7");
  app.turn("port");
  EXPECT_EQ(app.attr(theme, "a"), "1");
  EXPECT_EQ(app.attr(theme, "b"), "5");
  EXPECT_EQ(app.attr(theme, "c"), "none");
}

// Android gives such a style its own items from the second look on (ResourcesLock::bag).
TEST(Theme, HasNothingOfAStyleWhoseParentsParentIsNotThereHoweverOftenAsked) {
  App app(
      "<attr name='a'/><style name='Leaf' parent='Middle'><item name='a'>1</item></style>"
      "<style name='Middle' parent='Top'><item name='a'>2</item></style>",
      "<style name='Top'><item name='a'>3</item></style>");
  const ResId leaf = app.id("style/Leaf");
  Theme theme(app.resources);
  for (int i = 0; i < 3; i++) {
    EXPECT_FALSE(theme.applyStyle(leaf, true)) << i;
    EXPECT_EQ(app.attr(theme, "a"), "none") << i;
    EXPECT_EQ(app.obtain(theme, nullptr, {"a"}, 0, leaf), Strings{"@null"}) << i;
  }
  app.turn("land");
  EXPECT_EQ(app.attr(theme, "a"), "1");
}

TEST(Theme, IsMadeAgainWithTheForceOfEachStyle) {
  App app(
      "<attr name='a'/><style name='Under'><item name='a'>1</item></style>"
      "<style name='Over'><item name='a'>2</item></style>");
  Theme theme = app.theme({"Under"});
  EXPECT_TRUE(theme.applyStyle(app.id("style/Over"), true));
  EXPECT_EQ(app.attr(theme, "a"), "2");
  app.turn("land");
  EXPECT_EQ(app.attr(theme, "a"), "2");
}

// ThemeKey.append moves a style applied again to the end, which only a theme made again shows.
TEST(Theme, KeepsAStyleAppliedAgainWhereItWasLast) {
  App app(
      "<attr name='a'/><attr name='b'/>"
      "<style name='First'><item name='b'>9</item></style>"
      "<style name='A'><item name='a'>1</item><item name='b'>1</item></style>"
      "<style name='B'><item name='a'>2</item></style>");
  Theme theme = app.theme({"A", "B", "A"});
  EXPECT_EQ(app.attr(theme, "a"), "1");

  // With another `force` it is another: both of A's are kept, the first before B.
  Theme both = app.theme({"First"});
  EXPECT_TRUE(both.applyStyle(app.id("style/A"), true));
  EXPECT_TRUE(both.applyStyle(app.id("style/B"), true));
  EXPECT_TRUE(both.applyStyle(app.id("style/A"), false));
  EXPECT_EQ(app.attr(both, "a"), "2");
  EXPECT_EQ(app.attr(both, "b"), "1");

  app.turn("land");
  EXPECT_EQ(app.attr(theme, "a"), "2");
  EXPECT_EQ(app.attr(both, "a"), "2");
  EXPECT_EQ(app.attr(both, "b"), "1");
}

TEST(Theme, IsMadeAgainWhenTheTableChanges) {
  App app("<attr name='a'/><style name='S'><item name='a'>text</item></style>");
  const Theme theme = app.theme({"S"});
  EXPECT_EQ(app.attr(theme, "a"), "text");
  TempDir other;
  other.write("values/v.xml", "<resources><string name='s'>other</string></resources>");
  ASSERT_TRUE(app.table.addPackage(other.path(), "com.other", 0x02));
  EXPECT_EQ(app.attr(theme, "a"), "text");
}

// The styles are made again of what the one assigned has, though nothing of either has changed.
TEST(Theme, IsMadeAgainWhenItsResourcesIsAssignedAnother) {
  const auto xml = [](const std::string& text) {
    return "<attr name='a'/><style name='S'><item name='a'>" + text + "</item></style>";
  };
  const App two(xml("two"));
  for (const bool gone : {false, true}) {
    auto one = std::make_unique<App>(xml("one"));
    const ResId attr = one->id("attr/a");
    Resources resources(one->table);
    Theme theme(resources);
    EXPECT_TRUE(theme.applyStyle(one->id("style/S"), true));
    EXPECT_EQ(one->show(theme.attr(attr)), "one");
    resources = Resources(two.table);
    if (gone) one.reset();
    EXPECT_EQ(two.show(theme.attr(attr)), "two") << gone;
    const TypedArray array = obtainStyledAttributes(theme, nullptr, {attr});
    EXPECT_EQ(array.getString(0), "two") << gone;
  }

  // Of two that are swapped, each has a moment with nothing in it.
  const App one(xml("one"));
  const ResId attr = one.id("attr/a");
  Resources first(one.table);
  Resources second(two.table);
  Theme ofFirst(first);
  Theme ofSecond(second);
  EXPECT_TRUE(ofFirst.applyStyle(one.id("style/S"), true));
  EXPECT_TRUE(ofSecond.applyStyle(two.id("style/S"), true));
  EXPECT_EQ(one.show(ofFirst.attr(attr)), "one");
  EXPECT_EQ(two.show(ofSecond.attr(attr)), "two");
  std::swap(first, second);
  EXPECT_EQ(two.show(ofFirst.attr(attr)), "two");
  EXPECT_EQ(one.show(ofSecond.attr(attr)), "one");
}

TEST(Theme, AppliesOnlyAStyle) {
  const App app(
      "<attr name='a'/><style name='S'><item name='a'>1</item></style>"
      "<item type='string' name='alias'>@style/S</item><integer name='i'>1</integer>"
      "<string-array name='array'><item>x</item></string-array>");
  Theme theme(app.resources);
  // Theme.applyStyle follows no reference to a style.
  for (const char* none : {"string/alias", "integer/i", "array/array", "attr/a"}) {
    EXPECT_FALSE(theme.applyStyle(app.id(none), true)) << none;
  }
  EXPECT_FALSE(theme.applyStyle(0, true));
  EXPECT_FALSE(theme.applyStyle(0x7f7f0000, true));
  EXPECT_FALSE(theme.applyStyle(0x02010000, true));
  EXPECT_EQ(app.attr(theme, "a"), "none");
}

TEST(Theme, FollowsAttributesThenReferences) {
  App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/><attr name='e'/>"
      "<attr name='f'/><attr name='g'/>"
      "<style name='Bag'/><integer name='one'>1</integer><integer name='alias'>@integer/one"
      "</integer><item type='string' name='of_attr'>?attr/c</item>"
      "<style name='S'><item name='a'>?attr/b</item><item name='b'>?attr/c</item>"
      "<item name='c'>@integer/alias</item><item name='d'>?attr/g</item>"
      "<item name='e'>@string/of_attr</item><item name='f'>@style/Bag</item></style>"
      "<style name='Loop'><item name='a'>?attr/b</item><item name='b'>?attr/a</item></style>"
      "<style name='Broken'><item name='a'>@string/land</item><item name='b'>?attr/a</item>"
      "</style>",
      "<string name='land'>here</string>");
  const Theme theme = app.theme({"S"});
  EXPECT_EQ(app.attr(theme, "a"), "1");
  EXPECT_EQ(theme.attr(app.id("attr/a"))->id, app.id("integer/one"));
  EXPECT_NE(theme.attr(app.id("attr/a"))->candidate, nullptr);
  EXPECT_EQ(app.attr(theme, "a", References::Keep), "@integer/alias");
  EXPECT_EQ(theme.attr(app.id("attr/a"), References::Keep)->id, 0u);
  EXPECT_EQ(app.attr(theme, "d"), "none");
  EXPECT_EQ(app.attr(theme, "e"), "?attr/c");
  EXPECT_EQ(app.attr(theme, "f"), "@style/Bag");
  EXPECT_EQ(app.attr(app.theme({"Loop"}), "a"), "none");
  const Theme broken = app.theme({"Broken"});
  EXPECT_EQ(app.attr(broken, "b"), "none");
  EXPECT_EQ(app.attr(broken, "b", References::Keep), "@string/land");
  app.turn("land");
  EXPECT_EQ(app.attr(broken, "b"), "here");
}

// GetAttribute looks up twenty-one attributes at most.
TEST(Theme, FollowsTwentyAttributesAfterTheFirst) {
  std::string xml = "<style name='S'><item name='a21'>7</item>";
  for (int i = 0; i < 21; i++) {
    xml += "<item name='a" + std::to_string(i) + "'>?attr/a" + std::to_string(i + 1) + "</item>";
  }
  xml += "</style>";
  for (int i = 0; i < 22; i++) xml += "<attr name='a" + std::to_string(i) + "'/>";
  const App app(xml);
  const Theme theme = app.theme({"S"});
  EXPECT_EQ(app.attr(theme, "a1"), "7");
  EXPECT_EQ(app.attr(theme, "a0"), "none");
}

// Styles that are each other's parents have what each has up to the one that is there already,
// whichever is asked for first.
TEST(Theme, EndsAtAParentThatIsThereAlready) {
  const std::string xml =
      "<attr name='a'/><attr name='b'/>"
      "<style name='X' parent='Y'><item name='a'>1</item></style>"
      "<style name='Y' parent='X'><item name='a'>2</item><item name='b'>3</item></style>"
      "<style name='Into' parent='X'/>";
  for (const bool xFirst : {true, false}) {
    const App app(xml);
    if (xFirst) app.theme({"X"});
    EXPECT_EQ(app.attr(app.theme({"Y"}), "a"), "2");
    EXPECT_EQ(app.attr(app.theme({"X"}), "a"), "1");
    EXPECT_EQ(app.attr(app.theme({"X"}), "b"), "3");
    EXPECT_EQ(app.attr(app.theme({"Into"}), "a"), "1");
  }
}

// Styles that lead into a circle, of each length, after each number of others, have what all on the
// way have, whichever is asked for first and whichever are there already.
TEST(Theme, TakesEachStyleOfACircleOnce) {
  constexpr int kMost = 9;
  for (int styles = 1; styles <= kMost; styles++) {
    for (int back = 0; back < styles; back++) {
      SCOPED_TRACE(std::to_string(styles) + " styles, the last a child of " + std::to_string(back));
      std::string xml = "<attr name='all'/>";
      for (int i = 0; i < styles; i++) {
        const std::string n = std::to_string(i);
        xml += "<attr name='a" + n + "'/><style name='S" + n + "' parent='S" +
               std::to_string(i + 1 < styles ? i + 1 : back) + "'><item name='a" + n + "'>" + n +
               "</item><item name='all'>" + n + "</item></style>";
      }
      const App app(xml);
      const Resources kept(app.table);
      for (int i = styles - 1; i >= 0; i--) {
        const Resources fresh(app.table);
        for (const Resources* resources : {&fresh, &kept}) {
          Theme theme(*resources);
          ASSERT_TRUE(theme.applyStyle(app.id("style/S" + std::to_string(i)), false));
          EXPECT_EQ(app.attr(theme, "all"), std::to_string(i));
          for (int j = 0; j < styles; j++) {
            EXPECT_EQ(app.attr(theme, ("a" + std::to_string(j)).c_str()),
                      j >= i || j >= back ? std::to_string(j) : "none")
                << i << " " << j;
          }
        }
      }
    }
  }
}

// The styles of a chain too long for all of them to be kept have what they have when each is asked
// for after its parent, and so takes that as it is kept (#415). Some give an attribute twice, of
// which the second shows where a theme has the attribute and takes the style by force.
TEST(Theme, HasTheSameOfALongChainAsOfEachStyleInTurn) {
  constexpr int kStyles = 500;
  constexpr int kShared = 40;
  std::string xml;
  std::string under = "<style name='Under'>";
  std::vector<std::string> attrs;
  const auto attr = [&](const std::string& name) {
    xml += "<attr name='" + name + "'/>";
    under += "<item name='" + name + "'>-1</item>";
    attrs.push_back("attr/" + name);
  };
  for (int i = 0; i < kShared; i++) attr("shared" + std::to_string(i));
  uint32_t random = 1;
  for (int i = 0; i < kStyles; i++) {
    const std::string n = std::to_string(i);
    attr("own" + n);
    xml += "<style name='S" + n + "'" + (i == 0 ? "" : " parent='S" + std::to_string(i - 1) + "'") +
           "><item name='own" + n + "'>" + n + "</item>";
    for (int j = 0; j < 3; j++) {
      random = random * 1103515245 + 12345;
      const std::string shared = "shared" + std::to_string((random >> 16) % uint32_t{kShared});
      for (int k = 0; k <= j % 2; k++) {
        xml += "<item name='" + shared + "'>" + std::to_string(i * 10 + j * 2 + k) + "</item>";
      }
    }
    xml += "</style>";
  }
  const App app(xml + under + "</style>");
  std::vector<ResId> ids;
  for (const std::string& name : attrs) ids.push_back(app.id(name));
  std::vector<ResId> styles;
  for (int i = 0; i < kStyles; i++) styles.push_back(app.id("style/S" + std::to_string(i)));
  const ResId underId = app.id("style/Under");

  // Each value and the style it is from, then what the style by force makes of the others.
  const auto read = [&](const Resources& resources, ResId style) {
    std::vector<int64_t> out;
    const TypedArray array = obtainStyledAttributes(Theme(resources), nullptr, ids, 0, style);
    for (size_t i = 0; i < array.size(); i++) {
      out.push_back(array.getInt(i).value_or(-2));
      out.push_back(array[i].source);
    }
    Theme theme(resources);
    EXPECT_TRUE(theme.applyStyle(underId, false));
    EXPECT_TRUE(theme.applyStyle(style, true));
    for (const ResId id : ids) {
      const std::optional<ResolvedValue> v = theme.attr(id);
      out.push_back(v ? v->value.intValue() : -2);
    }
    return out;
  };
  const Resources inTurn(app.table);
  std::vector<std::vector<int64_t>> expected;
  for (const ResId style : styles) expected.push_back(read(inTurn, style));

  // The last first, then those it went through, kept or not.
  const Resources lastFirst(app.table);
  for (size_t i = styles.size(); i-- > 0;) {
    ASSERT_EQ(read(lastFirst, styles[i]), expected[i]) << i;
  }
  // And one in the middle, on which the last then builds.
  const Resources middleFirst(app.table);
  for (const size_t i : {size_t{450}, styles.size() - 1, size_t{449}, size_t{100}}) {
    ASSERT_EQ(read(middleFirst, styles[i]), expected[i]) << i;
  }
}

TEST(ObtainStyledAttributes, TakesTheFirstOfFivePlaces) {
  const App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/><attr name='e'/>"
      "<attr name='f'/><attr name='defStyle'/><attr name='styleAttr'/>"
      "<style name='OfSet'><item name='b'>2</item><item name='c'>@null</item></style>"
      "<style name='OfAttrBase'><item name='e'>40</item></style>"
      "<style name='OfAttr' parent='OfAttrBase'><item name='a'>3</item><item name='b'>3</item>"
      "<item name='c'>3</item><item name='d'>3</item></style>"
      "<style name='OfRes'><item name='d'>4</item><item name='f'>4</item></style>"
      "<style name='T'><item name='a'>5</item><item name='c'>5</item><item name='e'>5</item>"
      "<item name='f'>5</item><item name='defStyle'>@style/OfAttr</item>"
      "<item name='styleAttr'>@style/OfSet</item></style>"
      "<item type='id' name='file'/>");
  const Theme theme = app.theme({"T"});
  const std::vector<const char*> all = {"a", "b", "c", "d", "e", "f"};
  const ResId defStyle = app.id("attr/defStyle");
  const ResId ofRes = app.id("style/OfRes");
  AttributeSet set;
  set.attributes = {app.write("a", Value::integer(1))};
  set.style = Value::reference(app.id("style/OfSet"));
  set.source = app.id("id/file");

  const Strings want = {"1 from id/file",      "2 from style/OfSet",       "@null from style/OfSet",
                        "3 from style/OfAttr", "40 from style/OfAttrBase", "5"};
  EXPECT_EQ(app.obtain(theme, &set, all, defStyle, ofRes), want);
  set.style = Value::attrRef(app.id("attr/styleAttr"));
  EXPECT_EQ(app.obtain(theme, &set, all, defStyle, ofRes), want);

  // The order asked for is that of the answer, and no other.
  EXPECT_EQ(app.obtain(theme, &set, {"f", "a", "d", "a"}, defStyle, ofRes),
            (Strings{"5", "1 from id/file", "3 from style/OfAttr", "1 from id/file"}));

  // Without a def style of the theme, that of the resource.
  const Strings res = {"5", "none", "5", "4 from style/OfRes", "5", "4 from style/OfRes"};
  const auto withNone = [&](Strings got) {
    if (got[1] == "@null") got[1] = "none";
    return got;
  };
  EXPECT_EQ(withNone(app.obtain(theme, nullptr, all, 0, ofRes)), res);
  // attr/b is not in the theme, attr/a no reference.
  EXPECT_EQ(withNone(app.obtain(theme, nullptr, all, app.id("attr/b"), ofRes)), res);
  EXPECT_EQ(withNone(app.obtain(theme, nullptr, all, app.id("attr/a"), ofRes)), res);

  // A view without a theme.
  EXPECT_EQ(app.obtain(Theme(app.resources), &set, {"a", "b"}, defStyle, 0),
            (Strings{"1 from id/file", "@null"}));
}

// GetStyleBag takes the bag the value of the attribute names, and follows no reference to one. That
// of an array is one too, with nothing in it for a view.
TEST(ObtainStyledAttributes, TakesTheDefStyleOfTheResourceForAnAliasButNotForAnArray) {
  const App app(
      "<attr name='a'/><attr name='toAlias'/><attr name='toArray'/>"
      "<style name='S'><item name='a'>1</item></style>"
      "<style name='OfRes'><item name='a'>2</item></style>"
      "<item type='string' name='alias'>@style/S</item>"
      "<string-array name='array'><item>x</item></string-array>"
      "<style name='T'><item name='toAlias'>@string/alias</item>"
      "<item name='toArray'>@array/array</item></style>");
  const Theme theme = app.theme({"T"});
  const ResId ofRes = app.id("style/OfRes");
  EXPECT_EQ(app.obtain(theme, nullptr, {"a"}, app.id("attr/toAlias"), ofRes),
            Strings{"2 from style/OfRes"});
  EXPECT_EQ(app.obtain(theme, nullptr, {"a"}, app.id("attr/toArray"), ofRes), Strings{"@null"});
}

TEST(ObtainStyledAttributes, TakesTheFirstOfAnAttributeTheSetHasTwice) {
  const App app("<attr name='a'/><attr name='b'/>");
  AttributeSet set;
  set.attributes = {app.write("a", Value::integer(1)), app.write("b", Value::integer(2)),
                    app.write("a", Value::integer(3))};
  EXPECT_EQ(app.obtain(Theme(app.resources), &set, {"a", "b"}), (Strings{"1", "2"}));
}

TEST(ObtainStyledAttributes, LeavesWhatLeadsToNothing) {
  App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/><attr name='e'/>"
      "<attr name='x'/><attr name='y'/><attr name='z'/><attr name='w'/>"
      "<string name='mid'>@string/land</string><integer name='i'>3</integer>"
      "<style name='S'><item name='a'>@string/mid</item><item name='b'>?attr/x</item>"
      "<item name='c'>?attr/y</item><item name='d'>?attr/e</item>"
      "<item name='z'>@string/land</item></style>"
      "<style name='T'><item name='x'>@string/mid</item><item name='e'>@integer/i</item>"
      "<item name='y'>@null</item><item name='w'>@string/land</item></style>",
      "<string name='land'>here</string>");
  const Theme theme = app.theme({"T"});
  const std::vector<const char*> all = {"a", "b", "c", "d", "x"};
  // An AttrRef stays as it is written if the reference its value is leads to nothing.
  EXPECT_EQ(app.obtain(theme, nullptr, all, 0, app.id("style/S")),
            (Strings{"@string/land of string/land from style/S", "?attr/x from style/S",
                     "@null from style/S", "3 of integer/i from style/S",
                     "@string/land of string/land"}));
  AttributeSet set;
  set.attributes = {app.write("a", Value::reference(app.id("string/land"))),
                    app.write("b", Value::attrRef(app.id("attr/a"))),
                    app.write("c", Value::attrRef(app.id("attr/e")))};
  EXPECT_EQ(app.obtain(theme, &set, {"a", "b", "c"}),
            (Strings{"@string/land of string/land", "?attr/a", "3 of integer/i"}));
  const TypedArray left =
      obtainStyledAttributes(theme, nullptr, {app.id("attr/a")}, 0, app.id("style/S"));
  EXPECT_EQ(left[0].value.candidate, app.resources.candidate(app.id("string/mid")));
  EXPECT_EQ(left.indices(), std::vector<size_t>{0});

  // What is left of a style or the theme is of its package, however far it was followed. Only what
  // is written in the set is of none.
  const Package* package = app.table.package(kPackage);
  const TypedArray styled = obtainStyledAttributes(
      theme, nullptr, {app.id("attr/a"), app.id("attr/b"), app.id("attr/z"), app.id("attr/w")}, 0,
      app.id("style/S"));
  EXPECT_EQ(app.show(styled[2].value), "@string/land");
  EXPECT_EQ(app.show(styled[3].value), "@string/land");
  // Nothing was read to come to these, though they have the id of what is not there.
  for (const size_t i : {size_t{2}, size_t{3}}) {
    EXPECT_EQ(styled[i].value.id, app.id("string/land")) << i;
    EXPECT_EQ(styled[i].value.candidate, nullptr) << i;
  }
  for (size_t i = 0; i < styled.size(); i++) EXPECT_EQ(styled[i].value.package, package) << i;
  const TypedArray written =
      obtainStyledAttributes(theme, &set, {app.id("attr/a"), app.id("attr/b")});
  EXPECT_EQ(written[0].value.package, nullptr);
  EXPECT_EQ(written[0].value.id, app.id("string/land"));
  EXPECT_EQ(written[0].value.candidate, nullptr);
  EXPECT_EQ(written[1].value.package, nullptr);
  app.turn("land");
  EXPECT_EQ(app.obtain(theme, nullptr, {"a", "b"}, 0, app.id("style/S")),
            (Strings{"here of string/land from style/S", "here of string/land from style/S"}));
}

TEST(ObtainStyledAttributes, EndsTheSearchAtNullAndEmpty) {
  const App app(
      "<attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/>"
      "<item type='string' name='null'>@null</item>"
      "<style name='S'><item name='a'>1</item><item name='b'>1</item><item name='c'>1</item>"
      "</style>");
  AttributeSet set;
  set.attributes = {app.write("a", Value::null()), app.write("b", Value::empty()),
                    app.write("c", Value::reference(app.id("string/null")))};
  const TypedArray array = obtainStyledAttributes(
      app.theme({"S"}), &set,
      {app.id("attr/a"), app.id("attr/b"), app.id("attr/c"), app.id("attr/d")});
  EXPECT_EQ(array.indices(), std::vector<size_t>{1});
  EXPECT_FALSE(array.hasValueOrEmpty(0));
  EXPECT_FALSE(array.hasValue(1));
  EXPECT_TRUE(array.hasValueOrEmpty(1));
  EXPECT_FALSE(array.hasValueOrEmpty(2));
  EXPECT_EQ(array[2].value.id, app.id("string/null"));
  EXPECT_FALSE(array.getResourceId(2));
  EXPECT_FALSE(array.hasValueOrEmpty(3));
  EXPECT_FALSE(array.getInt(1));
  EXPECT_FALSE(array.getBoolean(1));
  EXPECT_FALSE(array.getString(1));
}

TEST(ObtainTypedArray, GivesTheItemsOfAnArrayInTheirOrder) {
  const App app(
      "<attr name='a'/><string name='s'>text</string><string name='t'>@string/s</string>"
      "<item type='string' name='of_attr'>?attr/a</item><item type='string' "
      "name='null'>@null</item>"
      "<style name='S'/>"
      "<array name='other'><item>5</item></array>"
      "<array "
      "name='mixed'><item>@string/t</item><item>2</item><item>here</item><item>?attr/a</item>"
      "<item>@string/of_attr</item><item>@null</item><item>@string/null</item><item>@empty</item>"
      "<item>@style/S</item><item>@array/other</item><item>2</item></array>"
      "<string-array name='strings'><item>12</item><item>@string/s</item></string-array>"
      "<integer-array name='integers'><item>0x10</item><item>-3</item></integer-array>"
      "<array name='none'/>");
  const std::optional<TypedArray> mixed = obtainTypedArray(app.resources, app.id("array/mixed"));
  ASSERT_TRUE(mixed);
  // What is written in the array itself has no id, and what a reference led to has that of the
  // last. There is no theme to look ?attr/a up in.
  EXPECT_EQ(app.show(*mixed),
            (Strings{"text of string/s", "2", "here", "?attr/a", "?attr/a of string/of_attr",
                     "@null", "@null of string/null", "@empty", "@style/S of style/S",
                     "@array/other of array/other", "2"}));
  EXPECT_FALSE(mixed->hasValue(5));
  EXPECT_FALSE(mixed->hasValue(7));
  EXPECT_TRUE(mixed->hasValueOrEmpty(7));
  EXPECT_EQ(mixed->getResourceId(0), app.id("string/s"));
  EXPECT_FALSE(mixed->getResourceId(1));
  EXPECT_EQ(mixed->getInt(1), 2);
  // TypedArray.getIndexCount is 0 for an array, though the places have values.
  EXPECT_TRUE(mixed->indices().empty());

  const std::optional<TypedArray> strings =
      obtainTypedArray(app.resources, app.id("array/strings"));
  ASSERT_TRUE(strings);
  EXPECT_EQ(app.show(*strings), (Strings{"12", "text of string/s"}));
  EXPECT_EQ(strings->getInt(0), 12);
  EXPECT_FALSE(strings->getInteger(0));
  const std::optional<TypedArray> integers =
      obtainTypedArray(app.resources, app.id("array/integers"));
  ASSERT_TRUE(integers);
  EXPECT_EQ(app.show(*integers), (Strings{"16", "-3"}));
  const std::optional<TypedArray> none = obtainTypedArray(app.resources, app.id("array/none"));
  ASSERT_TRUE(none);
  EXPECT_EQ(none->size(), 0u);
}

TEST(ObtainTypedArray, IsOfTheConfiguration) {
  App app(
      "<string name='s'>port</string>"
      "<array name='list'><item>@string/s</item><item>1</item></array>",
      "<string name='s'>land</string><array name='list'><item>2</item><item>3</item>"
      "<item>@string/s</item></array><array name='land'><item>4</item></array>");
  const ResId list = app.id("array/list");
  uint32_t generation = 0xdead;
  std::optional<TypedArray> array = obtainTypedArray(app.resources, list, &generation);
  ASSERT_TRUE(array);
  EXPECT_EQ(app.show(*array), (Strings{"port of string/s", "1"}));
  EXPECT_EQ(generation, app.resources.generation());
  generation = 0xdead;
  EXPECT_FALSE(obtainTypedArray(app.resources, app.id("array/land"), &generation));
  EXPECT_EQ(generation, app.resources.generation());

  app.turn("land");
  array = obtainTypedArray(app.resources, list, &generation);
  ASSERT_TRUE(array);
  EXPECT_EQ(app.show(*array), (Strings{"2", "3", "land of string/s"}));
  EXPECT_EQ(generation, app.resources.generation());
  array = obtainTypedArray(app.resources, app.id("array/land"));
  ASSERT_TRUE(array);
  EXPECT_EQ(app.show(*array), Strings{"4"});
}

// Where the reference of one item leads to nothing, there is none of the others either, but the
// table still has the array.
TEST(ObtainTypedArray, IsNoneOfWhatIsNoArrayOrLeadsToNothing) {
  App app(
      "<attr name='a'/><string name='s'>text</string><string name='mid'>@string/land</string>"
      "<style name='S'><item name='a'>1</item></style>"
      "<plurals name='p'><item quantity='other'>1</item></plurals>"
      "<array name='list'><item>1</item></array><item type='array' name='alias'>@array/list</item>"
      "<array name='broken'><item>1</item><item>@string/land</item><item>2</item></array>"
      "<array name='far'><item>@string/mid</item></array>",
      "<string name='land'>here</string>");
  for (const char* name :
       {"attr/a", "string/s", "style/S", "plurals/p", "array/alias", "array/broken", "array/far"}) {
    EXPECT_FALSE(obtainTypedArray(app.resources, app.id(name))) << name;
    const Candidate* there = app.resources.candidate(app.id(name));
    ASSERT_NE(there, nullptr) << name;
    const std::string of = name;
    EXPECT_EQ(there->value.kind() == ValueKind::Array, of == "array/broken" || of == "array/far")
        << name;
  }
  const ResId list = app.id("array/list");
  EXPECT_TRUE(obtainTypedArray(app.resources, list));
  for (const ResId id : {ResId{0}, list + 0x100, list + 0x01000000, ResId{0xffffffff}}) {
    EXPECT_FALSE(obtainTypedArray(app.resources, id)) << id;
  }

  app.turn("land");
  const std::optional<TypedArray> whole = obtainTypedArray(app.resources, app.id("array/broken"));
  ASSERT_TRUE(whole);
  EXPECT_EQ(app.show(*whole), (Strings{"1", "here of string/land", "2"}));
  EXPECT_TRUE(obtainTypedArray(app.resources, app.id("array/far")));
}

// A view with the value `value` alone.
struct Converted {
  explicit Converted(const Value& value) : app("<attr name='a'/>") {
    AttributeSet set;
    set.attributes = {app.write("a", value)};
    array = std::make_unique<TypedArray>(
        obtainStyledAttributes(Theme(app.resources), &set, {app.id("attr/a")}));
  }
  App app;
  std::unique_ptr<TypedArray> array;
};

TEST(TypedArray, ReadsTexts) {
  const App app("<attr name='a'/>");
  struct Case {
    const char* text;
    std::optional<bool> boolean;
    std::optional<int32_t> integer;
    std::optional<float> number;
  };
  constexpr std::nullopt_t none = std::nullopt;
  const std::vector<Case> cases = {
      {"", none, none, none},
      {"1", true, 1, 1.0f},
      {"true", true, none, none},
      {"TRUE", true, none, none},
      {"True", false, none, none},
      {"0", false, 0, 0.0f},
      {"-0", false, 0, -0.0f},
      {"-12", false, -12, -12.0f},
      {"+12", false, 12, 12.0f},
      {"-+12", false, -12, none},
      {"--12", false, 12, none},
      {"010", false, 8, 10.0f},
      {"-010", false, -8, -10.0f},
      {"08", false, none, 8.0f},
      {"0x1F", false, 31, none},
      {"0X1f", false, 31, none},
      {"#ff", false, 255, none},
      {"-#10", false, -16, none},
      {"0x", false, none, none},
      {"-", false, none, none},
      {"2147483647", false, INT32_MAX, 2147483648.0f},
      {"2147483648", false, none, 2147483648.0f},
      {"-2147483648", false, none, -2147483648.0f},
      {"--2147483648", false, INT32_MIN, none},
      {"0xffffffff", false, none, none},
      {" 1", false, none, 1.0f},
      {"1.5", false, none, 1.5f},
      {" 1.5f ", false, none, 1.5f},
      {".5D", false, none, 0.5f},
      {"2.", false, none, 2.0f},
      {"1e2", false, none, 100.0f},
      {"1 f", false, none, none},
      {"0x1p4", false, none, 16.0f},
      {" -0X.8P1f ", false, none, -1.0f},
      {"0x1f", false, 31, none},
      {"0x1.8", false, none, none},
      {"0x1pf", false, none, none},
      {"1ff", false, none, none},
      {"f", false, none, none},
      {"1dp", false, none, none},
      {"text", false, none, none},
  };
  const Theme theme(app.resources);
  for (const Case& c : cases) {
    AttributeSet set;
    set.attributes = {app.write("a", Value::string(0), c.text)};
    const TypedArray array = obtainStyledAttributes(theme, &set, {app.id("attr/a")});
    EXPECT_EQ(array.getString(0), std::string_view(c.text));
    EXPECT_EQ(array.getBoolean(0), c.boolean) << c.text;
    EXPECT_EQ(array.getInt(0), c.integer) << c.text;
    EXPECT_EQ(array.getFloat(0), c.number) << c.text;
    EXPECT_EQ(array.getInteger(0), std::nullopt) << c.text;
    EXPECT_EQ(array.getColor(0), std::nullopt) << c.text;
    EXPECT_TRUE(array.hasValue(0)) << c.text;
    // The text is the array's own.
    TypedArray copy = array;
    const TypedArray moved = std::move(copy);
    EXPECT_EQ(moved.getString(0), std::string_view(c.text));
  }
}

// A text ends before its first NUL, as Android's String does, wherever it is from: a style, whose
// text the table has whole (#396), or the AttributeSet, as given (#399).
TEST(TypedArray, ReadsATextUpToItsFirstNul) {
  struct Case {
    const char* before;
    std::optional<bool> boolean;
    std::optional<int32_t> integer;
    std::optional<float> number;
  };
  constexpr std::nullopt_t none = std::nullopt;
  const std::vector<Case> cases = {
      {"true", true, none, none}, {"1", true, 1, 1.0f},        {"12", false, 12, 12.0f},
      {"0", false, 0, 0.0f},      {"0x1F", false, 31, none},   {"1.5", false, none, 1.5f},
      {"x", false, none, none},   {"1.5f", false, none, 1.5f}, {"", none, none, none},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.before);
    const std::string before = c.before;
    const App app("<attr name='a'/><style name='S'><item name='a'>" + before +
                  "\\u0000yz</item></style>");
    const std::vector<ResId> attrs = {app.id("attr/a")};
    AttributeSet set;
    set.attributes = {app.write("a", Value::string(0), before + std::string("\0yz", 3))};
    const TypedArray styled = obtainStyledAttributes(app.theme({"S"}), nullptr, attrs);
    const TypedArray written = obtainStyledAttributes(Theme(app.resources), &set, attrs);
    for (const TypedArray* array : {&styled, &written}) {
      EXPECT_EQ(array->getString(0), std::string_view(before));
      EXPECT_EQ(array->getBoolean(0), c.boolean);
      EXPECT_EQ(array->getInt(0), c.integer);
      EXPECT_EQ(array->getFloat(0), c.number);
      EXPECT_EQ(array->getInteger(0), std::nullopt);
      EXPECT_TRUE(array->hasValue(0));
    }
    EXPECT_EQ(app.show(styled[0].value), before + std::string(3, '\0'));
  }

  // One with spans, that end before the NUL or are after it.
  const App app(
      "<attr name='a'/><attr name='b'/>"
      "<string name='before'>1<b>2</b>\\u00003</string>"
      "<string name='after'>4\\u0000<b>5</b></string>"
      "<style name='S'><item name='a'>@string/before</item><item name='b'>@string/after</item>"
      "</style>");
  const TypedArray array =
      obtainStyledAttributes(app.theme({"S"}), nullptr, {app.id("attr/a"), app.id("attr/b")});
  EXPECT_EQ(array.getString(0), "12");
  EXPECT_EQ(array.getInt(0), 12);
  EXPECT_EQ(array.getString(1), "4");
  EXPECT_EQ(array.getInt(1), 4);
}

TEST(TypedArray, ConvertsEachKind) {
  const DisplayMetrics m = DisplayMetrics::forDensity(240);
  const auto of = [](const char* literal) {
    const std::optional<Value> value = parseLiteral(literal, kFormatAny);
    EXPECT_TRUE(value) << literal;
    return Converted(value.value_or(Value::null()));
  };
  {
    const Converted c = of("42");
    EXPECT_EQ(c.array->getInt(0), 42);
    EXPECT_EQ(c.array->getInteger(0), 42);
    EXPECT_EQ(c.array->getFloat(0), 42.0f);
    EXPECT_EQ(c.array->getBoolean(0), true);
    EXPECT_EQ(c.array->getColor(0), 42u);
    EXPECT_EQ(c.array->getLayoutDimension(0, m), 42);
    EXPECT_FALSE(c.array->getDimension(0, m));
    EXPECT_FALSE(c.array->getFraction(0, 1, 1));
    EXPECT_FALSE(c.array->getString(0));
    EXPECT_FALSE(c.array->getResourceId(0));
  }
  {
    // aapt2 writes true as 0xffffffff.
    const Converted c = of("true");
    EXPECT_EQ(c.array->getBoolean(0), true);
    EXPECT_EQ(c.array->getInt(0), -1);
    EXPECT_EQ(c.array->getFloat(0), -1.0f);
    EXPECT_EQ(of("false").array->getInt(0), 0);
    EXPECT_EQ(of("false").array->getBoolean(0), false);
  }
  {
    const Converted c = of("#80102030");
    EXPECT_EQ(c.array->getColor(0), 0x80102030u);
    EXPECT_EQ(c.array->getInt(0), static_cast<int32_t>(0x80102030u));
    EXPECT_EQ(of("#0000").array->getBoolean(0), false);
  }
  {
    const Converted c = of("1.5");
    EXPECT_EQ(c.array->getFloat(0), 1.5f);
    EXPECT_FALSE(c.array->getInt(0));
    EXPECT_FALSE(c.array->getInteger(0));
    EXPECT_EQ(c.array->getBoolean(0), false);
  }
  {
    const Converted c = of("5dp");  // 7.5px
    EXPECT_EQ(c.array->getDimension(0, m), 7.5f);
    EXPECT_EQ(c.array->getDimensionPixelOffset(0, m), 7);
    EXPECT_EQ(c.array->getDimensionPixelSize(0, m), 8);
    EXPECT_EQ(c.array->getLayoutDimension(0, m), 8);
    EXPECT_FALSE(c.array->getInt(0));
    EXPECT_FALSE(c.array->getFloat(0));
    EXPECT_FALSE(c.array->getColor(0));
    EXPECT_EQ(c.array->getBoolean(0), false);
  }
  {
    const Converted c = of("50%p");
    EXPECT_EQ(c.array->getFraction(0, 10, 200), 100.0f);
    EXPECT_EQ(of("50%").array->getFraction(0, 10, 200), 5.0f);
    EXPECT_FALSE(c.array->getDimensionPixelSize(0, m));
  }
}

TEST(TypedArray, ReadsWhatAReferenceLeadsTo) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><attr name='a'/><string name='styled'>1<b>2</b></string><style name='S'/>"
            "<item type='id' name='i'/></resources>");
  dir.write("raw/f.txt", "x");
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(dir.path(), kPackage, kAppPackageId));
  const Resources resources(table);
  const auto idOf = [&](const char* name) { return table.find(name, kPackage).value_or(0); };
  const auto of = [&](const char* name) {
    AttributeSet set;
    set.attributes = {{idOf("@attr/a"), Value::reference(idOf(name)), ""}};
    return obtainStyledAttributes(Theme(resources), &set, {idOf("@attr/a")});
  };
  const TypedArray styled = of("@string/styled");
  EXPECT_EQ(styled.getString(0), "12");
  EXPECT_EQ(styled.getInt(0), 12);
  EXPECT_EQ(styled.getFloat(0), 12.0f);
  EXPECT_EQ(styled.getBoolean(0), false);
  EXPECT_EQ(styled.getResourceId(0), idOf("@string/styled"));
  const TypedArray file = of("@raw/f");
  EXPECT_EQ(file.getString(0), "res/raw/f.txt");
  EXPECT_FALSE(file.getInt(0));
  EXPECT_FALSE(file.getColor(0));
  EXPECT_EQ(file.getBoolean(0), false);
  EXPECT_EQ(file.getResourceId(0), idOf("@raw/f"));
  const TypedArray style = of("@style/S");
  EXPECT_EQ(style.getResourceId(0), idOf("@style/S"));
  EXPECT_FALSE(style.getString(0));
  // An id resource is false in the APK.
  const TypedArray id = of("@id/i");
  EXPECT_EQ(id.getResourceId(0), idOf("@id/i"));
  EXPECT_EQ(id.getInt(0), 0);
  EXPECT_TRUE(id.hasValue(0));
}

// The const members make the theme again, one thread at a time.
TEST(Theme, IsReadFromManyThreadsAsTheDeviceTurns) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  GTEST_SKIP() << "WebAssembly has no threads unless it is built with -pthread";
#endif
  App app("<attr name='a'/><style name='S'><item name='a'>1</item></style>",
          "<style name='S'><item name='a'>2</item></style>");
  const Theme theme = app.theme({"S"});
  const ResId attr = app.id("attr/a");
  std::atomic<bool> stop{false};
  std::atomic<int> wrong{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; i++) {
    threads.emplace_back([&] {
      while (!stop.load()) {
        const std::optional<ResolvedValue> v = theme.attr(attr);
        if (!v || (v->value.intValue() != 1 && v->value.intValue() != 2)) wrong++;
        const TypedArray array = obtainStyledAttributes(Theme(theme), nullptr, {attr});
        if (array.getInt(0) != 1 && array.getInt(0) != 2) wrong++;
      }
    });
  }
  for (int i = 0; i < 200; i++) app.turn(i % 2 == 0 ? "land" : "port");
  stop = true;
  for (std::thread& t : threads) t.join();
  EXPECT_EQ(wrong.load(), 0);
}

}  // namespace
}  // namespace hydroid::res
