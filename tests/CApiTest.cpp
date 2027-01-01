// The C API (hydroid_res.h, #203): that it loads a table, sets the configuration of a device and
// gives the values the C++ API picks for it, as they are, and that what fails says so rather than
// throwing. CApiCTest.c calls it from C.

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "GoldenLifecycle.h"
#include "TempDir.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid_res.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kTablePackage = "com.itechnika.hydroid.table";

// A device with every field of Config, as KeepsEveryFieldOfTheDevice sets it in C.
constexpr const char* kEveryField =
    "mcc310-mnc260-b+sr+Latn+RS+1901-feminine-ldrtl-sw600dp-w960dp-h600dp-large-long-notround-"
    "widecg-lowdr-land-car-night-xxhdpi-finger-keyssoft-qwerty-navhidden-dpad-2400x1080-v36.1";

// The C handles, freed at the end of their scope.
struct CTable {
  CTable() : table(hydroid_res_table_create()) {}
  ~CTable() { hydroid_res_table_destroy(table); }
  CTable(const CTable&) = delete;
  CTable& operator=(const CTable&) = delete;
  hydroid_res_table* table;
};
struct CResources {
  explicit CResources(const hydroid_res_table* table)
      : resources(hydroid_res_resources_create(table)) {}
  ~CResources() { hydroid_res_resources_destroy(resources); }
  CResources(const CResources&) = delete;
  CResources& operator=(const CResources&) = delete;
  hydroid_res_resources* resources;
};
struct CLocaleConfig {
  CLocaleConfig() : config(hydroid_res_locale_config_create()) {}
  ~CLocaleConfig() { hydroid_res_locale_config_destroy(config); }
  CLocaleConfig(const CLocaleConfig&) = delete;
  CLocaleConfig& operator=(const CLocaleConfig&) = delete;
  hydroid_res_locale_config* config;
};
struct CTheme {
  explicit CTheme(hydroid_res_theme* t) : theme(t) {}
  ~CTheme() { hydroid_res_theme_destroy(theme); }
  CTheme(const CTheme&) = delete;
  CTheme& operator=(const CTheme&) = delete;
  hydroid_res_theme* theme;
};
struct CTypedArray {
  explicit CTypedArray(hydroid_res_typed_array* a) : array(a) {}
  ~CTypedArray() { hydroid_res_typed_array_destroy(array); }
  CTypedArray(const CTypedArray&) = delete;
  CTypedArray& operator=(const CTypedArray&) = delete;
  hydroid_res_typed_array* array;
};

// The C configuration of `c`, written here field by field rather than taken from the library, so
// that a field the library leaves out of its conversion shows.
hydroid_res_config toC(const Config& c) {
  hydroid_res_config out{};
  out.mcc = c.mcc;
  out.mnc = c.mnc;
  std::memcpy(out.lang, c.lang.data(), sizeof out.lang);
  std::memcpy(out.region, c.region.data(), sizeof out.region);
  std::memcpy(out.script, c.script.data(), sizeof out.script);
  std::memcpy(out.variant, c.variant.data(), sizeof out.variant);
  out.grammatical_gender = static_cast<uint8_t>(c.grammaticalGender);
  out.layout_dir = static_cast<uint8_t>(c.layoutDir);
  out.smallest_width_dp = c.smallestWidthDp;
  out.width_dp = c.widthDp;
  out.height_dp = c.heightDp;
  out.screen_size = static_cast<uint8_t>(c.screenSize);
  out.screen_long = static_cast<uint8_t>(c.screenLong);
  out.screen_round = static_cast<uint8_t>(c.screenRound);
  out.wide_color_gamut = static_cast<uint8_t>(c.wideColorGamut);
  out.hdr = static_cast<uint8_t>(c.hdr);
  out.orientation = static_cast<uint8_t>(c.orientation);
  out.ui_mode_type = static_cast<uint8_t>(c.uiModeType);
  out.ui_mode_night = static_cast<uint8_t>(c.uiModeNight);
  out.density = c.density;
  out.touchscreen = static_cast<uint8_t>(c.touchscreen);
  out.keys_hidden = static_cast<uint8_t>(c.keysHidden);
  out.keyboard = static_cast<uint8_t>(c.keyboard);
  out.nav_hidden = static_cast<uint8_t>(c.navHidden);
  out.navigation = static_cast<uint8_t>(c.navigation);
  out.screen_width = c.screenWidth;
  out.screen_height = c.screenHeight;
  out.sdk_version = c.sdkVersion;
  out.minor_version = c.minorVersion;
  return out;
}

// Every field of `a` and `b`, by name, so that a failure says which differs.
void expectSameConfig(const hydroid_res_config& a, const hydroid_res_config& b) {
  // It binds 29 names, as Config has 29 fields, and fails to build once there are more: one added
  // goes here too.
  [[maybe_unused]] const auto& [f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15,
                                f16, f17, f18, f19, f20, f21, f22, f23, f24, f25, f26, f27, f28,
                                f29] = a;
#define HYDROID_EXPECT_FIELD(f) EXPECT_EQ(a.f, b.f) << #f
  HYDROID_EXPECT_FIELD(mcc);
  HYDROID_EXPECT_FIELD(mnc);
  EXPECT_EQ(std::string(a.lang, 4), std::string(b.lang, 4)) << "lang";
  EXPECT_EQ(std::string(a.region, 4), std::string(b.region, 4)) << "region";
  EXPECT_EQ(std::string(a.script, 4), std::string(b.script, 4)) << "script";
  EXPECT_EQ(std::string(a.variant, 8), std::string(b.variant, 8)) << "variant";
  HYDROID_EXPECT_FIELD(grammatical_gender);
  HYDROID_EXPECT_FIELD(layout_dir);
  HYDROID_EXPECT_FIELD(smallest_width_dp);
  HYDROID_EXPECT_FIELD(width_dp);
  HYDROID_EXPECT_FIELD(height_dp);
  HYDROID_EXPECT_FIELD(screen_size);
  HYDROID_EXPECT_FIELD(screen_long);
  HYDROID_EXPECT_FIELD(screen_round);
  HYDROID_EXPECT_FIELD(wide_color_gamut);
  HYDROID_EXPECT_FIELD(hdr);
  HYDROID_EXPECT_FIELD(orientation);
  HYDROID_EXPECT_FIELD(ui_mode_type);
  HYDROID_EXPECT_FIELD(ui_mode_night);
  HYDROID_EXPECT_FIELD(density);
  HYDROID_EXPECT_FIELD(touchscreen);
  HYDROID_EXPECT_FIELD(keys_hidden);
  HYDROID_EXPECT_FIELD(keyboard);
  HYDROID_EXPECT_FIELD(nav_hidden);
  HYDROID_EXPECT_FIELD(navigation);
  HYDROID_EXPECT_FIELD(screen_width);
  HYDROID_EXPECT_FIELD(screen_height);
  HYDROID_EXPECT_FIELD(sdk_version);
  HYDROID_EXPECT_FIELD(minor_version);
#undef HYDROID_EXPECT_FIELD
}

Config cfg(const std::string& qualifiers) {
  const std::optional<Config> c = parseConfig(qualifiers);
  EXPECT_TRUE(c) << qualifiers;
  return c.value_or(Config{});
}

uint32_t generationOf(const hydroid_res_resources* resources) {
  uint32_t generation = 0;
  EXPECT_EQ(hydroid_res_resources_generation(resources, &generation), 1);
  return generation;
}

hydroid_res_config configurationOf(const hydroid_res_resources* resources) {
  hydroid_res_config config{};
  EXPECT_EQ(hydroid_res_resources_configuration(resources, &config), 1);
  return config;
}

std::string text(const hydroid_res_value& v) {
  return v.string ? std::string(v.string, v.string_length) : std::string("(none)");
}

// Where the C value of a file says it is in res/.
std::string source(const hydroid_res_value& v) {
  return v.source ? std::string(v.source, v.source_length) : std::string("(none)");
}

// Which part of that file it says it is.
std::vector<uint32_t> inlined(const hydroid_res_value& v) {
  return std::vector<uint32_t>(v.inlined, v.inlined + v.inlined_count);
}

std::string tagOf(const hydroid_res_span& s) { return {s.tag, s.tag_length}; }

// What of the text of `v` is in `s`, by its bytes.
std::string inside(const hydroid_res_value& v, const hydroid_res_span& s) {
  return std::string(v.string + s.utf8_start, v.string + s.utf8_end);
}

// The tag of `v` at `index`, which it must have.
hydroid_res_span spanAt(const hydroid_res_value& v, size_t index) {
  hydroid_res_span span{};
  EXPECT_EQ(hydroid_res_value_span(&v, index, &span), 1) << index;
  return span;
}

// The attributes of the tag of `v` at `span`, as "name=value|name=value".
std::string attributesOf(const hydroid_res_value& v, size_t span) {
  std::string out;
  const size_t count = spanAt(v, span).attribute_count;
  hydroid_res_span_attribute a{};
  for (size_t i = 0; i < count; i++) {
    EXPECT_EQ(hydroid_res_value_span_attribute(&v, span, i, &a), 1);
    if (i > 0) out += '|';
    out += std::string(a.name, a.name_length) + "=" + std::string(a.value, a.value_length);
  }
  EXPECT_EQ(hydroid_res_value_span_attribute(&v, span, count, &a), 0);
  EXPECT_EQ(a.name, nullptr);
  EXPECT_EQ(a.value, nullptr);
  return out;
}

// The spans of `got` are those of `want`, whose text has no NUL and is not STRING_TOO_LARGE.
void expectSameSpans(const StyledString& want, const hydroid_res_value& got) {
  ASSERT_EQ(hydroid_res_value_span_count(&got), want.spans.size());
  for (size_t i = 0; i < want.spans.size(); i++) {
    const hydroid_res_span span = spanAt(got, i);
    EXPECT_EQ(tagOf(span), want.spans[i].name);
    EXPECT_EQ(span.tag[span.tag_length], '\0');
    EXPECT_EQ(span.utf16_start, want.spans[i].firstChar);
    EXPECT_EQ(static_cast<uint32_t>(span.utf16_end - 1), want.spans[i].lastChar);
  }
}

// `got`, the C value of `want` of `package`, holds what `want` does.
void expectSameValue(const Package& package, const Value& want, const hydroid_res_value& got,
                     const std::string& what) {
  SCOPED_TRACE(what);
  ASSERT_EQ(static_cast<int>(got.kind), static_cast<int>(want.kind()));
  uint32_t data = 0;
  uint8_t format = 0;
  const Text* string = nullptr;
  const Text* source = nullptr;
  std::vector<uint32_t> part;
  switch (want.kind()) {
    case ValueKind::Reference:
    case ValueKind::AttrRef: data = want.ref(); break;
    case ValueKind::Color:
      data = want.argb();
      format = static_cast<uint8_t>(want.colorFormat());
      break;
    case ValueKind::Int:
      data = static_cast<uint32_t>(want.intValue());
      format = static_cast<uint8_t>(want.intFormat());
      break;
    case ValueKind::Bool: data = want.boolValue(); break;
    case ValueKind::Float: {
      const float f = want.floatValue();
      std::memcpy(&data, &f, sizeof data);
      break;
    }
    case ValueKind::Dimension:
    case ValueKind::Fraction: data = want.complexData(); break;
    case ValueKind::String: string = &package.strings[want.index()]; break;
    case ValueKind::StyledString:
      string = &package.styledStrings[want.index()].text;
      expectSameSpans(package.styledStrings[want.index()], got);
      break;
    case ValueKind::File:
      string = &package.files[want.index()].path;
      format = static_cast<uint8_t>(package.files[want.index()].type);
      source = &package.files[want.index()].source;
      part.assign(package.files[want.index()].inlined.begin(),
                  package.files[want.index()].inlined.end());
      break;
    default: break;
  }
  EXPECT_EQ(got.data, data);
  EXPECT_EQ(got.format, format);
  const auto expectText = [](const char* text, size_t length, const Text* expected) {
    if (expected) {
      ASSERT_NE(text, nullptr);
      EXPECT_EQ(std::string(text, length), *expected);
      EXPECT_EQ(text[length], '\0');
    } else {
      EXPECT_EQ(text, nullptr);
      EXPECT_EQ(length, 0u);
    }
  };
  expectText(got.string, got.string_length, string);
  expectText(got.source, got.source_length, source);
  // Of a styled string it means nothing.
  if (want.kind() != ValueKind::StyledString) {
    EXPECT_EQ(inlined(got), part);
    EXPECT_EQ(got.inlined == nullptr, part.empty());
    EXPECT_EQ(hydroid_res_value_span_count(&got), 0u);
  }
}

// The C table of the golden table/res, which must load.
void addTable(hydroid_res_table* table) {
  ASSERT_EQ(hydroid_res_table_add_package(table, HYDROID_TABLE_RES_DIR, kTablePackage, 0x7f), 1)
      << hydroid_res_table_error(table);
  EXPECT_STREQ(hydroid_res_table_error(table), "");
}

TEST(CApi, FindsResourcesByName) {
  CTable c;
  ASSERT_NE(c.table, nullptr);
  addTable(c.table);
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, kTablePackage, kAppPackageId));
  const uint32_t id = table.find(kTablePackage, ResType::String, "app_name").value();
  EXPECT_EQ(hydroid_res_table_find(c.table, "com.itechnika.hydroid.table:string/app_name", nullptr),
            id);
  EXPECT_EQ(hydroid_res_table_find(c.table, "@string/app_name", kTablePackage), id);
  EXPECT_EQ(hydroid_res_table_find(c.table, "@string/app_name", nullptr), 0u);
  EXPECT_EQ(hydroid_res_table_find(c.table, "@string/no_such_name", kTablePackage), 0u);
  EXPECT_EQ(hydroid_res_table_find(c.table, "", nullptr), 0u);
}

TEST(CApi, GivesTheNameOfEachResource) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><string name='a.b'>1</string><item type='id' name='only'/>"
            "<attr name='x'/><declare-styleable name='View'><attr name='x'/></declare-styleable>"
            "</resources>");
  // Its attribute that is not <public> is of a type of its own.
  TempDir framework;
  framework.write("values/v.xml",
                  "<resources><attr name='open'/><attr name='hidden'/>"
                  "<public type='attr' name='open' id='0x01010001'/></resources>");
  CTable c;
  ASSERT_EQ(hydroid_res_table_add_framework(c.table, framework.path().u8string().c_str()), 1)
      << hydroid_res_table_error(c.table);
  ASSERT_EQ(
      hydroid_res_table_add_package(c.table, dir.path().u8string().c_str(), "com.example", 0x7f), 1)
      << hydroid_res_table_error(c.table);
  ResourceTable table;
  ASSERT_TRUE(table.addFramework(framework.path()));
  ASSERT_TRUE(table.addPackage(dir.path(), "com.example", kAppPackageId));

  const auto nameOf = [&](uint32_t id) -> std::optional<std::string> {
    const char* package = "before";
    const char* type = "before";
    const char* entry = "before";
    const int found = hydroid_res_table_name(c.table, id, &package, &type, &entry);
    if (found == 1) return std::string(package) + ":" + type + "/" + entry;
    EXPECT_EQ(found, 0);
    EXPECT_EQ(package, nullptr);
    EXPECT_EQ(type, nullptr);
    EXPECT_EQ(entry, nullptr);
    return std::nullopt;
  };
  size_t count = 0;
  for (const char* name : {"android", "com.example"}) {
    const Package* package = table.package(name);
    ASSERT_NE(package, nullptr) << name;
    for (const TypeTable& type : package->types) {
      for (const Entry& entry : type.entries) {
        const ResId id = makeResId(package->id, type.id, entry.id);
        const std::optional<std::string> want = table.nameOf(id);
        ASSERT_TRUE(want) << id;
        EXPECT_EQ(nameOf(id), want);
        count++;
      }
    }
  }
  EXPECT_EQ(count, 6u);  // open, hidden, a.b, only, x and View
  const uint32_t string = hydroid_res_table_find(c.table, "com.example:string/a.b", nullptr);
  EXPECT_EQ(nameOf(string), "com.example:string/a.b");
  EXPECT_EQ(nameOf(0x01010001), "android:attr/open");
  EXPECT_EQ(nameOf(table.find("android", ResType::AttrPrivate, "hidden").value_or(0)),
            "android:^attr-private/hidden");
  for (const uint32_t id : {0u, string + 0x100, string + 0x01000000, 0xffffffffu}) {
    EXPECT_FALSE(nameOf(id)) << id;
  }
}

TEST(CApi, ConvertsDimensionsAndFractions) {
  const hydroid_res_display_metrics m = {1.5f, 3.0f, 320.0f};
  const DisplayMetrics cpp = {1.5f, 3.0f, 320.0f};
  // 5dp, 14sp, 7mm, -5dp, 1px, one of no unit there is, and one of a fraction of a pixel.
  const uint32_t quarter = floatToComplex(0.25f, 1).value();
  for (const uint32_t data : {0x501u, 0xe02u, 0x705u, 0xfffffb01u, 0x100u, 0x106u, quarter}) {
    SCOPED_TRACE(data);
    EXPECT_EQ(hydroid_res_complex_to_dimension(data, &m), complexToDimension(data, cpp));
    EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_offset(data, &m),
              complexToDimensionPixelOffset(data, cpp));
    EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_size(data, &m),
              complexToDimensionPixelSize(data, cpp));
  }
  EXPECT_EQ(hydroid_res_complex_to_dimension(0xe02, &m), 42.0f);
  EXPECT_EQ(hydroid_res_complex_to_dimension(0xfffffb01, &m), -7.5f);
  EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_offset(0xfffffb01, &m), -7);
  EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_size(0xfffffb01, &m), -8);
  EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_offset(quarter, &m), 0);
  EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_size(quarter, &m), 1);
  EXPECT_EQ(hydroid_res_complex_to_fraction(0x40000030, 200, 1000), 100.0f);  // 50%
  EXPECT_EQ(hydroid_res_complex_to_fraction(0x40000031, 200, 1000), 500.0f);  // 50%p
}

// Those that take the font scale are as the C++ ones with DisplayMetrics::forDensity, by the curve
// and without one, and of the others none is (#465).
TEST(CApi, ScalesSpByTheFontScale) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><array name='sizes'><item>30sp</item><item>14.3sp</item><item>-0.1sp</item>"
            "<item>5dp</item><item>-1</item><item>text</item></array></resources>");
  CTable table;
  ASSERT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(), "com.example",
                                          0x7f),
            1)
      << hydroid_res_table_error(table.table);
  const CResources r(table.table);
  hydroid_res_typed_array* sizes = nullptr;
  ASSERT_EQ(hydroid_res_resources_obtain_typed_array(
                r.resources, hydroid_res_table_find(table.table, "@array/sizes", "com.example"),
                &sizes, nullptr),
            1);
  const CTypedArray owned(sizes);
  ASSERT_EQ(hydroid_res_typed_array_length(sizes), 6u);

  for (const float scale : {0.0f, 0.85f, 1.0f, 1.02f, 1.03f, 1.15f, 1.27f, 2.0f, 2.5f}) {
    SCOPED_TRACE(scale);
    const DisplayMetrics cpp = DisplayMetrics::forDensity(240, scale);
    const hydroid_res_scaled_metrics m = {cpp.density, scale, cpp.xdpi};
    for (uint32_t unit = 0; unit <= 5; unit++) {
      SCOPED_TRACE(unit);
      for (const float value : {30.0f, 14.3f, -0.1f, 0.0f, 250.0f}) {
        EXPECT_EQ(hydroid_res_apply_dimension_scaled(unit, value, &m),
                  applyDimension(static_cast<DimUnit>(unit), value, cpp));
        EXPECT_EQ(hydroid_res_derive_dimension_scaled(unit, value, &m),
                  deriveDimension(static_cast<DimUnit>(unit), value, cpp));
        const uint32_t data = floatToComplex(value, unit).value();
        EXPECT_EQ(hydroid_res_complex_to_dimension_scaled(data, &m), complexToDimension(data, cpp));
        EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_offset_scaled(data, &m),
                  complexToDimensionPixelOffset(data, cpp));
        EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_size_scaled(data, &m),
                  complexToDimensionPixelSize(data, cpp));
      }
    }
    for (size_t i = 0; i < 4; i++) {
      SCOPED_TRACE(i);
      hydroid_res_value v{};
      ASSERT_EQ(hydroid_res_typed_array_value(sizes, i, &v, nullptr, nullptr), 1);
      ASSERT_EQ(v.kind, HYDROID_RES_VALUE_DIMENSION);
      float f = 0;
      int32_t px = 0;
      EXPECT_EQ(hydroid_res_typed_array_dimension_scaled(sizes, i, &m, &f), 1);
      EXPECT_EQ(f, complexToDimension(v.data, cpp));
      EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_offset_scaled(sizes, i, &m, &px), 1);
      EXPECT_EQ(px, complexToDimensionPixelOffset(v.data, cpp));
      EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_size_scaled(sizes, i, &m, &px), 1);
      EXPECT_EQ(px, complexToDimensionPixelSize(v.data, cpp));
      px = 0;
      EXPECT_EQ(hydroid_res_typed_array_layout_dimension_scaled(sizes, i, &m, &px), 1);
      EXPECT_EQ(px, complexToDimensionPixelSize(v.data, cpp));
    }
  }

  const hydroid_res_scaled_metrics twice = {1, 2, 160};
  const hydroid_res_display_metrics alike = {1, 2, 160};
  float f = 5;
  EXPECT_EQ(hydroid_res_typed_array_dimension_scaled(sizes, 0, &twice, &f), 1);
  EXPECT_EQ(f, 38.0f);
  EXPECT_EQ(hydroid_res_typed_array_dimension(sizes, 0, &alike, &f), 1);
  EXPECT_EQ(f, 60.0f);
  EXPECT_EQ(hydroid_res_apply_dimension_scaled(6, 30, &twice), 0.0f);
  EXPECT_EQ(hydroid_res_derive_dimension_scaled(6, 30, &twice), 0.0f);

  // A whole number is a layout_dimension alone, a text is none, and nor is what is past the end.
  int32_t px = 5;
  f = 5;
  EXPECT_EQ(hydroid_res_typed_array_layout_dimension_scaled(sizes, 4, &twice, &px), 1);
  EXPECT_EQ(px, -1);
  px = 5;
  for (size_t i = 4; i <= 6; i++) {
    SCOPED_TRACE(i);
    EXPECT_EQ(hydroid_res_typed_array_dimension_scaled(sizes, i, &twice, &f), 0);
    EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_offset_scaled(sizes, i, &twice, &px), 0);
    EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_size_scaled(sizes, i, &twice, &px), 0);
    if (i > 4) {
      EXPECT_EQ(hydroid_res_typed_array_layout_dimension_scaled(sizes, i, &twice, &px), 0);
    }
  }
  EXPECT_EQ(f, 5.0f);
  EXPECT_EQ(px, 5);
}

