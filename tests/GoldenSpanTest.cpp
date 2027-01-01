// Golden check for the tags of a text (#477): what the C API (hydroid_res_value_span) and the C++
// one (StyledString::spans) say is in them, of each text of golden/spans and by each way to read
// one, against the spans Android made of them on the emulator (SpanDumpTest.kt), in
// golden/spans/data. What a span is made of is left to the caller, so the part of Android that does
// it, StringBlock.applyStyles of android17-qpr2-release, is written here again, on what the C API
// gives.

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "GoldenUtil.h"
#include "HrtFile.h"
#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"
#include "hydroid_res.h"

namespace hydroid::res {
namespace {

using nlohmann::json;

constexpr const char* kPackage = "com.itechnika.hydroid.golden.spans";

// Where each UTF-16 unit of a text starts in its UTF-8, and its end. There is none within a
// character, which is nullopt.
using Places = std::vector<std::optional<size_t>>;

Places placesOf(std::string_view text) {
  Places places;
  for (size_t i = 0; i < text.size(); i++) {
    const auto byte = static_cast<unsigned char>(text[i]);
    if ((byte & 0xc0) == 0x80) continue;
    places.emplace_back(i);
    if (byte >= 0xf0) places.emplace_back();
  }
  places.emplace_back(text.size());
  return places;
}

// A tag as the C API has it, but for `end`, in UTF-16 units.
struct Tag {
  std::string whole;
  std::string name;
  std::vector<std::pair<std::string, std::string>> attributes;
  size_t start = 0;
  size_t end = 0;
  bool past = false;  // it was written to end past the text, which ends at its first NUL

  // StringBlock.subtag: the first of that name.
  std::optional<std::string> attribute(std::string_view of) const {
    for (const auto& [key, value] : attributes) {
      if (key == of) return value;
    }
    return std::nullopt;
  }
};

// StringBlock.getColor, and Color.parseColor, as far as the texts of the golden app go: it is
// black for one that is none, as #rgb.
std::string colorOf(const std::string& color, bool foreground) {
  const auto span = [&](const char* argb) {
    return std::string(foreground ? "ForegroundColorSpan" : "BackgroundColorSpan") +
           " color=" + argb;
  };
  if (color == "@android:color/holo_blue_dark") {
    return foreground ? "TextAppearanceSpan color=ff0099cc" : span("ff0099cc");
  }
  if (color == "red") return span("ffff0000");
  if (color.size() == 7 && color[0] == '#') return span(("ff" + color.substr(1)).c_str());
  if (color.size() == 9 && color[0] == '#') return span(color.substr(1).c_str());
  return span("ff000000");
}

// The spans of a text in the order Android has them, as SpanDumpTest writes them.
class Spans {
 public:
  // `bytes` is the text and `places` those of it.
  Spans(std::string_view bytes, const Places& places) : bytes_(bytes), places_(places) {}

  // StringBlock.applyStyles. False if it throws.
  bool apply(const std::vector<Tag>& tags) {
    for (const Tag& tag : tags) {
      const size_t before = out_.size();
      add(tag);
      if (tag.past && out_.size() != before) return false;
    }
    return true;
  }

  std::vector<std::string> take() { return std::move(out_); }

 private:
  // Spanned's flags.
  static constexpr int kInclusiveExclusive = 17;
  static constexpr int kInclusiveInclusive = 18;
  static constexpr int kExclusiveExclusive = 33;
  static constexpr int kParagraph = 51;

  static std::string line(size_t start, size_t end, int flags, const std::string& what) {
    return std::to_string(start) + " " + std::to_string(end) + " " + std::to_string(flags) + " " +
           what;
  }

  // Whether the unit before `at` is a '\n'.
  bool afterNewline(size_t at) const {
    const std::optional<size_t> byte = places_[at - 1];
    return byte && bytes_[*byte] == '\n';
  }

