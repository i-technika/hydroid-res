// Golden check for themes and styled attributes: for every device condition of golden/styles/data,
// what hydroid's Theme and obtainStyledAttributes give against what Android's gave on the emulator:
// the attributes of TextView, Button and others of the framework's views under its themes, and
// those of the elements of the golden app's xml/golden_views.xml under the app's; and what themes
// give that were made for another configuration. And for those of golden/libraries/data, which are
// of an app with AppCompat and Material Components, the buttons and texts of the two.

#include <gtest/gtest.h>
#include <pugixml.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "AndroidLibraries.h"
#include "Framework.h"
#include "GoldenUtil.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/ValueParser.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

using nlohmann::json;

constexpr const char* kPackage = "com.itechnika.hydroid.golden";

// The framework's res/, the golden app's and, if they are fetched, that of the app with libraries,
// as hydroid loads them. Two apps of one device have one package id, so the second has another
// here, which nothing below shows: the ids are written as names.
const ResourceTable& table() {
  static const ResourceTable t = [] {
    ResourceTable loaded = test::frameworkTable();
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(loaded.addPackage(HYDROID_TEST_RES_DIR, kPackage, kAppPackageId, &errors))
        << (errors.empty() ? std::string() : errors[0].message);
    if (!test::androidLibraries().libraries.empty()) {
      test::addLibrariesApp(loaded, kAppPackageId + 1);
    }
    return loaded;
  }();
  return t;
}

// The id of a name as Resources.getResourceName has it, "android:^attr-private/x" too; 0 for "".
ResId idOf(const std::string& name) {
  if (name.empty()) return 0;
  const size_t colon = name.find(':');
  const size_t slash = name.find('/', colon);
  const std::string type = name.substr(colon + 1, slash - colon - 1);
  const std::optional<ResType> resType =
      type == toString(ResType::AttrPrivate) ? ResType::AttrPrivate : parseResType(type);
  if (!resType) {
    ADD_FAILURE() << "no type: " << name;
    return 0;
  }
  const std::optional<ResId> id =
      table().find(name.substr(0, colon), *resType, name.substr(slash + 1));
  if (!id) ADD_FAILURE() << "not in the table: " << name;
  return id.value_or(0);
}

std::string nameOf(ResId id) { return id == 0 ? "-" : table().nameOf(id).value_or("?"); }

std::string hex(uint32_t data) {
  char out[11];
  std::snprintf(out, sizeof out, "0x%08x", static_cast<unsigned>(data));
  return out;
}

// A value as StyleDumpTest writes it, "type resource source density value". `strings` is the text
// of a String of the AttributeSet.
std::string show(const ResolvedValue& v, ResId source, std::string_view text = {}) {
  const Value& value = v.value;
  std::string type;
  std::string data;
  switch (value.kind()) {
    // The dump has no more of these two.
    case ValueKind::Null: return "0 - " + nameOf(source) + " 0 0x00000000";
    case ValueKind::Empty: return "0 - " + nameOf(source) + " 0 0x00000001";
    case ValueKind::Reference:
      type = "1";
      data = nameOf(value.ref());
      break;
    case ValueKind::AttrRef:
      type = "2";
      data = nameOf(value.ref());
      break;
    case ValueKind::String:
      type = "3";
      data = v.package != nullptr ? v.package->strings.at(value.index()).view() : text;
      break;
    case ValueKind::StyledString:
      type = "3";
      data = v.package->styledStrings.at(value.index()).text;
      break;
    case ValueKind::File:
      type = "3";
      data = v.package->files.at(value.index()).path;
      break;
    case ValueKind::Float: {
      type = "4";
      const float number = value.floatValue();
      uint32_t bits = 0;
      std::memcpy(&bits, &number, sizeof bits);
      data = hex(bits);
      break;
    }
    case ValueKind::Dimension:
      type = "5";
      data = hex(value.complexData());
      break;
    case ValueKind::Fraction:
      type = "6";
      data = hex(value.complexData());
      break;
    case ValueKind::Int:
      type = std::to_string(static_cast<int>(value.intFormat()));
      data = hex(static_cast<uint32_t>(value.intValue()));
      break;
    case ValueKind::Bool:
      type = "18";
      data = hex(value.boolValue() ? 0xffffffffu : 0u);
      break;
    case ValueKind::Id:
      type = "18";
      data = hex(0);
      break;
    case ValueKind::Color:
      type = std::to_string(static_cast<int>(value.colorFormat()));
      data = hex(value.argb());
      break;
    default: return "a value no TypedValue has";
  }
  const int density = v.candidate != nullptr ? v.candidate->config->density : 0;
  return type + " " + nameOf(v.id) + " " + nameOf(source) + " " + std::to_string(density) + " " +
         data;
}

