#include "hydroid_res.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/FieldCount.h"
#include "hydroid/res/ColorStateList.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/FontFamily.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/Version.h"
#include "hydroid/res/XmlTree.h"

// Each function catches what the C++ API throws, which is only that it ran out of memory, as no
// exception may leave a C function: what calls it, C or Swift, cannot catch one.

namespace res = hydroid::res;

namespace hydroid::res {

struct TypedArrayAccess {
  // The text of a String of the attribute set, whole, where getString ends it at its first NUL.
  static const std::string& text(const TypedArray& array, const Value& value) {
    return array.strings_[value.index()];
  }
};

}  // namespace hydroid::res

struct hydroid_res_table {
  res::ResourceTable table;
  std::string error;  // what the last change has to tell, even of a folder that loaded
};

struct hydroid_res_resources {
  explicit hydroid_res_resources(const res::ResourceTable& t) : table(t), resources(t) {}

  const res::ResourceTable& table;
  res::Resources resources;
};

struct hydroid_res_locale_config {
  res::LocaleConfig config;
  // Its locales as language tags.
  std::vector<std::string> supported;
  std::optional<std::string> defaultLocale;
  std::string error;  // why the last read failed
};

struct hydroid_res_theme {
  res::Theme theme;
};

struct hydroid_res_typed_array {
  res::TypedArray array;
};

struct hydroid_res_color_state_list {
  res::ColorStateList list;
};

struct hydroid_res_font_family {
  res::FontFamily family;
};