// What failed is in hydroid_res_table_error until the next load, and the table holds what it did.
TEST(CApi, SaysWhyAPackageFailed) {
  TempDir dir;
  dir.write("bad/values/strings.xml",
            "<resources><string name=\"a\">x</string><string name=\"a\">y</string></resources>");
  dir.write("good/values/strings.xml", "<resources><string name=\"a\">x</string></resources>");
  const std::string bad = (dir.path() / "bad").u8string();
  const std::string good = (dir.path() / "good").u8string();

  CTable c;
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  EXPECT_EQ(hydroid_res_table_add_package(c.table, bad.c_str(), "com.example", 0x7f), 0);
  const std::string error = hydroid_res_table_error(c.table);
  EXPECT_NE(error.find("strings.xml:1: "), std::string::npos) << error;
  ASSERT_FALSE(error.empty());
  EXPECT_EQ(error.back(), '\n');
  EXPECT_EQ(hydroid_res_table_find(c.table, "com.example:string/a", nullptr), 0u);

  EXPECT_EQ(hydroid_res_table_add_package(c.table, good.c_str(), "com.example", 0), 0);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "a package needs a name and an id other than 0\n");

  EXPECT_EQ(hydroid_res_table_add_package(c.table, good.c_str(), "com.example", 0x7f), 1);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  EXPECT_NE(hydroid_res_table_find(c.table, "com.example:string/a", nullptr), 0u);

  const std::string missing = (dir.path() / "missing").u8string();
  EXPECT_EQ(hydroid_res_table_add_package(c.table, missing.c_str(), "com.other", 0x7e), 0);
  EXPECT_NE(std::string(hydroid_res_table_error(c.table)), "");
}

// A package from a .hrt file is the one of the folder, and one that is not whole is an error, which
// leaves the table as it was.
TEST(CApi, LoadsAHrtFile) {
  TempDir dir;
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, kTablePackage, kAppPackageId));
  const std::string_view bytes = toHrt(*table.package(kTablePackage));
  dir.write("한글.hrt", bytes);
  dir.write("cut.hrt", bytes.substr(0, bytes.size() - 1));
  const std::string whole = (dir.path() / std::filesystem::u8path("한글.hrt")).u8string();
  const std::string cut = (dir.path() / "cut.hrt").u8string();

  CTable c;  // after `dir`, whose files it has mapped
  EXPECT_EQ(hydroid_res_table_add_hrt(c.table, cut.c_str()), 0);
  const std::string error = hydroid_res_table_error(c.table);
  EXPECT_NE(error.find("cut.hrt: the .hrt file is damaged: its size is wrong\n"), std::string::npos)
      << error;
  EXPECT_EQ(hydroid_res_table_add_hrt(c.table, "\xff"), 0);
  EXPECT_STRNE(hydroid_res_table_error(c.table), "");
  EXPECT_EQ(hydroid_res_table_find(c.table, "@string/app_name", kTablePackage), 0u);

  ASSERT_EQ(hydroid_res_table_add_hrt(c.table, whole.c_str()), 1)
      << hydroid_res_table_error(c.table);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  const uint32_t id = hydroid_res_table_find(c.table, "@raw/data", kTablePackage);
  EXPECT_EQ(id, table.find(kTablePackage, ResType::Raw, "data").value());
  const CResources r(c.table);
  hydroid_res_value value;
  ASSERT_EQ(hydroid_res_resources_value(r.resources, id, &value, nullptr), 1);
  EXPECT_EQ(source(value), "raw/data.bin");
  EXPECT_STREQ(value.string, "res/raw/data.bin");
}

// As Hrt.OfBytesIsAsOfTheFolder and BytesAreReleasedWithTheLastTableThatHasThem, in C: with bytes
// that are copied, and with bytes that are used where they are, until `release`.
TEST(CApi, LoadsAHrtFileInMemory) {
  TempDir dir;
  dir.write("one/values/v.xml", "<resources><string name='s'>one</string></resources>");
  dir.write("two/values/v.xml",
            "<resources><bool name='b'>true</bool><string name='s'>two</string></resources>");
  dir.write("screen/values/v.xml",
            "<resources><string name='mine'>@*com.app:string/s</string></resources>");
  std::string app;
  std::string screen;
  {
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path() / "one", "com.app", kAppPackageId));
    ASSERT_TRUE(table.addPackage(dir.path() / "screen", "com.screen", 0x80));
    app = toHrt(*table.package("com.app"));
    screen = toHrt(*table.package("com.screen"));
  }
  const std::string whole = screen;
  void (*const count)(void*) = [](void* n) { ++*static_cast<int*>(n); };
  const auto mine = [](const hydroid_res_table* table) {
    const CResources r(table);
    const uint32_t id = hydroid_res_table_find(table, "com.screen:string/mine", nullptr);
    hydroid_res_value value{};
    EXPECT_EQ(hydroid_res_resources_resolved_value(r.resources, id, 0, &value, nullptr, nullptr),
              1);
    return value.string ? std::string(value.string) : "none";
  };
  struct Owner {
    ~Owner() { hydroid_res_table_destroy(table); }
    hydroid_res_table* table;
  };

  int released = 0;
  {
    CTable c;
    // Copied, so that they are the caller's again.
    std::string lent = app;
    ASSERT_EQ(
        hydroid_res_table_add_hrt_data(c.table, lent.data(), lent.size(), 0, nullptr, nullptr), 1)
        << hydroid_res_table_error(c.table);
    std::fill(lent.begin(), lent.end(), '\xee');
    EXPECT_STREQ(hydroid_res_table_error(c.table), "");

    ASSERT_EQ(
        hydroid_res_table_add_hrt_data(c.table, screen.data(), screen.size(), 0, count, &released),
        1)
        << hydroid_res_table_error(c.table);
    EXPECT_EQ(released, 0);
    EXPECT_EQ(mine(c.table), "one");

    // By the last table that has it.
    Owner copy{hydroid_res_table_copy(c.table)};
    ASSERT_NE(copy.table, nullptr);
    ASSERT_EQ(hydroid_res_table_remove_package(c.table, "com.screen"), 1);
    EXPECT_EQ(released, 0);
    EXPECT_EQ(mine(copy.table), "one");
    hydroid_res_table_destroy(copy.table);
    copy.table = nullptr;
    EXPECT_EQ(released, 1);

    // As it is replaced, and as what it names is, which has it linked again.
    for (const int relink : {0, 1}) {
      released = 0;
      ASSERT_EQ(hydroid_res_table_add_hrt_data(c.table, screen.data(), screen.size(), relink, count,
                                               &released),
                1);
      ASSERT_EQ(hydroid_res_table_replace_hrt_data(c.table, screen.data(), screen.size(), relink,
                                                   count, &released),
                1)
          << hydroid_res_table_error(c.table);
      EXPECT_EQ(released, 1);
      ASSERT_EQ(hydroid_res_table_remove_package(c.table, "com.screen"), 1);
      EXPECT_EQ(released, 2);
    }
    released = 0;
    ASSERT_EQ(
        hydroid_res_table_add_hrt_data(c.table, screen.data(), screen.size(), 0, count, &released),
        1);
    {
      ResourceTable table;
      ASSERT_TRUE(table.addPackage(dir.path() / "two", "com.app", kAppPackageId));
      const std::string_view two = toHrt(*table.package("com.app"));
      ASSERT_EQ(
          hydroid_res_table_replace_hrt_data(c.table, two.data(), two.size(), 0, nullptr, nullptr),
          1)
          << hydroid_res_table_error(c.table);
    }
    EXPECT_EQ(released, 1);
    EXPECT_EQ(mine(c.table), "two");

    // Now the screen is added by its names alone, in a copy that the library makes.
    ASSERT_EQ(hydroid_res_table_remove_package(c.table, "com.screen"), 1);
    EXPECT_EQ(
        hydroid_res_table_add_hrt_data(c.table, screen.data(), screen.size(), 0, count, &released),
        0);
    EXPECT_EQ(released, 2);
    EXPECT_STREQ(hydroid_res_table_error(c.table),
                 "it was compiled with another package com.app than the one that is loaded: "
                 "compile it again with that\n");
    ASSERT_EQ(
        hydroid_res_table_add_hrt_data(c.table, screen.data(), screen.size(), 1, count, &released),
        1)
        << hydroid_res_table_error(c.table);
    EXPECT_EQ(released, 3);
    EXPECT_EQ(mine(c.table), "two");
    ASSERT_EQ(hydroid_res_table_replace_hrt_data(c.table, screen.data(), screen.size(), 1, count,
                                                 &released),
              1);
    EXPECT_EQ(released, 4);
    EXPECT_EQ(mine(c.table), "two");
  }
  EXPECT_EQ(released, 4);
  EXPECT_TRUE(screen == whole) << "the bytes were written to";

  // What is none, with the texts of a path, but for its name.
  CTable c;
  released = 0;
  int tries = 0;
  const auto why = [&](const void* data, size_t size) {
    std::string out;
    for (const bool give : {false, true}) {
      for (const int relink : {0, 1}) {
        EXPECT_EQ(hydroid_res_table_add_hrt_data(c.table, data, size, relink,
                                                 give ? count : nullptr, &released),
                  0);
        if (!out.empty()) {
          EXPECT_EQ(hydroid_res_table_error(c.table), out);
        }
        out = hydroid_res_table_error(c.table);
        EXPECT_EQ(hydroid_res_table_replace_hrt_data(c.table, data, size, relink,
                                                     give ? count : nullptr, &released),
                  0);
        EXPECT_EQ(hydroid_res_table_error(c.table), out);
        if (give) tries += 2;
        EXPECT_EQ(released, tries);
      }
    }
    return out;
  };
  const std::string size = "the .hrt file is damaged: its size is wrong\n";
  EXPECT_EQ(why(app.data(), app.size() - 1), size);
  EXPECT_EQ(why(app.data(), static_cast<size_t>(-1)), size);
  EXPECT_EQ(why(app.data(), 0), "not a .hrt file\n");
  EXPECT_EQ(why(app.data() + 1, 64), "not a .hrt file\n");
  EXPECT_EQ(why(nullptr, 0), "not a .hrt file\n");
  EXPECT_EQ(why(nullptr, 64), "not a .hrt file\n");
}

// As Hrt.ReplacedIsAsMadeFromNothing and RemovesAPackageThatNoneNames, in C: what each returns, and
// says of what it cannot do.
TEST(CApi, ReplacesAndRemovesAPackage) {
  TempDir dir;
  dir.write("app1/values/v.xml", "<resources><string name='s'>one</string></resources>");
  dir.write("app2/values/v.xml",
            "<resources><bool name='b'>true</bool><string name='s'>two</string></resources>");
  dir.write("app3/values/v.xml", "<resources><bool name='s'>true</bool></resources>");
  dir.write("screen/values/v.xml",
            "<resources><string name='mine'>@*com.app:string/s</string></resources>");
  const auto path = [&](const char* name) { return (dir.path() / name).u8string(); };
  for (const char* app : {"app1", "app2", "app3"}) {
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path() / app, "com.app", kAppPackageId));
    dir.write(std::string(app) + ".hrt", toHrt(*table.package(kAppPackageId)));
  }

  CTable c;  // after `dir`, whose files it has mapped
  ASSERT_EQ(hydroid_res_table_add_hrt(c.table, path("app1.hrt").c_str()), 1);
  ASSERT_EQ(hydroid_res_table_add_package(c.table, path("screen").c_str(), "com.screen", 0x80), 1);
  const CResources r(c.table);
  const auto mine = [](const hydroid_res_table* table, const hydroid_res_resources* resources) {
    const uint32_t id = hydroid_res_table_find(table, "com.screen:string/mine", nullptr);
    hydroid_res_value value{};
    EXPECT_EQ(hydroid_res_resources_resolved_value(resources, id, 0, &value, nullptr, nullptr), 1);
    return value.string ? std::string(value.string) : "none";
  };
  EXPECT_EQ(mine(c.table, r.resources), "one");

  CTable none;
  EXPECT_EQ(hydroid_res_table_replace_hrt(none.table, path("app2.hrt").c_str()), 0);
  std::string error = hydroid_res_table_error(none.table);
  EXPECT_NE(error.find("app2.hrt: cannot replace com.app: it is not loaded\n"), std::string::npos)
      << error;
  EXPECT_EQ(hydroid_res_table_replace_hrt(none.table, "\xff"), 0);
  EXPECT_STRNE(hydroid_res_table_error(none.table), "");

  // In a copy, which the table knows nothing of.
  struct Owner {
    ~Owner() { hydroid_res_table_destroy(table); }
    hydroid_res_table* table;
  } copy{hydroid_res_table_copy(none.table)};
  ASSERT_NE(copy.table, nullptr);
  EXPECT_STREQ(hydroid_res_table_error(copy.table), "");
  hydroid_res_table_destroy(copy.table);
  copy.table = hydroid_res_table_copy(c.table);
  ASSERT_NE(copy.table, nullptr);
  ASSERT_EQ(hydroid_res_table_replace_hrt(copy.table, path("app2.hrt").c_str()), 1)
      << hydroid_res_table_error(copy.table);
  EXPECT_STREQ(hydroid_res_table_error(copy.table), "");
  {
    const CResources ofCopy(copy.table);
    EXPECT_EQ(mine(copy.table, ofCopy.resources), "two");
    EXPECT_EQ(mine(c.table, r.resources), "one");
    EXPECT_NE(generationOf(ofCopy.resources), generationOf(r.resources));
  }

  const uint32_t before = generationOf(r.resources);
  EXPECT_EQ(hydroid_res_table_replace_hrt(c.table, path("app3.hrt").c_str()), 0);
  error = hydroid_res_table_error(c.table);
  EXPECT_NE(
      error.find("app3.hrt: with this file in place of com.app, com.screen cannot be linked "
                 "again: com.app:string/s, which it names, is not in the package com.app that "
                 "is loaded\n"),
      std::string::npos)
      << error;
  EXPECT_EQ(hydroid_res_table_remove_package(c.table, "com.app"), 0);
  EXPECT_STREQ(hydroid_res_table_error(c.table),
               "cannot remove com.app: com.screen, which is loaded, names resources of it\n");
  EXPECT_EQ(generationOf(r.resources), before);
  EXPECT_EQ(mine(c.table, r.resources), "one");

  ASSERT_EQ(hydroid_res_table_replace_hrt(c.table, path("app2.hrt").c_str()), 1)
      << hydroid_res_table_error(c.table);
  EXPECT_EQ(mine(c.table, r.resources), "two");
  EXPECT_NE(generationOf(r.resources), before);
  EXPECT_EQ(hydroid_res_table_remove_package(c.table, "com.screen"), 1);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  EXPECT_EQ(hydroid_res_table_remove_package(c.table, "com.app"), 1);
  EXPECT_EQ(hydroid_res_table_find(c.table, "com.app:string/s", nullptr), 0u);
  EXPECT_EQ(hydroid_res_table_remove_package(c.table, "com.app"), 0);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "cannot remove com.app: it is not loaded\n");
  EXPECT_NE(hydroid_res_table_find(copy.table, "com.app:string/s", nullptr), 0u);
}

// As Hrt.ReplacesAScreenByOneThatIsLinkedAgain, in C: a new screen that was compiled with another
// app than the one there is, whose resources are found by their names.
TEST(CApi, ReplacesAPackageByItsNames) {
  TempDir dir;
  dir.write("one/values/v.xml",
            "<resources><string name='gone'>g</string><string name='s'>one</string></resources>");
  dir.write("two/values/v.xml",
            "<resources><string name='a'>a</string><string name='b'>b</string>"
            "<string name='s'>two</string></resources>");
  const auto screen = [](const std::string& strings) {
    return "<resources><string name='title'>@*com.app:string/s</string>" + strings + "</resources>";
  };
  dir.write("old/values/v.xml", screen(""));
  dir.write("new/values/v.xml", screen("<string name='more'>more</string>"));
  dir.write("bad/values/v.xml", screen("<string name='more'>@*com.app:string/gone</string>"));
  const auto path = [&](const char* name) { return (dir.path() / name).u8string(); };
  for (const char* name : {"new", "bad"}) {
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path() / "one", "com.app", kAppPackageId));
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addPackage(dir.path() / name, "com.screen", 0x80, &errors)) << errors.at(0);
    dir.write(std::string(name) + ".hrt", toHrt(*table.package("com.screen")));
  }

  CTable c;  // after `dir`, whose files it has mapped
  ASSERT_EQ(hydroid_res_table_add_package(c.table, path("two").c_str(), "com.app", 0x7f), 1);
  // Not there yet, so there is none to replace.
  EXPECT_EQ(hydroid_res_table_replace_hrt_relinked(c.table, path("new.hrt").c_str()), 0);
  ASSERT_EQ(hydroid_res_table_add_package(c.table, path("old").c_str(), "com.screen", 0x80), 1);
  const CResources r(c.table);
  const uint32_t before = generationOf(r.resources);

  // Without that, only the app it was compiled with will do.
  EXPECT_EQ(hydroid_res_table_replace_hrt(c.table, path("new.hrt").c_str()), 0);
  EXPECT_STRNE(hydroid_res_table_error(c.table), "");
  EXPECT_EQ(hydroid_res_table_replace_hrt_relinked(c.table, path("bad.hrt").c_str()), 0);
  const std::string error = hydroid_res_table_error(c.table);
  EXPECT_NE(error.find("bad.hrt: com.app:string/gone, which it names, is not in the package "
                       "com.app that is loaded\n"),
            std::string::npos)
      << error;
  EXPECT_EQ(hydroid_res_table_replace_hrt_relinked(c.table, "\xff"), 0);
  EXPECT_STRNE(hydroid_res_table_error(c.table), "");
  EXPECT_EQ(generationOf(r.resources), before);
  EXPECT_EQ(hydroid_res_table_find(c.table, "com.screen:string/more", nullptr), 0u);

  ASSERT_EQ(hydroid_res_table_replace_hrt_relinked(c.table, path("new.hrt").c_str()), 1)
      << hydroid_res_table_error(c.table);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  EXPECT_NE(generationOf(r.resources), before);
  EXPECT_NE(hydroid_res_table_find(c.table, "com.screen:string/more", nullptr), 0u);
  const uint32_t title = hydroid_res_table_find(c.table, "com.screen:string/title", nullptr);
  hydroid_res_value value{};
  ASSERT_EQ(hydroid_res_resources_resolved_value(r.resources, title, 0, &value, nullptr, nullptr),
            1);
  EXPECT_STREQ(value.string, "two");
}