// Compares, and tells of the first differences alone, as one mistake makes thousands, with how many
// each theme has.
class Comparison {
 public:
  // `data` is the folder of the dumps, with their overlaid.txt.
  explicit Comparison(const char* data) : overlaid_(readOverlaid(data)) {}

  // Of what theme the comparisons that follow are.
  void theme(const std::string& name) { theme_ = name; }

  // `golden` and `ours` as `show` has them. Of a resource that an overlay of the emulator gives
  // another value, ours must be the one that resource has without it, from the same source.
  void value(const std::string& where, const std::string& golden, const std::string& ours,
             const Resources& resources) {
    if (golden != "none") values_++;
    if (golden == ours) return;
    const size_t resource = golden.find(' ') + 1;
    const size_t source = golden.find(' ', resource) + 1;
    const std::string name = golden.substr(resource, source - 1 - resource);
    if (overlaid_.count(name) != 0) {
      const std::optional<ResolvedValue> own = resources.getValue(idOf(name));
      const std::string from = golden.substr(source, golden.find(' ', source) - source);
      if (own && ours == show(*own, from == "-" ? 0 : idOf(from))) return;
    }
    differ(where, golden, ours);
  }

  void same(const std::string& where, const std::string& golden, const std::string& ours) {
    if (golden != ours) differ(where, golden, ours);
  }

  // How many values Android gave, without the attributes it had none for.
  size_t values() const { return values_; }

  ~Comparison() {
    if (differences_ == 0) return;
    std::string themes;
    for (const auto& [name, count] : byTheme_) themes += name + " " + std::to_string(count) + "\n";
    ADD_FAILURE() << differences_ << " differ:\n" << themes << first_;
  }

 private:
  void differ(const std::string& where, const std::string& golden, const std::string& ours) {
    byTheme_[theme_]++;
    if (++differences_ > 60) return;
    first_ += where + "\n  Android: " + golden + "\n  hydroid: " + ours + "\n";
  }

  static std::set<std::string> readOverlaid(const char* data) {
    std::set<std::string> out;
    std::ifstream in(std::filesystem::path(data) / "overlaid.txt");
    EXPECT_TRUE(in) << "no overlaid.txt in " << data;
    for (std::string line; std::getline(in, line);) out.insert(line);
    return out;
  }

  // The framework's resources that the emulator's own overlays give another value: those of its
  // look, and of the colors it makes of the wallpaper (pull_golden.py).
  const std::set<std::string> overlaid_;
  std::string theme_;
  size_t values_ = 0;
  size_t differences_ = 0;
  std::map<std::string, size_t> byTheme_;
  std::string first_;
};

// The value aapt2 compiles `text` to for the attribute `attr`.
Attribute attribute(ResId attr, const std::string& text) {
  Attribute out;
  out.attr = attr;
  if (text == "@null") return out;
  if (text == "@empty") {
    out.value = Value::empty();
  } else if (text[0] == '@' || text[0] == '?') {
    const std::optional<ResId> id = table().find(std::string_view(text).substr(1), kPackage);
    EXPECT_TRUE(id) << text;
    if (id) out.value = text[0] == '@' ? Value::reference(*id) : Value::attrRef(*id);
  } else {
    const Package& package = *table().package(packageId(attr));
    const Value& decl = package.entry(attr)->candidates.at(0).value;
    const std::optional<Value> literal = parseLiteral(text, package.attrs.at(decl.index()).formats);
    out.value = literal.value_or(Value::string(0));
    if (!literal) out.text = text;
  }
  return out;
}