namespace {

using res::Config;
using res::ValueKind;

// hydroid_res_config has a field for each of Config's, and the conversions below copy them all.
static_assert(res::detail::fieldCount<Config>() == 29,
              "a field added to Config goes in hydroid_res_config and in toC and fromC too");

// The numbers of the C API are those of the C++ one.
static_assert(HYDROID_RES_VALUE_NULL == static_cast<int>(ValueKind::Null));
static_assert(HYDROID_RES_VALUE_EMPTY == static_cast<int>(ValueKind::Empty));
static_assert(HYDROID_RES_VALUE_ID == static_cast<int>(ValueKind::Id));
static_assert(HYDROID_RES_VALUE_REFERENCE == static_cast<int>(ValueKind::Reference));
static_assert(HYDROID_RES_VALUE_ATTR_REF == static_cast<int>(ValueKind::AttrRef));
static_assert(HYDROID_RES_VALUE_STRING == static_cast<int>(ValueKind::String));
static_assert(HYDROID_RES_VALUE_STYLED_STRING == static_cast<int>(ValueKind::StyledString));
static_assert(HYDROID_RES_VALUE_COLOR == static_cast<int>(ValueKind::Color));
static_assert(HYDROID_RES_VALUE_DIMENSION == static_cast<int>(ValueKind::Dimension));
static_assert(HYDROID_RES_VALUE_FRACTION == static_cast<int>(ValueKind::Fraction));
static_assert(HYDROID_RES_VALUE_FLOAT == static_cast<int>(ValueKind::Float));
static_assert(HYDROID_RES_VALUE_INT == static_cast<int>(ValueKind::Int));
static_assert(HYDROID_RES_VALUE_BOOL == static_cast<int>(ValueKind::Bool));
static_assert(HYDROID_RES_VALUE_FILE == static_cast<int>(ValueKind::File));
static_assert(HYDROID_RES_VALUE_STYLE == static_cast<int>(ValueKind::Style));
static_assert(HYDROID_RES_VALUE_ARRAY == static_cast<int>(ValueKind::Array));
static_assert(HYDROID_RES_VALUE_PLURALS == static_cast<int>(ValueKind::Plurals));
static_assert(HYDROID_RES_VALUE_ATTR_DECL == static_cast<int>(ValueKind::AttrDecl));
static_assert(HYDROID_RES_VALUE_STYLEABLE_DECL == static_cast<int>(ValueKind::StyleableDecl));
static_assert(static_cast<int>(res::ColorFormat::Argb8) == 28 &&
              static_cast<int>(res::ColorFormat::Rgb4) == 31);
static_assert(static_cast<int>(res::IntFormat::Dec) == 16 &&
              static_cast<int>(res::IntFormat::Hex) == 17);
static_assert(static_cast<int>(res::FileType::Other) == 0 &&
              static_cast<int>(res::FileType::Xml) == 1 &&
              static_cast<int>(res::FileType::Png) == 2);

// No struct changes in 1.x, as a program compiled with an older hydroid_res.h has the size it had.
// Only hydroid_res_load_options says its own, and may grow (readOptions). Those with pointers are
// checked on 64-bit targets, which all lay them out the same. tests/CAbiTest.cpp has all of the
// ABI, and these are here too for a build without the tests, whose flags may lay a struct out
// otherwise.
constexpr bool k64Bit = sizeof(void*) == 8;
static_assert(sizeof(hydroid_res_value_kind) == 4);
static_assert(sizeof(hydroid_res_config) == 56);
static_assert(sizeof(hydroid_res_display_metrics) == 12);
static_assert(sizeof(hydroid_res_scaled_metrics) == 12);
static_assert(!k64Bit || sizeof(hydroid_res_value) == 64);
static_assert(!k64Bit || sizeof(hydroid_res_span) == 72);
static_assert(!k64Bit || sizeof(hydroid_res_span_attribute) == 32);
static_assert(!k64Bit || sizeof(hydroid_res_attribute) == 72);
static_assert(!k64Bit || sizeof(hydroid_res_attribute_set) == 88);
static_assert(!k64Bit || sizeof(hydroid_res_xml_node) == 24);
static_assert(!k64Bit || sizeof(hydroid_res_xml_info) == 72);
static_assert(!k64Bit || sizeof(hydroid_res_xml_attribute) == 104);
static_assert(!k64Bit || sizeof(hydroid_res_xml_namespace) == 40);
static_assert(!k64Bit || sizeof(hydroid_res_font) == 64);
static_assert(!k64Bit || sizeof(hydroid_res_font_provider) == 72);

// And on 32-bit targets, as an Apple Watch of arm64_32 is, which the XCFramework is for too. No
// field is larger than a pointer there, so those all lay them out the same as well.
static_assert(k64Bit || sizeof(hydroid_res_value) == 36);
static_assert(k64Bit || sizeof(hydroid_res_span) == 36);
static_assert(k64Bit || sizeof(hydroid_res_span_attribute) == 16);
static_assert(k64Bit || sizeof(hydroid_res_attribute) == 40);
static_assert(k64Bit || sizeof(hydroid_res_attribute_set) == 48);
static_assert(k64Bit || sizeof(hydroid_res_xml_node) == 12);
static_assert(k64Bit || sizeof(hydroid_res_xml_info) == 40);
static_assert(k64Bit || sizeof(hydroid_res_xml_attribute) == 56);
static_assert(k64Bit || sizeof(hydroid_res_xml_namespace) == 20);
static_assert(k64Bit || sizeof(hydroid_res_font) == 40);
static_assert(k64Bit || sizeof(hydroid_res_font_provider) == 36);

template <size_t N>
void copyChars(const char (&from)[N], std::array<char, N>& to) {
  std::memcpy(to.data(), from, N);
}
template <size_t N>
void copyChars(const std::array<char, N>& from, char (&to)[N]) {
  std::memcpy(to, from.data(), N);
}

Config fromC(const hydroid_res_config& c) {
  Config out;
  out.mcc = c.mcc;
  out.mnc = c.mnc;
  copyChars(c.lang, out.lang);
  copyChars(c.region, out.region);
  copyChars(c.script, out.script);
  copyChars(c.variant, out.variant);
  out.grammaticalGender = static_cast<res::GrammaticalGender>(c.grammatical_gender);
  out.layoutDir = static_cast<res::LayoutDir>(c.layout_dir);
  out.smallestWidthDp = c.smallest_width_dp;
  out.widthDp = c.width_dp;
  out.heightDp = c.height_dp;
  out.screenSize = static_cast<res::ScreenSize>(c.screen_size);
  out.screenLong = static_cast<res::ScreenLong>(c.screen_long);
  out.screenRound = static_cast<res::ScreenRound>(c.screen_round);
  out.wideColorGamut = static_cast<res::WideColorGamut>(c.wide_color_gamut);
  out.hdr = static_cast<res::Hdr>(c.hdr);
  out.orientation = static_cast<res::Orientation>(c.orientation);
  out.uiModeType = static_cast<res::UiModeType>(c.ui_mode_type);
  out.uiModeNight = static_cast<res::UiModeNight>(c.ui_mode_night);
  out.density = c.density;
  out.touchscreen = static_cast<res::Touchscreen>(c.touchscreen);
  out.keysHidden = static_cast<res::KeysHidden>(c.keys_hidden);
  out.keyboard = static_cast<res::Keyboard>(c.keyboard);
  out.navHidden = static_cast<res::NavHidden>(c.nav_hidden);
  out.navigation = static_cast<res::Navigation>(c.navigation);
  out.screenWidth = c.screen_width;
  out.screenHeight = c.screen_height;
  out.sdkVersion = c.sdk_version;
  out.minorVersion = c.minor_version;
  return out;
}

hydroid_res_config toC(const Config& c) {
  hydroid_res_config out{};
  out.mcc = c.mcc;
  out.mnc = c.mnc;
  copyChars(c.lang, out.lang);
  copyChars(c.region, out.region);
  copyChars(c.script, out.script);
  copyChars(c.variant, out.variant);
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

// A C API node is the bytes of an XmlNode, which is of the same members.
static_assert(sizeof(hydroid_res_xml_node) == sizeof(res::XmlNode) &&
              alignof(hydroid_res_xml_node) == alignof(res::XmlNode) &&
              std::is_trivially_copyable_v<res::XmlNode>);

res::XmlNode fromC(const hydroid_res_xml_node& node) {
  res::XmlNode out;
  std::memcpy(static_cast<void*>(&out), &node, sizeof out);
  return out;
}

int giveNode(const res::XmlNode& node, hydroid_res_xml_node* out) {
  *out = hydroid_res_xml_node{};
  if (!node) return 0;
  std::memcpy(out, &node, sizeof *out);
  return 1;
}

// `s` is a whole string, which ends with a NUL, of the table or of a font family, or an empty one.
void setString(const char*& data, size_t& length, std::string_view s) {
  data = s.empty() ? "" : s.data();
  length = s.size();
}

void setOptional(const char*& data, size_t& length, const std::optional<std::string>& s) {
  data = s ? s->c_str() : nullptr;
  length = s ? s->size() : 0;
}

void setString(hydroid_res_value& out, std::string_view s) {
  out.string = s.data();
  out.string_length = s.size();
}

// The spans of a StyledString are where a File has its `inlined`, which mean nothing for its kind:
// so a value has them itself, whichever function gave it, and the struct is that of 1.0. A program
// that reads them as numbers all the same reads nothing past them.
static_assert(alignof(res::Span) == alignof(uint32_t) && sizeof(res::Span) >= sizeof(uint32_t));

void setSpans(hydroid_res_value& out, const res::List<res::Span>& spans) {
  if (spans.empty()) return;
  out.inlined = reinterpret_cast<const uint32_t*>(spans.data());
  out.inlined_count = spans.size();
}

// The span at `index` of `value`, or nullptr.
const res::Span* spanOf(const hydroid_res_value& value, size_t index) {
  if (index >= hydroid_res_value_span_count(&value)) return nullptr;
  return reinterpret_cast<const res::Span*>(value.inlined) + index;
}

// A place in a text, in both units.
struct Place {
  size_t utf16 = 0;
  size_t utf8 = 0;
};

// Sets `at`, a place in `text` between two characters, to the next, unless that is past `units`
// UTF-16 units or `at` is the end. Whether it did. A .hrt file may have a text that is no UTF-8,
// of which a character is a byte and all of 0x80 to 0xbf that follow, however many.
bool nextCharacter(std::string_view text, size_t units, Place& at) {
  if (at.utf8 >= text.size()) return false;
  // A character of 4 bytes is past U+FFFF, and so two units.
  const size_t more = static_cast<unsigned char>(text[at.utf8]) >= 0xf0 ? 2 : 1;
  if (at.utf16 + more > units) return false;
  at.utf16 += more;
  do {
    at.utf8++;
  } while (at.utf8 < text.size() && (static_cast<unsigned char>(text[at.utf8]) & 0xc0) == 0x80);
  return true;
}

// The place `units` UTF-16 units into `text`, or the last one before it that is between two
// characters, or at the end of the text. It counts from `at`, which is not after it.
Place placeAt(std::string_view text, size_t units, Place at = {}) {
  while (nextCharacter(text, units, at)) {
  }
  return at;
}

// How often a table may have changed, which takes the memory of its texts for others (addTo).
std::atomic<uint64_t> tableChanges{0};

// What this thread read last of a styled string, so that to read one tag or attribute after another
// does not count through all the text, or all the tag, for each (#477). Both are known by where
// they are, which is of the same bytes until a table changes: what is there after one went was put
// there by adding to another.
struct LastRead {
  // A text of no more bytes than this is counted through each time, and leaves here what is.
  static constexpr size_t kStride = 256;

  const char* text = nullptr;
  uint64_t textChanges = 0;
  size_t length = 0;  // up to its first NUL
  // The start of the text, each first place that is kStride bytes or more after the one before, and
  // the end. By bytes, and not by units, so that from one on to any place before the next there are
  // fewer bytes than that, also of a character of very many.
  std::vector<Place> places;

  const char* tag = nullptr;
  uint64_t tagChanges = 0;
  size_t index = 0;  // of an attribute of the tag
  size_t at = 0;     // where readAttribute reads it from
};
thread_local LastRead lastRead;

// Where a tag is from `first` up to and not with `end`, in UTF-16 units, in the text at `string`,
// whose end is at its first NUL, as that of Android's String is.
std::pair<Place, Place> placesOf(const char* string, uint32_t first, uint32_t end) {
  LastRead& last = lastRead;
  const uint64_t changes = tableChanges.load();
  if (last.text != string || last.textChanges != changes) {
    const std::string_view text = string;
    const auto count = [&] {
      const Place from = placeAt(text, first);
      return std::pair(from, end > first ? placeAt(text, end, from) : from);
    };
    if (text.size() <= LastRead::kStride) return count();
    last.text = nullptr;
    last.places.clear();
    try {
      Place at;
      last.places.push_back(at);
      while (nextCharacter(text, SIZE_MAX, at)) {
        if (at.utf8 - last.places.back().utf8 >= LastRead::kStride || at.utf8 == text.size()) {
          last.places.push_back(at);
        }
      }
    } catch (...) {
      return count();  // there is no memory for them
    }
    last.text = string;
    last.textChanges = changes;
    last.length = text.size();
  }
  const auto place = [&](uint32_t units) {
    // The last that is not after it, which there is, as the first is 0.
    const auto after = std::upper_bound(last.places.begin(), last.places.end(), units,
                                        [](uint32_t of, const Place& at) { return of < at.utf16; });
    return placeAt({string, last.length}, units, *(after - 1));
  };
  const Place from = place(first);
  return {from, end > first ? place(end) : from};
}

// Reads the attribute of `tag`, a Span::name, that the ';' at `at` starts into `out`, and sets `at`
// to the ';' after it, or to npos. False if there is none.
bool readAttribute(std::string_view tag, size_t& at, hydroid_res_span_attribute& out) {
  if (at == std::string_view::npos) return false;
  const size_t equals = tag.find('=', at);
  if (equals == std::string_view::npos) return false;
  // As Android's StringBlock, which looks for ";color=" in a tag, so that a name starts at the last
  // ';' before the '='. Of an <annotation> alone it takes all that is before the '='.
  constexpr std::string_view annotation = "annotation;";
  if (tag.substr(0, annotation.size()) != annotation) at = tag.rfind(';', equals);
  const std::string_view name = tag.substr(at + 1, equals - at - 1);
  at = tag.find(';', equals);
  const std::string_view value =
      tag.substr(equals + 1, at == std::string_view::npos ? at : at - equals - 1);
  out = {name.data(), name.size(), value.data(), value.size()};
  return true;
}

// `value`, which points into the pools of `package`.
hydroid_res_value toC(const res::Package* package, const res::Value& value) {
  hydroid_res_value out{};
  out.kind = static_cast<hydroid_res_value_kind>(value.kind());
  switch (value.kind()) {
    case ValueKind::Reference:
    case ValueKind::AttrRef: out.data = value.ref(); break;
    case ValueKind::Color:
      out.data = value.argb();
      out.format = static_cast<uint8_t>(value.colorFormat());
      break;
    case ValueKind::Int:
      out.data = static_cast<uint32_t>(value.intValue());
      out.format = static_cast<uint8_t>(value.intFormat());
      break;
    case ValueKind::Bool: out.data = value.boolValue() ? 1 : 0; break;
    case ValueKind::Float: {
      const float f = value.floatValue();
      static_assert(sizeof f == sizeof out.data);
      std::memcpy(&out.data, &f, sizeof f);
      break;
    }
    case ValueKind::Dimension:
    case ValueKind::Fraction: out.data = value.complexData(); break;
    case ValueKind::String:
      if (package) setString(out, package->strings[value.index()]);
      break;
    case ValueKind::StyledString:
      if (package) {
        const res::StyledString& styled = package->styledStrings[value.index()];
        setString(out, styled.text);
        setSpans(out, styled.spans);
      }
      break;
    case ValueKind::File:
      if (package) {
        const res::FileRef& file = package->files[value.index()];
        setString(out, file.path);
        out.format = static_cast<uint8_t>(file.type);
        out.source = file.source.c_str();
        out.source_length = file.source.size();
        if (!file.inlined.empty()) {
          out.inlined = file.inlined.data();
          out.inlined_count = file.inlined.size();
        }
      }
      break;
    case ValueKind::Null:
    case ValueKind::Empty:
    case ValueKind::Id:
    case ValueKind::Style:
    case ValueKind::Array:
    case ValueKind::Plurals:
    case ValueKind::AttrDecl:
    case ValueKind::StyleableDecl: break;
  }
  return out;
}

// A value that can be written in an XML file; nullopt for any other. The text of a String is left
// to the caller.
std::optional<res::Value> fromC(const hydroid_res_value& v) {
  // C may give any number, and to read one past the enum's as the enum is undefined.
  std::underlying_type_t<hydroid_res_value_kind> kind;
  static_assert(sizeof kind == sizeof v.kind);
  std::memcpy(&kind, &v.kind, sizeof kind);
  switch (kind) {
    case HYDROID_RES_VALUE_NULL: return res::Value::null();
    case HYDROID_RES_VALUE_EMPTY: return res::Value::empty();
    case HYDROID_RES_VALUE_ID: return res::Value::id();
    case HYDROID_RES_VALUE_REFERENCE:
      if (v.data == 0) return std::nullopt;
      return res::Value::reference(v.data);
    case HYDROID_RES_VALUE_ATTR_REF:
      if (v.data == 0) return std::nullopt;
      return res::Value::attrRef(v.data);
    case HYDROID_RES_VALUE_STRING: return res::Value::string(0);
    case HYDROID_RES_VALUE_COLOR:
      return res::Value::color(v.data, v.format >= 28 && v.format <= 31
                                           ? static_cast<res::ColorFormat>(v.format)
                                           : res::ColorFormat::Argb8);
    case HYDROID_RES_VALUE_DIMENSION: return res::Value::dimensionFromComplex(v.data);
    case HYDROID_RES_VALUE_FRACTION: return res::Value::fractionFromComplex(v.data);
    case HYDROID_RES_VALUE_FLOAT: {
      float f;
      std::memcpy(&f, &v.data, sizeof f);
      return res::Value::floating(f);
    }
    case HYDROID_RES_VALUE_INT:
      return res::Value::integer(static_cast<int32_t>(v.data),
                                 v.format == 17 ? res::IntFormat::Hex : res::IntFormat::Dec);
    case HYDROID_RES_VALUE_BOOL: return res::Value::boolean(v.data != 0);
    default: return std::nullopt;
  }
}

res::DisplayMetrics fromC(const hydroid_res_display_metrics& m) {
  return {m.density, m.scaled_density, m.xdpi};
}

// As DisplayMetrics::forDensity.
res::DisplayMetrics fromC(const hydroid_res_scaled_metrics& m) {
  return {m.density, m.density * (m.font_scale != 0 ? m.font_scale : 1.0f), m.xdpi,
          res::FontScaleConverter::forScale(m.font_scale)};
}

// Writes what `get`, a get function of TypedArray, gives for `index` and `args` to `out`, if there
// is one, which TypedArray itself does not check `index` for.
template <typename U, typename Get, typename... Args>
int give(const hydroid_res_typed_array* array, size_t index, U* out, Get get, const Args&... args) {
  if (index >= array->array.size()) return 0;
  const auto value = (array->array.*get)(index, args...);
  if (!value) return 0;
  *out = *value;
  return 1;
}

// Writes what `get`, given where the generation goes, gives to `out`: 1 if there is one, 0 if not,
// and -1 if there is no memory for it.
template <typename U, typename Get>
int giveOf(U* out, uint32_t* generation, Get get) {
  uint32_t of = 0;
  try {
    auto value = get(&of);
    if (generation) *generation = of;
    if (!value) return 0;
    *out = *value;
    return 1;
  } catch (...) {
    return -1;
  }
}

// The same of an object of the C API, a `T` made of what `get` gives, which the caller destroys.
template <typename T, typename Get>
int giveNew(T** out, uint32_t* generation, Get get) {
  *out = nullptr;
  uint32_t of = 0;
  try {
    auto value = get(&of);
    if (value) *out = new T{std::move(*value)};
    if (generation) *generation = of;
    return *out ? 1 : 0;
  } catch (...) {
    return -1;
  }
}

// Reads the options within the size of `given` into `out`, which has the others as 0. False, with
// why in `error`, for a size that cannot be one, or an option that is not known here.
bool readOptions(const hydroid_res_load_options* given, hydroid_res_load_options& out,
                 std::string& error) {
  // By its bytes, as there may be fewer of them than the struct has here.
  const char* const bytes = reinterpret_cast<const char*>(given);
  out = hydroid_res_load_options{};
  // Every field, so that it fails to build once there are more: one added is read here too. It must
  // start at the sizeof the struct had before, or later, and not in its padding, which a program
  // compiled with that struct sets to nothing. Nor may there be padding anywhere past that sizeof,
  // before the field, between two or at the end, on a 32-bit target too: a library from before the
  // field reads it as options, and a compiler may leave it other than 0. A field that must be 0
  // fills it.
  auto& [size, featureFlags, minSdk] = out;
  std::memcpy(&size, bytes, sizeof size);
  if (out.size < sizeof out.size) {
    error = "the size of the hydroid_res_load_options is " + std::to_string(out.size) +
            ": set it to its sizeof";
    return false;
  }
  const auto read = [&](auto& field, size_t offset) {
    if (offset + sizeof field <= out.size) std::memcpy(&field, bytes + offset, sizeof field);
  };
  read(featureFlags, offsetof(hydroid_res_load_options, feature_flags));
  read(minSdk, offsetof(hydroid_res_load_options, min_sdk));
  for (size_t i = sizeof out; i < out.size; i++) {
    if (bytes[i] == 0) continue;
    error = std::string("the hydroid_res_load_options has an option that hydroid-res ") +
            res::version() + " does not know, at byte " + std::to_string(i);
    return false;
  }
  return true;
}

// What addPackage said, as hydroid_res_table_error gives it. The lines are the same in any
// locale.
std::string describeErrors(const std::vector<res::Diagnostic>& errors) {
  std::ostringstream out;
  // A stream that runs out of memory only stops writing, unless it is told to throw.
  out.exceptions(std::ios_base::badbit);
  out.imbue(std::locale::classic());
  for (const res::Diagnostic& d : errors) out << d << '\n';
  return out.str();
}

// Loads something by `load`, which is given where its errors go: 1 if it loads, and 0 if not, with
// why in `error`, which also has what `load` tells of a folder that loads. Once `load` has loaded
// it, it is 1 whatever fails after.
template <typename F>
int loadTelling(std::string& error, F&& load) {
  error.clear();
  bool loaded = false;
  try {
    std::vector<res::Diagnostic> errors;
    loaded = load(&errors);
    if (!errors.empty()) error = describeErrors(errors);
  } catch (...) {
    // Out of memory, for the load or for the text of what it tells, so the error may not fit
    // either; one that does says so.
    try {
      error = "out of memory\n";
    } catch (...) {
    }
  }
  return loaded ? 1 : 0;
}

// The same of `what`, the folder or file at `from`, whose path `load` is given too.
template <typename F>
int loadFrom(std::string& error, const char* what, const char* from, F&& load) {
  return loadTelling(error, [&](std::vector<res::Diagnostic>* errors) {
    // A path that is not UTF-8 names nothing: u8path throws on it on Windows, and elsewhere
    // takes its bytes as they are, which is a path of its own.
    std::filesystem::path path;
    try {
      path = std::filesystem::u8path(from);
    } catch (const std::system_error&) {
      errors->push_back({{}, 0, std::string("the path of the ") + what + " is not UTF-8"});
      return false;
    }
    return load(path, errors);
  });
}

// The same into `table`, whose error it is, to add to what is there or to replace some of it. Every
// text of a table is made here or in changeData, so that LastRead is of none that was before.
template <typename F>
int addTo(hydroid_res_table* table, const char* what, const char* from, F&& add) {
  const int added = loadFrom(table->error, what, from, std::forward<F>(add));
  tableChanges++;
  return added;
}

// The same of a .hrt file in memory: `change` is given the bytes at `data`, which hold `release`,
// or a copy of them if that is null.
template <typename F>
int changeData(hydroid_res_table* table, const void* data, size_t size, int relink,
               void (*release)(void*), void* context, F&& change) {
  const int changed = loadTelling(table->error, [&](std::vector<res::Diagnostic>* errors) {
    res::HrtOptions options;
    options.relink = relink != 0;
    if (release) {
      // That calls it too where there is no memory for the shared_ptr, and where `data` is null.
      std::shared_ptr<const void> given(data,
                                        [release, context](const void*) { release(context); });
      return change(std::move(given), size, options, errors);
    }
    // Not of more than a .hrt file may have, which is refused by its size alone, as by a -1.
    const bool read = data && size <= std::numeric_limits<int32_t>::max();
    const auto* const bytes = static_cast<const char*>(data);
    const auto copy = std::make_shared<const std::vector<char>>(bytes, bytes + (read ? size : 0));
    std::shared_ptr<const void> given(copy, data ? copy->data() : nullptr);
    return change(std::move(given), size, options, errors);
  });
  tableChanges++;
  return changed;
}

// The language tag that parseLanguageTag makes `locale` of, a locale alone.
std::string languageTag(const Config& locale) {
  std::string tag;
  const auto add = [&](const auto& chars) {
    const std::string_view part(chars.data(), chars.size());
    if (part[0] == '\0') return;
    if (!tag.empty()) tag += '-';
    tag += part.substr(0, part.find('\0'));
  };
  add(locale.lang);
  add(locale.script);
  add(locale.region);
  add(locale.variant);
  return tag;
}

// Puts what was read in `into`, all of it or, if there is no memory for it, nothing: whether there
// is any.
bool take(std::optional<res::LocaleConfig> read, hydroid_res_locale_config* into) {
  if (!read) return false;
  std::vector<std::string> supported;
  supported.reserve(read->supported.size());
  for (const Config& locale : read->supported) supported.push_back(languageTag(locale));
  std::optional<std::string> defaultLocale;
  if (read->defaultLocale) defaultLocale = languageTag(*read->defaultLocale);
  into->config = std::move(*read);
  into->supported = std::move(supported);
  into->defaultLocale = std::move(defaultLocale);
  return true;
}

}  // namespace

extern "C" {

const char* hydroid_res_version(void) { return res::version(); }

hydroid_res_table* hydroid_res_table_create(void) {
  try {
    return new hydroid_res_table();
  } catch (...) {
    return nullptr;
  }
}

void hydroid_res_table_destroy(hydroid_res_table* table) { delete table; }

int hydroid_res_table_add_package(hydroid_res_table* table, const char* folder, const char* name,
                                  uint8_t id) {
  return hydroid_res_table_add_package_with_flags(table, folder, name, id, nullptr);
}

int hydroid_res_table_add_package_with_flags(hydroid_res_table* table, const char* folder,
                                             const char* name, uint8_t id, const char* flags) {
  hydroid_res_load_options options{};
  options.size = sizeof options;
  options.feature_flags = flags;
  return hydroid_res_table_add_package_with_options(table, folder, name, id, &options);
}

int hydroid_res_table_add_package_with_options(hydroid_res_table* table, const char* folder,
                                               const char* name, uint8_t id,
                                               const hydroid_res_load_options* options) {
  return addTo(table, "res/ folder", folder,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 res::LoadOptions with;
                 if (options) {
                   hydroid_res_load_options of;
                   std::string why;
                   if (!readOptions(options, of, why) ||
                       (of.feature_flags &&
                        !res::parseFeatureFlags(of.feature_flags, with.featureFlags, &why))) {
                     errors->push_back({{}, 0, why});
                     return false;
                   }
                   with.minSdk = of.min_sdk;
                 }
                 return table->table.addPackage(path, name, id, with, errors);
               });
}

int hydroid_res_table_add_framework(hydroid_res_table* table, const char* folder) {
  return addTo(table, "res/ folder", folder,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 return table->table.addFramework(path, errors);
               });
}