// As Hrt.IsReplacedInACopyAsOthersRead, in C: a table and its resources take the place of others at
// once, and those go after the last thread that reads them.
TEST(CApi, ReplacesInACopyAsOthersRead) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  GTEST_SKIP() << "WebAssembly has no threads unless it is built with -pthread";
#endif
  struct Loaded {
    explicit Loaded(hydroid_res_table* t)
        : table(t), resources(t ? hydroid_res_resources_create(t) : nullptr) {}
    ~Loaded() {
      hydroid_res_resources_destroy(resources);
      hydroid_res_table_destroy(table);
    }
    Loaded(const Loaded&) = delete;
    Loaded& operator=(const Loaded&) = delete;
    hydroid_res_table* const table;
    hydroid_res_resources* const resources;
  };
  TempDir dir;
  std::string files[2];
  for (size_t i = 0; i < 2; i++) {
    const std::string name = "app" + std::to_string(i);
    dir.write(name + "/values/v.xml", "<resources><string name='s'>" + name +
                                          "</string><string name='t'>" + name +
                                          "</string></resources>");
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path() / name, "com.app", kAppPackageId));
    dir.write(name + ".hrt", toHrt(*table.package(kAppPackageId)));
    files[i] = (dir.path() / (name + ".hrt")).u8string();
  }
  std::mutex mutex;
  auto current = std::make_shared<const Loaded>(hydroid_res_table_create());
  ASSERT_NE(current->resources, nullptr);
  ASSERT_EQ(hydroid_res_table_add_hrt(current->table, files[0].c_str()), 1);
  const auto now = [&] {
    const std::lock_guard<std::mutex> lock(mutex);
    return current;
  };
  constexpr int kReaders = 2;
  constexpr int kReads = 200;
  std::atomic<int> started{0};
  std::atomic<int> reads{0};
  std::atomic<int> wrong{0};
  std::atomic<int> failed{0};
  std::atomic<bool> done{false};
  std::vector<std::thread> readers;
  for (int t = 0; t < kReaders; t++) {
    readers.emplace_back([&] {
      started++;
      while (!done) {
        const std::shared_ptr<const Loaded> with = now();
        hydroid_res_value s{};
        hydroid_res_value t2{};
        for (const auto& [name, out] :
             {std::pair{"com.app:string/s", &s}, std::pair{"com.app:string/t", &t2}}) {
          const uint32_t id = hydroid_res_table_find(with->table, name, nullptr);
          if (hydroid_res_resources_value(with->resources, id, out, nullptr) != 1) failed++;
        }
        if (!s.string || !t2.string || std::strcmp(s.string, t2.string) != 0) wrong++;
        reads++;
      }
    });
  }
  while (started < kReaders) std::this_thread::yield();
  for (size_t i = 1; i <= 100 || reads < kReads; i++) {
    hydroid_res_table* const next = hydroid_res_table_copy(now()->table);
    if (!next || hydroid_res_table_replace_hrt(next, files[i % 2].c_str()) != 1) failed++;
    auto loaded = std::make_shared<const Loaded>(next);
    if (!loaded->resources) break;
    const std::lock_guard<std::mutex> lock(mutex);
    current.swap(loaded);
  }
  done = true;
  for (std::thread& reader : readers) reader.join();
  EXPECT_EQ(wrong.load(), 0);
  EXPECT_EQ(failed.load(), 0);
}

// A folder that loads can have something to tell too, given in the form of the errors: its strings
// too large for an APK (#394). So only what the function returns says whether it loaded.
TEST(CApi, TellsOfStringsTooLargeThoughItLoads) {
  const std::string more(32768, 'b');
  TempDir dir;
  dir.write("large/values/v.xml", "<resources>\n<string name='s'>" + more +
                                      "</string>\n<bool name='" + more +
                                      "'>true</bool></resources>");
  dir.write("small/values/v.xml", "<resources><string name='s'>x</string></resources>");
  const std::string large = (dir.path() / "large").u8string();
  const std::string small = (dir.path() / "small").u8string();

  ResourceTable table;
  std::vector<Diagnostic> notices;
  ASSERT_TRUE(
      table.addPackage(std::filesystem::u8path(large), "com.example", kAppPackageId, &notices));
  ASSERT_EQ(notices.size(), 2u);
  std::ostringstream expected;
  for (const Diagnostic& d : notices) expected << d << '\n';
  EXPECT_NE(
      expected.str().find("v.xml:2: string too large to encode using UTF-8 written instead as "
                          "'STRING_TOO_LARGE'"),
      std::string::npos)
      << expected.str();

  struct Add {
    const char* function;
    const char* name;  // that of the string
    int (*add)(hydroid_res_table* to, const char* folder);
  };
  const Add adds[] = {
      {"add_package", "com.example:string/s",
       [](hydroid_res_table* to, const char* folder) {
         return hydroid_res_table_add_package(to, folder, "com.example", 0x7f);
       }},
      {"add_package_with_flags", "com.example:string/s",
       [](hydroid_res_table* to, const char* folder) {
         return hydroid_res_table_add_package_with_flags(to, folder, "com.example", 0x7f,
                                                         "a.b=true");
       }},
      {"add_package_with_options", "com.example:string/s",
       [](hydroid_res_table* to, const char* folder) {
         return hydroid_res_table_add_package_with_options(to, folder, "com.example", 0x7f,
                                                           nullptr);
       }},
      {"add_framework", "android:string/s", hydroid_res_table_add_framework},
  };
  for (const Add& a : adds) {
    SCOPED_TRACE(a.function);
    CTable c;
    EXPECT_EQ(a.add(c.table, large.c_str()), 1);
    EXPECT_EQ(hydroid_res_table_error(c.table), expected.str());
    const uint32_t id = hydroid_res_table_find(c.table, a.name, nullptr);
    ASSERT_NE(id, 0u);
    {
      const CResources r(c.table);
      hydroid_res_value v{};
      ASSERT_EQ(hydroid_res_resources_value(r.resources, id, &v, nullptr), 1);
      EXPECT_EQ(text(v), "STRING_TOO_LARGE");
    }

    // It is of the last call alone, whether that fails or loads with nothing to tell.
    EXPECT_EQ(a.add(c.table, large.c_str()), 0);
    const std::string again = hydroid_res_table_error(c.table);
    EXPECT_NE(again.find("already loaded"), std::string::npos) << again;
    EXPECT_EQ(again.find("STRING_TOO_LARGE"), std::string::npos) << again;
    EXPECT_EQ(hydroid_res_table_add_package(c.table, small.c_str(), "com.other", 0x7e), 1);
    EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  }
}

// The flags the folder names are those of the text, and it does not load without them (#309).
TEST(CApi, LoadsWithFeatureFlags) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources xmlns:android='http://schemas.android.com/apk/res/android'>"
            "<string name='s'>no</string>"
            "<string name='s' android:featureFlag='a.b'>yes</string></resources>");
  const std::string folder = dir.path().u8string();
  const auto load = [&](hydroid_res_table* table, const char* flags) {
    return hydroid_res_table_add_package_with_flags(table, folder.c_str(), "com.example", 0x7f,
                                                    flags);
  };
  const std::pair<const char*, const char*> loaded[] = {
      {"a.b=true", "yes"}, {"a.b=false", "no"}, {"c.d=true, a.b:ro = TRUE ", "yes"}};
  for (const auto& [flags, expected] : loaded) {
    SCOPED_TRACE(flags);
    CTable c;
    ASSERT_EQ(load(c.table, flags), 1) << hydroid_res_table_error(c.table);
    EXPECT_STREQ(hydroid_res_table_error(c.table), "");
    CResources r(c.table);
    const uint32_t id = hydroid_res_table_find(c.table, "com.example:string/s", nullptr);
    hydroid_res_value v{};
    ASSERT_EQ(hydroid_res_resources_value(r.resources, id, &v, nullptr), 1);
    EXPECT_EQ(text(v), expected);
  }

  CTable c;
  EXPECT_EQ(hydroid_res_table_add_package(c.table, folder.c_str(), "com.example", 0x7f), 0);
  const std::string none = hydroid_res_table_error(c.table);
  EXPECT_NE(none.find("v.xml:1: Resource flag value undefined: 'a.b'"), std::string::npos) << none;
  // No flags, and those with no value, are as without.
  for (const char* flags : {static_cast<const char*>(nullptr), "", "a.b", "c.d=true"}) {
    EXPECT_EQ(load(c.table, flags), 0);
    EXPECT_EQ(hydroid_res_table_error(c.table), none);
  }
  EXPECT_EQ(load(c.table, "a.b=true,"), 0);
  EXPECT_STREQ(hydroid_res_table_error(c.table),
               "No name given for one or more flags in: a.b=true,\n");
  EXPECT_EQ(hydroid_res_table_find(c.table, "com.example:string/s", nullptr), 0u);
}

// A file that was compiled with another version of the app is linked again by the names in it, and
// where some of them are not there, the error has a line for each and the table is as it was.
TEST(CApi, LoadsAHrtFileThatIsLinkedAgain) {
  TempDir dir;
  const auto app = [&](const std::string& folder, const std::string& values) {
    dir.write(folder + "/values/v.xml", "<resources>" + values + "</resources>");
    return (dir.path() / folder).u8string();
  };
  const std::string mode =
      "<attr name='mode'><enum name='off' value='0'/><enum name='on' value='1'/></attr>";
  const std::string one = app("one", mode + "<string name='s'>one</string>");
  const std::string two =
      app("two", "<attr name='first'/>" + mode + "<string name='a'/><string name='s'>two</string>");
  const std::string three = app(
      "three", "<attr name='mode'><enum name='on' value='2'/></attr><color name='s'>#fff</color>");
  const std::string screen = (dir.path() / "screen.hrt").u8string();
  {
    dir.write("screen/values/v.xml",
              "<resources><string name='title'>@*com.app:string/s</string>"
              "<style name='S'><item name='*com.app:mode'>on</item></style></resources>");
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path() / "one", "com.app", kAppPackageId));
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(table.addPackage(dir.path() / "screen", "com.screen", 0x80, &errors))
        << errors.at(0);
    dir.write("screen.hrt", toHrt(*table.package("com.screen")));
  }

  // Without that, only the app it was compiled with will do.
  for (const std::string& with : {one, two}) {
    SCOPED_TRACE(with);
    CTable c;
    ASSERT_EQ(hydroid_res_table_add_package(c.table, with.c_str(), "com.app", 0x7f), 1);
    EXPECT_EQ(hydroid_res_table_add_hrt(c.table, screen.c_str()), with == one ? 1 : 0);
  }

  CTable c;
  ASSERT_EQ(hydroid_res_table_add_package(c.table, two.c_str(), "com.app", 0x7f), 1);
  ASSERT_EQ(hydroid_res_table_add_hrt_relinked(c.table, screen.c_str()), 1)
      << hydroid_res_table_error(c.table);
  EXPECT_STREQ(hydroid_res_table_error(c.table), "");
  {
    const CResources r(c.table);
    hydroid_res_value value;
    const uint32_t title = hydroid_res_table_find(c.table, "com.screen:string/title", nullptr);
    ASSERT_EQ(hydroid_res_resources_resolved_value(r.resources, title, 0, &value, nullptr, nullptr),
              1);
    EXPECT_STREQ(value.string, "two");
  }
  // Its name is taken now.
  EXPECT_EQ(hydroid_res_table_add_hrt_relinked(c.table, screen.c_str()), 0);

  CTable other;
  ASSERT_EQ(hydroid_res_table_add_package(other.table, three.c_str(), "com.app", 0x7f), 1);
  EXPECT_EQ(hydroid_res_table_add_hrt_relinked(other.table, screen.c_str()), 0);
  const std::string error = hydroid_res_table_error(other.table);
  EXPECT_EQ(std::count(error.begin(), error.end(), '\n'), 2) << error;
  EXPECT_NE(error.find("screen.hrt: \"on\" of com.app:attr/mode, which it names, is 2 in the "
                       "package com.app that is loaded, and was 1 in the one it was compiled "
                       "with\n"),
            std::string::npos)
      << error;
  EXPECT_NE(
      error.find("screen.hrt: com.app:string/s, which it names, is not in the package com.app "
                 "that is loaded\n"),
      std::string::npos)
      << error;
  EXPECT_EQ(hydroid_res_table_find(other.table, "com.screen:string/title", nullptr), 0u);
  EXPECT_EQ(hydroid_res_table_add_hrt_relinked(other.table, "\xff"), 0);
  EXPECT_STRNE(hydroid_res_table_error(other.table), "");
}

// The options are those within their size, and an option that is not known is an error unless it is
// 0. They are given in as many bytes as they say, so that ASan sees a read past them.
TEST(CApi, TakesTheOptionsWithinTheirSize) {
  const std::string android = " xmlns:android='http://schemas.android.com/apk/res/android'";
  TempDir framework;
  framework.write("values/attrs.xml",
                  "<resources><attr name='angle' format='float'/>"
                  "<public type='attr' name='angle' id='0x010101a0'/></resources>");
  TempDir dir;
  dir.write("plain/drawable/g.xml", "<gradient" + android + "/>");
  dir.write("flag/drawable/g.xml", "<gradient" + android + "/>");
  dir.write("flag/values/v.xml", "<resources" + android +
                                     "><string name='s' android:featureFlag='a.b'>s</string>"
                                     "</resources>");
  // What a newer header may have.
  struct Newer {
    hydroid_res_load_options known;
    uint64_t added;
  };
  Newer options{};
  options.known.feature_flags = "a.b=true";
  options.known.min_sdk = 30;

  struct Result {
    int loaded;
    std::string error;
    size_t attributes;  // of the <gradient>: 1 with no min_sdk of 30, which gives it an angle
  };
  const auto load = [&](const char* folder, size_t size) {
    options.known.size = size;
    // The size itself is always read.
    std::vector<unsigned char> given(std::max(size, sizeof size));
    std::memcpy(given.data(), &options, given.size());
    CTable c;
    EXPECT_EQ(hydroid_res_table_add_package(c.table, framework.path().u8string().c_str(), "android",
                                            kFrameworkPackageId),
              1)
        << hydroid_res_table_error(c.table);
    Result out{};
    out.loaded = hydroid_res_table_add_package_with_options(
        c.table, (dir.path() / folder).u8string().c_str(), "com.example", 0x7f,
        reinterpret_cast<const hydroid_res_load_options*>(given.data()));
    out.error = hydroid_res_table_error(c.table);
    const uint32_t id = hydroid_res_table_find(c.table, "com.example:drawable/g", nullptr);
    EXPECT_EQ(id != 0, out.loaded == 1);
    if (id == 0) return out;
    const CResources r(c.table);
    hydroid_res_xml_node root{};
    EXPECT_EQ(hydroid_res_resources_xml(r.resources, id, 0, &root, nullptr, nullptr), 1);
    hydroid_res_xml_info info{};
    hydroid_res_xml_node_info(root, &info);
    out.attributes = info.attribute_count;
    return out;
  };

  // All of them, and with one of a newer header that is 0.
  for (const size_t size : {sizeof(hydroid_res_load_options), sizeof(Newer)}) {
    SCOPED_TRACE(size);
    const Result all = load("flag", size);
    EXPECT_EQ(all.loaded, 1) << all.error;
    EXPECT_EQ(all.error, "");
    EXPECT_EQ(all.attributes, 0u);
  }

  // Without min_sdk, or a part of it.
  constexpr size_t kMinSdk = offsetof(hydroid_res_load_options, min_sdk);
  for (const size_t size : {kMinSdk, kMinSdk + sizeof(int32_t) - 1}) {
    SCOPED_TRACE(size);
    const Result flags = load("flag", size);
    EXPECT_EQ(flags.loaded, 1) << flags.error;
    EXPECT_EQ(flags.attributes, 1u);
  }
  EXPECT_EQ(load("flag", kMinSdk + sizeof(int32_t)).attributes, 0u);

  // Without the flags too, or with a part of the pointer to them.
  constexpr size_t kFlags = offsetof(hydroid_res_load_options, feature_flags);
  for (const size_t size : {kFlags, kFlags + sizeof(const char*) - 1}) {
    SCOPED_TRACE(size);
    const Result none = load("plain", size);
    EXPECT_EQ(none.loaded, 1) << none.error;
    EXPECT_EQ(none.attributes, 1u);
    const Result flag = load("flag", size);
    EXPECT_EQ(flag.loaded, 0);
    EXPECT_NE(flag.error.find("Resource flag value undefined: 'a.b'"), std::string::npos)
        << flag.error;
  }

  // A size that is not set, or is less than that of the size.
  EXPECT_EQ(load("plain", 0).loaded, 0);
  EXPECT_EQ(load("plain", 0).error,
            "the size of the hydroid_res_load_options is 0: set it to its sizeof\n");
  EXPECT_EQ(load("plain", sizeof(size_t) - 1).loaded, 0);

  // An option that is not known, in any of its bytes.
  for (const uint64_t added : {uint64_t{1}, uint64_t{1} << 63}) {
    options.added = added;
    const Result unknown = load("plain", sizeof(Newer));
    EXPECT_EQ(unknown.loaded, 0);
    EXPECT_NE(unknown.error.find("does not know"), std::string::npos) << unknown.error;
    EXPECT_EQ(unknown.error.back(), '\n');
    // Past the size it is not looked at.
    EXPECT_EQ(load("plain", sizeof(hydroid_res_load_options)).loaded, 1);
  }
}

// A path is UTF-8, and one that is not is an error, not an exception, on Windows, where it can
// name no folder; elsewhere it is bytes, and these name no folder that is there.
TEST(CApi, TakesAPathThatIsNotUtf8) {
  CTable c;
  EXPECT_EQ(hydroid_res_table_add_package(c.table, "\xff\xfe/res", "com.example", 0x7f), 0);
#ifdef _WIN32
  EXPECT_STREQ(hydroid_res_table_error(c.table), "the path of the res/ folder is not UTF-8\n");
#else
  EXPECT_NE(std::string(hydroid_res_table_error(c.table)), "");
#endif
}

// Each value of the table is what the C++ API picks, under some devices: every kind it holds.
TEST(CApi, GivesTheValuesTheCppApiPicks) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  ASSERT_NE(r.resources, nullptr);
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, kTablePackage, kAppPackageId));
  Resources resources(table);
  const Package& package = table.packages().front();

  struct Device {
    std::string qualifiers;
    std::vector<const char*> locales;
  };
  std::vector<Device> devices = {
      {"", {}},
      {"ko-rKR-land-night-xxhdpi", {}},
      {"sw600dp-hdpi", {"fr-CA", "ko"}},
      {"mcc310-mnc260-en-rUS-port-v21", {"de-CH"}},
      {kEveryField, {}},
  };
  // And one of each values-<qualifiers>/, which then decide config_order where they come before
  // the density: a field the conversions lose, or two they swap, picks another (w720dp/ for
  // w720dp, h480dp/ if swapped). values-anydpi/ is picked before those after the density, which
  // PicksByEachFieldAfterTheDensity has a table of their own for.
  for (const auto& folder : std::filesystem::directory_iterator(HYDROID_TABLE_RES_DIR)) {
    const std::string name = folder.path().filename().string();
    if (name.rfind("values-", 0) == 0) devices.push_back({name.substr(7), {}});
  }
  ASSERT_GT(devices.size(), 50u);
  std::vector<int> kinds(HYDROID_RES_VALUE_STYLEABLE_DECL + 1);
  for (const Device& device : devices) {
    SCOPED_TRACE(device.qualifiers);
    const Config config = cfg(device.qualifiers);
    std::vector<Config> locales;
    for (const char* tag : device.locales) locales.push_back(parseLanguageTag(tag).value());
    resources.setConfiguration(config, locales);
    const hydroid_res_config cConfig = toC(config);
    ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &cConfig, device.locales.data(),
                                                      device.locales.size()),
              1);
    expectSameConfig(configurationOf(r.resources), toC(resources.configuration()));

    for (const TypeTable& type : package.types) {
      for (const Entry& entry : type.entries) {
        const ResId id = makeResId(package.id, type.id, entry.id);
        const Candidate* want = resources.candidate(id);
        hydroid_res_value value;
        uint32_t generation = 0xdead;
        const int found = hydroid_res_resources_value(r.resources, id, &value, &generation);
        EXPECT_EQ(generation, generationOf(r.resources));
        const std::string what = std::string(toString(type.type)) + "/" + entry.name;
        if (!want) {
          EXPECT_EQ(found, 0) << what;
          continue;
        }
        ASSERT_EQ(found, 1) << what;
        expectSameValue(package, want->value, value, what);
        kinds[value.kind]++;
      }
    }
  }
  for (size_t kind = 0; kind < kinds.size(); kind++) {
    EXPECT_GT(kinds[kind], 0) << "no value of kind " << kind;
  }
}

