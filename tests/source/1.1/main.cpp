// A program of the C++ API of 1.1.0, written as README.md, "Compatibility", says one may count on.
// It must compile with every later 1.x as it is, and read the same: it built with the headers
// of 1.1.0, and stays as it is. The argument is the golden table/res.
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ColorStateList.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/Config.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/FontFamily.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/Value.h"
#include "hydroid/res/ValueParser.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"

namespace res = hydroid::res;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (ok) return;
  std::cerr << what << '\n';
  ++failures;
}

// A switch with a default, as an enum may get values.
std::string textOf(const res::Package& package, const res::Value& value) {
  switch (value.kind()) {
    case res::ValueKind::String: return std::string(package.strings[value.index()]);
    case res::ValueKind::StyledString:
      return std::string(std::string_view(package.styledStrings[value.index()].text));
    default: return {};
  }
}

void literals() {
  const std::optional<res::Value> color = res::parseColor("#0f0");
  check(color && *color == res::Value::color(0xff00ff00u, res::ColorFormat::Rgb4), "parseColor");
  const std::optional<res::Value> number = res::parseInteger("0x10");
  check(number && number->intValue() == 16 && number->intFormat() == res::IntFormat::Hex,
        "parseInteger");
  check(res::parseBool("true") == res::Value::boolean(true), "parseBool");
  check(res::parseFloatValue("1.5") == res::Value::floating(1.5f), "parseFloatValue");
  const std::optional<res::Value> size =
      res::parseLiteral("5dp", res::kFormatDimension | res::kFormatReference);
  const res::DisplayMetrics metrics = res::DisplayMetrics::forDensity(res::kDensityHdpi);
  check(size && size->kind() == res::ValueKind::Dimension &&
            res::complexToDimension(size->complexData(), metrics) == 7.5f &&
            res::complexToDimensionPixelOffset(size->complexData(), metrics) == 7 &&
            res::complexToDimensionPixelSize(size->complexData(), metrics) == 8,
        "a dimension");
  check(res::applyDimension(res::DimUnit::Sp, 10, metrics) == 15.0f, "applyDimension");
  // Metrics that a program fills in, by their names, scale every size alike.
  res::DisplayMetrics own{};
  own.density = 2;
  own.scaledDensity = 4;
  own.xdpi = 320;
  check(res::applyDimension(res::DimUnit::Sp, 30, own) == 120.0f, "metrics of the program's own");
  const std::optional<uint32_t> half = res::floatToComplex(0.5f, res::kComplexUnitFraction);
  check(half && res::complexToFloat(*half) == 0.5f &&
            res::complexToFraction(*half, 200, 1000) == 100.0f,
        "a fraction");
}

void configs() {
  const std::optional<res::Config> land = res::parseConfig("ko-rKR-land");
  const std::optional<res::ResDir> dir = res::parseResDir("values-land");
  const std::optional<res::Config> korean = res::parseLanguageTag("ko-KR");
  check(land && dir && korean, "the parsers of configurations");
  if (!land || !dir || !korean) return;
  res::Config device = *korean;
  device.orientation = res::Orientation::Land;
  check(device == *land && res::toString(*land) == "ko-rKR-land", "a Config");
  check(dir->type == "values" && res::matches(dir->config, device), "matches");
  check(res::isBetterThan(*land, dir->config, device), "isBetterThan");
  check(res::compareConfigs(*land, *land) == 0 && device != dir->config, "compareConfigs");
}

void packages(const res::ResourceTable& table) {
  const res::Package* package = table.package("com.example");
  check(package != nullptr && package == table.package(res::kAppPackageId), "package");
  if (package == nullptr) return;
  size_t entries = 0;
  for (const res::Package& each : table.packages()) {
    for (const res::TypeTable& type : each.types) {
      for (const res::Entry& entry : type.entries) {
        check(!std::string_view(entry.name).empty() && entry.candidates.size() != 0, "an entry");
        for (const res::Candidate& candidate : entry.candidates) {
          const res::Config& config = candidate.config;
          check(res::matches(config, config), "the configuration of a candidate");
        }
        ++entries;
      }
    }
  }
  check(entries != 0 && table.packages().size() == 1, "entries");
  check(package->type(res::ResType::String) != nullptr, "type");

  const std::optional<res::ResId> things =
      table.find("com.example", res::ResType::Plurals, "things");
  const res::Entry* entry = things ? table.entry(*things) : nullptr;
  check(entry != nullptr, "the entry of a plurals");
  if (entry != nullptr) {
    const res::Plurals& plurals = package->plurals[entry->candidates[0].value.index()];
    const auto& other = plurals.items[static_cast<size_t>(res::Quantity::Other)];
    check(other && textOf(*package, *other) == "%d things", "an item of a plurals");
    check(table.nameOf(*things) == "com.example:plurals/things", "nameOf");
    check(res::packageId(*things) == res::kAppPackageId &&
              res::makeResId(res::packageId(*things), res::typeId(*things),
                             res::entryId(*things)) == *things,
          "the parts of an id");
  }
  std::ostringstream all;
  res::dump(all, table);
  check(!all.str().empty(), "dump");
}