int hydroid_res_table_add_hrt(hydroid_res_table* table, const char* file) {
  return addTo(table, ".hrt file", file,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 return table->table.addHrt(path, errors);
               });
}

int hydroid_res_table_add_hrt_relinked(hydroid_res_table* table, const char* file) {
  return addTo(table, ".hrt file", file,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 res::HrtOptions options;
                 options.relink = true;
                 return table->table.addHrt(path, options, errors);
               });
}

int hydroid_res_table_add_hrt_data(hydroid_res_table* table, const void* data, size_t size,
                                   int relink, void (*release)(void*), void* context) {
  return changeData(table, data, size, relink, release, context,
                    [&](auto&& bytes, size_t count, const auto& options, auto* errors) {
                      return table->table.addHrt(std::move(bytes), count, options, errors);
                    });
}

const char* hydroid_res_table_error(const hydroid_res_table* table) { return table->error.c_str(); }

int hydroid_res_table_remove_package(hydroid_res_table* table, const char* name) {
  const int removed = loadTelling(table->error, [&](std::vector<res::Diagnostic>* errors) {
    return table->table.removePackage(name, errors);
  });
  tableChanges++;
  return removed;
}

int hydroid_res_table_replace_hrt(hydroid_res_table* table, const char* file) {
  return addTo(table, ".hrt file", file,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 return table->table.replaceHrt(path, errors);
               });
}