  // StringBlock.addParagraphSpan. A start or an end that is at neither end of the text, and not
  // just after a '\n', goes to the nearest place that is, the start back and the end on. So a tag
  // with nothing in it at such a place has nothing in it still.
  void addParagraph(const Tag& tag, const std::string& what) {
    const size_t length = places_.size() - 1;
    size_t start = tag.start;
    size_t end = tag.end;
    if (start != length) {
      while (start != 0 && !afterNewline(start)) start--;
    }
    if (end != 0) {
      while (end != length && !afterNewline(end)) end++;
    }
    out_.push_back(line(start, end, kParagraph, what));
  }

  void add(const Tag& tag) {
    const auto span = [&](const std::string& what, int flags = kExclusiveExclusive) {
      out_.push_back(line(tag.start, tag.end, flags, what));
    };
    // Known by all of the tag, so only without attributes.
    static const std::map<std::string, std::string> plain = {
        {"b", "StyleSpan style=1"},
        {"i", "StyleSpan style=2"},
        {"u", "UnderlineSpan"},
        {"tt", "TypefaceSpan family=monospace"},
        {"big", "RelativeSizeSpan size=1.25"},
        {"small", "RelativeSizeSpan size=0.8"},
        {"sub", "SubscriptSpan"},
        {"sup", "SuperscriptSpan"},
        {"strike", "StrikethroughSpan"},
    };
    if (const auto known = plain.find(tag.whole); known != plain.end()) {
      span(known->second);
    } else if (tag.whole == "li") {
      addParagraph(tag, "BulletSpan gap=10");
    } else if (tag.whole == "marquee") {
      // One object for all, TextUtils.TruncateAt.MARQUEE, which a second one moves.
      if (!marquee_) {
        marquee_ = out_.size();
        out_.emplace_back();
      }
      out_[*marquee_] = line(tag.start, tag.end, kInclusiveInclusive, "TruncateAt MARQUEE");
    } else if (tag.whole == "nobreak") {
      span("LineBreakConfigSpan style=4 word=-1 hyphenation=-1", kInclusiveExclusive);
    } else if (tag.whole == "nohyphen") {
      span("LineBreakConfigSpan style=-1 word=-1 hyphenation=0", kInclusiveExclusive);
    } else if (tag.name == "font") {
      if (const auto height = tag.attribute("height")) {
        addParagraph(tag, "Height size=" + *height);
      }
      if (const auto size = tag.attribute("size")) {
        span("AbsoluteSizeSpan size=" + *size + " dip=true");
      }
      if (const auto color = tag.attribute("fgcolor")) span(colorOf(*color, true));
      if (const auto color = tag.attribute("color")) span(colorOf(*color, true));
      if (const auto color = tag.attribute("bgcolor")) span(colorOf(*color, false));
      if (const auto face = tag.attribute("face")) span("TypefaceSpan family=" + *face);
    } else if (tag.name == "a") {
      if (const auto href = tag.attribute("href")) span("URLSpan url=" + *href);
    } else if (tag.name == "annotation") {
      for (const auto& [key, value] : tag.attributes) span("Annotation " + key + "=" + value);
    } else if (tag.name == "lineBreakConfig") {
      static const std::map<std::string, int> styles = {
          {"none", 0}, {"loose", 1}, {"normal", 2}, {"strict", 3}};
      static const std::map<std::string, int> wordStyles = {{"none", 0}, {"phrase", 1}};
      const auto style = tag.attribute("style");
      const auto wordStyle = tag.attribute("wordStyle");
      if (!style && !wordStyle) return;
      span("LineBreakConfigSpan style=" + std::to_string(style ? styles.at(*style) : -1) +
           " word=" + std::to_string(wordStyle ? wordStyles.at(*wordStyle) : -1) +
           " hyphenation=-1");
    }
  }