void values(const res::ResourceTable& table) {
  const auto id = [&](std::string_view name) {
    return table.find(name, "com.example").value_or(0);
  };
  res::Resources resources(table);
  res::Config device;
  device.orientation = res::Orientation::Land;
  const std::optional<res::Config> korean = res::parseLanguageTag("ko-KR");
  const std::optional<res::Config> english = res::parseLanguageTag("en");
  if (!korean || !english) return;
  resources.setConfiguration(device, {*korean});
  check(resources.configuration().orientation == res::Orientation::Land, "configuration");

  uint32_t generation = 0;
  const std::optional<res::ResolvedValue> text =
      resources.getValue(id("@string/config_order"), 0, &generation);
  check(text && text->package != nullptr && textOf(*text->package, text->value) == "ko-rKR",
        "getValue");
  check(generation == resources.generation(), "generation");
  const std::optional<res::ResolvedValue> color = resources.getValue(id("@color/alias"));
  check(color && color->value.kind() == res::ValueKind::Color && color->id == id("@color/rgb8"),
        "a reference followed");
  const std::optional<res::ResolvedValue> alias =
      resources.getValue(id("@color/alias"), 0, nullptr, res::References::Keep);
  check(alias && alias->value == res::Value::reference(id("@color/rgb8")), "a reference kept");
  const std::optional<res::ResolvedValue> things =
      resources.getQuantityText(id("@plurals/things"), 5);
  check(things && textOf(*things->package, things->value) == "%d things", "getQuantityText");
  const std::optional<res::ResolvedValue> data = resources.getValue(id("@raw/data"));
  check(data && data->value.kind() == res::ValueKind::File &&
            std::string_view(data->package->files[data->value.index()].source) == "raw/data.bin",
        "a file");
  check(res::getColor(resources, id("@color/rgb8")).has_value(), "getColor");

  res::Theme theme(resources);
  const res::ResId colorAttr = id("@attr/colorAttr");
  const res::ResId limited = id("@attr/limited");
  check(theme.applyStyle(id("@style/Base"), false), "applyStyle");
  check(theme.attr(colorAttr).has_value(), "attr");
  res::TypedArray array = res::obtainStyledAttributes(theme, nullptr, {colorAttr, limited});
  check(array.size() == 2 && array.getColor(0) == 0xff00ff00u && array.getInt(1) == 3,
        "obtainStyledAttributes");
  res::Attribute attribute;
  attribute.attr = limited;
  attribute.value = res::Value::integer(5);
  res::AttributeSet set;
  set.attributes.push_back(attribute);
  array = res::obtainStyledAttributes(theme, &set, {colorAttr, limited}, 0, 0);
  check(array.getInteger(1) == 5 && array.hasValue(0), "an AttributeSet");
  const std::optional<res::TypedArray> integers =
      res::obtainTypedArray(resources, id("@array/integers"));
  check(integers && integers->size() == 4 && (*integers)[3].value.id == id("@integer/dec"),
        "obtainTypedArray");

  const res::ResId rgb4 = id("@color/rgb4");
  const std::optional<res::TypedArray> mixed = res::obtainTypedArray(resources, id("@array/mixed"));
  check(mixed && mixed->size() == 9, "an array of many kinds");
  if (mixed && mixed->size() == 9) {
    res::DisplayMetrics metrics{};
    metrics.density = 2;
    metrics.scaledDensity = 2;
    metrics.xdpi = 320;
    check(mixed->getResourceId(0) == rgb4 && mixed->getColor(0) == res::getColor(resources, rgb4),
          "getResourceId");
    const std::optional<res::ColorStateList> colors = mixed->getColorStateList(0, theme);
    check(colors && colors->defaultColor() == mixed->getColor(0, theme), "getColorStateList");
    check(mixed->getFloat(1) == 1.0f, "getFloat");
    check(mixed->getString(2) == "hello", "getString");
    check(mixed->getDimension(4, metrics) == 32.0f &&
              mixed->getDimensionPixelOffset(4, metrics) == 32 &&
              mixed->getDimensionPixelSize(4, metrics) == 32 &&
              mixed->getLayoutDimension(4, metrics) == 32,
          "getDimension");
    check(mixed->getBoolean(5) == true, "getBoolean");
    check(!mixed->getFraction(2, 1, 1), "getFraction");
  }
  const std::optional<res::ColorStateList> plain = res::getColorStateList(theme, rgb4);
  check(plain && plain->defaultColor() == res::getColor(theme, rgb4), "the colors of a color");

  res::Theme copy(theme);
  copy.clear();
  check(!copy.attr(colorAttr) && theme.attr(colorAttr), "a copy of a theme");
  copy = theme;
  check(copy.attr(colorAttr).has_value(), "a theme given another");
  check(resources.candidateForDensity(rgb4, res::kDensityXhdpi) != nullptr, "candidateForDensity");

  // Held upright, as layout-land/ has another main.xml.
  device.orientation = res::Orientation::Port;
  resources.setConfiguration(device, {*korean});
  const res::XmlNode root = res::xmlRoot(resources, id("@layout/main"));
  check(root && root.isElement() && root.name() == "LinearLayout", "xmlRoot");
  size_t elements = 0;
  for (res::XmlNode node = root; node; node = node.next(root)) {
    for (size_t i = 0; i < node.attributeCount(); ++i) {
      const res::XmlAttribute each = node.attribute(i);
      check(!each.name.empty(), "an attribute");
    }
    ++elements;
  }
  check(elements == 3 && res::attributeSet(root).attributes.size() <= root.attributeCount(),
        "the elements");

  const res::ColorStateList red = res::ColorStateList::of(0xffff0000u);
  check(red.defaultColor() == 0xffff0000u && !red.isStateful() && red.isOpaque() &&
            red.colorForState({}, 0) == 0xffff0000u,
        "a ColorStateList");
  const std::optional<res::FontFamily> font = res::getFontFamily(resources, id("@font/font"));
  check(font && font->fonts.size() == 1 && font->fonts[0].id == id("@font/font"), "getFontFamily");

  // The languages of the app, whose fields are set by their names.
  res::LocaleConfig languages;
  languages.supported = {*english, *korean};
  languages.defaultLocale = *english;
  resources.setLocaleConfig(languages);
  resources.setConfiguration(device, {*korean, *english});
  check(resources.candidate(id("@string/config_order")) != nullptr, "candidate");
}