int hydroid_res_table_replace_hrt_relinked(hydroid_res_table* table, const char* file) {
  return addTo(table, ".hrt file", file,
               [&](const auto& path, std::vector<res::Diagnostic>* errors) {
                 res::HrtOptions options;
                 options.relink = true;
                 return table->table.replaceHrt(path, options, errors);
               });
}

int hydroid_res_table_replace_hrt_data(hydroid_res_table* table, const void* data, size_t size,
                                       int relink, void (*release)(void*), void* context) {
  return changeData(table, data, size, relink, release, context,
                    [&](auto&& bytes, size_t count, const auto& options, auto* errors) {
                      return table->table.replaceHrt(std::move(bytes), count, options, errors);
                    });
}

hydroid_res_table* hydroid_res_table_copy(const hydroid_res_table* table) {
  try {
    return new hydroid_res_table{table->table, {}};
  } catch (...) {
    return nullptr;
  }
}

uint32_t hydroid_res_table_find(const hydroid_res_table* table, const char* name,
                                const char* default_package) {
  try {
    return table->table.find(name, default_package ? default_package : std::string_view())
        .value_or(0);
  } catch (...) {
    return 0;
  }
}

int hydroid_res_table_name(const hydroid_res_table* table, uint32_t id, const char** package,
                           const char** type, const char** entry) {
  *package = *type = *entry = nullptr;
  // As ResourceTable::nameOf, whose string has them in one.
  const res::Entry* of = table->table.entry(id);
  if (!of) return 0;
  const res::Package* in = table->table.package(res::packageId(id));
  *package = in->name.c_str();
  *type = res::toString(in->typeWithId(res::typeId(id))->type);
  *entry = of->name.c_str();
  return 1;
}