// The fields after the density, in a table with no density folder, so that each folder's device
// picks that folder: two of them the conversions swap pick another (qwerty/ for dpad, if the
// keyboard and the navigation were swapped).
TEST(CApi, PicksByEachFieldAfterTheDensity) {
  const std::vector<std::string> folders = {
      "notouch", "stylus", "finger", "keysexposed", "keyshidden", "keyssoft", "nokeys",
      "qwerty",  "12key",  "nonav",  "dpad",        "trackball",  "wheel"};
  TempDir dir;
  dir.write("values/strings.xml", "<resources><string name=\"where\">default</string></resources>");
  for (const std::string& folder : folders) {
    dir.write("values-" + folder + "/strings.xml",
              "<resources><string name=\"where\">" + folder + "</string></resources>");
  }
  CTable c;
  ASSERT_EQ(
      hydroid_res_table_add_package(c.table, dir.path().u8string().c_str(), "com.example", 0x7f), 1)
      << hydroid_res_table_error(c.table);
  CResources r(c.table);
  const uint32_t where = hydroid_res_table_find(c.table, "com.example:string/where", nullptr);
  for (const std::string& folder : folders) {
    SCOPED_TRACE(folder);
    const hydroid_res_config device = toC(cfg(folder));
    ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
    hydroid_res_value v{};
    ASSERT_EQ(hydroid_res_resources_value(r.resources, where, &v, nullptr), 1);
    EXPECT_EQ(text(v), folder);
  }
}

// What the values are, written out, so that a C caller can read them by the header alone.
TEST(CApi, GivesValuesAsTheHeaderSays) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  const auto value = [&](const char* name) {
    hydroid_res_value v{};
    const uint32_t id = hydroid_res_table_find(c.table, name, kTablePackage);
    EXPECT_NE(id, 0u) << name;
    EXPECT_EQ(hydroid_res_resources_value(r.resources, id, &v, nullptr), 1) << name;
    return v;
  };
  hydroid_res_value v = value("@color/rgb4");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(v.data, 0xffff8800u);
  EXPECT_EQ(v.format, 31);
  v = value("@color/argb8");
  EXPECT_EQ(v.data, 0x806200eeu);
  EXPECT_EQ(v.format, 28);
  v = value("@color/alias");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_REFERENCE);
  EXPECT_EQ(v.data, hydroid_res_table_find(c.table, "@color/rgb8", kTablePackage));
  v = value("@color/theme_color");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_ATTR_REF);
  EXPECT_EQ(v.data, hydroid_res_table_find(c.table, "@attr/colorAttr", kTablePackage));
  v = value("@integer/neg");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_INT);
  EXPECT_EQ(static_cast<int32_t>(v.data), -7);
  EXPECT_EQ(v.format, 16);
  v = value("@integer/hex");
  EXPECT_EQ(v.data, 0x7fu);
  EXPECT_EQ(v.format, 17);
  v = value("@bool/yes");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_BOOL);
  EXPECT_EQ(v.data, 1u);
  v = value("@dimen/item_float");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_FLOAT);
  float f;
  std::memcpy(&f, &v.data, sizeof f);
  EXPECT_EQ(f, 0.25f);
  v = value("@dimen/dp");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_DIMENSION);
  EXPECT_EQ(v.data, 0x1001u);  // 16, of unit 1, dp
  v = value("@string/korean");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_STRING);
  EXPECT_EQ(text(v), "\xec\x95\x88\xeb\x85\x95\xed\x95\x98\xec\x84\xb8\xec\x9a\x94");  // 안녕하세요
  v = value("@string/styled");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_STYLED_STRING);
  EXPECT_EQ(text(v), "a bold, italic under and red");
  v = value("@drawable/icon");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_FILE);
  EXPECT_EQ(text(v), "res/drawable/icon.png");
  EXPECT_EQ(v.format, 2);
  // And where it is in res/, which the APK's path does not say (#254).
  EXPECT_EQ(source(v), "drawable/icon.png");
  v = value("@raw/data");
  EXPECT_EQ(text(v), "res/raw/data.bin");
  EXPECT_EQ(v.format, 0);
  EXPECT_EQ(source(v), "raw/data.bin");
  v = value("@style/Base");
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_STYLE);
  EXPECT_EQ(v.data, 0u);
  EXPECT_EQ(v.string, nullptr);
  EXPECT_EQ(v.source, nullptr);
  EXPECT_EQ(v.source_length, 0u);
  EXPECT_EQ(v.inlined, nullptr);
  EXPECT_EQ(v.inlined_count, 0u);
}

// An app of one values file with `values` in it.
struct TextApp {
  explicit TextApp(const std::string& values) : resources(nullptr) {
    dir.write("values/v.xml", "<resources>" + values + "</resources>");
    EXPECT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(),
                                            "com.example", 0x7f),
              1)
        << hydroid_res_table_error(table.table);
    resources = hydroid_res_resources_create(table.table);
  }
  ~TextApp() { hydroid_res_resources_destroy(resources); }
  TextApp(const TextApp&) = delete;
  TextApp& operator=(const TextApp&) = delete;

  uint32_t id(const char* name) const {
    const uint32_t found = hydroid_res_table_find(table.table, name, "com.example");
    EXPECT_NE(found, 0u) << name;
    return found;
  }
  hydroid_res_value value(const char* name) const {
    hydroid_res_value v{};
    EXPECT_EQ(hydroid_res_resources_value(resources, id(name), &v, nullptr), 1) << name;
    return v;
  }

  TempDir dir;
  CTable table;
  hydroid_res_resources* resources;
};

void expectPlaces(const hydroid_res_span& s, size_t utf16Start, size_t utf16End, size_t utf8Start,
                  size_t utf8End) {
  SCOPED_TRACE(tagOf(s));
  EXPECT_EQ(s.utf16_start, utf16Start);
  EXPECT_EQ(s.utf16_end, utf16End);
  EXPECT_EQ(s.utf8_start, utf8Start);
  EXPECT_EQ(s.utf8_end, utf8End);
}

// The tags of a text, and where they are in it in both units (#464): of characters of one, two,
// three and four bytes, the last of which are two units of UTF-16.
TEST(CApi, GivesTheTagsOfAStyledString) {
  const TextApp app(
      "<string name='s'>a\u00e9<b>\ud55c\uae00<i>\U0001f600</i></b> <u></u>"
      "<font color='#f00'>\U0001f468\u200d\U0001f469</font>.</string>"
      "<string name='empty'><b></b>x<i/></string>"
      "<string name='nothing'><b/></string>"
      "<string name='plain'>x</string>");
  hydroid_res_value v = app.value("@string/s");
  ASSERT_EQ(v.kind, HYDROID_RES_VALUE_STYLED_STRING);
  ASSERT_EQ(hydroid_res_value_span_count(&v), 4u);
  hydroid_res_span span = spanAt(v, 0);
  EXPECT_EQ(std::string(span.name, span.name_length), "b");
  EXPECT_EQ(span.attribute_count, 0u);
  expectPlaces(span, 2, 6, 3, 13);
  EXPECT_EQ(inside(v, span), "\ud55c\uae00\U0001f600");
  span = spanAt(v, 1);
  EXPECT_EQ(tagOf(span), "i");
  expectPlaces(span, 4, 6, 9, 13);
  EXPECT_EQ(inside(v, span), "\U0001f600");
  span = spanAt(v, 2);
  EXPECT_EQ(tagOf(span), "u");
  expectPlaces(span, 7, 7, 14, 14);
  span = spanAt(v, 3);
  EXPECT_EQ(std::string(span.name, span.name_length), "font");
  EXPECT_EQ(tagOf(span), "font;color=#f00");
  expectPlaces(span, 7, 12, 14, 25);
  EXPECT_EQ(inside(v, span), "\U0001f468\u200d\U0001f469");

  // Past the last, and of what has none.
  EXPECT_EQ(hydroid_res_value_span(&v, 4, &span), 0);
  EXPECT_EQ(span.tag, nullptr);
  EXPECT_EQ(span.utf16_end, 0u);
  EXPECT_EQ(hydroid_res_value_span(&v, SIZE_MAX, &span), 0);
  hydroid_res_span_attribute attribute{};
  EXPECT_EQ(hydroid_res_value_span_attribute(&v, 4, 0, &attribute), 0);
  v = app.value("@string/plain");
  EXPECT_EQ(hydroid_res_value_span_count(&v), 0u);
  EXPECT_EQ(hydroid_res_value_span(&v, 0, &span), 0);
  EXPECT_EQ(hydroid_res_value_span_attribute(&v, 0, 0, &attribute), 0);
  v = hydroid_res_value{};
  EXPECT_EQ(hydroid_res_value_span_count(&v), 0u);

  // At the start, where the C++ API has a lastChar of 0xffffffff, and at the end.
  v = app.value("@string/empty");
  ASSERT_EQ(hydroid_res_value_span_count(&v), 2u);
  expectPlaces(spanAt(v, 0), 0, 0, 0, 0);
  expectPlaces(spanAt(v, 1), 1, 1, 1, 1);
  v = app.value("@string/nothing");
  EXPECT_EQ(text(v), "");
  ASSERT_EQ(hydroid_res_value_span_count(&v), 1u);
  expectPlaces(spanAt(v, 0), 0, 0, 0, 0);
}

// As StringBlock.applyStyles reads them out of the tag.
TEST(CApi, GivesTheAttributesOfATag) {
  const TextApp app(
      "<string name='s'><font size='3' color='#f00' face=''>1</font><a href='x?a=1;b=2'>2</a>"
      "<a href='x;y' title='=z'>3</a><annotation k='x;y' l='z'>4</annotation>"
      "<a href='x;y'>5</a></string>");
  const hydroid_res_value v = app.value("@string/s");
  ASSERT_EQ(hydroid_res_value_span_count(&v), 5u);
  EXPECT_EQ(attributesOf(v, 0), "color=#f00|face=|size=3");
  EXPECT_EQ(attributesOf(v, 1), "href=x?a=1|b=2");
  EXPECT_EQ(attributesOf(v, 2), "href=x|title==z");
  EXPECT_EQ(attributesOf(v, 3), "k=x|y;l=z");
  EXPECT_EQ(attributesOf(v, 4), "href=x");
  EXPECT_EQ(tagOf(spanAt(v, 4)), "a;href=x;y");
}

// The text ends at its first NUL, or is another, and its tags are of what was written.
TEST(CApi, CutsATagOffAtTheEndOfTheText) {
  const TextApp app(
      "<string name='nul'>a<b>b\\u0000\U0001f600</b>c<i>d</i></string>"
      "<string name='large'><u>1</u><b>" +
      std::string(40000, 'x') + "</b><i>y</i></string>");
  hydroid_res_value v = app.value("@string/nul");
  EXPECT_GT(v.string_length, 2u);
  ASSERT_EQ(hydroid_res_value_span_count(&v), 2u);
  expectPlaces(spanAt(v, 0), 1, 2, 1, 2);
  expectPlaces(spanAt(v, 1), 2, 2, 2, 2);
  v = app.value("@string/large");
  EXPECT_EQ(text(v), "STRING_TOO_LARGE");
  ASSERT_EQ(hydroid_res_value_span_count(&v), 3u);
  expectPlaces(spanAt(v, 0), 0, 1, 0, 1);
  expectPlaces(spanAt(v, 1), 1, 16, 1, 16);
  expectPlaces(spanAt(v, 2), 16, 16, 16, 16);
}

// Whichever function gave the text, and after the array and the theme it was read from are gone.
TEST(CApi, GivesTheTagsOfATextFromAnywhere) {
  const TextApp app(
      "<attr name='a' format='string'/><string name='s'>1<b>2</b></string>"
      "<string name='alias'>@string/s</string>"
      "<style name='S'><item name='a'>1<b>2</b></item></style>"
      "<style name='R'><item name='a'>@string/s</item></style>"
      "<plurals name='p'><item quantity='other'>1<b>2</b></item></plurals>"
      "<string-array name='l'><item>1<b>2</b></item></string-array>");
  std::vector<std::pair<const char*, hydroid_res_value>> values(8);
  size_t next = 0;
  const auto to = [&](const char* what) {
    values[next].first = what;
    return &values[next++].second;
  };
  EXPECT_EQ(hydroid_res_resources_value(app.resources, app.id("@string/s"), to("value"), nullptr),
            1);
  EXPECT_EQ(hydroid_res_resources_value_for_density(app.resources, app.id("@string/s"), 480,
                                                    to("value_for_density"), nullptr),
            1);
  EXPECT_EQ(hydroid_res_resources_resolved_value(app.resources, app.id("@string/alias"), 0,
                                                 to("resolved_value"), nullptr, nullptr),
            1);
  EXPECT_EQ(hydroid_res_resources_quantity_text(app.resources, app.id("@plurals/p"), 5,
                                                to("quantity_text"), nullptr, nullptr),
            1);
  const uint32_t attr = app.id("@attr/a");
  for (const char* style : {"@style/S", "@style/R"}) {
    const CTheme theme(hydroid_res_theme_create(app.resources));
    ASSERT_EQ(hydroid_res_theme_apply_style(theme.theme, app.id(style), 1), 1);
    EXPECT_EQ(hydroid_res_theme_value(theme.theme, attr, 1, to(style), nullptr, nullptr), 1);
  }
  {
    const CTheme theme(hydroid_res_theme_create(app.resources));
    const CTypedArray array(hydroid_res_obtain_styled_attributes(theme.theme, nullptr, &attr, 1, 0,
                                                                 app.id("@style/S"), nullptr));
    ASSERT_NE(array.array, nullptr);
    EXPECT_EQ(hydroid_res_typed_array_value(array.array, 0, to("typed_array"), nullptr, nullptr),
              1);
    hydroid_res_typed_array* items = nullptr;
    ASSERT_EQ(hydroid_res_resources_obtain_typed_array(app.resources, app.id("@array/l"), &items,
                                                       nullptr),
              1);
    const CTypedArray owned(items);
    EXPECT_EQ(hydroid_res_typed_array_value(items, 0, to("array"), nullptr, nullptr), 1);
  }
  ASSERT_EQ(next, values.size());
  for (const auto& [what, v] : values) {
    SCOPED_TRACE(what);
    EXPECT_EQ(v.kind, HYDROID_RES_VALUE_STYLED_STRING);
    EXPECT_EQ(text(v), "12");
    ASSERT_EQ(hydroid_res_value_span_count(&v), 1u);
    EXPECT_EQ(tagOf(spanAt(v, 0)), "b");
    expectPlaces(spanAt(v, 0), 1, 2, 1, 2);
  }
}

// The XML an <aapt:attr> holds has the source of the file it is in, and says which part of it it
// is (#307), so that it is not taken for the drawable that names it. What it points to is the
// table's: it stays while the configuration changes, and after the resources go.
TEST(CApi, SaysWhichPartOfItsFileAnAaptAttrIs) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><drawable name='alias'>@drawable/$icon__1</drawable>"
            "<attr name='x'/></resources>");
  dir.write("drawable/icon.xml",
            "<v xmlns:aapt='http://schemas.android.com/aapt'><aapt:attr name='x'><a/></aapt:attr>"
            "<b><aapt:attr name='x'><c><aapt:attr name='x'><d/></aapt:attr></c></aapt:attr></b>"
            "</v>");
  CTable c;
  ASSERT_EQ(
      hydroid_res_table_add_package(c.table, dir.path().u8string().c_str(), "com.example", 0x7f), 1)
      << hydroid_res_table_error(c.table);
  std::vector<std::pair<hydroid_res_value, std::vector<uint32_t>>> values;
  {
    CResources r(c.table);
    const std::pair<const char*, std::vector<uint32_t>> expected[] = {
        {"@drawable/icon", {}},      {"@drawable/$icon__0", {0}},
        {"@drawable/$icon__1", {1}}, {"@drawable/$$icon__1__0", {1, 0}},
        {"@drawable/alias", {1}},
    };
    for (const auto& [name, part] : expected) {
      SCOPED_TRACE(name);
      hydroid_res_value v{};
      const uint32_t id = hydroid_res_table_find(c.table, name, "com.example");
      ASSERT_EQ(hydroid_res_resources_resolved_value(r.resources, id, 0, &v, nullptr, nullptr), 1);
      ASSERT_EQ(v.kind, HYDROID_RES_VALUE_FILE);
      EXPECT_EQ(inlined(v), part);
      EXPECT_EQ(v.inlined == nullptr, part.empty());
      values.emplace_back(v, part);
    }
    hydroid_res_config device{};
    device.orientation = 2;
    ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
  }
  for (const auto& [v, part] : values) {
    EXPECT_EQ(source(v), "drawable/icon.xml");
    EXPECT_EQ(inlined(v), part);
  }
}

TEST(CApi, GivesTheValueForAnotherDensity) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  const uint32_t icon = hydroid_res_table_find(c.table, "@drawable/icon", kTablePackage);
  hydroid_res_value v{};
  EXPECT_EQ(hydroid_res_resources_value_for_density(r.resources, icon, 240, &v, nullptr), 1);
  EXPECT_EQ(text(v), "res/drawable-hdpi-v4/icon.png");
  EXPECT_EQ(source(v), "drawable-hdpi/icon.png");
  EXPECT_EQ(hydroid_res_resources_value_for_density(r.resources, icon, 0, &v, nullptr), 1);
  EXPECT_EQ(text(v), "res/drawable/icon.png");
  EXPECT_EQ(source(v), "drawable/icon.png");
}

// What the C++ getValue gives, with a framework of the test's own for a name in android.
TEST(CApi, GivesTheValueAReferenceLeadsTo) {
  TempDir dir;
  dir.write("framework/values/v.xml",
            "<resources><color name='white'>#ffffffff</color>"
            "<public type='color' name='white'/></resources>");
  dir.write(
      "app/values/v.xml",
      "<resources><color name='a'>@color/b</color><color name='b'>@android:color/white</color>"
      "<style name='S'/><item type='string' name='bag'>@style/S</item></resources>");
  dir.write("app/values-hdpi/v.xml", "<resources><color name='a'>#123</color></resources>");
  CTable c;
  // A folder with no resources is not the framework's.
  EXPECT_EQ(hydroid_res_table_add_framework(c.table, dir.path().u8string().c_str()), 0);
  EXPECT_NE(std::string(hydroid_res_table_error(c.table)).find("no resources"), std::string::npos);
  ASSERT_EQ(hydroid_res_table_add_framework(c.table, (dir.path() / "framework").u8string().c_str()),
            1)
      << hydroid_res_table_error(c.table);
  ASSERT_EQ(hydroid_res_table_add_package(c.table, (dir.path() / "app").u8string().c_str(),
                                          "com.example", 0x7f),
            1)
      << hydroid_res_table_error(c.table);
  const auto idOf = [&](const char* name) {
    return hydroid_res_table_find(c.table, name, "com.example");
  };
  const uint32_t white = idOf("@android:color/white");
  EXPECT_EQ(white, 0x01010000u);
  CResources r(c.table);

  hydroid_res_value v{};
  uint32_t id = 0;
  uint32_t generation = 0xdead;
  EXPECT_EQ(
      hydroid_res_resources_resolved_value(r.resources, idOf("@color/a"), 0, &v, &id, &generation),
      1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(v.data, 0xffffffffu);
  EXPECT_EQ(id, white);
  EXPECT_EQ(generation, generationOf(r.resources));
  EXPECT_EQ(
      hydroid_res_resources_resolved_value(r.resources, idOf("@color/a"), 240, &v, &id, nullptr),
      1);
  EXPECT_EQ(v.data, 0xff112233u);
  EXPECT_EQ(id, idOf("@color/a"));
  EXPECT_EQ(hydroid_res_resources_resolved_value(r.resources, idOf("@string/bag"), 0, &v, nullptr,
                                                 nullptr),
            1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_REFERENCE);
  EXPECT_EQ(v.data, idOf("@style/S"));

  // A bag is none of its own, and neither is what is not there.
  for (const uint32_t none : {idOf("@style/S"), 0x7f7f0000u}) {
    v.kind = HYDROID_RES_VALUE_STRING;
    id = 1;
    EXPECT_EQ(hydroid_res_resources_resolved_value(r.resources, none, 0, &v, &id, nullptr), 0);
    EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
    EXPECT_EQ(id, 0u);
  }

  // The framework is loaded once, and says why where it is not.
  EXPECT_EQ(hydroid_res_table_add_framework(c.table, (dir.path() / "framework").u8string().c_str()),
            0);
  EXPECT_NE(std::string(hydroid_res_table_error(c.table)).find("already loaded"),
            std::string::npos);
}

TEST(CApi, SaysWhenThereIsNoValue) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  hydroid_res_value v;
  v.kind = HYDROID_RES_VALUE_STRING;
  v.data = 1;
  v.format = 1;
  v.string = "stale";
  v.string_length = 5;
  const uint32_t part = 0;
  v.inlined = &part;
  v.inlined_count = 1;
  uint32_t generation = 0xdead;
  EXPECT_EQ(hydroid_res_resources_value(r.resources, 0x7f7f0000, &v, &generation), 0);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
  EXPECT_EQ(v.data, 0u);
  EXPECT_EQ(v.format, 0);
  EXPECT_EQ(v.string, nullptr);
  EXPECT_EQ(v.string_length, 0u);
  EXPECT_EQ(v.inlined, nullptr);
  EXPECT_EQ(v.inlined_count, 0u);
  EXPECT_EQ(generation, generationOf(r.resources));
  EXPECT_EQ(hydroid_res_resources_value(r.resources, 0, &v, nullptr), 0);
}