// The elements of xml/golden_views.xml, by their names.
std::map<std::string, AttributeSet> goldenViews() {
  std::map<std::string, AttributeSet> out;
  pugi::xml_document xml;
  const std::filesystem::path file =
      std::filesystem::path(HYDROID_TEST_RES_DIR) / "xml" / "golden_views.xml";
  EXPECT_TRUE(xml.load_file(file.c_str()));
  for (const pugi::xml_node node : xml.child("views").children()) {
    AttributeSet set;
    set.source = idOf(std::string(kPackage) + ":xml/golden_views");
    for (const pugi::xml_attribute a : node.attributes()) {
      const std::string name = a.name();
      if (name == "style") {
        set.style = attribute(0, a.value()).value;
        continue;
      }
      const std::string package = name.rfind("android:", 0) == 0 ? "android" : kPackage;
      set.attributes.push_back(
          attribute(idOf(package + ":attr/" + name.substr(name.find(':') + 1)), a.value()));
    }
    out[node.name()] = set;
  }
  return out;
}

// What the get functions give of the value, compared with `golden`, as StyleDumpTest writes it:
// "boolean=true int=1 ... string=...", without those that give their default or throw.
void compareConverted(Comparison& comparison, const std::string& where, std::string golden,
                      const TypedArray& array, size_t i, const Theme& theme,
                      const DisplayMetrics& metrics) {
  std::map<std::string, std::string> android;
  const size_t string = golden.find("string=");
  if (string != std::string::npos) {
    android["string"] = golden.substr(string + 7);
    golden.resize(string);
  }
  for (size_t start = 0; start < golden.size();) {
    const size_t end = std::min(golden.find(' ', start), golden.size());
    const size_t equals = golden.find('=', start);
    android[golden.substr(start, equals - start)] = golden.substr(equals + 1, end - equals - 1);
    start = end + 1;
  }
  const auto check = [&](const char* name, const std::optional<std::string>& ours) {
    const auto it = android.find(name);
    comparison.same(where + " " + name, it != android.end() ? it->second : "none",
                    ours.value_or("none"));
  };
  const auto integer = [](std::optional<int32_t> v) {
    return v ? std::make_optional(std::to_string(*v)) : std::nullopt;
  };
  // Java writes a float its own way, so both are written as C does.
  const auto number = [](float v) {
    char out[32];
    std::snprintf(out, sizeof out, "%.9g", static_cast<double>(v));
    return std::string(out);
  };
  const auto floating = [&](std::optional<float> v) {
    return v ? std::make_optional(number(*v)) : std::nullopt;
  };
  for (const char* name : {"float", "dimension", "fraction"}) {
    const auto it = android.find(name);
    if (it != android.end()) it->second = number(std::strtof(it->second.c_str(), nullptr));
  }

  const std::optional<bool> boolean = array.getBoolean(i);
  check("boolean",
        boolean ? std::make_optional<std::string>(*boolean ? "true" : "false") : std::nullopt);
  check("int", integer(array.getInt(i)));
  check("integer", integer(array.getInteger(i)));
  check("float", floating(array.getFloat(i)));
  check("dimension", floating(array.getDimension(i, metrics)));
  check("offset", integer(array.getDimensionPixelOffset(i, metrics)));
  check("size", integer(array.getDimensionPixelSize(i, metrics)));
  check("layout", integer(array.getLayoutDimension(i, metrics)));
  check("fraction", floating(array.getFraction(i, 360, 1234)));
  const std::optional<ResId> resource = array.getResourceId(i);
  check("resource", resource ? std::make_optional(nameOf(*resource)) : std::nullopt);
  const ValueKind kind = array[i].value.value.kind();
  const std::optional<uint32_t> color = array.getColor(i, theme);
  check("color", integer(color ? std::make_optional(static_cast<int32_t>(*color)) : std::nullopt));
  // Android makes a text of a value that is none, too.
  const std::optional<std::string_view> text = array.getString(i);
  if (text) {
    check("string", std::string(*text));
  } else {
    comparison.same(
        where + " is no text", "true",
        kind != ValueKind::String && kind != ValueKind::StyledString && kind != ValueKind::File
            ? "true"
            : "false");
  }
}

