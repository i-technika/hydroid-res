// Golden check for what is made of XML files and plurals (#100): what hydroid's getColorStateList,
// getColor, getFontFamily and getQuantityText give of the golden/trees app and of the framework
// against what Android gave on the emulator (TreeDumpTest.kt), in golden/trees/data.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "Framework.h"
#include "GoldenUtil.h"
#include "hydroid/res/ColorStateList.h"
#include "hydroid/res/FontFamily.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

using nlohmann::json;

constexpr const char* kPackage = "com.itechnika.hydroid.golden.trees";

ResourceTable withApp(ResourceTable table) {
  std::vector<Diagnostic> errors;
  EXPECT_TRUE(table.addPackage(HYDROID_TREES_RES_DIR, kPackage, kAppPackageId, &errors))
      << (errors.empty() ? std::string() : errors[0].message);
  return table;
}

json readGolden(const char* name) {
  std::ifstream in(std::filesystem::path(HYDROID_GOLDEN_TREES_DIR) / name);
  EXPECT_TRUE(in) << name;
  return json::parse(in);
}

ResId idOf(const ResourceTable& table, const std::string& name) {
  const std::optional<ResId> id = table.find("@" + name);
  EXPECT_TRUE(id) << name;
  return id.value_or(0);
}

std::string hex(uint32_t color) {
  char out[9];
  std::snprintf(out, sizeof out, "%08x", static_cast<unsigned>(color));
  return out;
}

// A list as TreeDumpTest writes it.
std::string show(const ResourceTable& table, const std::optional<ColorStateList>& list,
                 const std::vector<std::vector<ResId>>& views) {
  if (!list) return "throws";
  std::string out = hex(list->defaultColor());
  if (list->isStateful()) out += " stateful";
  if (list->isOpaque()) out += " opaque";
  for (const std::vector<ResId>& view : views) {
    const uint32_t color = list->colorForState(view, 1);
    out += color == list->colorForState(view, 2) ? " " + hex(color) : " -";
  }
  for (const ColorStateList::Item& item : list->items()) {
    out += " | " + hex(item.color);
    for (const int32_t state : item.states) {
      const uint32_t id =
          state < 0 ? 0u - static_cast<uint32_t>(state) : static_cast<uint32_t>(state);
      out += state < 0 ? " -" : " ";
      out += id == 0 ? "0" : table.nameOf(id).value_or("?");
    }
  }
  return out;
}

std::string show(const std::optional<uint32_t>& color) { return color ? hex(*color) : "throws"; }

// A list as `show` has it, without its colors.
std::string withoutColors(const std::string& list) {
  std::istringstream in(list);
  std::string out;
  for (std::string word; in >> word;) {
    if (word == "opaque") continue;
    const bool color =
        word.size() == 8 && word.find_first_not_of("0123456789abcdef") == std::string::npos;
    out += (color ? "color" : word) + " ";
  }
  return out;
}

// Counts what was compared, and tells of the first differences alone.
class Comparison {
 public:
  void same(const std::string& where, const std::string& golden, const std::string& ours) {
    compared_++;
    if (golden == ours || ++differences_ > 40) return;
    first_ += where + "\n  Android: " + golden + "\n  hydroid: " + ours + "\n";
  }
  size_t compared() const { return compared_; }
  ~Comparison() {
    if (differences_ != 0) ADD_FAILURE() << differences_ << " differ:\n" << first_;
  }

 private:
  size_t compared_ = 0;
  size_t differences_ = 0;
  std::string first_;
};

class GoldenColors {
 public:
  GoldenColors(const ResourceTable& table, const char* file)
      : table_(table), golden_(readGolden(file)), resources_(table) {
    const test::GoldenDevice device = test::goldenDevice(golden_.at("condition"));
    resources_.setConfiguration(device.config, device.locales);
    std::ifstream in(std::filesystem::path(HYDROID_GOLDEN_TREES_DIR) / "overlaid.txt");
    for (std::string line; std::getline(in, line);) {
      if (const std::optional<ResId> id = table.find("@" + line)) overlaid_.insert(*id);
    }
    EXPECT_FALSE(overlaid_.empty());
    for (const json& view : golden_.at("views")) {
      std::vector<ResId>& states = views_.emplace_back();
      const std::string names = view.get<std::string>();
      for (size_t start = 0; start < names.size();) {
        const size_t end = std::min(names.find(' ', start), names.size());
        states.push_back(idOf(table_, names.substr(start, end - start)));
        start = end + 1;
      }
    }
  }