// The user's languages are language tags, of which the table's is chosen; one that is not a tag
// changes nothing. The generation follows the configuration and the table.
TEST(CApi, TakesTheUsersLanguages) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  const uint32_t order = hydroid_res_table_find(c.table, "@string/config_order", kTablePackage);
  hydroid_res_value v{};
  ASSERT_EQ(hydroid_res_resources_value(r.resources, order, &v, nullptr), 1);
  EXPECT_EQ(text(v), "anydpi");  // values-anydpi/ comes before all (Resources.h)

  const hydroid_res_config device{};
  const char* locales[] = {"xx-YY", "ko-KR"};
  const uint32_t before = generationOf(r.resources);
  ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, locales, 2), 1);
  const uint32_t after = generationOf(r.resources);
  EXPECT_NE(after, before);
  ASSERT_EQ(hydroid_res_resources_value(r.resources, order, &v, nullptr), 1);
  EXPECT_EQ(text(v), "ko-rKR");
  const hydroid_res_config got = configurationOf(r.resources);
  EXPECT_EQ(std::string(got.lang, 4), std::string("ko\0\0", 4));
  EXPECT_EQ(std::string(got.region, 4), std::string("KR\0\0", 4));

  const char* bad[] = {"ko-KR", "not a tag"};
  EXPECT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, bad, 2), 0);
  EXPECT_EQ(generationOf(r.resources), after);
  ASSERT_EQ(hydroid_res_resources_value(r.resources, order, &v, nullptr), 1);
  EXPECT_EQ(text(v), "ko-rKR");

  EXPECT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
  ASSERT_EQ(hydroid_res_resources_value(r.resources, order, &v, nullptr), 1);
  EXPECT_EQ(text(v), "anydpi");

  // A package added after changes the generation.
  TempDir dir;
  dir.write("values/strings.xml", "<resources><string name=\"a\">x</string></resources>");
  const uint32_t beforeTable = generationOf(r.resources);
  ASSERT_EQ(
      hydroid_res_table_add_package(c.table, dir.path().u8string().c_str(), "com.other", 0x7e), 1);
  ASSERT_EQ(hydroid_res_resources_value(r.resources, order, &v, nullptr), 1);
  EXPECT_NE(generationOf(r.resources), beforeTable);
}

// Each field of the device goes through, and comes back as setConfiguration makes it.
TEST(CApi, KeepsEveryFieldOfTheDevice) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  hydroid_res_config device{};
  device.mcc = 310;
  device.mnc = 260;
  std::memcpy(device.lang, "sr", 2);
  std::memcpy(device.region, "RS", 2);
  std::memcpy(device.script, "Latn", 4);
  std::memcpy(device.variant, "1901", 4);
  device.grammatical_gender = 2;
  device.layout_dir = 2;
  device.smallest_width_dp = 600;
  device.width_dp = 960;
  device.height_dp = 600;
  device.screen_size = 3;
  device.screen_long = 2;
  device.screen_round = 1;
  device.wide_color_gamut = 2;
  device.hdr = 1;
  device.orientation = 2;
  device.ui_mode_type = 3;
  device.ui_mode_night = 2;
  device.density = 480;
  device.touchscreen = 3;
  device.keys_hidden = 3;
  device.keyboard = 2;
  device.nav_hidden = 2;
  device.navigation = 2;
  device.screen_width = 2400;
  device.screen_height = 1080;
  device.sdk_version = 36;
  device.minor_version = 1;
  ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
  hydroid_res_config got;
  std::memset(&got, 0x5a, sizeof got);
  ASSERT_EQ(hydroid_res_resources_configuration(r.resources, &got), 1);
  hydroid_res_config want = device;
  want.nav_hidden = 0;  // as Android tells its resources nothing of it
  expectSameConfig(got, want);

  // As the C++ API has it, by toC here.
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, kTablePackage, kAppPackageId));
  Resources resources(table);
  resources.setConfiguration(cfg(kEveryField));
  expectSameConfig(got, toC(resources.configuration()));
}

TEST(CApi, DestroysNothingOfNull) {
  hydroid_res_table_destroy(nullptr);
  hydroid_res_resources_destroy(nullptr);
  hydroid_res_theme_destroy(nullptr);
  hydroid_res_typed_array_destroy(nullptr);
  hydroid_res_color_state_list_destroy(nullptr);
  hydroid_res_font_family_destroy(nullptr);
  hydroid_res_locale_config_destroy(nullptr);
}

// An app of a theme, two styles and a value of each kind an attribute converts to.
struct ThemedApp {
  ThemedApp() {
    dir.write("values/v.xml",
              "<resources><attr name='a'/><attr name='b'/><attr name='c'/><attr name='d'/>"
              "<attr name='button'/><string name='s'>text</string><color name='red'>#f00</color>"
              "<style name='T'><item name='a'>?attr/b</item><item name='b'>@color/red</item>"
              "<item name='button'>@style/Button</item></style>"
              "<style name='Button'><item name='c'>5dp</item><item name='d'>@null</item></style>"
              "<style name='More'><item name='b'>@string/s</item><item name='d'>1</item></style>"
              "</resources>");
    dir.write("values-land/v.xml",
              "<resources><style name='Land'><item name='c'>7</item></style></resources>");
    EXPECT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(),
                                            "com.example", 0x7f),
              1)
        << hydroid_res_table_error(table.table);
  }
  uint32_t id(const char* name) const {
    const uint32_t found = hydroid_res_table_find(table.table, name, "com.example");
    EXPECT_NE(found, 0u) << name;
    return found;
  }
  TempDir dir;
  CTable table;
};

TEST(CApi, GivesWhatAThemeGives) {
  const ThemedApp app;
  CResources r(app.table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  ASSERT_NE(t.theme, nullptr);
  hydroid_res_value v{};
  uint32_t id = 1;
  uint32_t generation = 0xdead;
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/a"), 1, &v, &id, nullptr), 0);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
  EXPECT_EQ(id, 0u);
  EXPECT_EQ(hydroid_res_theme_apply_style(t.theme, app.id("@style/T"), 0), 1);
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/a"), 1, &v, &id, &generation), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(v.data, 0xffff0000u);
  EXPECT_EQ(id, app.id("@color/red"));
  EXPECT_EQ(generation, generationOf(r.resources));

  CTheme copy(hydroid_res_theme_copy(t.theme));
  ASSERT_NE(copy.theme, nullptr);
  EXPECT_EQ(hydroid_res_theme_apply_style(copy.theme, app.id("@style/More"), 1), 1);
  EXPECT_EQ(hydroid_res_theme_value(copy.theme, app.id("@attr/a"), 1, &v, nullptr, nullptr), 1);
  EXPECT_EQ(text(v), "text");
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/a"), 1, &v, nullptr, nullptr), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(hydroid_res_theme_value(copy.theme, app.id("@attr/d"), 1, &v, &id, nullptr), 1);
  EXPECT_EQ(v.data, 1u);
  EXPECT_EQ(id, 0u);

  // One the device has no value of yet.
  EXPECT_EQ(hydroid_res_theme_apply_style(t.theme, app.id("@style/Land"), 0), 0);
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/c"), 1, &v, nullptr, nullptr), 0);
  hydroid_res_config device{};
  device.orientation = 2;
  ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/c"), 1, &v, nullptr, nullptr), 1);
  EXPECT_EQ(v.data, 7u);
  EXPECT_EQ(hydroid_res_theme_clear(t.theme), 1);
  EXPECT_EQ(hydroid_res_theme_value(t.theme, app.id("@attr/a"), 1, &v, nullptr, nullptr), 0);
}

TEST(CApi, KeepsTheReferenceAThemeGives) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><attr name='a'/><attr name='b'/><attr name='gone'/><attr name='text'/>"
            "<string name='s'>text</string><string name='alias'>@string/s</string>"
            "<style name='T'><item name='a'>?attr/b</item><item name='b'>@string/alias</item>"
            "<item name='gone'>@string/land</item><item name='text'>own</item></style>"
            "</resources>");
  dir.write("values-land/v.xml", "<resources><string name='land'>l</string></resources>");
  CTable table;
  ASSERT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(), "com.example",
                                          0x7f),
            1)
      << hydroid_res_table_error(table.table);
  const auto idOf = [&](const char* name) {
    return hydroid_res_table_find(table.table, name, "com.example");
  };
  CResources r(table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  ASSERT_EQ(hydroid_res_theme_apply_style(t.theme, idOf("@style/T"), 0), 1);

  // ?attr/b is followed either way.
  hydroid_res_value v{};
  uint32_t id = 1;
  uint32_t generation = 0xdead;
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/a"), 0, &v, &id, &generation), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_REFERENCE);
  EXPECT_EQ(v.data, idOf("@string/alias"));
  EXPECT_EQ(id, 0u);
  EXPECT_EQ(generation, generationOf(r.resources));
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/a"), 1, &v, &id, nullptr), 1);
  EXPECT_EQ(text(v), "text");
  EXPECT_EQ(id, idOf("@string/s"));
  // Any number but 0 follows.
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/a"), -1, &v, nullptr, nullptr), 1);
  EXPECT_EQ(text(v), "text");

  // What leads to nothing is there as it is.
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/gone"), 0, &v, nullptr, nullptr), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_REFERENCE);
  EXPECT_EQ(v.data, idOf("@string/land"));
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/gone"), 1, &v, &id, nullptr), 0);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);

  id = 1;
  EXPECT_EQ(hydroid_res_theme_value(t.theme, idOf("@attr/text"), 0, &v, &id, nullptr), 1);
  EXPECT_EQ(text(v), "own");
  EXPECT_EQ(id, 0u);
  id = 1;
  EXPECT_EQ(hydroid_res_theme_value(t.theme, 0x7f01ffff, 0, &v, &id, nullptr), 0);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
  EXPECT_EQ(id, 0u);
}

TEST(CApi, GivesTheAttributesOfAStyleable) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><attr name='a'/><attr name='b'/><attr name='c'/><color name='red'>#f00"
            "</color><style name='S'><item name='a'>1</item><item name='c'>3</item></style>"
            "<array name='list'><item>1</item></array>"
            "<declare-styleable name='View'><attr name='c'/><attr name='a'/><attr name='b'/>"
            "</declare-styleable><declare-styleable name='Empty'/>"
            "<item type='styleable' name='alias'>@color/red</item></resources>");
  dir.write("values-land/v.xml",
            "<resources><declare-styleable name='Land'><attr name='b'/></declare-styleable>"
            "<item type='styleable' name='View'>@null</item></resources>");
  CTable table;
  ASSERT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(), "com.example",
                                          0x7f),
            1)
      << hydroid_res_table_error(table.table);
  const auto idOf = [&](const char* name) {
    const uint32_t found = hydroid_res_table_find(table.table, name, "com.example");
    EXPECT_NE(found, 0u) << name;
    return found;
  };

  // Its other value, of values-land/, is no list.
  const uint32_t* attrs = nullptr;
  size_t count = 5;
  ASSERT_EQ(hydroid_res_table_styleable(table.table, idOf("@styleable/View"), &attrs, &count), 1);
  EXPECT_EQ(std::vector<uint32_t>(attrs, attrs + count),
            (std::vector<uint32_t>{idOf("@attr/c"), idOf("@attr/a"), idOf("@attr/b")}));

  // It goes on to the attributes of a view as it is.
  CResources r(table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  const CTypedArray a(hydroid_res_obtain_styled_attributes(t.theme, nullptr, attrs, count, 0,
                                                           idOf("@style/S"), nullptr));
  ASSERT_NE(a.array, nullptr);
  ASSERT_EQ(hydroid_res_typed_array_length(a.array), 3u);
  int32_t i = 0;
  EXPECT_EQ(hydroid_res_typed_array_int(a.array, 0, &i), 1);
  EXPECT_EQ(i, 3);
  EXPECT_EQ(hydroid_res_typed_array_int(a.array, 1, &i), 1);
  EXPECT_EQ(i, 1);
  EXPECT_EQ(hydroid_res_typed_array_int(a.array, 2, &i), 0);

  // One of a folder of another configuration, which the device need not match.
  ASSERT_EQ(hydroid_res_table_styleable(table.table, idOf("@styleable/Land"), &attrs, &count), 1);
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(attrs[0], idOf("@attr/b"));

  count = 5;
  EXPECT_EQ(hydroid_res_table_styleable(table.table, idOf("@styleable/Empty"), &attrs, &count), 1);
  EXPECT_EQ(count, 0u);
  const CTypedArray empty(
      hydroid_res_obtain_styled_attributes(t.theme, nullptr, attrs, count, 0, 0, nullptr));
  ASSERT_NE(empty.array, nullptr);
  EXPECT_EQ(hydroid_res_typed_array_length(empty.array), 0u);

  // Other resources, a styleable that is a reference, and ids the table does not have.
  const uint32_t view = idOf("@styleable/View");
  for (const uint32_t id : {idOf("@attr/a"), idOf("@array/list"), idOf("@style/S"),
                            idOf("@color/red"), idOf("@styleable/alias"), 0u, view + 0x100,
                            view + 0x100000, view - 0x01000000, 0xffffffffu}) {
    SCOPED_TRACE(id);
    attrs = &view;
    count = 5;
    EXPECT_EQ(hydroid_res_table_styleable(table.table, id, &attrs, &count), 0);
    EXPECT_EQ(attrs, nullptr);
    EXPECT_EQ(count, 0u);
  }
}

TEST(CApi, GivesTheStyleablesOfEachPackage) {
  TempDir app;
  app.write("values/v.xml",
            "<resources><attr name='a'/><declare-styleable name='View'><attr name='a'/>"
            "</declare-styleable></resources>");
  TempDir library;
  library.write("values/v.xml",
                "<resources><attr name='x'/><attr name='y'/><declare-styleable name='View'>"
                "<attr name='y'/><attr name='x'/></declare-styleable></resources>");
  CTable table;
  ASSERT_EQ(hydroid_res_table_add_package(table.table, library.path().u8string().c_str(),
                                          "com.example.library", 0x30),
            1)
      << hydroid_res_table_error(table.table);
  ASSERT_EQ(hydroid_res_table_add_package(table.table, app.path().u8string().c_str(), "com.example",
                                          0x7f),
            1)
      << hydroid_res_table_error(table.table);
  const auto attrsOf = [&](const char* package) {
    const uint32_t id = hydroid_res_table_find(table.table, "@styleable/View", package);
    const uint32_t* attrs = nullptr;
    size_t count = 0;
    EXPECT_EQ(hydroid_res_table_styleable(table.table, id, &attrs, &count), 1) << package;
    return std::vector<uint32_t>(attrs, attrs + count);
  };
  const auto idOf = [&](const char* name) {
    return hydroid_res_table_find(table.table, name, nullptr);
  };
  EXPECT_EQ(attrsOf("com.example.library"),
            (std::vector<uint32_t>{idOf("com.example.library:attr/y"),
                                   idOf("com.example.library:attr/x")}));
  EXPECT_EQ(attrsOf("com.example"), std::vector<uint32_t>{idOf("com.example:attr/a")});
}

TEST(CApi, GivesTheAttributesOfAView) {
  const ThemedApp app;
  CResources r(app.table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  ASSERT_EQ(hydroid_res_theme_apply_style(t.theme, app.id("@style/T"), 0), 1);
  const std::vector<uint32_t> attrs = {app.id("@attr/a"), app.id("@attr/b"), app.id("@attr/c"),
                                       app.id("@attr/d")};
  std::string written = "-12";
  hydroid_res_attribute attribute{};
  attribute.attr = app.id("@attr/b");
  attribute.value.kind = HYDROID_RES_VALUE_STRING;
  attribute.value.string = written.c_str();
  attribute.value.string_length = written.size();
  hydroid_res_attribute_set set{};
  set.attributes = &attribute;
  set.count = 1;
  set.style.kind = HYDROID_RES_VALUE_REFERENCE;
  set.style.data = app.id("@style/More");
  set.source = app.id("@string/s");
  uint32_t generation = 0xdead;
  const CTypedArray a(hydroid_res_obtain_styled_attributes(
      t.theme, &set, attrs.data(), attrs.size(), app.id("@attr/button"), 0, &generation));
  ASSERT_NE(a.array, nullptr);
  EXPECT_EQ(generation, generationOf(r.resources));
  written = "gone";
  ASSERT_EQ(hydroid_res_typed_array_length(a.array), 4u);
  EXPECT_EQ(hydroid_res_typed_array_index_count(a.array), 4u);
  EXPECT_EQ(hydroid_res_typed_array_index(a.array, 3), 3u);

  hydroid_res_value v{};
  uint32_t id = 1;
  uint32_t source = 1;
  EXPECT_EQ(hydroid_res_typed_array_value(a.array, 0, &v, &id, &source), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(id, app.id("@color/red"));
  EXPECT_EQ(source, 0u);
  uint32_t color = 0;
  EXPECT_EQ(hydroid_res_typed_array_color(a.array, 0, &color), 1);
  EXPECT_EQ(color, 0xffff0000u);

  EXPECT_EQ(hydroid_res_typed_array_value(a.array, 1, &v, &id, &source), 1);
  EXPECT_EQ(text(v), "-12");
  EXPECT_EQ(id, 0u);
  EXPECT_EQ(source, app.id("@string/s"));
  int32_t i = 5;
  float f = 5;
  EXPECT_EQ(hydroid_res_typed_array_integer(a.array, 1, &i), 0);
  EXPECT_EQ(i, 5);
  EXPECT_EQ(hydroid_res_typed_array_int(a.array, 1, &i), 1);
  EXPECT_EQ(i, -12);
  EXPECT_EQ(hydroid_res_typed_array_float(a.array, 1, &f), 1);
  EXPECT_EQ(f, -12.0f);

  const hydroid_res_display_metrics m = {1.5f, 1.5f, 240};
  EXPECT_EQ(hydroid_res_typed_array_dimension(a.array, 2, &m, &f), 1);
  EXPECT_EQ(f, 7.5f);
  EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_offset(a.array, 2, &m, &i), 1);
  EXPECT_EQ(i, 7);
  EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_size(a.array, 2, &m, &i), 1);
  EXPECT_EQ(i, 8);
  i = 0;
  EXPECT_EQ(hydroid_res_typed_array_layout_dimension(a.array, 2, &m, &i), 1);
  EXPECT_EQ(i, 8);
  EXPECT_EQ(hydroid_res_typed_array_fraction(a.array, 2, 1, 1, &f), 0);
  EXPECT_EQ(hydroid_res_typed_array_value(a.array, 2, &v, &id, &source), 1);
  EXPECT_EQ(source, app.id("@style/Button"));

  int b = 5;
  EXPECT_EQ(hydroid_res_typed_array_bool(a.array, 3, &b), 1);
  EXPECT_EQ(b, 1);

  // No element: attr/d is @null in the def style.
  const CTypedArray none(hydroid_res_obtain_styled_attributes(
      t.theme, nullptr, attrs.data(), attrs.size(), 0, app.id("@style/Button"), nullptr));
  ASSERT_NE(none.array, nullptr);
  EXPECT_EQ(hydroid_res_typed_array_index_count(none.array), 3u);
  EXPECT_EQ(hydroid_res_typed_array_value(none.array, 3, &v, &id, &source), 0);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
  EXPECT_EQ(source, app.id("@style/Button"));
  EXPECT_EQ(hydroid_res_typed_array_bool(none.array, 3, &b), 0);

  // What no XML file can have, and no attribute at all.
  attribute.value.kind = HYDROID_RES_VALUE_STYLE;
  EXPECT_EQ(hydroid_res_obtain_styled_attributes(t.theme, &set, attrs.data(), attrs.size(), 0, 0,
                                                 nullptr),
            nullptr);
  attribute.value.kind = HYDROID_RES_VALUE_REFERENCE;
  EXPECT_EQ(hydroid_res_obtain_styled_attributes(t.theme, &set, attrs.data(), attrs.size(), 0, 0,
                                                 nullptr),
            nullptr);
  const CTypedArray empty(
      hydroid_res_obtain_styled_attributes(t.theme, nullptr, nullptr, 0, 0, 0, nullptr));
  ASSERT_NE(empty.array, nullptr);
  EXPECT_EQ(hydroid_res_typed_array_length(empty.array), 0u);
}