// One golden view: its values, their places, and what they convert to.
void compareView(Comparison& comparison, const std::string& where, const json& golden,
                 const std::map<std::string, std::vector<ResId>>& styleables, const Theme& theme,
                 const AttributeSet* set, const DisplayMetrics& metrics) {
  // The attributes of the styleables together, in the order of their ids.
  std::set<ResId> ids;
  for (const json& name : golden.at("styleables")) {
    const std::vector<ResId>& attrs = styleables.at(name.get<std::string>());
    ids.insert(attrs.begin(), attrs.end());
  }
  const std::vector<ResId> attrs(ids.begin(), ids.end());
  const TypedArray array =
      obtainStyledAttributes(theme, set, attrs, idOf(golden.at("defStyleAttr").get<std::string>()),
                             idOf(golden.at("defStyleRes").get<std::string>()));

  std::string indices;
  for (const size_t i : array.indices())
    indices += (indices.empty() ? "" : ",") + std::to_string(i);
  comparison.same(where + " indices", golden.at("indices").get<std::string>(), "[" + indices + "]");

  const json& values = golden.at("values");
  for (size_t i = 0; i < attrs.size(); i++) {
    const std::string name = nameOf(attrs[i]);
    const std::string at = where + " " + name;
    const TypedArray::Item& item = array[i];
    // Android has no more of a value that is not there, and leaves it out.
    const bool none = item.value.value.kind() == ValueKind::Null && item.source == 0;
    const auto it = values.find(name);
    comparison.value(at, it != values.end() ? it->get<std::string>() : "none",
                     none ? "none" : show(item.value, item.source, array.getString(i).value_or("")),
                     theme.resources());
    // The elements of the app's own xml/golden_views.xml are dumped with what they convert to.
    if (set == nullptr || !golden.contains("converted")) continue;
    const json& converted = golden.at("converted");
    comparison.same(at + " hasValueOrEmpty", converted.contains(name) ? "true" : "false",
                    array.hasValueOrEmpty(i) ? "true" : "false");
    if (converted.contains(name)) {
      compareConverted(comparison, at, converted.at(name).get<std::string>(), array, i, theme,
                       metrics);
    }
  }
}

// Theme.resolveAttribute of each of the attributes of `package`, with references followed and not.
void compareAttributes(Comparison& comparison, const std::string& where, const json& golden,
                       const Theme& theme, const std::string& package = kPackage) {
  EXPECT_EQ(golden.size(), table().package(package)->type(ResType::Attr)->entries.size()) << where;
  for (const auto& [attr, values] : golden.items()) {
    const ResId id = idOf(package + ":attr/" + attr);
    for (const References references : {References::Follow, References::Keep}) {
      const json& value = values.at(references == References::Follow ? 0 : 1);
      std::string android = value.is_null() ? "none" : value.get<std::string>();
      // @null, which resolveAttribute gives as the reference to 0 that aapt2 writes.
      if (android == "1 - - 0 -") android = show(ResolvedValue(), 0);
      const std::optional<ResolvedValue> ours = theme.attr(id, references);
      comparison.value(where + " " + attr, android, ours ? show(*ours, 0) : "none",
                       theme.resources());
    }
  }
}

using Names = std::set<std::string>;

Names namesOf(const json& object) {
  Names out;
  for (const auto& [name, value] : object.items()) out.insert(name);
  return out;
}

// What the conditions differ in, from the configuration in the JSON, as
// "night port 320dpi sw320dp en-US".
std::string describe(const json& condition) {
  const json& c = condition.at("configuration");
  const auto at = [&](const char* key) { return c.at(key).get<int>(); };
  return std::string((at("uiMode") & 0x30) == 0x20 ? "night" : "day") +
         (at("orientation") == 2 ? " land " : " port ") + std::to_string(at("densityDpi")) +
         "dpi sw" + std::to_string(at("smallestScreenWidthDp")) + "dp " +
         c.at("locales").get<std::string>();
}

// The styles of a theme of the dump, those of the app without its package, "!" before one by force.
std::vector<std::string> stylesOf(const json& theme) {
  const std::string app = std::string(kPackage) + ":style/";
  std::vector<std::string> out = theme.at("styles").get<std::vector<std::string>>();
  for (std::string& style : out) {
    const size_t at = style.find(app);
    if (at != std::string::npos) style.erase(at, app.size());
  }
  return out;
}