  std::string_view bytes_;
  const Places& places_;
  std::vector<std::string> out_;
  std::optional<size_t> marquee_;
};

// A text read by both APIs: by the C++ one its bytes, and its spans if it is a StyledString.
struct Read {
  hydroid_res_value c{};
  std::string_view text;
  const StyledString* styled = nullptr;
};

Read readOf(const hydroid_res_value& c, const std::optional<ResolvedValue>& v) {
  Read read;
  read.c = c;
  EXPECT_TRUE(v);
  if (!v) return read;
  if (v->value.kind() == ValueKind::StyledString) {
    read.styled = &v->package->styledStrings[v->value.index()];
    read.text = read.styled->text;
  } else {
    EXPECT_EQ(v->value.kind(), ValueKind::String);
    if (v->package) read.text = v->package->strings[v->value.index()];
  }
  return read;
}

std::string text(const char* data, size_t length) { return {data, length}; }

// The tags of `read`, by the C API, which must have those the C++ API has, where it has them.
std::vector<Tag> tagsOf(const Read& read, const Places& places) {
  std::vector<Tag> tags;
  const size_t length = places.size() - 1;
  const size_t count = hydroid_res_value_span_count(&read.c);
  EXPECT_EQ(count, read.styled->spans.size());
  for (size_t i = 0; i < std::min(count, read.styled->spans.size()); i++) {
    const Span& want = read.styled->spans[i];
    SCOPED_TRACE(want.name);
    hydroid_res_span got{};
    EXPECT_EQ(hydroid_res_value_span(&read.c, i, &got), 1);
    // One more than lastChar, which is 0xffffffff for a tag with nothing in it at the start.
    const size_t end = static_cast<uint32_t>(want.lastChar + 1);
    EXPECT_EQ(text(got.tag, got.tag_length), want.name);
    EXPECT_EQ(got.utf16_start, std::min<size_t>(want.firstChar, length));
    EXPECT_EQ(got.utf16_end, std::min(end, length));
    // In bytes it is the same place.
    if (got.utf16_start > length || got.utf16_end > length) return tags;
    EXPECT_EQ(places[got.utf16_start], got.utf8_start);
    EXPECT_EQ(places[got.utf16_end], got.utf8_end);
    Tag tag;
    tag.whole = text(got.tag, got.tag_length);
    tag.name = text(got.name, got.name_length);
    tag.start = got.utf16_start;
    tag.end = got.utf16_end;
    tag.past = end > length;
    for (size_t j = 0; j < got.attribute_count; j++) {
      hydroid_res_span_attribute a{};
      EXPECT_EQ(hydroid_res_value_span_attribute(&read.c, i, j, &a), 1);
      tag.attributes.emplace_back(text(a.name, a.name_length), text(a.value, a.value_length));
    }
    tags.push_back(std::move(tag));
  }
  return tags;
}

// Holds `read` to what Android made of the same text. How many tags it has.
size_t compare(const json& golden, const Read& read) {
  const std::string_view bytes = read.c.string ? read.c.string : "";
  if (golden.contains("text")) {
    EXPECT_EQ(bytes, golden.at("text").get<std::string>());
  }
  EXPECT_EQ(bytes, read.text.substr(0, read.text.find('\0')));
  EXPECT_EQ(read.c.kind, read.styled ? HYDROID_RES_VALUE_STYLED_STRING : HYDROID_RES_VALUE_STRING);
  if (!read.styled) {
    // A String in Android too, and not a Spanned.
    EXPECT_TRUE(golden.contains("text") && !golden.contains("spans")) << golden;
    EXPECT_EQ(hydroid_res_value_span_count(&read.c), 0u);
    return 0;
  }
  const Places places = placesOf(bytes);
  const std::vector<Tag> tags = tagsOf(read, places);
  Spans spans(bytes, places);
  if (!spans.apply(tags)) {
    EXPECT_EQ(golden.value("throws", std::string()), "IndexOutOfBoundsException") << golden;
    return tags.size();
  }
  EXPECT_TRUE(golden.contains("spans")) << golden;
  if (golden.contains("spans")) {
    EXPECT_EQ(spans.take(), golden.at("spans").get<std::vector<std::string>>());
  }
  return tags.size();
}

size_t compareAll(const json& golden, const std::vector<Read>& read) {
  EXPECT_EQ(golden.size(), read.size());
  size_t tags = 0;
  for (size_t i = 0; i < std::min(golden.size(), read.size()); i++) {
    SCOPED_TRACE(i);
    tags += compare(golden[i], read[i]);
  }
  return tags;
}

// The app in both APIs, `c` being a table with it.
class App {
 public:
  App(const ResourceTable& table, const hydroid_res_table* c, const test::GoldenDevice& device)
      : table_(table), cTable_(c), resources_(table), c_(hydroid_res_resources_create(c)) {
    resources_.setConfiguration(device.config, device.locales);
    // The app has each resource once, so that only the language matters, which a quantity is for.
    const hydroid_res_config any{};
    const char* const locale = "en-US";
    EXPECT_EQ(hydroid_res_resources_set_configuration(c_, &any, &locale, 1), 1);
  }
  ~App() { hydroid_res_resources_destroy(c_); }
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  ResId id(const std::string& name) const {
    const std::optional<ResId> id = table_.find("@" + name, kPackage);
    EXPECT_TRUE(id) << name;
    EXPECT_EQ(hydroid_res_table_find(cTable_, ("@" + name).c_str(), kPackage), id.value_or(0));
    return id.value_or(0);
  }