// The value of a text with a NUL is all of it, of the table or of the array, and what is read of it
// ends before the first one (#399).
TEST(CApi, ReadsATextUpToItsFirstNul) {
  TempDir dir;
  dir.write(
      "values/v.xml",
      "<resources><attr name='bool'/><attr name='int'/><attr name='empty'/>"
      "<style name='S'><item name='bool'>true\\u0000x</item><item name='int'>12\\u0000x</item>"
      "<item name='empty'>\\u0000x</item></style></resources>");
  dir.write("layout/v.xml",
            "<View xmlns:app='http://schemas.android.com/apk/res-auto' app:bool='true\\u0000x'"
            " app:int='12\\u0000x' app:empty='\\u0000x'/>");
  CTable table;
  ASSERT_EQ(hydroid_res_table_add_package(table.table, dir.path().u8string().c_str(), "com.example",
                                          0x7f),
            1)
      << hydroid_res_table_error(table.table);
  const auto idOf = [&](const char* name) {
    return hydroid_res_table_find(table.table, name, "com.example");
  };
  const CResources r(table.table);
  const CTheme t(hydroid_res_theme_create(r.resources));
  const std::vector<uint32_t> attrs = {idOf("@attr/bool"), idOf("@attr/int"), idOf("@attr/empty")};
  hydroid_res_xml_node root{};
  ASSERT_EQ(hydroid_res_resources_xml(r.resources, idOf("@layout/v"), 0, &root, nullptr, nullptr),
            1);
  const CTypedArray styled(hydroid_res_obtain_styled_attributes(
      t.theme, nullptr, attrs.data(), attrs.size(), 0, idOf("@style/S"), nullptr));
  const CTypedArray written(hydroid_res_obtain_styled_attributes_of_xml(
      t.theme, root, 0, attrs.data(), attrs.size(), 0, 0, nullptr));
  for (const hydroid_res_typed_array* array : {styled.array, written.array}) {
    ASSERT_NE(array, nullptr);
    int b = 5;
    int32_t i = 5;
    float f = 5;
    EXPECT_EQ(hydroid_res_typed_array_bool(array, 0, &b), 1);
    EXPECT_EQ(b, 1);
    EXPECT_EQ(hydroid_res_typed_array_int(array, 1, &i), 1);
    EXPECT_EQ(i, 12);
    EXPECT_EQ(hydroid_res_typed_array_float(array, 1, &f), 1);
    EXPECT_EQ(f, 12.0f);
    EXPECT_EQ(hydroid_res_typed_array_bool(array, 2, &b), 0);
    EXPECT_EQ(hydroid_res_typed_array_int(array, 2, &i), 0);
    hydroid_res_value v{};
    ASSERT_EQ(hydroid_res_typed_array_value(array, 1, &v, nullptr, nullptr), 1);
    EXPECT_EQ(text(v), "12" + std::string(2, '\0'));
    EXPECT_STREQ(v.string, "12");
  }
}

TEST(CApi, TakesNoKindThatIsNone) {
  const ThemedApp app;
  CResources r(app.table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  hydroid_res_attribute attribute{};
  attribute.attr = app.id("@attr/b");
  hydroid_res_attribute_set set{};
  set.attributes = &attribute;
  set.count = 1;
  const auto obtain = [&] {
    return hydroid_res_obtain_styled_attributes(t.theme, &set, &attribute.attr, 1, 0, 0, nullptr);
  };
  {
    const CTypedArray a(obtain());
    ASSERT_NE(a.array, nullptr);
  }
  // As C may set it, which C++ may not by a cast.
  for (const uint32_t number : {19u, 32u, 0x7f7f7f7fu, 0xffffffffu}) {
    SCOPED_TRACE(number);
    static_assert(sizeof number == sizeof attribute.value.kind);
    std::memcpy(&attribute.value.kind, &number, sizeof number);
    EXPECT_EQ(CTypedArray(obtain()).array, nullptr);
    attribute.value.kind = HYDROID_RES_VALUE_NULL;
    std::memcpy(&set.style.kind, &number, sizeof number);
    EXPECT_EQ(CTypedArray(obtain()).array, nullptr);
    set.style.kind = HYDROID_RES_VALUE_NULL;
  }
}

TEST(CApi, TakesAFormatThatIsNoneForTheUsualOne) {
  const ThemedApp app;
  CResources r(app.table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  struct Case {
    hydroid_res_value_kind kind;
    uint8_t given;
    uint8_t format;
  };
  for (const Case& c :
       {Case{HYDROID_RES_VALUE_INT, 0, 16}, Case{HYDROID_RES_VALUE_INT, 15, 16},
        Case{HYDROID_RES_VALUE_INT, 16, 16}, Case{HYDROID_RES_VALUE_INT, 17, 17},
        Case{HYDROID_RES_VALUE_INT, 18, 16}, Case{HYDROID_RES_VALUE_INT, 28, 16},
        Case{HYDROID_RES_VALUE_COLOR, 0, 28}, Case{HYDROID_RES_VALUE_COLOR, 27, 28},
        Case{HYDROID_RES_VALUE_COLOR, 28, 28}, Case{HYDROID_RES_VALUE_COLOR, 29, 29},
        Case{HYDROID_RES_VALUE_COLOR, 31, 31}, Case{HYDROID_RES_VALUE_COLOR, 32, 28},
        Case{HYDROID_RES_VALUE_COLOR, 255, 28}}) {
    SCOPED_TRACE(testing::Message() << c.kind << " " << int{c.given});
    hydroid_res_attribute attribute{};
    attribute.attr = app.id("@attr/b");
    attribute.value.kind = c.kind;
    attribute.value.data = 0xff123456;
    attribute.value.format = c.given;
    hydroid_res_attribute_set set{};
    set.attributes = &attribute;
    set.count = 1;
    const CTypedArray a(
        hydroid_res_obtain_styled_attributes(t.theme, &set, &attribute.attr, 1, 0, 0, nullptr));
    ASSERT_NE(a.array, nullptr);
    hydroid_res_value v{};
    EXPECT_EQ(hydroid_res_typed_array_value(a.array, 0, &v, nullptr, nullptr), 1);
    EXPECT_EQ(v.kind, c.kind);
    EXPECT_EQ(v.data, 0xff123456u);
    EXPECT_EQ(v.format, c.format);
  }
}

TEST(CApi, HasNoValuePastTheEndOfAnArray) {
  const ThemedApp app;
  CResources r(app.table.table);
  CTheme t(hydroid_res_theme_create(r.resources));
  const uint32_t attr = app.id("@attr/b");
  // Of a theme with no style, so with no value; with one; and of no attribute.
  const CTypedArray none(
      hydroid_res_obtain_styled_attributes(t.theme, nullptr, &attr, 1, 0, 0, nullptr));
  ASSERT_EQ(hydroid_res_theme_apply_style(t.theme, app.id("@style/T"), 0), 1);
  const CTypedArray one(
      hydroid_res_obtain_styled_attributes(t.theme, nullptr, &attr, 1, 0, 0, nullptr));
  const CTypedArray empty(
      hydroid_res_obtain_styled_attributes(t.theme, nullptr, nullptr, 0, 0, 0, nullptr));
  ASSERT_NE(none.array, nullptr);
  ASSERT_NE(one.array, nullptr);
  ASSERT_NE(empty.array, nullptr);

  EXPECT_EQ(hydroid_res_typed_array_index_count(none.array), 0u);
  EXPECT_EQ(hydroid_res_typed_array_index(none.array, 0), 1u);
  EXPECT_EQ(hydroid_res_typed_array_index(one.array, 0), 0u);
  EXPECT_EQ(hydroid_res_typed_array_index(one.array, 1), 1u);
  EXPECT_EQ(hydroid_res_typed_array_index(one.array, SIZE_MAX), 1u);
  EXPECT_EQ(hydroid_res_typed_array_index(empty.array, 0), 0u);

  const hydroid_res_display_metrics m = {1, 1, 160};
  for (const auto& [array, index] :
       {std::pair<const hydroid_res_typed_array*, size_t>{one.array, 1},
        {one.array, SIZE_MAX},
        {empty.array, 0}}) {
    SCOPED_TRACE(index);
    hydroid_res_value v{};
    v.kind = HYDROID_RES_VALUE_INT;
    v.data = 5;
    uint32_t id = 5;
    uint32_t source = 5;
    EXPECT_EQ(hydroid_res_typed_array_value(array, index, &v, &id, &source), 0);
    EXPECT_EQ(v.kind, HYDROID_RES_VALUE_NULL);
    EXPECT_EQ(v.data, 0u);
    EXPECT_EQ(id, 0u);
    EXPECT_EQ(source, 0u);
    EXPECT_EQ(hydroid_res_typed_array_value(array, index, &v, nullptr, nullptr), 0);

    int32_t i = 5;
    EXPECT_EQ(hydroid_res_typed_array_int(array, index, &i), 0);
    EXPECT_EQ(hydroid_res_typed_array_integer(array, index, &i), 0);
    EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_offset(array, index, &m, &i), 0);
    EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_size(array, index, &m, &i), 0);
    EXPECT_EQ(hydroid_res_typed_array_layout_dimension(array, index, &m, &i), 0);
    EXPECT_EQ(i, 5);
    int b = 5;
    EXPECT_EQ(hydroid_res_typed_array_bool(array, index, &b), 0);
    EXPECT_EQ(b, 5);
    float f = 5;
    EXPECT_EQ(hydroid_res_typed_array_float(array, index, &f), 0);
    EXPECT_EQ(hydroid_res_typed_array_dimension(array, index, &m, &f), 0);
    EXPECT_EQ(hydroid_res_typed_array_fraction(array, index, 1, 1, &f), 0);
    EXPECT_EQ(f, 5.0f);
    uint32_t color = 5;
    EXPECT_EQ(hydroid_res_typed_array_color(array, index, &color), 0);
    EXPECT_EQ(color, 5u);
  }
}

// The items of each array of the golden table/res, whose values as they are written aapt2 gives in
// golden/aapt2/table.txt.
TEST(CApi, GivesTheItemsOfAnArray) {
  CTable c;
  addTable(c.table);
  CResources r(c.table);
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(HYDROID_TABLE_RES_DIR, kTablePackage, kAppPackageId));
  const Resources resources(table);
  const Package& package = *table.package(kTablePackage);
  hydroid_res_typed_array* out = nullptr;
  for (const auto& [name, size] : {std::pair<const char*, size_t>{"empty_array", 0},
                                   {"formatted", 3},
                                   {"integers", 4},
                                   {"mixed", 9},
                                   {"strings", 4}}) {
    SCOPED_TRACE(name);
    const ResId id = table.find(kTablePackage, ResType::Array, name).value_or(0);
    const std::optional<TypedArray> want = obtainTypedArray(resources, id);
    ASSERT_TRUE(want);
    uint32_t generation = 0xdead;
    ASSERT_EQ(hydroid_res_resources_obtain_typed_array(r.resources, id, &out, &generation), 1);
    const CTypedArray got(out);
    ASSERT_NE(got.array, nullptr);
    EXPECT_EQ(generation, generationOf(r.resources));
    ASSERT_EQ(hydroid_res_typed_array_length(got.array), size);
    ASSERT_EQ(want->size(), size);
    // As in Android, whatever the items are.
    EXPECT_EQ(hydroid_res_typed_array_index_count(got.array), 0u);
    EXPECT_EQ(hydroid_res_typed_array_index(got.array, 0), size);
    for (size_t i = 0; i < size; i++) {
      hydroid_res_value v{};
      uint32_t of = 5;
      uint32_t source = 5;
      const TypedArray::Item& item = (*want)[i];
      EXPECT_EQ(hydroid_res_typed_array_value(got.array, i, &v, &of, &source),
                want->hasValueOrEmpty(i) ? 1 : 0);
      expectSameValue(package, item.value.value, v, std::to_string(i));
      EXPECT_EQ(of, item.value.id);
      EXPECT_EQ(source, 0u);
    }
  }

  const uint32_t mixed = hydroid_res_table_find(c.table, "@array/mixed", kTablePackage);
  ASSERT_EQ(hydroid_res_resources_obtain_typed_array(r.resources, mixed, &out, nullptr), 1);
  const CTypedArray items(out);
  hydroid_res_value v{};
  uint32_t of = 0;
  EXPECT_EQ(hydroid_res_typed_array_value(items.array, 0, &v, &of, nullptr), 1);
  EXPECT_EQ(v.kind, HYDROID_RES_VALUE_COLOR);
  EXPECT_EQ(of, hydroid_res_table_find(c.table, "@color/rgb4", kTablePackage));
  EXPECT_EQ(hydroid_res_typed_array_value(items.array, 2, &v, &of, nullptr), 1);
  EXPECT_EQ(text(v), "hello");
  EXPECT_EQ(of, 0u);
  const hydroid_res_display_metrics m = {2, 2, 320};
  int32_t pixels = 0;
  EXPECT_EQ(hydroid_res_typed_array_dimension_pixel_size(items.array, 4, &m, &pixels), 1);
  EXPECT_EQ(pixels, 32);
  EXPECT_EQ(hydroid_res_typed_array_value(items.array, 6, &v, nullptr, nullptr), 0);

  // What is no array, and no resource.
  for (const char* name : {"@string/app_name", "@plurals/things", "@style/Base", "@array/none"}) {
    SCOPED_TRACE(name);
    const uint32_t id = hydroid_res_table_find(c.table, name, kTablePackage);
    uint32_t generation = 0xdead;
    hydroid_res_typed_array* none = items.array;
    EXPECT_EQ(hydroid_res_resources_obtain_typed_array(r.resources, id, &none, &generation), 0);
    EXPECT_EQ(none, nullptr);
    EXPECT_EQ(generation, generationOf(r.resources));
  }
}

// An array of which one item leads to nothing is 0, as what is no array. Its value tells the two
// apart, as hydroid_res.h says.
TEST(CApi, TellsABrokenArrayFromNone) {
  TempDir dir;
  dir.write("values/v.xml",
            "<resources><attr name='a'/><string name='mid'>@string/land</string>"
            "<style name='S'><item name='a'>1</item></style>"
            "<plurals name='p'><item quantity='other'>1</item></plurals>"
            "<array name='list'><item>1</item></array>"
            "<item type='array' name='alias'>@array/list</item>"
            "<array name='broken'><item>1</item><item>@string/land</item></array>"
            "<array name='far'><item>@string/mid</item></array></resources>");
  dir.write("values-land/v.xml",
            "<resources><string name='land'>here</string>"
            "<array name='land'><item>1</item></array></resources>");
  CTable c;
  ASSERT_EQ(
      hydroid_res_table_add_package(c.table, dir.path().u8string().c_str(), "com.example", 0x7f), 1)
      << hydroid_res_table_error(c.table);
  CResources r(c.table);
  const auto idOf = [&](const char* name) {
    const uint32_t found = hydroid_res_table_find(c.table, name, "com.example");
    EXPECT_NE(found, 0u) << name;
    return found;
  };
  const auto obtained = [&](const char* name) {
    hydroid_res_typed_array* array = nullptr;
    const int result =
        hydroid_res_resources_obtain_typed_array(r.resources, idOf(name), &array, nullptr);
    EXPECT_EQ(array != nullptr, result == 1) << name;
    hydroid_res_typed_array_destroy(array);
    return result;
  };
  const auto isThere = [&](const char* name) {
    hydroid_res_value v{};
    return hydroid_res_resources_value(r.resources, idOf(name), &v, nullptr) == 1 &&
           v.kind == HYDROID_RES_VALUE_ARRAY;
  };
  EXPECT_EQ(obtained("@array/list"), 1);
  EXPECT_TRUE(isThere("@array/list"));
  for (const char* broken : {"@array/broken", "@array/far"}) {
    EXPECT_EQ(obtained(broken), 0) << broken;
    EXPECT_TRUE(isThere(broken)) << broken;
  }
  for (const char* none :
       {"@array/land", "@array/alias", "@style/S", "@plurals/p", "@attr/a", "@string/mid"}) {
    EXPECT_EQ(obtained(none), 0) << none;
    EXPECT_FALSE(isThere(none)) << none;
  }

  hydroid_res_config device{};
  device.orientation = 2;  // land
  ASSERT_EQ(hydroid_res_resources_set_configuration(r.resources, &device, nullptr, 0), 1);
  for (const char* whole : {"@array/broken", "@array/far", "@array/land"}) {
    EXPECT_EQ(obtained(whole), 1) << whole;
  }
}

// All that may be done with an array whose table has changed or gone.
TEST(CApi, DestroysAnArrayAfterItsTable) {
  auto app = std::make_unique<ThemedApp>();
  auto r = std::make_unique<CResources>(app->table.table);
  auto t = std::make_unique<CTheme>(hydroid_res_theme_create(r->resources));
  ASSERT_EQ(hydroid_res_theme_apply_style(t->theme, app->id("@style/More"), 0), 1);
  const uint32_t attr = app->id("@attr/b");
  const auto obtain = [&] {
    return hydroid_res_obtain_styled_attributes(t->theme, nullptr, &attr, 1, 0, 0, nullptr);
  };
  hydroid_res_typed_array* changed = obtain();
  ASSERT_NE(changed, nullptr);
  ASSERT_EQ(hydroid_res_table_add_package(app->table.table, app->dir.path().u8string().c_str(),
                                          "com.example.more", 0x02),
            1)
      << hydroid_res_table_error(app->table.table);
  hydroid_res_typed_array_destroy(changed);

  // One made after the change has the values.
  hydroid_res_typed_array* gone = obtain();
  ASSERT_NE(gone, nullptr);
  hydroid_res_value v{};
  EXPECT_EQ(hydroid_res_typed_array_value(gone, 0, &v, nullptr, nullptr), 1);
  EXPECT_EQ(text(v), "text");
  t.reset();
  r.reset();
  app.reset();
  hydroid_res_typed_array_destroy(gone);
}