  const json& json_of(const char* key) const { return golden_.at(key); }
  const Resources& resources() const { return resources_; }

  // The lists and the colors of `golden`, under the theme of `style`, "" for none of its own, or
  // with no theme for nullptr.
  void compare(Comparison& comparison, const std::string& where, const json& golden,
               const char* style) const {
    const Theme theme = themeOf(style);
    const json& first = golden.at("first");
    for (const auto& [name, list] : golden.at("lists").items()) {
      const ResId id = idOf(table_, name);
      if (overlaid_.count(id) != 0) continue;
      const bool changed = first.contains(name);
      std::string android = (changed ? first.at(name) : list).get<std::string>();
      if (isTrue(resources_.getValue(id))) android = "throws";
      std::string ours =
          show(table_,
               style != nullptr ? getColorStateList(theme, id) : getColorStateList(resources_, id),
               views_);
      std::set<ResId> seen;
      if (isOfOverlaid(theme, id, seen)) {
        EXPECT_EQ(withoutColors(android), withoutColors(ours)) << where << " " << name;
        continue;
      }
      comparison.same(where + " " + name, android, ours);
      // getColor was asked after that.
      if (changed) continue;
      comparison.same(where + " getColor " + name, golden.at("colors").at(name).get<std::string>(),
                      show(style != nullptr ? getColor(theme, id) : getColor(resources_, id)));
    }
  }

  // The colors of the framework that are no files.
  void comparePlain(Comparison& comparison, const std::string& where) const {
    const json& plain = golden_.at("plain");
    EXPECT_GT(plain.size(), 500u);
    for (const auto& [name, color] : plain.items()) {
      const ResId id = idOf(table_, name);
      const std::optional<ResolvedValue> value = resources_.getValue(id);
      std::set<ResId> seen;
      if (value && value->value.kind() != ValueKind::Color) continue;
      if (isOfOverlaid(Theme(resources_), id, seen)) continue;
      comparison.same(where + " " + name, color.get<std::string>(), show(getColor(resources_, id)));
    }
  }

  // TypedArray's of the elements of xml/tree_views.xml, of a theme whose `first` is given: what
  // Android gave when it first read a file, where that is not what it gave from then on
  // (ColorStateList.h), and so for the elements.
  void compareElements(Comparison& comparison, const std::string& where, const json& golden,
                       const json& first, const char* style) const {
    const Theme theme = themeOf(style);
    const ResId file = idOf(table_, std::string(kPackage) + ":xml/tree_views");
    const std::optional<ResolvedValue> value = resources_.getValue(file);
    ASSERT_TRUE(value);
    size_t elements = 0;
    for (XmlNode node = xmlRoot(*value->package, value->value).firstElement(); node;
         node = node.nextElement()) {
      ++elements;
      const std::string element(node.name());
      ASSERT_TRUE(golden.contains(element)) << element;
      std::vector<ResId> attrs;
      for (const auto& [name, values] : golden.at(element).items()) {
        attrs.push_back(idOf(table_, name));
      }
      std::sort(attrs.begin(), attrs.end());
      const AttributeSet set = attributeSet(node, file);
      const TypedArray array = obtainStyledAttributes(theme, &set, attrs);
      for (size_t i = 0; i < attrs.size(); i++) {
        const std::string name = table_.nameOf(attrs[i]).value_or("?");
        const json& values = golden.at(element).at(name);
        const std::string at = where + " " + element + " " + name;
        // Android tells one that is not there, null, from one that cannot be read, which it throws
        // for, and both are nullopt.
        const auto known = [](const json& text) {
          const auto out = text.get<std::string>();
          return out == "null" ? "throws" : out;
        };
        std::string list = known(values.at(0));
        std::string color = known(values.at(1));
        const std::string resource = table_.nameOf(array[i].value.id).value_or("");
        if (first.contains(resource)) {
          list = first.at(resource).get<std::string>();
          color = list.substr(0, list.find(' '));
        }
        if (isTrue(array[i].value)) list = "throws";
        comparison.same(at, list, show(table_, array.getColorStateList(i, theme), views_));
        comparison.same(at + " getColor", color, show(array.getColor(i, theme)));
      }
    }
    EXPECT_EQ(elements, golden.size());
  }