// What StyleDumpTest.kt dumps, so that nothing of it can go missing, or be of something else,
// unseen. First the files: the condition each is of, and of a remade_*, the one its themes were
// made for before they were made again.
struct Dump {
  std::string condition;
  std::string from;
};
const std::map<std::string, Dump> kFiles = {
    {"default", {"day port 320dpi sw320dp en-US", ""}},
    {"night", {"night port 320dpi sw320dp en-US", ""}},
    {"sw600dp_land", {"day land 320dpi sw600dp en-US", ""}},
    {"160dpi", {"day port 160dpi sw320dp en-US", ""}},
    {"480dpi", {"day port 480dpi sw320dp en-US", ""}},
    {"ko-KR", {"day port 320dpi sw320dp ko-KR", ""}},
    {"remade_default", {"day port 320dpi sw320dp en-US", "night port 320dpi sw320dp en-US"}},
    {"remade_night", {"night port 320dpi sw320dp en-US", "day port 320dpi sw320dp en-US"}},
    {"remade_sw600dp_land", {"day land 320dpi sw600dp en-US", "day port 320dpi sw320dp en-US"}},
};
const std::map<std::string, std::vector<std::string>> kStyles = {
    {"Material", {"!android:style/Theme.Material"}},
    {"Material.Light", {"!android:style/Theme.Material.Light"}},
    {"DeviceDefault", {"!android:style/Theme.DeviceDefault"}},
    {"DeviceDefault.Light", {"!android:style/Theme.DeviceDefault.Light"}},
    {"DeviceDefault.DayNight", {"!android:style/Theme.DeviceDefault.DayNight"}},
    {"Holo.Light", {"!android:style/Theme.Holo.Light"}},
    {"Theme", {"!android:style/Theme"}},
    {"Material+Dialog",
     {"!android:style/Theme.Material", "!android:style/ThemeOverlay.Material.Dialog"}},
    {"Golden", {"!Theme.Golden"}},
    {"Golden, overlaid", {"!Theme.Golden", "Overlay.Golden", "Overlay.Land"}},
    {"Golden, overlaid by force", {"!Theme.Golden", "!Overlay.Golden", "!Overlay.Land"}},
    {"none", {}},
    {"Golden, overlaid, Golden again", {"Theme.Golden", "Overlay.Golden", "Theme.Golden"}},
};
const Names kFrameworkThemes = {"Material",
                                "Material.Light",
                                "DeviceDefault",
                                "DeviceDefault.Light",
                                "DeviceDefault.DayNight",
                                "Holo.Light",
                                "Theme",
                                "Material+Dialog"};
const Names kAppThemes = {"Golden", "Golden, overlaid", "Golden, overlaid by force", "none"};
const Names kRemadeFrameworkThemes = {"DeviceDefault.DayNight"};
const Names kRemadeAppThemes = {"Golden, overlaid", "Golden, overlaid by force",
                                "Golden, overlaid, Golden again"};
const Names kViews = {"TextView", "Button", "Button's text", "EditText", "CheckBox", "the theme"};
const Names kDefaultStyles = {"golden_style", "golden_missing"};

Names both(Names a, const Names& b) {
  a.insert(b.begin(), b.end());
  return a;
}