// The attributes of the package android that the colors and the fonts take, and an app that has
// some of each.
struct TreeApp {
  TreeApp() : resources(nullptr) {
    framework.write("values/attrs.xml",
                    "<resources><attr name='color' format='color'/>"
                    "<attr name='alpha' format='float'/><attr name='lStar' format='float'/>"
                    "<attr name='state_pressed' format='boolean'/>"
                    "<attr name='font' format='reference'/><attr name='angle' format='float'/>"
                    "<attr name='fontWeight' format='integer'/>"
                    "<attr name='fontVariationSettings' format='string'/>"
                    "<attr name='fontProviderAuthority' format='string'/>"
                    "<attr name='fontProviderPackage' format='string'/>"
                    "<attr name='fontProviderQuery' format='string'/>"
                    "<public type='attr' name='color' id='0x010101a5'/>"
                    "<public type='attr' name='alpha' id='0x0101031f'/>"
                    "<public type='attr' name='lStar' id='0x01010647'/>"
                    "<public type='attr' name='state_pressed' id='0x010100a7'/>"
                    "<public type='attr' name='angle' id='0x010101a0'/>"
                    "<public type='attr' name='font' id='0x01010532'/>"
                    "<public type='attr' name='fontWeight' id='0x01010533'/>"
                    "<public type='attr' name='fontVariationSettings' id='0x01010570'/>"
                    "<public type='attr' name='fontProviderAuthority' id='0x01010550'/>"
                    "<public type='attr' name='fontProviderQuery' id='0x01010551'/>"
                    "<public type='attr' name='fontProviderPackage' id='0x01010557'/>"
                    "</resources>");
    const std::string android = " xmlns:android='http://schemas.android.com/apk/res/android'";
    const std::string app = " xmlns:app='http://schemas.android.com/apk/res-auto'";
    dir.write("values/v.xml",
              "<resources><attr name='a' format='color'/><attr name='b' format='string'/>"
              "<style name='T'><item name='a'>#102030</item></style>"
              "<style name='S'><item name='b'>styled</item></style><color name='plain'>#123</color>"
              "<string name='s'>text</string>"
              "<plurals name='p'><item quantity='one'>@string/s</item>"
              "<item quantity='other'>%d</item></plurals></resources>");
    dir.write("color/c.xml", "<selector" + android +
                                 "><item android:state_pressed='true' android:color='#111'/>"
                                 "<item android:color='?attr/a'/></selector>");
    dir.write("color/pressed.xml",
              "<selector" + android +
                  "><item android:state_pressed='true' android:color='#0000'/></selector>");
    dir.write("drawable/g.xml", "<gradient" + android + "/>");
    dir.write("layout/v.xml", "<View" + app + " app:a='@color/c' style='@style/S' plain='x'>\n" +
                                  "<Child/>text\n</View>");
    dir.write("layout/texts.xml",
              "<View" + app + " app:b='written'><View app:b='@string/s'/></View>");
    dir.write("font/sans.ttf", "1");
    dir.write("font/f.xml", "<font-family" + android +
                                "><font android:font='@font/sans' android:fontWeight='700'"
                                " android:fontVariationSettings='axes'/></font-family>");
    dir.write("values/fonts.xml",
              "<resources><string name='path'>res/font/sans.ttf</string></resources>");
    dir.write("color/styled.xml",
              "<selector" + android + "><item style='@style/Colored'/></selector>");
    dir.write("values/colors.xml",
              "<resources><style name='Colored'><item name='android:color'>#112233</item></style>"
              "<array name='colors'><item>@color/styled</item><item>#445566</item></array>"
              "</resources>");
    dir.write("font/parts.xml",
              "<font-family xmlns:aapt='http://schemas.android.com/aapt'" + android +
                  "><font android:font='@string/path'/>"
                  "<font><aapt:attr name='android:font'><font-family/></aapt:attr></font>"
                  "</font-family>");
    dir.write("font/p.xml", "<font-family" + android +
                                " android:fontProviderAuthority='com.example.fonts.authority'"
                                " android:fontProviderPackage='com.example.fonts.package'"
                                " android:fontProviderQuery='name=Example Sans, weight=700'/>");
    EXPECT_EQ(hydroid_res_table_add_package(table.table, framework.path().u8string().c_str(),
                                            "android", kFrameworkPackageId),
              1)
        << hydroid_res_table_error(table.table);
    hydroid_res_load_options options{};
    options.size = sizeof options;
    options.min_sdk = 24;
    EXPECT_EQ(hydroid_res_table_add_package_with_options(table.table, dir.path().u8string().c_str(),
                                                         "com.example", 0x7f, &options),
              1)
        << hydroid_res_table_error(table.table);
    resources.resources = hydroid_res_resources_create(table.table);
  }
  uint32_t id(const char* name) const {
    const uint32_t found = hydroid_res_table_find(table.table, name, "com.example");
    EXPECT_NE(found, 0u) << name;
    return found;
  }

  TempDir framework;
  TempDir dir;
  CTable table;
  struct Owner {
    explicit Owner(hydroid_res_resources* r) : resources(r) {}
    ~Owner() { hydroid_res_resources_destroy(resources); }
    Owner(const Owner&) = delete;
    Owner& operator=(const Owner&) = delete;
    hydroid_res_resources* resources;
  } resources;
};

TEST(CApi, WalksTheTreeOfAnXmlFile) {
  const TreeApp app;
  hydroid_res_xml_node root{};
  uint32_t resolved = 0;
  uint32_t generation = 0;
  ASSERT_EQ(hydroid_res_resources_xml(app.resources.resources, app.id("@layout/v"), 0, &root,
                                      &resolved, &generation),
            1);
  EXPECT_EQ(resolved, app.id("@layout/v"));
  EXPECT_EQ(generation, generationOf(app.resources.resources));
  hydroid_res_xml_info info{};
  hydroid_res_xml_node_info(root, &info);
  EXPECT_EQ(info.is_text, 0);
  EXPECT_EQ(info.line, 1);
  EXPECT_STREQ(info.ns, "");
  EXPECT_EQ(std::string(info.name, info.name_length), "View");
  EXPECT_STREQ(info.text, "");
  ASSERT_EQ(info.attribute_count, 3u);
  ASSERT_EQ(info.namespace_count, 1u);

  hydroid_res_xml_namespace ns{};
  ASSERT_EQ(hydroid_res_xml_node_namespace(root, 0, &ns), 1);
  EXPECT_STREQ(ns.prefix, "app");
  EXPECT_STREQ(ns.uri, "http://schemas.android.com/apk/res-auto");
  EXPECT_EQ(ns.line, 1);
  EXPECT_EQ(hydroid_res_xml_node_namespace(root, 1, &ns), 0);
  EXPECT_EQ(ns.uri, nullptr);

  hydroid_res_xml_attribute a{};
  ASSERT_EQ(hydroid_res_xml_node_attribute(root, 0, &a), 1);
  EXPECT_STREQ(a.ns, "http://schemas.android.com/apk/res-auto");
  EXPECT_STREQ(a.name, "a");
  EXPECT_EQ(a.attr, app.id("@attr/a"));
  EXPECT_EQ(a.value.kind, HYDROID_RES_VALUE_REFERENCE);
  EXPECT_EQ(a.value.data, app.id("@color/c"));
  ASSERT_EQ(hydroid_res_xml_node_attribute(root, 1, &a), 1);
  EXPECT_STREQ(a.name, "plain");
  EXPECT_EQ(a.attr, 0u);
  EXPECT_EQ(a.value.kind, HYDROID_RES_VALUE_STRING);
  EXPECT_EQ(std::string(a.value.string, a.value.string_length), "x");
  EXPECT_EQ(hydroid_res_xml_node_attribute(root, 3, &a), 0);
  EXPECT_EQ(a.name, nullptr);

  hydroid_res_xml_node child{};
  ASSERT_EQ(hydroid_res_xml_node_first_child(root, &child), 1);
  hydroid_res_xml_node_info(child, &info);
  EXPECT_STREQ(info.name, "Child");
  EXPECT_EQ(info.line, 2);
  hydroid_res_xml_node text{};
  EXPECT_EQ(hydroid_res_xml_node_first_child(child, &text), 0);
  EXPECT_EQ(text.tree, nullptr);
  ASSERT_EQ(hydroid_res_xml_node_next_sibling(child, &text), 1);
  hydroid_res_xml_node_info(text, &info);
  EXPECT_EQ(info.is_text, 1);
  EXPECT_EQ(std::string(info.text, info.text_length), "text ");
  EXPECT_EQ(info.attribute_count, 0u);
  hydroid_res_xml_node parent{};
  ASSERT_EQ(hydroid_res_xml_node_parent(text, &parent), 1);
  EXPECT_EQ(parent.index, root.index);
  EXPECT_EQ(parent.tree, root.tree);
  EXPECT_EQ(hydroid_res_xml_node_parent(root, &parent), 0);
  EXPECT_EQ(hydroid_res_xml_node_next_sibling(text, &parent), 0);

  // The gradient of a minSdk of 24 has an android:angle, which it does not have as written.
  ASSERT_EQ(hydroid_res_resources_xml(app.resources.resources, app.id("@drawable/g"), 0, &root,
                                      nullptr, nullptr),
            1);
  hydroid_res_xml_node_info(root, &info);
  EXPECT_EQ(info.attribute_count, 1u);

  EXPECT_EQ(hydroid_res_resources_xml(app.resources.resources, app.id("@color/plain"), 0, &root,
                                      &resolved, nullptr),
            0);
  EXPECT_EQ(root.tree, nullptr);
  EXPECT_EQ(resolved, 0u);
}

TEST(CApi, GivesTheColorsOfASelector) {
  const TreeApp app;
  const uint32_t c = app.id("@color/c");
  const uint32_t pressed = 0x010100a7;
  const CTheme theme(hydroid_res_theme_create(app.resources.resources));
  ASSERT_EQ(hydroid_res_theme_apply_style(theme.theme, app.id("@style/T"), 1), 1);
  uint32_t color = 0;
  uint32_t generation = 0;
  EXPECT_EQ(hydroid_res_theme_color(theme.theme, c, &color, &generation), 1);
  EXPECT_EQ(color, 0xff102030u);
  EXPECT_EQ(generation, generationOf(app.resources.resources));
  EXPECT_EQ(hydroid_res_resources_color(app.resources.resources, c, &color, nullptr), 1);
  EXPECT_EQ(color, 0xffff00ffu);
  EXPECT_EQ(
      hydroid_res_resources_color(app.resources.resources, app.id("@string/s"), &color, nullptr),
      0);
  EXPECT_EQ(color, 0xffff00ffu);

  const auto check = [&](int result, hydroid_res_color_state_list* list, uint32_t last) {
    ASSERT_EQ(result, 1);
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(hydroid_res_color_state_list_count(list), 2u);
    EXPECT_EQ(hydroid_res_color_state_list_default_color(list), last);
    const int32_t* states = nullptr;
    size_t count = 0;
    EXPECT_EQ(hydroid_res_color_state_list_item(list, 0, &color, &states, &count), 1);
    EXPECT_EQ(color, 0xff111111u);
    ASSERT_EQ(count, 1u);
    EXPECT_EQ(states[0], static_cast<int32_t>(pressed));
    EXPECT_EQ(hydroid_res_color_state_list_item(list, 1, &color, &states, &count), 1);
    EXPECT_EQ(color, last);
    EXPECT_EQ(count, 0u);
    EXPECT_EQ(hydroid_res_color_state_list_item(list, 2, &color, &states, &count), 0);
    EXPECT_EQ(hydroid_res_color_state_list_color_for_state(list, &pressed, 1, &color), 1);
    EXPECT_EQ(color, 0xff111111u);
    EXPECT_EQ(hydroid_res_color_state_list_color_for_state(list, nullptr, 0, &color), 1);
    EXPECT_EQ(color, last);
    hydroid_res_color_state_list_destroy(list);
  };
  hydroid_res_color_state_list* list = nullptr;
  int result = hydroid_res_theme_color_state_list(theme.theme, c, &list, nullptr);
  check(result, list, 0xff102030u);
  result = hydroid_res_resources_color_state_list(app.resources.resources, c, &list, nullptr);
  check(result, list, 0xffff00ffu);
  hydroid_res_xml_node root{};
  ASSERT_EQ(hydroid_res_resources_xml(app.resources.resources, c, 0, &root, nullptr, nullptr), 1);
  result = hydroid_res_xml_color_state_list(theme.theme, root, &list, nullptr);
  check(result, list, 0xff102030u);

  // Of a view, whose element is of a layout.
  hydroid_res_xml_node view{};
  const uint32_t layout = app.id("@layout/v");
  ASSERT_EQ(hydroid_res_resources_xml(app.resources.resources, layout, 0, &view, nullptr, nullptr),
            1);
  const uint32_t attrs[] = {app.id("@attr/a"), app.id("@attr/b")};
  const CTypedArray array(hydroid_res_obtain_styled_attributes_of_xml(theme.theme, view, layout,
                                                                      attrs, 2, 0, 0, nullptr));
  ASSERT_NE(array.array, nullptr);
  result = hydroid_res_typed_array_color_state_list(array.array, 0, theme.theme, &list);
  check(result, list, 0xff102030u);
  EXPECT_EQ(hydroid_res_typed_array_theme_color(array.array, 0, theme.theme, &color), 1);
  EXPECT_EQ(color, 0xff102030u);
  EXPECT_EQ(hydroid_res_typed_array_color(array.array, 0, &color), 0);
  hydroid_res_value value{};
  uint32_t source = 0;
  EXPECT_EQ(hydroid_res_typed_array_value(array.array, 0, &value, nullptr, &source), 1);
  EXPECT_EQ(source, layout);
  EXPECT_EQ(hydroid_res_typed_array_value(array.array, 1, &value, nullptr, &source), 1);
  EXPECT_STREQ(value.string, "styled");
  for (const size_t none : {1u, 2u}) {
    EXPECT_EQ(hydroid_res_typed_array_color_state_list(array.array, none, theme.theme, &list), 0);
    EXPECT_EQ(list, nullptr);
    EXPECT_EQ(hydroid_res_typed_array_theme_color(array.array, none, theme.theme, &color), 0);
  }

  // A color of 0 is one, and not the lack of one.
  ASSERT_EQ(
      hydroid_res_theme_color_state_list(theme.theme, app.id("@color/pressed"), &list, nullptr), 1);
  color = 7;
  EXPECT_EQ(hydroid_res_color_state_list_color_for_state(list, nullptr, 0, &color), 0);
  EXPECT_EQ(color, 7u);
  EXPECT_EQ(hydroid_res_color_state_list_color_for_state(list, &pressed, 1, &color), 1);
  EXPECT_EQ(color, 0u);
  hydroid_res_color_state_list_destroy(list);
}

// Android's TypedArray of an array has no theme, and so leaves the style="" of an <item> out, which
// a theme with no style does not.
TEST(CApi, GivesTheColorsOfTheItemsOfAnArray) {
  const TreeApp app;
  hydroid_res_resources* resources = app.resources.resources;
  hydroid_res_typed_array* out = nullptr;
  ASSERT_EQ(
      hydroid_res_resources_obtain_typed_array(resources, app.id("@array/colors"), &out, nullptr),
      1);
  const CTypedArray array(out);
  hydroid_res_value value{};
  uint32_t of = 0;
  ASSERT_EQ(hydroid_res_typed_array_value(array.array, 0, &value, &of, nullptr), 1);
  EXPECT_EQ(of, app.id("@color/styled"));
  uint32_t color = 0;
  EXPECT_EQ(hydroid_res_resources_color(resources, of, &color, nullptr), 1);
  EXPECT_EQ(color, 0xffff00ffu);
  hydroid_res_color_state_list* list = nullptr;
  ASSERT_EQ(hydroid_res_resources_color_state_list(resources, of, &list, nullptr), 1);
  EXPECT_EQ(hydroid_res_color_state_list_default_color(list), 0xffff00ffu);
  hydroid_res_color_state_list_destroy(list);

  const CTheme none(hydroid_res_theme_create(resources));
  EXPECT_EQ(hydroid_res_typed_array_theme_color(array.array, 0, none.theme, &color), 1);
  EXPECT_EQ(color, 0xff112233u);

  EXPECT_EQ(hydroid_res_typed_array_color(array.array, 1, &color), 1);
  EXPECT_EQ(color, 0xff445566u);
}

TEST(CApi, GivesTheTextOfAQuantity) {
  const TreeApp app;
  const hydroid_res_config device{};
  const char* const en = "en";
  ASSERT_EQ(hydroid_res_resources_set_configuration(app.resources.resources, &device, &en, 1), 1);
  hydroid_res_value value{};
  uint32_t resolved = 0;
  uint32_t generation = 0;
  EXPECT_EQ(hydroid_res_resources_quantity_text(app.resources.resources, app.id("@plurals/p"), 1,
                                                &value, &resolved, &generation),
            1);
  EXPECT_STREQ(value.string, "text");
  EXPECT_EQ(resolved, app.id("@string/s"));
  EXPECT_EQ(generation, generationOf(app.resources.resources));
  EXPECT_EQ(hydroid_res_resources_quantity_text(app.resources.resources, app.id("@plurals/p"), 2,
                                                &value, &resolved, nullptr),
            1);
  EXPECT_STREQ(value.string, "%d");
  EXPECT_EQ(resolved, 0u);
  EXPECT_EQ(hydroid_res_resources_quantity_text(app.resources.resources, app.id("@string/s"), 1,
                                                &value, &resolved, nullptr),
            0);
  EXPECT_EQ(value.kind, HYDROID_RES_VALUE_NULL);
}

TEST(CApi, GivesTheFontsOfAFamily) {
  const TreeApp app;
  hydroid_res_font_family* family = nullptr;
  uint32_t generation = 0;
  ASSERT_EQ(hydroid_res_resources_font_family(app.resources.resources, app.id("@font/f"), &family,
                                              &generation),
            1);
  EXPECT_EQ(generation, generationOf(app.resources.resources));
  ASSERT_EQ(hydroid_res_font_family_count(family), 1u);
  hydroid_res_font font{};
  ASSERT_EQ(hydroid_res_font_family_font(family, 0, &font), 1);
  EXPECT_STREQ(font.path, "res/font/sans.ttf");
  EXPECT_EQ(std::string(font.source, font.source_length), "font/sans.ttf");
  EXPECT_EQ(font.id, app.id("@font/sans"));
  EXPECT_EQ(font.weight, 700);
  EXPECT_EQ(font.italic, -1);
  EXPECT_EQ(font.ttc_index, 0);
  EXPECT_STREQ(font.variation_settings, "axes");
  EXPECT_EQ(hydroid_res_font_family_font(family, 1, &font), 0);
  EXPECT_EQ(font.path, nullptr);
  EXPECT_EQ(font.id, 0u);
  hydroid_res_font_provider provider{};
  EXPECT_EQ(hydroid_res_font_family_provider(family, &provider), 0);
  hydroid_res_font_family_destroy(family);

  ASSERT_EQ(hydroid_res_resources_font_family(app.resources.resources, app.id("@font/p"), &family,
                                              nullptr),
            1);
  EXPECT_EQ(hydroid_res_font_family_count(family), 0u);
  ASSERT_EQ(hydroid_res_font_family_provider(family, &provider), 1);
  EXPECT_STREQ(provider.authority, "com.example.fonts.authority");
  EXPECT_STREQ(provider.package, "com.example.fonts.package");
  EXPECT_STREQ(provider.query, "name=Example Sans, weight=700");
  EXPECT_EQ(provider.system_font_family, nullptr);
  EXPECT_EQ(provider.certs, 0u);
  hydroid_res_font_family_destroy(family);

  EXPECT_EQ(hydroid_res_resources_font_family(app.resources.resources, app.id("@string/s"), &family,
                                              nullptr),
            0);
  EXPECT_EQ(family, nullptr);
}

// The id of a font gives the value that says which part of its file it is, and a text has none.
TEST(CApi, GivesTheResourceOfAFont) {
  const TreeApp app;
  hydroid_res_font_family* family = nullptr;
  ASSERT_EQ(hydroid_res_resources_font_family(app.resources.resources, app.id("@font/parts"),
                                              &family, nullptr),
            1);
  ASSERT_EQ(hydroid_res_font_family_count(family), 2u);
  hydroid_res_font font{};
  ASSERT_EQ(hydroid_res_font_family_font(family, 0, &font), 1);
  EXPECT_STREQ(font.path, "res/font/sans.ttf");
  EXPECT_EQ(font.source, nullptr);
  EXPECT_EQ(font.id, 0u);

  ASSERT_EQ(hydroid_res_font_family_font(family, 1, &font), 1);
  EXPECT_EQ(font.id, app.id("@font/$parts__0"));
  hydroid_res_value value{};
  ASSERT_EQ(hydroid_res_resources_value(app.resources.resources, font.id, &value, nullptr), 1);
  EXPECT_EQ(value.kind, HYDROID_RES_VALUE_FILE);
  EXPECT_EQ(value.source, font.source);
  EXPECT_EQ(source(value), "font/parts.xml");
  EXPECT_EQ(inlined(value), std::vector<uint32_t>{0});
  hydroid_res_font_family_destroy(family);

  // A font alone.
  ASSERT_EQ(hydroid_res_resources_font_family(app.resources.resources, app.id("@font/sans"),
                                              &family, nullptr),
            1);
  ASSERT_EQ(hydroid_res_font_family_font(family, 0, &font), 1);
  EXPECT_EQ(font.id, app.id("@font/sans"));
  hydroid_res_font_family_destroy(family);
}