 private:
  Theme themeOf(const char* style) const {
    Theme theme(resources_);
    if (style != nullptr && *style != '\0') {
      EXPECT_TRUE(theme.applyStyle(idOf(table_, style), true)) << style;
    }
    return theme;
  }

  // Of a bool that is true Android makes a list of white, where it throws for false: it looks for
  // the list by the data of the value alone, -1, which is that of white too, and finds the one the
  // system had read of that before the app started.
  static bool isTrue(const std::optional<ResolvedValue>& value) {
    return value && value->value.kind() == ValueKind::Bool && value->value.boolValue();
  }

  // Whether the color `id` is of a resource that the emulator's own overlays give another value: a
  // reference leads to one, or it is a file with a color that is of one.
  bool isOfOverlaid(const Theme& theme, ResId id, std::set<ResId>& seen) const {
    if (overlaid_.count(id) != 0) return true;
    if (!seen.insert(id).second) return false;
    const std::optional<ResolvedValue> value =
        resources_.getValue(id, 0, nullptr, References::Keep);
    return value && isOfOverlaid(theme, *value, seen);
  }
  bool isOfOverlaid(const Theme& theme, const ResolvedValue& value, std::set<ResId>& seen) const {
    switch (value.value.kind()) {
      case ValueKind::Reference: return isOfOverlaid(theme, value.value.ref(), seen);
      case ValueKind::AttrRef: {
        if (!seen.insert(value.value.ref()).second) return false;
        const std::optional<ResolvedValue> of = theme.attr(value.value.ref(), References::Keep);
        return of && isOfOverlaid(theme, *of, seen);
      }
      case ValueKind::File:
        for (XmlNode root = xmlRoot(*value.package, value.value), node = root; node;
             node = node.next(root)) {
          for (size_t i = 0; i < node.attributeCount(); i++) {
            ResolvedValue attribute;
            attribute.value = node.attribute(i).value;
            attribute.package = value.package;
            if (isOfOverlaid(theme, attribute, seen)) return true;
          }
        }
        return false;
      default: return false;
    }
  }

  const ResourceTable& table_;
  json golden_;
  Resources resources_;
  std::vector<std::vector<ResId>> views_;
  std::set<ResId> overlaid_;
};

struct ThemeCase {
  const char* name;
  const char* style;
};

TEST(GoldenTree, ColorsAreThoseOfAndroid) {
  const ResourceTable table = withApp(test::frameworkTable());
  const ThemeCase themes[] = {
      {"Trees", "com.itechnika.hydroid.golden.trees:style/Theme.Trees"},
      {"Trees.Light", "com.itechnika.hydroid.golden.trees:style/Theme.Trees.Light"},
      {"none", ""},
      {"null", nullptr}};
  const ThemeCase frameworkThemes[] = {
      {"Material", "android:style/Theme.Material"},
      {"Material.Light", "android:style/Theme.Material.Light"},
      {"Holo", "android:style/Theme.Holo"},
      {"Holo.Light", "android:style/Theme.Holo.Light"},
      {"Theme", "android:style/Theme"},
      {"DeviceDefault", "android:style/Theme.DeviceDefault"},
      {"DeviceDefault.Light", "android:style/Theme.DeviceDefault.Light"},
      {"null", nullptr}};
  Comparison comparison;
  for (const char* file : {"default.json", "night.json"}) {
    const GoldenColors colors(table, file);
    ASSERT_EQ(colors.json_of("themes").size(), std::size(themes));
    for (const auto& [name, style] : themes) {
      const json& theme = colors.json_of("themes").at(name);
      const std::string where = std::string(file) + " " + name;
      // Every color of the app.
      EXPECT_GT(theme.at("lists").size(),
                table.package(kPackage)->type(ResType::Color)->entries.size());
      colors.compare(comparison, where, theme, style);
      if (style != nullptr) {
        colors.compareElements(comparison, where, theme.at("elements"), theme.at("first"), style);
      }
    }
    colors.comparePlain(comparison, std::string(file) + " framework");
    ASSERT_EQ(colors.json_of("framework").size(), std::size(frameworkThemes));
    for (const auto& [name, style] : frameworkThemes) {
      const json& theme = colors.json_of("framework").at(name);
      EXPECT_GT(theme.at("lists").size(), 100u);
      colors.compare(comparison, std::string(file) + " framework " + name, theme, style);
    }
  }
  EXPECT_GT(comparison.compared(), 4000u);
}