// The completion criterion of step 7: the attributes of TextView and Button are those of Android,
// each with the resource it is of and the style it is from.
TEST(GoldenStyle, GivesWhatAndroidGave) {
  const std::map<std::string, AttributeSet> elements = goldenViews();
  Names files;
  Comparison comparison(HYDROID_GOLDEN_STYLES_DIR);
  for (const auto& file : std::filesystem::directory_iterator(HYDROID_GOLDEN_STYLES_DIR)) {
    if (file.path().extension() != ".json") continue;
    const std::string condition = file.path().stem().string();
    SCOPED_TRACE(condition);
    const auto dump = kFiles.find(condition);
    if (dump == kFiles.end()) {
      ADD_FAILURE() << "a file StyleDumpTest does not write";
      continue;
    }
    files.insert(condition);
    std::ifstream in(file.path());
    const json golden = json::parse(in);
    const bool remade = !dump->second.from.empty();
    EXPECT_EQ(describe(golden.at("condition")), dump->second.condition);
    if (remade) {
      EXPECT_EQ(describe(golden.at("from")), dump->second.from);
    }
    const Names& appThemes = remade ? kRemadeAppThemes : kAppThemes;
    EXPECT_EQ(namesOf(golden.at("themes")),
              both(remade ? kRemadeFrameworkThemes : kFrameworkThemes, appThemes));
    Resources resources(table());
    const auto configure = [&](const json& to) {
      const test::GoldenDevice device = test::goldenDevice(to);
      resources.setConfiguration(device.config, device.locales);
    };
    const json& m = golden.at("metrics");
    const DisplayMetrics metrics = {m.at("density").get<float>(),
                                    m.at("scaledDensity").get<float>(), m.at("xdpi").get<float>()};

    std::map<std::string, std::vector<ResId>> styleables;
    for (const auto& [name, attrs] : golden.at("styleables").items()) {
      std::vector<ResId>& ids = styleables[name];
      for (const json& attr : attrs) ids.push_back(idOf(attr.get<std::string>()));
      EXPECT_TRUE(std::is_sorted(ids.begin(), ids.end())) << name;
      // A <declare-styleable> has the attributes of Android's R.styleable, in the order written.
      const std::string package = name == "GoldenView" ? kPackage : "android";
      const std::optional<ResId> id = table().find(package, ResType::Styleable, name);
      ASSERT_TRUE(id) << name;
      const Package& of = *table().package(package);
      const List<ResId>& attributes =
          of.styleables.at(of.entry(*id)->candidates.at(0).value.index()).attrs;
      std::vector<ResId> declared(attributes.begin(), attributes.end());
      std::sort(declared.begin(), declared.end());
      EXPECT_EQ(declared, ids) << name;
    }

    configure(golden.at(remade ? "from" : "condition"));
    std::map<std::string, Theme> themes;
    for (const auto& [name, goldenTheme] : golden.at("themes").items()) {
      EXPECT_EQ(stylesOf(goldenTheme), kStyles.at(name)) << name;
      Theme& theme = themes.try_emplace(name, resources).first->second;
      for (const json& s : goldenTheme.at("styles")) {
        const std::string style = s.get<std::string>();
        const bool force = style[0] == '!';
        theme.applyStyle(idOf(style.substr(force ? 1 : 0)), force);
      }
      if (!remade || appThemes.count(name) == 0) continue;
      const std::string where = condition + ", " + name;
      comparison.theme(where + ", before");
      compareAttributes(comparison, where + ", before:", goldenTheme.at("before"), theme);
    }
    // The same themes go on, as those Android made again with Theme.rebase.
    if (remade) configure(golden.at("condition"));

    for (const auto& [name, goldenTheme] : golden.at("themes").items()) {
      const std::string where = condition + ", " + name + ":";
      const Theme& theme = themes.at(name);
      comparison.theme(condition + ", " + name);
      EXPECT_EQ(namesOf(goldenTheme.at("views")), kViews) << name;
      for (const auto& [view, values] : goldenTheme.at("views").items()) {
        compareView(comparison, where + " " + view, values, styleables, theme, nullptr, metrics);
      }
      if (appThemes.count(name) == 0) continue;

      compareAttributes(comparison, where, goldenTheme.at("attributes"), theme);
      EXPECT_EQ(namesOf(goldenTheme.at("elements")), kDefaultStyles) << name;
      for (const auto& [defStyle, views] : goldenTheme.at("elements").items()) {
        EXPECT_EQ(views.size(), elements.size());
        for (const auto& [element, values] : views.items()) {
          compareView(comparison, where + " " + element + " (" + defStyle + ")", values, styleables,
                      theme, &elements.at(element), metrics);
        }
      }
    }
  }
  Names expected;
  for (const auto& [name, dump] : kFiles) expected.insert(name);
  EXPECT_EQ(files, expected);
  EXPECT_GT(comparison.values(), 45000u);  // of 45,427
}

// What the StyleDumpTest.kt of golden/libraries dumps: its themes, with whether all the attributes
// of the package are of each, and its views.
const std::map<std::string, bool> kLibraryThemes = {
    {"Theme.AppCompat", false},         {"Theme.AppCompat.Light", false},
    {"Theme.AppCompat.DayNight", true}, {"Theme.MaterialComponents.DayNight", true},
    {"Theme.Material3.Dark", false},    {"Theme.Material3.Light", false},
    {"Theme.Material3.DayNight", true}, {"Theme.Golden.Material3", true},
};
const Names kLibraryViews = {"TextView",
                             "Button",
                             "MaterialButton",
                             "MaterialButton: text",
                             "MaterialButton, outlined",
                             "MaterialButton, outlined: text",
                             "MaterialButton, tonal",
                             "MaterialButton, tonal: text",
                             "MaterialButton, text",
                             "MaterialButton, text: text",
                             "GoldenButton",
                             "text, body",
                             "text, title",
                             "text, label",
                             "layout"};