// A text written in the element is of the array, and one a reference leads to, or a style has, is
// the table's.
TEST(CApi, KeepsTheTextsOfAnXmlElementInTheArray) {
  auto app = std::make_unique<TreeApp>();
  const hydroid_res_resources* resources = app->resources.resources;
  auto theme = std::make_unique<CTheme>(hydroid_res_theme_create(resources));
  const uint32_t layout = app->id("@layout/texts");
  const uint32_t attr = app->id("@attr/b");
  hydroid_res_xml_node root{};
  ASSERT_EQ(hydroid_res_resources_xml(resources, layout, 0, &root, nullptr, nullptr), 1);
  hydroid_res_xml_attribute inFile{};
  ASSERT_EQ(hydroid_res_xml_node_attribute(root, 0, &inFile), 1);
  const auto obtain = [&](hydroid_res_xml_node element) {
    return hydroid_res_obtain_styled_attributes_of_xml(theme->theme, element, layout, &attr, 1, 0,
                                                       0, nullptr);
  };

  // The array goes first, and the text in the file stays.
  hydroid_res_value written{};
  {
    const CTypedArray first(obtain(root));
    ASSERT_NE(first.array, nullptr);
    ASSERT_EQ(hydroid_res_typed_array_value(first.array, 0, &written, nullptr, nullptr), 1);
    EXPECT_EQ(text(written), "written");
    EXPECT_NE(written.string, inFile.value.string);
  }
  EXPECT_EQ(text(inFile.value), "written");

  // So does what a reference leads to.
  hydroid_res_xml_node child{};
  ASSERT_EQ(hydroid_res_xml_node_first_child(root, &child), 1);
  hydroid_res_value led{};
  {
    const CTypedArray first(obtain(child));
    ASSERT_NE(first.array, nullptr);
    ASSERT_EQ(hydroid_res_typed_array_value(first.array, 0, &led, nullptr, nullptr), 1);
  }
  EXPECT_EQ(text(led), "text");

  // And what the style of the element has.
  hydroid_res_xml_node inStyle{};
  ASSERT_EQ(
      hydroid_res_resources_xml(resources, app->id("@layout/v"), 0, &inStyle, nullptr, nullptr), 1);
  hydroid_res_value styled{};
  {
    const CTypedArray first(obtain(inStyle));
    ASSERT_NE(first.array, nullptr);
    ASSERT_EQ(hydroid_res_typed_array_value(first.array, 0, &styled, nullptr, nullptr), 1);
  }
  EXPECT_EQ(text(styled), "styled");

  // The table goes first, and the text of the array stays.
  const CTypedArray array(obtain(root));
  ASSERT_NE(array.array, nullptr);
  ASSERT_EQ(hydroid_res_typed_array_value(array.array, 0, &written, nullptr, nullptr), 1);
  theme.reset();
  app.reset();
  EXPECT_EQ(text(written), "written");
}

// What stays of the colors and the fonts once the table has changed or gone: all of a color state
// list, and of a font family what it gave before, but for a source.
TEST(CApi, KeepsColorsAndFontsAfterTheirTable) {
  auto app = std::make_unique<TreeApp>();
  const hydroid_res_resources* resources = app->resources.resources;
  hydroid_res_font_family* changed = nullptr;
  ASSERT_EQ(hydroid_res_resources_font_family(resources, app->id("@font/f"), &changed, nullptr), 1);
  const TempDir more;
  more.write("values/v.xml", "<resources><string name='more'>more</string></resources>");
  ASSERT_EQ(hydroid_res_table_add_package(app->table.table, more.path().u8string().c_str(),
                                          "com.example.more", 0x02),
            1)
      << hydroid_res_table_error(app->table.table);
  hydroid_res_font_family_destroy(changed);

  hydroid_res_font_family* family = nullptr;
  ASSERT_EQ(hydroid_res_resources_font_family(resources, app->id("@font/f"), &family, nullptr), 1);
  hydroid_res_font font{};
  ASSERT_EQ(hydroid_res_font_family_font(family, 0, &font), 1);
  hydroid_res_value file{};
  ASSERT_EQ(hydroid_res_resources_value(resources, app->id("@font/sans"), &file, nullptr), 1);
  EXPECT_EQ(font.source, file.source);
  EXPECT_NE(font.path, file.string);
  hydroid_res_font_family* provided = nullptr;
  ASSERT_EQ(hydroid_res_resources_font_family(resources, app->id("@font/p"), &provided, nullptr),
            1);
  hydroid_res_font_provider provider{};
  ASSERT_EQ(hydroid_res_font_family_provider(provided, &provider), 1);
  hydroid_res_color_state_list* list = nullptr;
  ASSERT_EQ(hydroid_res_resources_color_state_list(resources, app->id("@color/c"), &list, nullptr),
            1);

  app.reset();
  EXPECT_EQ(std::string(font.path, font.path_length), "res/font/sans.ttf");
  EXPECT_EQ(std::string(font.variation_settings, font.variation_settings_length), "axes");
  EXPECT_EQ(std::string(provider.authority, provider.authority_length),
            "com.example.fonts.authority");
  EXPECT_EQ(std::string(provider.package, provider.package_length), "com.example.fonts.package");
  EXPECT_EQ(std::string(provider.query, provider.query_length), "name=Example Sans, weight=700");
  hydroid_res_font_family_destroy(family);
  hydroid_res_font_family_destroy(provided);

  EXPECT_EQ(hydroid_res_color_state_list_default_color(list), 0xffff00ffu);
  const uint32_t pressed = 0x010100a7;
  uint32_t color = 0;
  EXPECT_EQ(hydroid_res_color_state_list_color_for_state(list, &pressed, 1, &color), 1);
  EXPECT_EQ(color, 0xff111111u);
  const int32_t* states = nullptr;
  size_t count = 0;
  ASSERT_EQ(hydroid_res_color_state_list_item(list, 0, &color, &states, &count), 1);
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(states[0], static_cast<int32_t>(pressed));
  hydroid_res_color_state_list_destroy(list);
}

// The languages of `config`, then the default one after a '*', if there is one.
std::vector<std::string> languagesOf(const hydroid_res_locale_config* config) {
  std::vector<std::string> out;
  const size_t count = hydroid_res_locale_config_count(config);
  for (size_t i = 0; i < count; i++) {
    const char* tag = hydroid_res_locale_config_locale(config, i);
    out.push_back(tag ? tag : "(null)");
  }
  EXPECT_EQ(hydroid_res_locale_config_locale(config, count), nullptr);
  EXPECT_EQ(hydroid_res_locale_config_locale(config, static_cast<size_t>(-1)), nullptr);
  if (const char* tag = hydroid_res_locale_config_default_locale(config)) {
    out.push_back(std::string("*") + tag);
  }
  return out;
}

// A golden app replayed by the C API, with the LocaleConfig `config`.
class CLifecycleApp : public test::LifecycleApp {
 public:
  CLifecycleApp(const hydroid_res_table* table, const char* package,
                const hydroid_res_locale_config* config)
      : table_(table), package_(package), config_(config), resources_(table) {}
  void setConfiguration(const test::GoldenDevice& device,
                        const std::vector<std::string>& languages) override {
    const hydroid_res_config c = toC(device.config);
    std::vector<const char*> tags;
    for (const std::string& language : languages) tags.push_back(language.c_str());
    EXPECT_EQ(
        hydroid_res_resources_set_configuration(resources_.resources, &c, tags.data(), tags.size()),
        1);
  }
  void setLocaleConfig() override {
    EXPECT_EQ(hydroid_res_resources_set_locale_config(resources_.resources, config_), 1);
  }
  Config configuration() const override {
    const hydroid_res_config c = configurationOf(resources_.resources);
    Config out;  // the locale alone, which is what is compared
    std::memcpy(out.lang.data(), c.lang, sizeof c.lang);
    std::memcpy(out.region.data(), c.region, sizeof c.region);
    std::memcpy(out.script.data(), c.script, sizeof c.script);
    std::memcpy(out.variant.data(), c.variant, sizeof c.variant);
    return out;
  }
  std::string text(const std::string& name) const override {
    const uint32_t id =
        hydroid_res_table_find(table_, ("@string/" + name).c_str(), package_.c_str());
    hydroid_res_value value{};
    if (hydroid_res_resources_value(resources_.resources, id, &value, nullptr) != 1) return "none";
    return res::text(value);
  }

 private:
  const hydroid_res_table* table_;
  std::string package_;
  const hydroid_res_locale_config* config_;
  CResources resources_;
};

// The res/ folder of a golden app and the .hrt file made of it, each after the package android of
// GoldenLifecycle.h in a table of the C API.
struct GoldenAppTables {
  GoldenAppTables(const char* res, const char* package) {
    ResourceTable table;
    test::addFrameworkPackage(table, dir);
    EXPECT_TRUE(table.addPackage(res, package, kAppPackageId));
    if (table.packages().size() != 2) return;
    names = test::stringNames(*table.package(package));
    dir.write("app.hrt", toHrt(*table.package(package)));
    const std::string android = (dir.path() / "android").u8string();
    const std::string file = (dir.path() / "app.hrt").u8string();
    for (const CTable* c : {&folder, &hrt}) {
      EXPECT_EQ(hydroid_res_table_add_package(c->table, android.c_str(), "android", 0x01), 1)
          << hydroid_res_table_error(c->table);
    }
    EXPECT_EQ(hydroid_res_table_add_package(folder.table, res, package, 0x7f), 1)
        << hydroid_res_table_error(folder.table);
    EXPECT_EQ(hydroid_res_table_add_hrt(hrt.table, file.c_str()), 1)
        << hydroid_res_table_error(hrt.table);
  }

  TempDir dir;  // before the tables, which have a file in it mapped
  std::set<std::string> names;
  CTable folder;
  CTable hrt;
};

// What Android picked for an app with a default language, as GoldenLocaleConfigTest checks the C++
// API: with the app and its LocaleConfig from the res/ folder, and with both from a .hrt file.
TEST(CApiLocaleConfig, PicksWhatAndroidPicked) {
  constexpr const char* kPackage = "com.itechnika.hydroid.golden.localeconfig";
  const GoldenAppTables app(HYDROID_LOCALECONFIG_RES_DIR, kPackage);
  for (const CTable* c : {&app.folder, &app.hrt}) {
    const CResources resources(c->table);
    const uint32_t id = hydroid_res_table_find(c->table, "@xml/locales_config", kPackage);
    for (const bool ofFile : {true, false}) {
      SCOPED_TRACE(std::string(c == &app.hrt ? ".hrt" : "res/") + (ofFile ? ", file" : ", table"));
      const CLocaleConfig config;
      const int read =
          ofFile ? hydroid_res_locale_config_read_file(
                       config.config, HYDROID_LOCALECONFIG_RES_DIR "/xml/locales_config.xml")
                 : hydroid_res_locale_config_read_resource(config.config, resources.resources, id);
      ASSERT_EQ(read, 1) << hydroid_res_locale_config_error(config.config);
      EXPECT_EQ(languagesOf(config.config),
                (std::vector<std::string>{"en-US", "fr", "es", "*en-US"}));
      test::expectLifecyclesMatch(HYDROID_GOLDEN_LOCALECONFIG_DIR, app.names, [&] {
        return std::make_unique<CLifecycleApp>(c->table, kPackage, config.config);
      });
    }
  }
}

// And for one without a LocaleConfig, which one of no languages is too.
TEST(CApiLocaleConfig, PicksWhatAndroidPickedWithoutOne) {
  constexpr const char* kPackage = "com.itechnika.hydroid.golden.nolocale";
  const GoldenAppTables app(HYDROID_NOLOCALE_RES_DIR, kPackage);
  const CLocaleConfig none;
  EXPECT_TRUE(languagesOf(none.config).empty());
  for (const CTable* c : {&app.folder, &app.hrt}) {
    for (const bool given : {false, true}) {
      SCOPED_TRACE(std::string(c == &app.hrt ? ".hrt" : "res/") + (given ? ", given none" : ""));
      test::expectLifecyclesMatch(HYDROID_GOLDEN_NOLOCALE_DIR, app.names, [&] {
        auto replayed = std::make_unique<CLifecycleApp>(c->table, kPackage, none.config);
        if (given) replayed->setLocaleConfig();
        return replayed;
      });
    }
  }
}

// An app of a string in es too and some LocaleConfigs, with no package android.
struct AppOfLanguages {
  AppOfLanguages() {
    const std::string open =
        "<locale-config xmlns:android='http://schemas.android.com/apk/res/android'";
    dir.write("res/values/v.xml",
              "<resources><string name='s'>default</string><string name='fr'>fr</string>"
              "</resources>");
    dir.write("res/values-es/v.xml", "<resources><string name='s'>es</string></resources>");
    dir.write("res/xml/a.xml",
              open +
                  " android:defaultLocale='es'><locale android:name='es'/>"
                  "<locale android:name='zh-Hant-TW'/><locale android:name='de-DE-1996'/>"
                  "<locale android:name='es-419'/><locale android:name='ca-valencia'/>"
                  "<locale android:name='he'/><locale android:name='iw'/>"
                  "<locale android:name='not a tag'/><locale android:name='es'/>"
                  "<locale android:name='fr'/></locale-config>");
    dir.write("res/xml/b.xml", open + "><locale android:name='@string/fr'/></locale-config>");
    dir.write("res/xml/und.xml", open +
                                     " android:defaultLocale='no tag'><locale "
                                     "android:name='no tag'/></locale-config>");
    dir.write("res/xml/wrong.xml",
              open + "\n android:defaultLocale='de'><locale android:name='fr'/></locale-config>");
    dir.write("res/xml/other.xml", "<other/>");
    EXPECT_EQ(hydroid_res_table_add_package(table.table, path("res").c_str(), "com.example", 0x7f),
              1)
        << hydroid_res_table_error(table.table);
    resources = std::make_unique<CResources>(table.table);
  }

  std::string path(const char* relative) const {
    return (dir.path() / std::filesystem::u8path(relative)).u8string();
  }
  int read(const CLocaleConfig& config, const char* name) const {
    return hydroid_res_locale_config_read_resource(
        config.config, resources->resources,
        hydroid_res_table_find(table.table, name, "com.example"));
  }
  // @string/s for a user of fr, then es, as an app has it whose configuration was set before.
  std::string picked() const {
    const hydroid_res_config device{};
    const char* languages[] = {"fr-FR", "es-ES"};
    EXPECT_EQ(hydroid_res_resources_set_configuration(resources->resources, &device, languages, 2),
              1);
    hydroid_res_value value{};
    EXPECT_EQ(hydroid_res_resources_value(
                  resources->resources,
                  hydroid_res_table_find(table.table, "@string/s", "com.example"), &value, nullptr),
              1);
    return text(value);
  }

  TempDir dir;
  CTable table;
  std::unique_ptr<CResources> resources;
};

// Its languages as tags, which stay when the table has gone, and which set_configuration takes.
TEST(CApiLocaleConfig, GivesTheLanguagesOfTheApp) {
  const std::vector<std::string> want = {"es", "zh-Hant-TW", "de-DE-1996", "es-419", "ca-valencia",
                                         "he", "iw",         "fr",         "*es"};
  const CLocaleConfig ofFile;
  const CLocaleConfig ofTable;
  const CLocaleConfig other;
  {
    const AppOfLanguages app;
    ASSERT_EQ(hydroid_res_locale_config_read_file(ofFile.config, app.path("res/xml/a.xml").c_str()),
              1)
        << hydroid_res_locale_config_error(ofFile.config);
    ASSERT_EQ(app.read(ofTable, "@xml/a"), 1) << hydroid_res_locale_config_error(ofTable.config);

    // One with no default, and a reference, which only the table follows.
    ASSERT_EQ(app.read(other, "@xml/b"), 1) << hydroid_res_locale_config_error(other.config);
    EXPECT_EQ(languagesOf(other.config), std::vector<std::string>{"fr"});
    ASSERT_EQ(hydroid_res_locale_config_read_file(other.config, app.path("res/xml/b.xml").c_str()),
              1);
    EXPECT_TRUE(languagesOf(other.config).empty());
    // A default of no language.
    ASSERT_EQ(app.read(other, "@xml/und"), 1);
    EXPECT_EQ(languagesOf(other.config), std::vector<std::string>{"*und"});
  }
  EXPECT_EQ(languagesOf(ofFile.config), want);
  EXPECT_EQ(languagesOf(ofTable.config), want);

  const CTable table;
  const CResources resources(table.table);
  for (size_t i = 0; i < hydroid_res_locale_config_count(ofTable.config); i++) {
    const char* tag = hydroid_res_locale_config_locale(ofTable.config, i);
    const hydroid_res_config device{};
    EXPECT_EQ(hydroid_res_resources_set_configuration(resources.resources, &device, &tag, 1), 1)
        << tag;
  }
}

// The tags are of what the resources are picked by, which is not always what is written, as
// hydroid_res.h says.
TEST(CApiLocaleConfig, GivesATagOfWhatTheResourcesArePickedBy) {
  const TempDir dir;
  std::string file =
      "<locale-config xmlns:android='http://schemas.android.com/apk/res/android' "
      "android:defaultLocale='zh-yue-HK'>";
  for (const char* name : {"zh-yue-HK", "ar-EG-u-nu-latn", "ar-EG", "sl-rozaj-biske",
                           "ca-ES-valencia-1996", "und", "not a tag"}) {
    file += std::string("<locale android:name='") + name + "'/>";
  }
  dir.write("a.xml", file + "</locale-config>");
  const CLocaleConfig config;
  ASSERT_EQ(
      hydroid_res_locale_config_read_file(config.config, (dir.path() / "a.xml").u8string().c_str()),
      1)
      << hydroid_res_locale_config_error(config.config);
  EXPECT_EQ(languagesOf(config.config),
            (std::vector<std::string>{"zh", "ar-EG", "sl-biske", "ca-ES-1996ncia", "und", "*zh"}));
}

// One that cannot be read is 0, with why, and leaves the languages that were read before.
TEST(CApiLocaleConfig, KeepsWhatItHasIfAReadFails) {
  const AppOfLanguages app;
  const CLocaleConfig config;
  EXPECT_STREQ(hydroid_res_locale_config_error(config.config), "");
  ASSERT_EQ(app.read(config, "@xml/a"), 1);
  EXPECT_STREQ(hydroid_res_locale_config_error(config.config), "");
  const std::vector<std::string> before = languagesOf(config.config);

  const std::string why = "default locale 'de' is not one of the <locale> names\n";
  const std::string none = "the resource of the LocaleConfig is not there, or is no XML file\n";
  for (const auto& [name, error] : std::vector<std::pair<const char*, std::string>>{
           {"@xml/wrong", ":1: " + why},
           {"@xml/other", ":1: expected <locale-config>, not <other>\n"},
           {"@string/s", none},
           {"@xml/none", none},
       }) {
    SCOPED_TRACE(name);
    EXPECT_EQ(app.read(config, name), 0);
    const std::string said = hydroid_res_locale_config_error(config.config);
    ASSERT_GE(said.size(), error.size()) << said;
    EXPECT_EQ(said.substr(said.size() - error.size()), error);
    if (error != none) {
      EXPECT_EQ(said.rfind("xml", 0), 0u) << said;
    }
    EXPECT_EQ(languagesOf(config.config), before);
  }

  EXPECT_EQ(
      hydroid_res_locale_config_read_file(config.config, app.path("res/xml/wrong.xml").c_str()), 0);
  const std::string said = hydroid_res_locale_config_error(config.config);
  EXPECT_NE(said.find("wrong.xml:1: " + why), std::string::npos) << said;
  EXPECT_EQ(hydroid_res_locale_config_read_file(config.config, app.path("none.xml").c_str()), 0);
  EXPECT_STRNE(hydroid_res_locale_config_error(config.config), "");
  EXPECT_EQ(hydroid_res_locale_config_read_file(config.config, "\xff\xfe.xml"), 0);
#ifdef _WIN32
  EXPECT_STREQ(hydroid_res_locale_config_error(config.config),
               "the path of the LocaleConfig is not UTF-8\n");
#else
  EXPECT_STRNE(hydroid_res_locale_config_error(config.config), "");
#endif
  EXPECT_EQ(languagesOf(config.config), before);

  // And one that is read takes the error away.
  app.dir.write("한글.xml", "<locale-config/>");
  EXPECT_EQ(hydroid_res_locale_config_read_file(config.config, app.path("한글.xml").c_str()), 1)
      << hydroid_res_locale_config_error(config.config);
  EXPECT_STREQ(hydroid_res_locale_config_error(config.config), "");
  EXPECT_TRUE(languagesOf(config.config).empty());
}

// The resources have a copy of it from the next configuration on, until they are given another.
TEST(CApiLocaleConfig, IsTakenInByTheNextConfiguration) {
  const AppOfLanguages app;
  EXPECT_EQ(app.picked(), "es");  // of es, the only one the table has
  {
    const CLocaleConfig config;
    ASSERT_EQ(app.read(config, "@xml/a"), 1);
    EXPECT_EQ(hydroid_res_resources_set_locale_config(app.resources->resources, config.config), 1);
  }
  const auto language = [&] {
    return std::string(configurationOf(app.resources->resources).lang, 2);
  };
  EXPECT_EQ(language(), "es");
  EXPECT_EQ(app.picked(), "es");
  EXPECT_EQ(language(), "fr");  // both are read in now, fr first

  const CLocaleConfig none;
  EXPECT_EQ(hydroid_res_resources_set_locale_config(app.resources->resources, none.config), 1);
  EXPECT_EQ(language(), "fr");
  EXPECT_EQ(app.picked(), "default");  // of fr alone, the first of the configuration
  EXPECT_EQ(language(), "fr");
}

}  // namespace
}  // namespace hydroid::res