TEST(GoldenTree, FontsAreThoseOfAndroid) {
  const ResourceTable table = withApp(test::frameworkTable());
  const json golden = readGolden("default.json");
  Resources resources(table);
  const test::GoldenDevice device = test::goldenDevice(golden.at("condition"));
  resources.setConfiguration(device.config, device.locales);
  EXPECT_EQ(golden.at("fonts").size(),
            table.package(kPackage)->type(ResType::Font)->entries.size());
  const auto text = [](const std::optional<std::string>& of) { return of ? json(*of) : json(); };
  for (const auto& [name, expected] : golden.at("fonts").items()) {
    const std::optional<FontFamily> family = getFontFamily(resources, idOf(table, name));
    json ours;
    if (!family) {
      ours = expected == "throws" ? "throws" : "null";
    } else if (family->provider) {
      const FontFamily::Provider& p = *family->provider;
      EXPECT_TRUE(family->fonts.empty()) << name;
      ours = {{"Authority", p.authority},
              {"Package", p.package},
              {"Query", p.query},
              {"SystemFontFamilyName", text(p.systemFontFamily)},
              {"Certs", p.certs != 0 ? json("[[certificate]]") : json()}};
    } else if (expected.is_string()) {  // a file that is no XML
      ASSERT_EQ(family->fonts.size(), 1u) << name;
      ours = "file " + family->fonts[0].path;
    } else {
      ours["fonts"] = json::array();
      for (const FontFamily::Font& font : family->fonts) {
        ours["fonts"].push_back({{"FileName", font.path},
                                 {"Weight", font.weight},
                                 {"Italic", font.italic},
                                 {"TtcIndex", font.ttcIndex},
                                 {"VariationSettings", text(font.variationSettings)}});
      }
    }
    EXPECT_EQ(ours, expected) << name;
  }
}

// The text of plurals/all for each quantity, a letter each, in the languages ICU has rules for and
// in many it has not; and what the others give for a quantity they have no text for.
TEST(GoldenTree, PluralsAreThoseOfAndroid) {
  // Of the framework for string/ok alone, which each language has its own text for.
  const ResourceTable table = withApp(test::frameworkTable());
  const json golden = readGolden("plurals.json");
  const auto quantities =
      json::parse(golden.at("quantities").get<std::string>()).get<std::vector<int32_t>>();
  EXPECT_GT(quantities.size(), 150u);
  Resources resources(table);
  const auto textOf = [&](ResId id, int32_t quantity) -> std::string {
    const std::optional<ResolvedValue> v = resources.getQuantityText(id, quantity);
    if (!v) return "throws";
    switch (v->value.kind()) {
      case ValueKind::String: return "text:" + v->package->strings.at(v->value.index());
      case ValueKind::StyledString:
        return "styled:" + v->package->styledStrings.at(v->value.index()).text;
      // As TypedValue.coerceToString writes a reference to 0 and an attribute.
      case ValueKind::Null: return "text:@0";
      case ValueKind::AttrRef: return "text:?" + std::to_string(v->value.ref());
      default: return "a value of another kind";
    }
  };

  Comparison comparison;
  const ResId all = idOf(table, std::string(kPackage) + ":plurals/all");
  for (const auto& [tags, letters] : golden.at("all").items()) {
    std::vector<Config> locales;
    for (size_t start = 0; start <= tags.size();) {
      const size_t comma = std::min(tags.find(',', start), tags.size());
      const std::optional<Config> locale = parseLanguageTag(tags.substr(start, comma - start));
      ASSERT_TRUE(locale) << tags;
      locales.push_back(*locale);
      start = comma + 1;
    }
    resources.setConfiguration(Config{}, locales);
    std::string ours;
    for (const int32_t n : quantities) ours += textOf(all, n).substr(5);
    comparison.same(tags, letters.get<std::string>(), ours);
  }
  EXPECT_GT(comparison.compared(), 600u);

  for (const auto& [tags, plurals] : golden.at("texts").items()) {
    const test::GoldenDevice device = test::goldenDevice(plurals.at("condition"));
    resources.setConfiguration(device.config, device.locales);
    for (const auto& [name, texts] : plurals.items()) {
      if (name == "condition") continue;
      const ResId id = idOf(table, name);
      for (size_t n = 0; n < texts.size(); n++) {
        comparison.same(tags + " " + name + " " + std::to_string(n), texts[n].get<std::string>(),
                        textOf(id, static_cast<int32_t>(n)));
      }
    }
  }
}

}  // namespace
}  // namespace hydroid::res