int hydroid_res_table_styleable(const hydroid_res_table* table, uint32_t id, const uint32_t** attrs,
                                size_t* count) {
  *attrs = nullptr;
  *count = 0;
  // A <declare-styleable> is of the default configuration in any folder, and that comes first.
  const res::Entry* entry = table->table.entry(id);
  if (!entry || entry->candidates.empty()) return 0;
  const res::Value& value = entry->candidates.front().value;
  if (value.kind() != ValueKind::StyleableDecl) return 0;
  const res::List<res::ResId>& of =
      table->table.package(res::packageId(id))->styleables[value.index()].attrs;
  if (!of.empty()) *attrs = of.data();
  *count = of.size();
  return 1;
}

size_t hydroid_res_value_span_count(const hydroid_res_value* value) {
  return value->kind == HYDROID_RES_VALUE_STYLED_STRING ? value->inlined_count : 0;
}

int hydroid_res_value_span(const hydroid_res_value* value, size_t index, hydroid_res_span* out) {
  *out = hydroid_res_span{};
  const res::Span* span = spanOf(*value, index);
  if (!span) return 0;
  const std::string_view tag = span->name;
  setString(out->tag, out->tag_length, tag);
  setString(out->name, out->name_length, tag.substr(0, tag.find(';')));
  hydroid_res_span_attribute attribute;
  for (size_t at = tag.find(';'); readAttribute(tag, at, attribute);) out->attribute_count++;

  // The last unit is in it: a tag with nothing in it at the start of the text has 0xffffffff.
  const auto [from, to] = placesOf(value->string, span->firstChar, span->lastChar + 1);
  out->utf16_start = from.utf16;
  out->utf16_end = to.utf16;
  out->utf8_start = from.utf8;
  out->utf8_end = to.utf8;
  return 1;
}

int hydroid_res_value_span_attribute(const hydroid_res_value* value, size_t span, size_t index,
                                     hydroid_res_span_attribute* out) {
  *out = hydroid_res_span_attribute{};
  const res::Span* of = spanOf(*value, span);
  if (!of) return 0;
  const std::string_view tag = of->name;
  LastRead& last = lastRead;
  const uint64_t changes = tableChanges.load();
  if (last.tag != tag.data() || last.tagChanges != changes || last.index > index) {
    last.tag = tag.data();
    last.tagChanges = changes;
    last.index = 0;
    last.at = tag.find(';');
  }
  hydroid_res_span_attribute attribute;
  for (size_t at = last.at; readAttribute(tag, at, attribute); last.index++, last.at = at) {
    if (last.index < index) continue;
    *out = attribute;
    return 1;
  }
  return 0;
}

float hydroid_res_complex_to_dimension(uint32_t data, const hydroid_res_display_metrics* metrics) {
  return res::complexToDimension(data, fromC(*metrics));
}

int32_t hydroid_res_complex_to_dimension_pixel_offset(uint32_t data,
                                                      const hydroid_res_display_metrics* metrics) {
  return res::complexToDimensionPixelOffset(data, fromC(*metrics));
}

int32_t hydroid_res_complex_to_dimension_pixel_size(uint32_t data,
                                                    const hydroid_res_display_metrics* metrics) {
  return res::complexToDimensionPixelSize(data, fromC(*metrics));
}

float hydroid_res_complex_to_dimension_scaled(uint32_t data,
                                              const hydroid_res_scaled_metrics* metrics) {
  return res::complexToDimension(data, fromC(*metrics));
}

int32_t hydroid_res_complex_to_dimension_pixel_offset_scaled(
    uint32_t data, const hydroid_res_scaled_metrics* metrics) {
  return res::complexToDimensionPixelOffset(data, fromC(*metrics));
}

int32_t hydroid_res_complex_to_dimension_pixel_size_scaled(
    uint32_t data, const hydroid_res_scaled_metrics* metrics) {
  return res::complexToDimensionPixelSize(data, fromC(*metrics));
}

float hydroid_res_apply_dimension_scaled(uint32_t unit, float value,
                                         const hydroid_res_scaled_metrics* metrics) {
  if (unit > static_cast<uint32_t>(res::DimUnit::Mm)) return 0;
  return res::applyDimension(static_cast<res::DimUnit>(unit), value, fromC(*metrics));
}

float hydroid_res_derive_dimension_scaled(uint32_t unit, float pixels,
                                          const hydroid_res_scaled_metrics* metrics) {
  if (unit > static_cast<uint32_t>(res::DimUnit::Mm)) return 0;
  return res::deriveDimension(static_cast<res::DimUnit>(unit), pixels, fromC(*metrics));
}