// The pools of a package, by the index of a value.
void pools(const res::ResourceTable& table) {
  const res::Package* package = table.package("com.example");
  if (package == nullptr) return;
  const auto value = [&](std::string_view name) -> res::Value {
    const res::Entry* entry = table.entry(table.find(name, "com.example").value_or(0));
    return entry != nullptr ? entry->candidates[0].value : res::Value();
  };
  const res::Value style = value("@style/Base");
  const res::Value array = value("@array/integers");
  const res::Value attr = value("@attr/limited");
  const res::Value styleable = value("@styleable/TableView");
  check(style.kind() == res::ValueKind::Style && array.kind() == res::ValueKind::Array &&
            attr.kind() == res::ValueKind::AttrDecl &&
            styleable.kind() == res::ValueKind::StyleableDecl,
        "the kinds of the pools");
  if (failures != 0) return;
  check(package->styles[style.index()].parent == 0 &&
            package->styles[style.index()].items.size() == 2,
        "a style");
  check(package->arrays[array.index()].items.at(1).intValue() == 16, "an array");
  check((package->attrs[attr.index()].formats & res::kFormatInteger) != 0, "an attribute");
  check(package->styleables[styleable.index()].attrs.size() == 4, "a styleable");

  const res::Resources resources(table);
  const std::optional<res::ResolvedValue> followed =
      resources.resolve(*package, package->arrays[array.index()].items[3]);
  check(followed && followed->value.kind() == res::ValueKind::Int, "resolve");
}

// A path in each way a program gives one, to files that are not what is asked for.
void notTheirFiles(const std::filesystem::path& file) {
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  check(!table.addHrt(file, &errors) && !errors.empty() && !errors[0].message.empty(),
        "addHrt of a path");
  check(!table.addHrt(file.string()) && !table.addHrt(file.string().c_str(), &errors),
        "addHrt of a text");
  check(table.packages().empty(), "a table that nothing was loaded into");
  errors.clear();
  check(!res::parseLocaleConfig(file, &errors) && !errors.empty(), "parseLocaleConfig");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: " << argv[0] << " <table/res>\n";
    return 2;
  }
  try {
    check(std::string_view(res::version()) == HYDROID_RES_VERSION, "version");
    check(res::kEmulatedSdkVersion >= 37, "kEmulatedSdkVersion");
    literals();
    configs();

    res::LoadOptions options;
    options.minSdk = 21;
    std::string error;
    check(res::parseFeatureFlags("a.b=true,c.d=false", options.featureFlags, &error) &&
              options.featureFlags.size() == 2,
          "parseFeatureFlags");
    res::ResourceTable table;
    std::vector<res::Diagnostic> errors;
    if (!table.addPackage(argv[1], "com.example", res::kAppPackageId, options, &errors)) {
      for (const res::Diagnostic& e : errors) std::cerr << e << '\n';
      return 1;
    }
    packages(table);
    values(table);
    pools(table);
    notTheirFiles(std::filesystem::path(argv[1]) / "raw" / "data.bin");
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return failures == 0 ? 0 : 1;
}
