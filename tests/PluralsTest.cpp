// Resources::getQuantityText, in tables the tests write: the quantity each language has for a
// number, and what stands in for one that is not there. GoldenTreeTest checks it against what
// Android gave.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.example";

struct App {
  explicit App(const std::string& xml) : resources(table) {
    dir.write("values/v.xml", "<resources>" + xml + "</resources>");
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(table.addPackage(dir.path(), kPackage, kAppPackageId, &errors))
        << (errors.empty() ? "" : errors[0].message);
  }
  void language(const char* tag) {
    resources.setConfiguration(Config{}, {parseLanguageTag(tag).value()});
  }
  std::string text(const char* name, int32_t quantity) const {
    const std::optional<ResId> id = table.find(std::string("@") + name, kPackage);
    EXPECT_TRUE(id) << name;
    const std::optional<ResolvedValue> v = resources.getQuantityText(id.value_or(0), quantity);
    if (!v) return "none";
    if (v->value.kind() == ValueKind::String) {
      return std::string(v->package->strings.at(v->value.index()));
    }
    if (v->value.kind() == ValueKind::StyledString) {
      return "styled " + v->package->styledStrings.at(v->value.index()).text;
    }
    if (v->value.kind() == ValueKind::Null) return "null";
    return "kind " + std::to_string(static_cast<int>(v->value.kind()));
  }

  TempDir dir;
  ResourceTable table;
  Resources resources;
};

// The quantities of `numbers` in the language `tag`, or in none, a letter each: z, 1, 2, f, m, o.
std::string quantities(const char* tag, const std::vector<int32_t>& numbers) {
  App app(
      "<plurals name='p'><item quantity='zero'>z</item><item quantity='one'>1</item>"
      "<item quantity='two'>2</item><item quantity='few'>f</item><item quantity='many'>m</item>"
      "<item quantity='other'>o</item></plurals>");
  if (tag != nullptr) app.language(tag);
  std::string out;
  for (const int32_t n : numbers) out += app.text("plurals/p", n);
  return out;
}

TEST(PluralRules, AreThoseOfTheLanguage) {
  const std::vector<int32_t> numbers = {0, 1, 2, 3, 5, 11, 21, 22, 100, 1000000};
  EXPECT_EQ(quantities("ja", numbers), "oooooooooo");
  EXPECT_EQ(quantities("en-US", numbers), "o1oooooooo");
  EXPECT_EQ(quantities("fr", numbers), "11ooooooom");
  EXPECT_EQ(quantities("ru", numbers), "m1ffmm1fmm");
  EXPECT_EQ(quantities("pl", numbers), "m1ffmmmfmm");
  EXPECT_EQ(quantities("ar", numbers), "z12ffmmmoo");
  EXPECT_EQ(quantities("cy", numbers), "z12foooooo");
  EXPECT_EQ(quantities("lv", numbers), "z1oooz1ozz");
  EXPECT_EQ(quantities("he", numbers), "o12ooooooo");
  EXPECT_EQ(quantities("iw", numbers), "o12ooooooo");
  EXPECT_EQ(quantities("fil", numbers), "1111111111");
}

TEST(PluralRules, AreOfTheRegionThenTheLanguage) {
  EXPECT_EQ(quantities("pt", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("pt-BR", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("pt-PT", {0, 1, 2}), "o1o");
  // ICU looks for pt_Latn_PT, pt_Latn and pt.
  EXPECT_EQ(quantities("pt-Latn-PT", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("sr-Latn-RS", {1, 2, 5}), "1fo");
  EXPECT_EQ(quantities("en-XA", {1, 2}), "1o");
  // One with no rules, and none.
  EXPECT_EQ(quantities("qaa", {0, 1, 2}), "ooo");
  EXPECT_EQ(quantities(nullptr, {1}), "o");
}

TEST(PluralRules, TakeTheMagnitude) {
  EXPECT_EQ(quantities("en", {-1, -2}), "1o");
  EXPECT_EQ(quantities("ru", {-1, -2, -5}), "1fm");
  // 2147483648 has no rule by its last digits in ICU, but by the number n (PluralRules.cpp).
  EXPECT_EQ(quantities("ru", {std::numeric_limits<int32_t>::max()}), "m");
  EXPECT_EQ(quantities("ru", {std::numeric_limits<int32_t>::min()}), "o");
  EXPECT_EQ(quantities("ar", {std::numeric_limits<int32_t>::min()}), "m");
}

// Those of the code ICU has for the language.
TEST(PluralRules, AreOfTheCanonicalLanguage) {
  EXPECT_EQ(quantities("deu", {0, 1, 2}), "o1o");
  EXPECT_EQ(quantities("rus-RU", {1, 2, 5}), "1fm");
  EXPECT_EQ(quantities("tw", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("por-BR", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("por-PT", {0, 1, 2}), "o1o");
  // Afar has no rules, and Saho does.
  EXPECT_EQ(quantities("aa", {0, 1, 2}), "ooo");
  EXPECT_EQ(quantities("aa-saaho", {0, 1, 2}), "o1o");
  // Armenian does, and Western Armenian has none.
  EXPECT_EQ(quantities("hy", {0, 1, 2}), "11o");
  EXPECT_EQ(quantities("hy-arevmda", {0, 1, 2}), "ooo");
}

TEST(GetQuantityText, GivesTheTextOfTheQuantityOrOther) {
  App app(
      "<string name='s'>text</string>"
      "<plurals name='p'><item quantity='one'>%d day</item><item quantity='few'>@string/s</item>"
      "<item quantity='other'><b>%d</b> days</item></plurals>"
      "<plurals name='q'><item quantity='one'>@empty</item><item quantity='few'>@null</item>"
      "<item quantity='other'>o</item></plurals>"
      "<plurals name='r'><item quantity='one'>1</item></plurals>");
  app.language("en");
  EXPECT_EQ(app.text("plurals/p", 1), "%d day");
  EXPECT_EQ(app.text("plurals/p", 2), "styled %d days");
  EXPECT_EQ(app.text("plurals/q", 1), "o");
  EXPECT_EQ(app.text("plurals/r", 1), "1");
  EXPECT_EQ(app.text("plurals/r", 2), "none");
  EXPECT_EQ(app.text("string/s", 1), "none");
  EXPECT_FALSE(app.resources.getQuantityText(0, 1));
  app.language("ru");
  EXPECT_EQ(app.text("plurals/p", 2), "text");
  EXPECT_EQ(app.text("plurals/p", 5), "styled %d days");
  // @null is a value, of which Android makes the text "@0".
  EXPECT_EQ(app.text("plurals/q", 2), "null");

  const std::optional<ResId> p = app.table.find("@plurals/p", kPackage);
  uint32_t generation = 0;
  const std::optional<ResolvedValue> v = app.resources.getQuantityText(*p, 2, &generation);
  EXPECT_EQ(generation, app.resources.generation());
  EXPECT_EQ(v->id, app.table.find("@string/s", kPackage));
}

}  // namespace
}  // namespace hydroid::res