float hydroid_res_complex_to_fraction(uint32_t data, float base, float parent_base) {
  return res::complexToFraction(data, base, parent_base);
}

hydroid_res_resources* hydroid_res_resources_create(const hydroid_res_table* table) {
  try {
    return new hydroid_res_resources(table->table);
  } catch (...) {
    return nullptr;
  }
}

void hydroid_res_resources_destroy(hydroid_res_resources* resources) { delete resources; }

int hydroid_res_resources_set_configuration(hydroid_res_resources* resources,
                                            const hydroid_res_config* device,
                                            const char* const* locales, size_t locale_count) {
  try {
    std::vector<Config> tags;
    tags.reserve(locale_count);
    for (size_t i = 0; i < locale_count; i++) {
      const std::optional<Config> locale = res::parseLanguageTag(locales[i]);
      if (!locale) return 0;
      tags.push_back(*locale);
    }
    resources->resources.setConfiguration(fromC(*device), tags);
    return 1;
  } catch (...) {
    // setConfiguration changes nothing if it throws (Resources.cpp).
    return -1;
  }
}

// Both take in a change of the table, which allocates (Resources.cpp, syncWithTable).
int hydroid_res_resources_configuration(const hydroid_res_resources* resources,
                                        hydroid_res_config* out) {
  try {
    *out = toC(resources->resources.configuration());
    return 1;
  } catch (...) {
    return -1;
  }
}

int hydroid_res_resources_generation(const hydroid_res_resources* resources, uint32_t* out) {
  try {
    *out = resources->resources.generation();
    return 1;
  } catch (...) {
    return -1;
  }
}

int hydroid_res_resources_value(const hydroid_res_resources* resources, uint32_t id,
                                hydroid_res_value* out, uint32_t* generation) {
  return hydroid_res_resources_value_for_density(resources, id, 0, out, generation);
}

int hydroid_res_resources_value_for_density(const hydroid_res_resources* resources, uint32_t id,
                                            uint16_t density, hydroid_res_value* out,
                                            uint32_t* generation) {
  const res::Candidate* candidate;
  uint32_t of = 0;
  try {
    candidate = resources->resources.candidateForDensity(id, density, &of);
  } catch (...) {
    return -1;
  }
  if (generation) *generation = of;
  if (!candidate) {
    *out = hydroid_res_value{};
    return 0;
  }
  *out = toC(resources->table.package(res::packageId(id)), candidate->value);
  return 1;
}

int hydroid_res_resources_resolved_value(const hydroid_res_resources* resources, uint32_t id,
                                         uint16_t density, hydroid_res_value* out,
                                         uint32_t* resolved_id, uint32_t* generation) {
  std::optional<res::ResolvedValue> found;
  uint32_t of = 0;
  try {
    found = resources->resources.getValue(id, density, &of);
  } catch (...) {
    return -1;
  }
  if (generation) *generation = of;
  if (resolved_id) *resolved_id = found ? found->id : 0;
  *out = found ? toC(found->package, found->value) : hydroid_res_value{};
  return found ? 1 : 0;
}

int hydroid_res_resources_quantity_text(const hydroid_res_resources* resources, uint32_t id,
                                        int32_t quantity, hydroid_res_value* out,
                                        uint32_t* resolved_id, uint32_t* generation) {
  std::optional<res::ResolvedValue> found;
  uint32_t of = 0;
  try {
    found = resources->resources.getQuantityText(id, quantity, &of);
  } catch (...) {
    return -1;
  }
  if (generation) *generation = of;
  if (resolved_id) *resolved_id = found ? found->id : 0;
  *out = found ? toC(found->package, found->value) : hydroid_res_value{};
  return found ? 1 : 0;
}

hydroid_res_locale_config* hydroid_res_locale_config_create(void) {
  try {
    return new hydroid_res_locale_config();
  } catch (...) {
    return nullptr;
  }
}

void hydroid_res_locale_config_destroy(hydroid_res_locale_config* config) { delete config; }

int hydroid_res_locale_config_read_file(hydroid_res_locale_config* config, const char* file) {
  return loadFrom(config->error, "LocaleConfig", file,
                  [&](const std::filesystem::path& path, std::vector<res::Diagnostic>* errors) {
                    return take(res::parseLocaleConfig(path, errors), config);
                  });
}

int hydroid_res_locale_config_read_resource(hydroid_res_locale_config* config,
                                            const hydroid_res_resources* resources, uint32_t id) {
  return loadTelling(config->error, [&](std::vector<res::Diagnostic>* errors) {
    return take(res::getLocaleConfig(resources->resources, id, errors), config);
  });
}

const char* hydroid_res_locale_config_error(const hydroid_res_locale_config* config) {
  return config->error.c_str();
}

size_t hydroid_res_locale_config_count(const hydroid_res_locale_config* config) {
  return config->supported.size();
}

const char* hydroid_res_locale_config_locale(const hydroid_res_locale_config* config,
                                             size_t index) {
  return index < config->supported.size() ? config->supported[index].c_str() : nullptr;
}

const char* hydroid_res_locale_config_default_locale(const hydroid_res_locale_config* config) {
  return config->defaultLocale ? config->defaultLocale->c_str() : nullptr;
}

int hydroid_res_resources_set_locale_config(hydroid_res_resources* resources,
                                            const hydroid_res_locale_config* config) {
  try {
    resources->resources.setLocaleConfig(config->config);
    return 1;
  } catch (...) {
    return -1;
  }
}

int hydroid_res_resources_xml(const hydroid_res_resources* resources, uint32_t id, uint16_t density,
                              hydroid_res_xml_node* out, uint32_t* resolved_id,
                              uint32_t* generation) {
  std::optional<res::ResolvedValue> found;
  uint32_t of = 0;
  try {
    found = resources->resources.getValue(id, density, &of);
  } catch (...) {
    return -1;
  }
  if (generation) *generation = of;
  const res::XmlNode root = found ? res::xmlRoot(*found->package, found->value) : res::XmlNode();
  if (resolved_id) *resolved_id = root ? found->id : 0;
  return giveNode(root, out);
}

void hydroid_res_xml_node_info(hydroid_res_xml_node node, hydroid_res_xml_info* out) {
  const res::XmlNode of = fromC(node);
  *out = hydroid_res_xml_info{};
  out->is_text = of.isText() ? 1 : 0;
  out->line = of.line();
  setString(out->ns, out->ns_length, of.ns());
  setString(out->name, out->name_length, of.name());
  setString(out->text, out->text_length, of.text());
  out->attribute_count = of.attributeCount();
  out->namespace_count = of.namespaceCount();
}

int hydroid_res_xml_node_parent(hydroid_res_xml_node node, hydroid_res_xml_node* out) {
  return giveNode(fromC(node).parent(), out);
}

int hydroid_res_xml_node_first_child(hydroid_res_xml_node node, hydroid_res_xml_node* out) {
  return giveNode(fromC(node).firstChild(), out);
}

int hydroid_res_xml_node_next_sibling(hydroid_res_xml_node node, hydroid_res_xml_node* out) {
  return giveNode(fromC(node).nextSibling(), out);
}

int hydroid_res_xml_node_attribute(hydroid_res_xml_node node, size_t index,
                                   hydroid_res_xml_attribute* out) {
  const res::XmlNode of = fromC(node);
  *out = hydroid_res_xml_attribute{};
  if (index >= of.attributeCount()) return 0;
  const res::XmlAttribute a = of.attribute(index);
  setString(out->ns, out->ns_length, a.ns);
  setString(out->name, out->name_length, a.name);
  out->attr = a.attr;
  out->value = toC(nullptr, a.value);
  if (a.value.kind() == ValueKind::String) {
    setString(out->value.string, out->value.string_length, a.text);
  }
  return 1;
}