  // The names of `golden` must be those of all the resources of `type`.
  void expectAll(const char* type, const json& golden) const {
    std::set<std::string> ours;
    std::set<std::string> android;
    for (const TypeTable& of : table_.packages().back().types) {
      if (toString(of.type) != std::string_view(type)) continue;
      for (const Entry& entry : of.entries) ours.emplace(entry.name.view());
    }
    for (const auto& [name, of] : golden.items()) android.insert(name);
    EXPECT_EQ(ours, android) << type;
  }

  Read text(ResId id) const {
    hydroid_res_value v{};
    EXPECT_EQ(hydroid_res_resources_resolved_value(c_, id, 0, &v, nullptr, nullptr), 1);
    return readOf(v, resources_.getValue(id));
  }

  Read quantityText(ResId id, int32_t quantity) const {
    hydroid_res_value v{};
    EXPECT_EQ(hydroid_res_resources_quantity_text(c_, id, quantity, &v, nullptr, nullptr), 1);
    return readOf(v, resources_.getQuantityText(id, quantity));
  }

  std::vector<Read> array(ResId id) const {
    hydroid_res_typed_array* c = nullptr;
    EXPECT_EQ(hydroid_res_resources_obtain_typed_array(c_, id, &c, nullptr), 1);
    const std::optional<TypedArray> array = obtainTypedArray(resources_, id);
    EXPECT_TRUE(array);
    return array && c ? readAll(*array, c) : std::vector<Read>();
  }

  // R.styleable.SpanView, of the style, or of the element of the XML file.
  size_t compareStyle(const json& golden) const {
    const Theme theme(resources_);
    hydroid_res_theme* c = hydroid_res_theme_create(c_);
    const std::vector<ResId> attrs = styleable();
    const ResId style = id("style/Spans");
    hydroid_res_typed_array* values = hydroid_res_obtain_styled_attributes(
        c, nullptr, attrs.data(), attrs.size(), 0, style, nullptr);
    const TypedArray array = obtainStyledAttributes(theme, nullptr, attrs, 0, style);
    const size_t tags = compareAll(golden, readAll(array, values));
    hydroid_res_theme_destroy(c);
    return tags;
  }
  size_t compareElement(const json& golden) const {
    const Theme theme(resources_);
    hydroid_res_theme* c = hydroid_res_theme_create(c_);
    const std::vector<ResId> attrs = styleable();
    const ResId file = id("xml/span_view");
    hydroid_res_xml_node root{};
    EXPECT_EQ(hydroid_res_resources_xml(c_, file, 0, &root, nullptr, nullptr), 1);
    hydroid_res_typed_array* values = hydroid_res_obtain_styled_attributes_of_xml(
        c, root, file, attrs.data(), attrs.size(), 0, 0, nullptr);
    const AttributeSet set = attributeSet(xmlRoot(resources_, file), file);
    const TypedArray array = obtainStyledAttributes(theme, &set, attrs);
    // The text written in the element is of the C array, which goes with this.
    std::vector<Read> read = readAll(array, nullptr);
    for (size_t i = 0; i < read.size(); i++) {
      hydroid_res_typed_array_value(values, i, &read[i].c, nullptr, nullptr);
    }
    const size_t tags = compareAll(golden, read);
    hydroid_res_typed_array_destroy(values);
    hydroid_res_theme_destroy(c);
    return tags;
  }