// The completion criterion of step 12: under the themes of AppCompat and Material Components, the
// attributes of their buttons and texts are those of Android, where the res/ of the libraries are
// merged into the app's.
TEST(GoldenStyle, GivesWhatAndroidGaveWithLibraries) {
  if (test::androidLibraries().libraries.empty()) GTEST_SKIP() << "no library is fetched";
  const std::string package = test::kLibrariesPackage;
  ASSERT_NE(table().package(package), nullptr);
  const std::map<std::string, std::string> conditions = {
      {"default", "day port 320dpi sw320dp en-US"},
      {"night", "night port 320dpi sw320dp en-US"},
      {"sw600dp_land", "day land 320dpi sw600dp en-US"},
  };
  Names files;
  Comparison comparison(HYDROID_LIBRARIES_DIR);
  for (const auto& file : std::filesystem::directory_iterator(HYDROID_LIBRARIES_DIR)) {
    if (file.path().extension() != ".json") continue;
    const std::string condition = file.path().stem().string();
    SCOPED_TRACE(condition);
    ASSERT_EQ(conditions.count(condition), 1u) << "a file StyleDumpTest does not write";
    files.insert(condition);
    std::ifstream in(file.path());
    const json golden = json::parse(in);
    EXPECT_EQ(describe(golden.at("condition")), conditions.at(condition));
    Resources resources(table());
    const test::GoldenDevice device = test::goldenDevice(golden.at("condition"));
    resources.setConfiguration(device.config, device.locales);

    std::map<std::string, std::vector<ResId>> styleables;
    for (const auto& [name, attrs] : golden.at("styleables").items()) {
      std::vector<ResId>& ids = styleables[name];
      for (const json& attr : attrs) ids.push_back(idOf(attr.get<std::string>()));
      // A view finds the styleable of its library by its name in the one package. It has the
      // attributes of every folder's, where the R class of a library has those of its own alone.
      const size_t colon = name.find(':');
      const std::string of = name.rfind("android:", 0) == 0 ? "android" : package;
      const std::optional<ResId> id = table().find(
          of, ResType::Styleable, name.substr(colon == std::string::npos ? 0 : colon + 1));
      ASSERT_TRUE(id) << name;
      const Package& owner = *table().package(of);
      const List<ResId>& declared =
          owner.styleables.at(owner.entry(*id)->candidates.at(0).value.index()).attrs;
      const std::set<ResId> all(declared.begin(), declared.end());
      for (const ResId attr : ids) EXPECT_EQ(all.count(attr), 1u) << name << " " << nameOf(attr);
    }

    Names themes;
    for (const auto& [name, goldenTheme] : golden.at("themes").items()) {
      themes.insert(name);
      const auto expected = kLibraryThemes.find(name);
      ASSERT_NE(expected, kLibraryThemes.end()) << name;
      Theme theme(resources);
      EXPECT_TRUE(theme.applyStyle(idOf(package + ":style/" + name), true)) << name;
      comparison.theme(condition + ", " + name);
      const std::string where = condition + ", " + name + ":";
      EXPECT_EQ(namesOf(goldenTheme.at("views")), kLibraryViews) << name;
      for (const auto& [view, values] : goldenTheme.at("views").items()) {
        AttributeSet set;
        if (view == "layout") {
          const ResId layout = idOf(package + ":layout/golden_button");
          set = attributeSet(xmlRoot(resources, layout), layout);
          EXPECT_FALSE(set.attributes.empty());
        }
        compareView(comparison, where + " " + view, values, styleables, theme,
                    view == "layout" ? &set : nullptr, DisplayMetrics());
      }
      EXPECT_EQ(goldenTheme.contains("attributes"), expected->second) << name;
      if (expected->second) {
        compareAttributes(comparison, where, goldenTheme.at("attributes"), theme, package);
      }
    }
    EXPECT_EQ(themes.size(), kLibraryThemes.size());
  }
  EXPECT_EQ(files.size(), conditions.size());
  EXPECT_GT(comparison.values(), 10000u);
}

}  // namespace
}  // namespace hydroid::res