int hydroid_res_xml_node_namespace(hydroid_res_xml_node node, size_t index,
                                   hydroid_res_xml_namespace* out) {
  const res::XmlNode of = fromC(node);
  *out = hydroid_res_xml_namespace{};
  if (index >= of.namespaceCount()) return 0;
  const res::XmlNamespace n = of.namespaceAt(index);
  setString(out->prefix, out->prefix_length, n.prefix);
  setString(out->uri, out->uri_length, n.uri);
  out->line = n.line;
  return 1;
}

hydroid_res_theme* hydroid_res_theme_create(const hydroid_res_resources* resources) {
  try {
    return new hydroid_res_theme{res::Theme(resources->resources)};
  } catch (...) {
    return nullptr;
  }
}

hydroid_res_theme* hydroid_res_theme_copy(const hydroid_res_theme* theme) {
  try {
    return new hydroid_res_theme{theme->theme};
  } catch (...) {
    return nullptr;
  }
}

void hydroid_res_theme_destroy(hydroid_res_theme* theme) { delete theme; }

int hydroid_res_theme_apply_style(hydroid_res_theme* theme, uint32_t style, int force) {
  try {
    return theme->theme.applyStyle(style, force != 0) ? 1 : 0;
  } catch (...) {
    return -1;
  }
}

int hydroid_res_theme_clear(hydroid_res_theme* theme) {
  try {
    theme->theme.clear();
    return 1;
  } catch (...) {
    return -1;
  }
}

int hydroid_res_theme_value(const hydroid_res_theme* theme, uint32_t attr, int follow,
                            hydroid_res_value* out, uint32_t* resolved_id, uint32_t* generation) {
  std::optional<res::ResolvedValue> found;
  uint32_t of = 0;
  try {
    found = theme->theme.attr(attr, follow ? res::References::Follow : res::References::Keep, &of);
  } catch (...) {
    return -1;
  }
  if (generation) *generation = of;
  if (resolved_id) *resolved_id = found ? found->id : 0;
  *out = found ? toC(found->package, found->value) : hydroid_res_value{};
  return found ? 1 : 0;
}

hydroid_res_typed_array* hydroid_res_obtain_styled_attributes(
    const hydroid_res_theme* theme, const hydroid_res_attribute_set* set, const uint32_t* attrs,
    size_t attr_count, uint32_t def_style_attr, uint32_t def_style_res, uint32_t* generation) {
  try {
    res::AttributeSet attributes;
    if (set) {
      attributes.attributes.reserve(set->count);
      for (size_t i = 0; i < set->count; i++) {
        const hydroid_res_attribute& a = set->attributes[i];
        const std::optional<res::Value> value = fromC(a.value);
        if (!value) return nullptr;
        res::Attribute attribute{a.attr, *value, {}};
        if (value->kind() == ValueKind::String && a.value.string) {
          attribute.text.assign(a.value.string, a.value.string_length);
        }
        attributes.attributes.push_back(std::move(attribute));
      }
      const std::optional<res::Value> style = fromC(set->style);
      if (!style) return nullptr;
      attributes.style = *style;
      attributes.source = set->source;
    }
    const std::vector<res::ResId> ids(attrs, attrs + attr_count);
    uint32_t of = 0;
    auto* out = new hydroid_res_typed_array{res::obtainStyledAttributes(
        theme->theme, set ? &attributes : nullptr, ids, def_style_attr, def_style_res, &of)};
    if (generation) *generation = of;
    return out;
  } catch (...) {
    return nullptr;
  }
}

hydroid_res_typed_array* hydroid_res_obtain_styled_attributes_of_xml(
    const hydroid_res_theme* theme, hydroid_res_xml_node element, uint32_t source,
    const uint32_t* attrs, size_t attr_count, uint32_t def_style_attr, uint32_t def_style_res,
    uint32_t* generation) {
  try {
    const res::AttributeSet set = res::attributeSet(fromC(element), source);
    const std::vector<res::ResId> ids(attrs, attrs + attr_count);
    uint32_t of = 0;
    auto* out = new hydroid_res_typed_array{
        res::obtainStyledAttributes(theme->theme, &set, ids, def_style_attr, def_style_res, &of)};
    if (generation) *generation = of;
    return out;
  } catch (...) {
    return nullptr;
  }
}

int hydroid_res_resources_obtain_typed_array(const hydroid_res_resources* resources, uint32_t id,
                                             hydroid_res_typed_array** out, uint32_t* generation) {
  return giveNew(out, generation,
                 [&](uint32_t* of) { return res::obtainTypedArray(resources->resources, id, of); });
}

void hydroid_res_typed_array_destroy(hydroid_res_typed_array* array) { delete array; }

size_t hydroid_res_typed_array_length(const hydroid_res_typed_array* array) {
  return array->array.size();
}

size_t hydroid_res_typed_array_index_count(const hydroid_res_typed_array* array) {
  return array->array.indices().size();
}

size_t hydroid_res_typed_array_index(const hydroid_res_typed_array* array, size_t at) {
  const std::vector<size_t>& indices = array->array.indices();
  return at < indices.size() ? indices[at] : array->array.size();
}

int hydroid_res_typed_array_value(const hydroid_res_typed_array* array, size_t index,
                                  hydroid_res_value* out, uint32_t* resolved_id, uint32_t* source) {
  if (index >= array->array.size()) {
    *out = hydroid_res_value{};
    if (resolved_id) *resolved_id = 0;
    if (source) *source = 0;
    return 0;
  }
  const res::TypedArray::Item& item = array->array[index];
  *out = toC(item.value.package, item.value.value);
  if (item.value.value.kind() == ValueKind::String && !item.value.package) {
    // Of the attribute set: a copy of the array.
    setString(*out, res::TypedArrayAccess::text(array->array, item.value.value));
  }
  if (resolved_id) *resolved_id = item.value.id;
  if (source) *source = item.source;
  return array->array.hasValueOrEmpty(index) ? 1 : 0;
}

int hydroid_res_typed_array_int(const hydroid_res_typed_array* array, size_t index, int32_t* out) {
  return give(array, index, out, &res::TypedArray::getInt);
}

int hydroid_res_typed_array_integer(const hydroid_res_typed_array* array, size_t index,
                                    int32_t* out) {
  return give(array, index, out, &res::TypedArray::getInteger);
}

int hydroid_res_typed_array_bool(const hydroid_res_typed_array* array, size_t index, int* out) {
  return give(array, index, out, &res::TypedArray::getBoolean);
}

int hydroid_res_typed_array_float(const hydroid_res_typed_array* array, size_t index, float* out) {
  // A text is read through parseFloatValue, which may allocate.
  try {
    return give(array, index, out, &res::TypedArray::getFloat);
  } catch (...) {
    return 0;
  }
}

int hydroid_res_typed_array_color(const hydroid_res_typed_array* array, size_t index,
                                  uint32_t* out) {
  using Get = std::optional<uint32_t> (res::TypedArray::*)(size_t) const;
  return give(array, index, out, static_cast<Get>(&res::TypedArray::getColor));
}

int hydroid_res_typed_array_dimension(const hydroid_res_typed_array* array, size_t index,
                                      const hydroid_res_display_metrics* metrics, float* out) {
  return give(array, index, out, &res::TypedArray::getDimension, fromC(*metrics));
}

