// Golden check for matching and references: for every device condition of golden/data, the value
// hydroid picks of each resource of the golden app, with its references followed into the
// framework, against the one Android resolved on the emulator, and the locale it reads the
// resources in. The pick_ strings of the app's values*/match.xml say which folder they are in, so
// a value picked from another folder shows as its name. The fw_ resources of its
// values*/framework.xml lead to what is in the framework. The colors that are attributes are also
// checked as a view sees them, looked up in a theme (#41).

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Framework.h"
#include "GoldenUtil.h"
#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"

namespace hydroid::res {
namespace {

using test::forEachGoldenCondition;
using test::GoldenDevice;
using test::goldenDevice;

constexpr const char* kPackage = "com.itechnika.hydroid.golden";

constexpr int kTypeAttribute = 2;    // TypedValue.TYPE_ATTRIBUTE
constexpr int kTypeString = 3;       // TypedValue.TYPE_STRING
constexpr int kTypeDimension = 5;    // TypedValue.TYPE_DIMENSION
constexpr int kTypeFraction = 6;     // TypedValue.TYPE_FRACTION
constexpr int kTypeIntBoolean = 18;  // TypedValue.TYPE_INT_BOOLEAN

// The framework's res/ and the golden app's, as hydroid loads them.
const ResourceTable& table() {
  static const ResourceTable t = [] {
    ResourceTable loaded = test::frameworkTable();
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(loaded.addPackage(HYDROID_TEST_RES_DIR, kPackage, kAppPackageId, &errors))
        << (errors.empty() ? std::string() : errors[0].message);
    return loaded;
  }();
  return t;
}

// A value as TypedValue has it: its type and data, and the text of a string, or the path of a
// file, whose data is only its place in a pool.
struct Resolved {
  int type = 0;
  uint32_t data = 0;
  std::string text;
};

// What Resources::getValue or Theme::attr found, as the golden app has it of
// Resources.getValue(id, value, true) or Theme.resolveAttribute. A reference to an attribute, which
// takes a theme to follow, Android gives as TYPE_ATTRIBUTE and the id of the attribute, and hydroid
// as an AttrRef of it.
std::optional<Resolved> resolve(const std::optional<ResolvedValue>& found) {
  if (!found) return std::nullopt;
  const Value& v = found->value;
  switch (v.kind()) {
    case ValueKind::String:
      return Resolved{kTypeString, 0, std::string(found->package->strings.at(v.index()))};
    case ValueKind::StyledString:
      return Resolved{kTypeString, 0,
                      std::string(found->package->styledStrings.at(v.index()).text)};
    case ValueKind::File:
      return Resolved{kTypeString, 0, std::string(found->package->files.at(v.index()).path)};
    case ValueKind::AttrRef: return Resolved{kTypeAttribute, v.ref(), {}};
    case ValueKind::Color: return Resolved{static_cast<int>(v.colorFormat()), v.argb(), {}};
    case ValueKind::Dimension: return Resolved{kTypeDimension, v.complexData(), {}};
    case ValueKind::Fraction: return Resolved{kTypeFraction, v.complexData(), {}};
    case ValueKind::Int:
      return Resolved{static_cast<int>(v.intFormat()), static_cast<uint32_t>(v.intValue()), {}};
    case ValueKind::Bool: return Resolved{kTypeIntBoolean, v.boolValue() ? 0xffffffffu : 0u, {}};
    default: return std::nullopt;
  }
}

// A locale without telling a language's old code from its new one: Android's Configuration
// names Hebrew he, and its resources iw.
std::string localeKey(const Config& c) {
  Config locale;
  locale.lang = c.lang;
  static constexpr std::pair<const char*, const char*> kOldAndNew[] = {
      {"iw", "he"}, {"in", "id"}, {"ji", "yi"}};
  for (const auto& [oldCode, newCode] : kOldAndNew) {
    if (std::string(c.lang.data()) == oldCode) locale.lang = {newCode[0], newCode[1]};
  }
  locale.region = c.region;
  locale.script = c.script;
  locale.variant = c.variant;
  return toString(locale);
}

// The completion criterion of steps 5 and 6: hydroid picks what Android picked, under every
// condition, and follows the references in it to what Android did, those to the framework included.
TEST(GoldenMatch, PicksWhatAndroidPicked) {
  size_t conditions = 0;
  size_t values = 0;
  size_t themed = 0;
  forEachGoldenCondition([&](const std::string& condition, const nlohmann::json& golden) {
    SCOPED_TRACE(condition);
    conditions++;
    const GoldenDevice device = goldenDevice(golden.at("condition"));
    Resources resources(table());
    resources.setConfiguration(device.config, device.locales);

    // The locale Android put first is the one it read the resources in.
    const std::string locales =
        golden.at("condition").at("configuration").at("locales").get<std::string>();
    const std::optional<Config> first = parseLanguageTag(locales.substr(0, locales.find(',')));
    ASSERT_TRUE(first) << locales;
    EXPECT_EQ(localeKey(resources.configuration()), localeKey(*first))
        << "of " << golden.at("condition").at("requestedLocales");

    for (const auto& [key, v] : golden.at("values").items()) {
      SCOPED_TRACE(key);
      values++;
      const size_t slash = key.find('/');
      const std::optional<ResType> type = parseResType(key.substr(0, slash));
      ASSERT_TRUE(type);
      const std::optional<ResId> id = table().find(kPackage, *type, key.substr(slash + 1));
      ASSERT_TRUE(id);
      // The id aapt2 gave it in the app.
      EXPECT_EQ(*id, std::stoul(v.at("id").get<std::string>(), nullptr, 16));

      const std::optional<Resolved> resolved = resolve(resources.getValue(*id));
      ASSERT_TRUE(resolved) << "no value picked";
      const int goldenType = v.at("type").get<int>();
      EXPECT_EQ(resolved->type, goldenType);
      if (goldenType == kTypeString) {
        EXPECT_EQ(resolved->text, v.at("string").get<std::string>());
      } else {
        EXPECT_EQ(resolved->data, static_cast<uint32_t>(v.at("data").get<int64_t>()));
      }
    }

    // The colors that are ?attr/x, in each theme: null where it has no such attribute.
    for (const auto& [name, colors] : golden.at("themes").items()) {
      SCOPED_TRACE(name);
      const std::optional<ResId> style =
          table().find(name.rfind("android:", 0) == 0 ? "android" : kPackage, ResType::Style,
                       name.substr(name.find(':') + 1));
      ASSERT_TRUE(style);
      Theme theme(resources);
      EXPECT_TRUE(theme.applyStyle(*style, true));
      for (const auto& [key, v] : colors.items()) {
        SCOPED_TRACE(key);
        themed++;
        const std::optional<ResId> id =
            table().find(kPackage, ResType::Color, key.substr(key.find('/') + 1));
        ASSERT_TRUE(id);
        const std::optional<ResolvedValue> attr = resources.getValue(*id);
        ASSERT_TRUE(attr && attr->value.kind() == ValueKind::AttrRef);
        const std::optional<Resolved> resolved = resolve(theme.attr(attr->value.ref()));
        ASSERT_EQ(resolved.has_value(), !v.is_null());
        if (!resolved) continue;
        EXPECT_EQ(resolved->type, v.at("type").get<int>());
        EXPECT_EQ(resolved->data, static_cast<uint32_t>(v.at("data").get<int64_t>()));
      }
    }
  });
  // The matrix of 7 densities x 3 languages x night x orientation x 3 smallest widths, the
  // extras of GoldenDumpTest.kt, one for each thing the matrix does not vary, and the three
  // grammatical genders, which it sets for the whole app.
  EXPECT_EQ(conditions, 252u + 125u + 3u);
  // Every resource of the app of the types GoldenDumpTest.kt dumps, under every condition.
  const std::set<ResType> dumped = {ResType::String,   ResType::Color,   ResType::Dimen,
                                    ResType::Fraction, ResType::Integer, ResType::Bool,
                                    ResType::Drawable};
  // The others have no value of one line; golden/styles/data has the styles and attributes.
  const std::set<ResType> others = {ResType::Attr, ResType::Style, ResType::Styleable,
                                    ResType::Xml};
  size_t resources = 0;
  for (const TypeTable& type : table().package(kPackage)->types) {
    if (dumped.count(type.type) != 0) {
      resources += type.entries.size();
    } else {
      EXPECT_EQ(others.count(type.type), 1u) << toString(type.type);
    }
  }
  EXPECT_EQ(values, conditions * resources);
  EXPECT_EQ(themed, conditions * 3 * 3);  // the colors attr_ under the three themes
}

// The texts, or else the types and data, that Android gave the resources of the app whose key, as
// "string/pick_night", `wanted` takes, by the key, under all the conditions.
template <typename Wanted>
std::map<std::string, std::set<std::string>> goldenValues(Wanted&& wanted) {
  std::map<std::string, std::set<std::string>> out;
  forEachGoldenCondition([&](const std::string&, const nlohmann::json& golden) {
    for (const auto& [key, v] : golden.at("values").items()) {
      if (!wanted(key)) continue;
      const int type = v.at("type").get<int>();
      out[key].insert(type == kTypeString ? v.at("string").get<std::string>()
                                          : std::to_string(type) + ":" + v.at("data").dump());
    }
  });
  return out;
}

// Every value of a pick_ string is there to be picked under some condition: one that never is
// checks nothing. Those that Android never picks are listed with the reason.
TEST(GoldenMatch, EveryFolderIsPickedSomewhere) {
  const std::map<std::string, std::set<std::string>> golden =
      goldenValues([](const std::string& key) { return key.rfind("string/pick_", 0) == 0; });
  // The match.xml files alone, which hold the pick_ strings and name nothing of the framework, as
  // that takes seconds to load.
  test::TempDir dir;
  for (const auto& folder : std::filesystem::directory_iterator(HYDROID_TEST_RES_DIR)) {
    const std::filesystem::path file = folder.path() / "match.xml";
    if (!std::filesystem::exists(file)) continue;
    const std::filesystem::path copy = dir.path() / "res" / folder.path().filename();
    std::filesystem::create_directories(copy);
    std::filesystem::copy_file(file, copy / "match.xml");
  }
  ResourceTable strings;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(strings.addPackage(dir.path() / "res", kPackage, kAppPackageId, &errors))
      << (errors.empty() ? std::string() : errors[0].message);
  std::map<std::string, std::set<std::string>> never;
  const Package& package = *strings.package(kPackage);
  EXPECT_EQ(golden.size(), package.type(ResType::String)->entries.size());
  for (const Entry& entry : package.type(ResType::String)->entries) {
    const auto picked = golden.find("string/" + entry.name);
    for (const Candidate& candidate : entry.candidates) {
      const std::string text(package.strings.at(candidate.value.index()));
      if (picked == golden.end() || picked->second.count(text) == 0) {
        never[std::string(entry.name)].insert(text);
      }
    }
  }
  const std::map<std::string, std::set<std::string>> kNeverPicked = {
      // The emulator always says what its screen, its colors and its input are, so a value for
      // one of their states is always there to take.
      {"pick_gamut", {"default"}},
      {"pick_hdr", {"default"}},
      {"pick_keyboard", {"default"}},
      {"pick_keys_hidden", {"default"}},
      {"pick_layout_dir", {"default"}},
      {"pick_long", {"default"}},
      {"pick_navigation", {"default"}},
      {"pick_night", {"default"}},
      {"pick_orientation", {"default"}},
      {"pick_round", {"default"}},
      {"pick_size", {"default"}},
      {"pick_touch", {"default"}},
      // No density is mdpi, and values-mdpi/ comes after values/ in the table.
      {"pick_density", {"default"}},
      // anydpi is better than any density.
      {"pick_density_any", {"default", "mdpi", "nodpi", "xhdpi"}},
      // Hebrew and Indonesian are iw and in to Android's resources: values-he/ and values-id/
      // are of no device.
      {"pick_he", {"he"}},
      {"pick_id", {"id"}},
      // Android gives its resources no navigationHidden.
      {"pick_nav_hidden", {"navexposed", "navhidden"}},
      // The emulator's display is 2400x1080 with its longer side first, in either orientation:
      // larger than 1920x1080, which is better than 800x480, and smaller than 4000x3000.
      {"pick_pixels", {"4000x3000", "800x480", "default"}},
      // Every condition is of API 37.2: v30 and v37 always match, v38 never does. The app is built
      // for API 24 and up, so aapt2 leaves out what v21 replaces there, the value of values/.
      // v37 is better than v36.1, the version going before the minor one.
      {"pick_precedence", {"default"}},
      {"pick_version", {"default", "v21", "v30", "v36.1", "v38"}},
      // Of its minor versions, v37.2 is better than v37.1, and v37.3 needs 37.3 or later.
      {"pick_minor_version", {"default", "v36", "v36.1", "v37.1", "v37.3"}},
  };
  EXPECT_EQ(never, kNeverPicked);
}

// The resources of the framework that differ by night, screen, density or language did differ under
// the conditions, so that following a reference to the wrong value of one shows.
TEST(GoldenMatch, FrameworkValuesDifferByDevice) {
  const std::set<std::string> differ = {
      "color/fw_app_night",   // another resource of the framework by night
      "color/fw_night",       // by night
      "dimen/fw_width",       // by smallest width
      "fraction/fw_size",     // by screen size
      "drawable/fw_density",  // by density
      "drawable/fw_density_reference",
      "string/fw_cancel",  // by language
  };
  std::map<std::string, std::set<std::string>> golden =
      goldenValues([&](const std::string& key) { return differ.count(key) != 0; });
  EXPECT_EQ(golden.size(), differ.size());
  // The app's own texts for the pseudo-locales, which are not of the framework.
  for (const char* own : {"en-rXA", "ar-rXB"}) {
    EXPECT_EQ(golden["string/fw_cancel"].erase(own), 1u) << own;
  }
  for (const auto& [key, values] : golden) EXPECT_GT(values.size(), 1u) << key;
}

}  // namespace
}  // namespace hydroid::res