 private:
  // The attributes of SpanView in the order of Android's R.styleable, by their ids, which go by the
  // names. That of hydroid_res_table_styleable is the one written.
  std::vector<ResId> styleable() const {
    return {id("attr/span_inline"), id("attr/span_plain"), id("attr/span_reference")};
  }

  // All of `array`, and of `c`, if not NULL, which is destroyed: no text here is its own.
  static std::vector<Read> readAll(const TypedArray& array, hydroid_res_typed_array* c) {
    std::vector<Read> all;
    if (c) {
      EXPECT_EQ(hydroid_res_typed_array_length(c), array.size());
    }
    for (size_t i = 0; i < array.size(); i++) {
      hydroid_res_value v{};
      if (c) {
        EXPECT_EQ(hydroid_res_typed_array_value(c, i, &v, nullptr, nullptr), 1);
      }
      all.push_back(readOf(v, array[i].value));
      // One of the element itself is of no package.
      if (!array[i].value.package) all.back().text = array.getString(i).value_or("");
    }
    hydroid_res_typed_array_destroy(c);
    return all;
  }

  const ResourceTable& table_;
  const hydroid_res_table* cTable_;
  Resources resources_;
  hydroid_res_resources* c_;
};

void compareApp(const App& app, const json& golden) {
  size_t tags = 0;
  app.expectAll("string", golden.at("getText"));
  for (const auto& [name, of] : golden.at("getText").items()) {
    SCOPED_TRACE(name);
    tags += compare(of, app.text(app.id("string/" + name)));
  }
  app.expectAll("plurals", golden.at("getQuantityText"));
  const json& quantities = golden.at("quantities");
  for (const auto& [name, of] : golden.at("getQuantityText").items()) {
    SCOPED_TRACE(name);
    std::vector<Read> read;
    for (const json& quantity : quantities) {
      read.push_back(app.quantityText(app.id("plurals/" + name), quantity.get<int32_t>()));
    }
    tags += compareAll(of, read);
  }
  for (const char* how : {"getTextArray", "array"}) {
    app.expectAll("array", golden.at(how));
    for (const auto& [name, of] : golden.at(how).items()) {
      SCOPED_TRACE(name);
      tags += compareAll(of, app.array(app.id("array/" + name)));
    }
  }
  tags += app.compareStyle(golden.at("style"));
  tags += app.compareElement(golden.at("element"));
  // The number there is, so that none was passed over.
  EXPECT_EQ(tags, 203u);
}

// From the res/ folder, and from a .hrt file.
TEST(GoldenSpan, TagsAreWhereAndroidHasThem) {
  std::ifstream in(std::filesystem::path(HYDROID_GOLDEN_SPANS_DIR) / "spans.json");
  ASSERT_TRUE(in);
  const json golden = json::parse(in);
  const test::GoldenDevice device = test::goldenDevice(golden.at("condition"));
  ResourceTable table;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(HYDROID_SPANS_RES_DIR, kPackage, kAppPackageId, &errors))
      << errors[0];

  const test::TempDir dir;
  const std::filesystem::path file = dir.path() / "spans.hrt";
  ASSERT_NO_FATAL_FAILURE(test::writeBytes(file, toHrt(table.packages().back())));
  for (const bool hrt : {false, true}) {
    SCOPED_TRACE(hrt ? ".hrt" : "res/");
    hydroid_res_table* c = hydroid_res_table_create();
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(hrt ? hydroid_res_table_add_hrt(c, file.u8string().c_str())
                  : hydroid_res_table_add_package(c, HYDROID_SPANS_RES_DIR, kPackage, 0x7f),
              1)
        << hydroid_res_table_error(c);
    compareApp(App(table, c, device), golden);
    hydroid_res_table_destroy(c);
  }
}

}  // namespace
}  // namespace hydroid::res