int hydroid_res_typed_array_dimension_pixel_offset(const hydroid_res_typed_array* array,
                                                   size_t index,
                                                   const hydroid_res_display_metrics* metrics,
                                                   int32_t* out) {
  return give(array, index, out, &res::TypedArray::getDimensionPixelOffset, fromC(*metrics));
}

int hydroid_res_typed_array_dimension_pixel_size(const hydroid_res_typed_array* array, size_t index,
                                                 const hydroid_res_display_metrics* metrics,
                                                 int32_t* out) {
  return give(array, index, out, &res::TypedArray::getDimensionPixelSize, fromC(*metrics));
}

int hydroid_res_typed_array_layout_dimension(const hydroid_res_typed_array* array, size_t index,
                                             const hydroid_res_display_metrics* metrics,
                                             int32_t* out) {
  return give(array, index, out, &res::TypedArray::getLayoutDimension, fromC(*metrics));
}

int hydroid_res_typed_array_dimension_scaled(const hydroid_res_typed_array* array, size_t index,
                                             const hydroid_res_scaled_metrics* metrics,
                                             float* out) {
  return give(array, index, out, &res::TypedArray::getDimension, fromC(*metrics));
}

int hydroid_res_typed_array_dimension_pixel_offset_scaled(const hydroid_res_typed_array* array,
                                                          size_t index,
                                                          const hydroid_res_scaled_metrics* metrics,
                                                          int32_t* out) {
  return give(array, index, out, &res::TypedArray::getDimensionPixelOffset, fromC(*metrics));
}

int hydroid_res_typed_array_dimension_pixel_size_scaled(const hydroid_res_typed_array* array,
                                                        size_t index,
                                                        const hydroid_res_scaled_metrics* metrics,
                                                        int32_t* out) {
  return give(array, index, out, &res::TypedArray::getDimensionPixelSize, fromC(*metrics));
}

int hydroid_res_typed_array_layout_dimension_scaled(const hydroid_res_typed_array* array,
                                                    size_t index,
                                                    const hydroid_res_scaled_metrics* metrics,
                                                    int32_t* out) {
  return give(array, index, out, &res::TypedArray::getLayoutDimension, fromC(*metrics));
}

int hydroid_res_typed_array_fraction(const hydroid_res_typed_array* array, size_t index, float base,
                                     float parent_base, float* out) {
  return give(array, index, out, &res::TypedArray::getFraction, base, parent_base);
}

int hydroid_res_theme_color(const hydroid_res_theme* theme, uint32_t id, uint32_t* out,
                            uint32_t* generation) {
  return giveOf(out, generation, [&](uint32_t* of) { return res::getColor(theme->theme, id, of); });
}

int hydroid_res_resources_color(const hydroid_res_resources* resources, uint32_t id, uint32_t* out,
                                uint32_t* generation) {
  return giveOf(out, generation,
                [&](uint32_t* of) { return res::getColor(resources->resources, id, of); });
}

int hydroid_res_typed_array_theme_color(const hydroid_res_typed_array* array, size_t index,
                                        const hydroid_res_theme* theme, uint32_t* out) {
  if (index >= array->array.size()) return 0;
  return giveOf(out, nullptr,
                [&](uint32_t*) { return array->array.getColor(index, theme->theme); });
}

int hydroid_res_theme_color_state_list(const hydroid_res_theme* theme, uint32_t id,
                                       hydroid_res_color_state_list** out, uint32_t* generation) {
  return giveNew(out, generation,
                 [&](uint32_t* of) { return res::getColorStateList(theme->theme, id, of); });
}

int hydroid_res_resources_color_state_list(const hydroid_res_resources* resources, uint32_t id,
                                           hydroid_res_color_state_list** out,
                                           uint32_t* generation) {
  return giveNew(out, generation, [&](uint32_t* of) {
    return res::getColorStateList(resources->resources, id, of);
  });
}

int hydroid_res_typed_array_color_state_list(const hydroid_res_typed_array* array, size_t index,
                                             const hydroid_res_theme* theme,
                                             hydroid_res_color_state_list** out) {
  *out = nullptr;
  if (index >= array->array.size()) return 0;
  return giveNew(out, nullptr,
                 [&](uint32_t*) { return array->array.getColorStateList(index, theme->theme); });
}

int hydroid_res_xml_color_state_list(const hydroid_res_theme* theme, hydroid_res_xml_node selector,
                                     hydroid_res_color_state_list** out, uint32_t* generation) {
  return giveNew(out, generation, [&](uint32_t* of) {
    return res::getColorStateList(theme->theme, fromC(selector), of);
  });
}

void hydroid_res_color_state_list_destroy(hydroid_res_color_state_list* list) { delete list; }

uint32_t hydroid_res_color_state_list_default_color(const hydroid_res_color_state_list* list) {
  return list->list.defaultColor();
}

int hydroid_res_color_state_list_color_for_state(const hydroid_res_color_state_list* list,
                                                 const uint32_t* states, size_t count,
                                                 uint32_t* out) {
  return giveOf(out, nullptr, [&](uint32_t*) -> std::optional<uint32_t> {
    const std::vector<res::ResId> of(states, states + count);
    // No item is for the view if what it gives is the fallback, whatever that is.
    const uint32_t color = list->list.colorForState(of, 0);
    if (color == 0 && list->list.colorForState(of, 1) == 1) return std::nullopt;
    return color;
  });
}

size_t hydroid_res_color_state_list_count(const hydroid_res_color_state_list* list) {
  return list->list.items().size();
}

int hydroid_res_color_state_list_item(const hydroid_res_color_state_list* list, size_t index,
                                      uint32_t* color, const int32_t** states,
                                      size_t* state_count) {
  if (index >= list->list.items().size()) return 0;
  const res::ColorStateList::Item& item = list->list.items()[index];
  *color = item.color;
  *states = item.states.data();
  *state_count = item.states.size();
  return 1;
}

int hydroid_res_resources_font_family(const hydroid_res_resources* resources, uint32_t id,
                                      hydroid_res_font_family** out, uint32_t* generation) {
  return giveNew(out, generation,
                 [&](uint32_t* of) { return res::getFontFamily(resources->resources, id, of); });
}

void hydroid_res_font_family_destroy(hydroid_res_font_family* family) { delete family; }

size_t hydroid_res_font_family_count(const hydroid_res_font_family* family) {
  return family->family.fonts.size();
}

int hydroid_res_font_family_font(const hydroid_res_font_family* family, size_t index,
                                 hydroid_res_font* out) {
  *out = hydroid_res_font{};
  if (index >= family->family.fonts.size()) return 0;
  const res::FontFamily::Font& font = family->family.fonts[index];
  setString(out->path, out->path_length, font.path);
  if (font.file) setString(out->source, out->source_length, font.file->source);
  out->id = font.id;
  out->weight = font.weight;
  out->italic = font.italic;
  out->ttc_index = font.ttcIndex;
  setOptional(out->variation_settings, out->variation_settings_length, font.variationSettings);
  return 1;
}

int hydroid_res_font_family_provider(const hydroid_res_font_family* family,
                                     hydroid_res_font_provider* out) {
  *out = hydroid_res_font_provider{};
  if (!family->family.provider) return 0;
  const res::FontFamily::Provider& provider = *family->family.provider;
  setString(out->authority, out->authority_length, provider.authority);
  setString(out->package, out->package_length, provider.package);
  setString(out->query, out->query_length, provider.query);
  setOptional(out->system_font_family, out->system_font_family_length, provider.systemFontFamily);
  out->certs = provider.certs;
  return 1;
}

}  // extern "C"
