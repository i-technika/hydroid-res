#include "core/ValuesParser.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "core/PathUtf8.h"
#include "core/Utf8.h"
#include "core/Whitespace.h"
#include "core/Xid.h"
#include "core/Xml.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res::detail {
namespace {

int hexDigit(uint32_t c) {
  if (c >= '0' && c <= '9') return static_cast<int>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<int>(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return static_cast<int>(c - 'A' + 10);
  return -1;
}

// AppendCodepointToUtf8, which writes nothing for a surrogate or past U+10FFFF.
void appendCodepoint(uint32_t cp, std::string& out) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xc0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  } else if (cp < 0x10000) {
    if (cp >= 0xd800 && cp <= 0xdfff) return;
    out += static_cast<char>(0xe0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  } else if (cp <= 0x10ffff) {
    out += static_cast<char>(0xf0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  }
}

// aapt2's ResourceUtils::StringBuilder: the text and spans of a string, with span positions in
// UTF-16 units. Each piece of text collapses its own whitespace, and a span starting or ending
// also ends a "quote".
class StringBuilder {
 public:
  // With `preserveSpaces` whitespace, quotes and apostrophes are characters as any other.
  explicit StringBuilder(bool preserveSpaces = false)
      : preserveSpaces_(preserveSpaces), quote_(preserveSpaces) {}

  void appendText(std::string_view text) {
    if (!error_.empty()) return;
    const size_t previous = text_.size();
    Utf8Reader in(text);
    while (in.hasNext()) {
      uint32_t c = in.next();
      if (!quote_ && isSpace(c)) {
        if (!lastWasSpace_) {
          text_ += ' ';
          lastWasSpace_ = true;
        }
        continue;
      }
      lastWasSpace_ = false;
      if (c == '\\') {
        if (!in.hasNext()) continue;  // a \ at the end is dropped
        c = in.next();
        switch (c) {
          case 't': text_ += '\t'; break;
          case 'n': text_ += '\n'; break;
          case 'u': {
            // Up to four hex digits, as many as the text has.
            uint32_t code = 0;
            for (int i = 0; i < 4 && in.hasNext(); i++) {
              const int d = hexDigit(in.next());
              if (d < 0) {
                error_ = "invalid unicode escape sequence in string\n\"" + std::string(text) + '"';
                return;
              }
              code = code * 16 + static_cast<uint32_t>(d);
            }
            appendCodepoint(code, text_);
            break;
          }
          default:
            // \#, \@, \?, \", \', \\ and any other: the character itself.
            appendCodepoint(c, text_);
            break;
        }
      } else if (!preserveSpaces_ && c == '"') {
        quote_ = !quote_;
      } else if (!quote_ && c == '\'') {
        // As aapt2 puts it, and a bad \u above, the text on a line of its own.
        error_ = "unescaped apostrophe in string\n\"" + std::string(text) + '"';
        return;
      } else {
        appendCodepoint(c, text_);
      }
    }
    if (in.invalid()) {
      error_ = "invalid unicode code point in string";
      return;
    }
    Utf8Reader added(std::string_view(text_).substr(previous));
    while (added.hasNext()) utf16Length_ += added.next() >= 0x10000 ? 2 : 1;
  }

  size_t startSpan(std::string name) {
    if (!error_.empty()) return 0;
    resetTextState();
    spans_.push_back({std::move(name), utf16Length_, utf16Length_});
    return spans_.size() - 1;
  }

  void endSpan(size_t span) {
    if (!error_.empty()) return;
    resetTextState();
    spans_[span].lastChar = utf16Length_ - 1;  // inclusive, so an empty span ends before it starts
  }

  const std::string& error() const { return error_; }
  std::string& text() { return text_; }
  std::vector<SpanData>& spans() { return spans_; }

 private:
  void resetTextState() {
    quote_ = preserveSpaces_;
    lastWasSpace_ = false;
  }

  std::string text_;
  std::vector<SpanData> spans_;
  uint32_t utf16Length_ = 0;
  bool preserveSpaces_;
  bool quote_;
  bool lastWasSpace_ = false;
  std::string error_;
};

// The XML under a value element as ResourceParser::FlattenXmlSubtree sees it, in the order written:
// text, and where each tag with no namespace (a span) starts and ends. Of <xliff:g>
// (untranslatable, but kept) and other tags only the text is kept, in pieces of its own.
struct FlatPiece {
  enum class Kind : uint8_t { Text, Span, SpanEnd };
  Kind kind;
  std::string data;  // Text: the text; Span: the tag and its attributes
};

// A value element's text as aapt2 reads it: `raw` is its text and that of its tags, as written,
// to read a literal or reference from; `styled` is what StringBuilder makes of it.
struct Flattened {
  std::string raw;
  StyledStringData styled;
};

// ResourceUtils::ParseBool's words, as in parseBool.
std::optional<bool> boolOf(std::string_view s) {
  if (std::optional<Value> v = parseBool(s)) return v->boolValue();
  return std::nullopt;
}

// util::VerifyJavaStringFormat: false if a string has more than one argument and any of them is
// not positional (%s %s, %1$s %s), as translations may reorder them.
bool verifyJavaStringFormat(std::string_view s) {
  size_t argCount = 0;
  bool nonPositional = false;
  const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '%' && i + 1 < s.size()) {
      i++;
      if (s[i] == '%' || s[i] == 'n') {
        i++;
        continue;
      }
      argCount++;
      size_t digits = 0;
      while (i + digits < s.size() && isDigit(s[i + digits])) digits++;
      if (digits > 0) {
        i += digits;
        if (i < s.size() && s[i] != '$') nonPositional = true;  // a width, not a position
      } else if (s[i] == '<') {
        nonPositional = true;  // the last argument again
        i++;
        if (i < s.size() && s[i] == '$') i++;
      } else {
        nonPositional = true;
      }
      while (i < s.size() && (s[i] == '-' || s[i] == '#' || s[i] == '+' || s[i] == ' ' ||
                              s[i] == ',' || s[i] == '(' || isDigit(s[i]))) {
        i++;
      }
      // A conversion only Time.format() has: not a String.format() string at all.
      if (i < s.size() && std::string_view("DFKMWZkmwyz").find(s[i]) != std::string_view::npos) {
        return true;
      }
    }
    if (i < s.size()) i++;
  }
  return !(argCount > 1 && nonPositional);
}

// ParseFormatTypeNoEnumsOrFlags.
uint32_t formatOf(std::string_view s) {
  if (s == "reference") return kFormatReference;
  if (s == "string") return kFormatString;
  if (s == "integer") return kFormatInteger;
  if (s == "boolean") return kFormatBoolean;
  if (s == "color") return kFormatColor;
  if (s == "float") return kFormatFloat;
  if (s == "dimension") return kFormatDimension;
  if (s == "fraction") return kFormatFraction;
  return 0;
}

// ParseFormatAttribute: formats joined by '|', each with whitespace around; 0 if one is not a
// format.
uint32_t formatsOf(std::string_view s) {
  uint32_t mask = 0;
  for (;;) {
    const size_t bar = s.find('|');
    const std::string_view part = trim(s.substr(0, bar));
    uint32_t format = part == "enum"    ? kFormatEnum
                      : part == "flags" ? kFormatFlags
                                        : formatOf(part);
    if (format == 0) return 0;
    mask |= format;
    if (bar == std::string_view::npos) return mask;
    s.remove_prefix(bar + 1);
  }
}

// The value of attribute `name` with no namespace, as written.
std::optional<std::string_view> attribute(pugi::xml_node el, const char* name) {
  if (pugi::xml_attribute a = el.attribute(name)) return std::string_view(a.value());
  return std::nullopt;
}

// xml::FindNonEmptyAttribute: the value without whitespace around, if any is left.
std::optional<std::string_view> nonEmptyAttribute(pugi::xml_node el, const char* name) {
  if (std::optional<std::string_view> v = attribute(el, name)) {
    if (const std::string_view t = trim(*v); !t.empty()) return t;
  }
  return std::nullopt;
}

// ResourceUtils::ExtractResourceName: [package:]type/entry, where the first ':' before an entry
// ends the package and the first '/' the type, in either order. One with nothing before it does
// not, and the next may. False if there is such a ':' and no package, or such a '/' and no type:
// only the parent of a style may be written so (#324).
bool extractResourceName(std::string_view s, std::string_view* package, std::string_view* type,
                         std::string_view* entry) {
  if (!s.empty() && s[0] == '@') s.remove_prefix(1);
  size_t start = 0;
  bool hasPackage = false;
  bool hasType = false;
  for (size_t i = 0; i < s.size(); i++) {
    if (type->empty() && s[i] == '/') {
      hasType = true;
      *type = s.substr(start, i - start);
      start = i + 1;
    } else if (package->empty() && s[i] == ':') {
      hasPackage = true;
      *package = s.substr(start, i - start);
      start = i + 1;
    }
  }
  *entry = s.substr(start);
  return !(hasPackage && package->empty()) && !(hasType && type->empty());
}

const struct {
  std::string_view element;
  ResType type;
  uint32_t formats;
} kItemElements[] = {
    {"bool", ResType::Bool, kFormatBoolean},
    {"color", ResType::Color, kFormatColor},
    {"dimen", ResType::Dimen, kFormatFloat | kFormatFraction | kFormatDimension},
    {"drawable", ResType::Drawable, kFormatColor},
    {"fraction", ResType::Fraction, kFormatFloat | kFormatFraction | kFormatDimension},
    {"integer", ResType::Integer, kFormatInteger},
    {"string", ResType::String, kFormatString},
};

// The types of aapt2 that a reference may name and no ResType stands for (#142). aapt2 has
// overlayable too, but does not read it in a reference: @overlayable/o is text.
constexpr std::string_view kOtherRefTypes[] = {"configVarying", "macro"};

// ParseResourceNamedType, of the type a reference names: `type`, and `otherType` where no ResType
// is all of it (ResName::otherType). What comes before the first '.' is a type, and what follows
// it, if anything, only names one of that type (#293). False if there is no such type.
bool parseRefType(std::string_view name, ResType* type, std::string* otherType) {
  const size_t dot = name.find('.');
  if (dot != std::string_view::npos && dot + 1 == name.size()) return false;
  const std::string_view base = name.substr(0, dot);
  const std::optional<ResType> parsed = parseResType(base);
  if (!parsed && std::find(std::begin(kOtherRefTypes), std::end(kOtherRefTypes), base) ==
                     std::end(kOtherRefTypes)) {
    return false;
  }
  *type = parsed.value_or(ResType::Anim);
  if (!parsed || dot != std::string_view::npos) *otherType = std::string(name);
  return true;
}

// Elements aapt2 reads that this does not yet.
constexpr std::string_view kUnsupported[] = {
    "add-resource",
    "configVarying",
    "overlayable",
};

// The elements that give the <public>s in them ids one after another, and what each makes them.
const struct {
  std::string_view element;
  Visibility visibility;
  bool staged;
  bool alias;  // the id is that they had while staged, and not theirs
} kPublicGroups[] = {
    {"public-group", Visibility::Public, false, false},
    {"staging-public-group", Visibility::Public, true, false},
    {"staging-public-group-final", Visibility::Undefined, false, true},
};

class Parser {
 public:
  Parser(const XmlDocument& doc, const std::filesystem::path& file, const Config& config,
         const LoadOptions& options, ParsedFolder& out, Diagnostics& diag)
      : doc_(doc),
        file_(file),
        config_(config),
        options_(options),
        out_(out),
        diag_(diag),
        translatable_(utf8(file.filename()).rfind("donottranslate", 0) != 0) {}

  void parseResources(pugi::xml_node resources) {
    for (pugi::xml_node node : resources.children()) {
      if (node.type() == pugi::node_pcdata || node.type() == pugi::node_cdata) {
        if (!trim(node.value()).empty()) error(node, "plain text not allowed here");
        continue;
      }
      if (node.type() != pugi::node_element) continue;
      if (!elementNamespace(node).empty()) continue;  // another namespace: skipped
      const std::string_view name = node.name();
      if (name == "skip" || name == "eat-comment") continue;

      ParsedResource res;
      res.config = config_;
      res.source = at(node);
      if (std::optional<std::string_view> product = nonEmptyAttribute(node, "product")) {
        res.product = std::string(*product);
      }
      children_.clear();
      if (!parseResource(node, res)) continue;
      res.children = children_.size();
      add(std::move(res));
      for (ParsedResource& child : children_) add(std::move(child));
    }
  }

 private:
  Source at(pugi::xml_node node) const { return {file_, doc_.line(node)}; }
  void error(pugi::xml_node node, std::string message) {
    diag_.error(at(node), std::move(message));
  }

  // A resource read, whose name the table builder checks when it adds it, as AddResourcesToTable
  // does, after the resources before it (#159).
  void add(ParsedResource res) {
    res.checkName = true;
    out_.resources.push_back(std::move(res));
  }

  // An id that @+[package:]id/ makes, its name checked as any resource's, though a bad one fails
  // nothing (ParsedResource::ofReference). aapt2's ParseXml adds it to the table as soon as it
  // reads it, before the resource it is in, and whether that one is read or not.
  void addId(const std::string& name, const Source& source, const std::string& package = "",
             const std::string& otherType = "") {
    ParsedResource id = makeIdResource(name, source);
    id.package = package;
    id.otherType = otherType;
    id.ofReference = true;
    add(std::move(id));
  }

  // ParseFlag and GetFlagStatus: the android:featureFlag of `el`, or nullopt, with why in `why`, if
  // the options give the flag no value.
  std::optional<Flag> flagOf(pugi::xml_node el, std::string* why) const {
    Flag flag;
    for (pugi::xml_attribute a : el.attributes()) {
      if (localName(a.name()) != "featureFlag" || attributeNamespace(el, a) != kAndroidNamespace) {
        continue;
      }
      flag.name = std::string(trim(a.value()));
      break;
    }
    if (flag.name.empty()) return flag;
    const bool negated = flag.name[0] == '!';
    const std::string name = flag.name.substr(negated ? 1 : 0);
    const auto value = options_.featureFlags.find(name);
    if (value == options_.featureFlags.end()) {
      *why = "Resource flag value undefined: '" + name + "'";
      return std::nullopt;
    }
    flag.status = value->second != negated ? FlagStatus::Enabled : FlagStatus::Disabled;
    return flag;
  }

  bool parseResource(pugi::xml_node el, ParsedResource& res) {
    const std::string_view element = el.name();
    std::string why;
    std::optional<Flag> flag = flagOf(el, &why);
    if (!flag) {
      error(el, why);
      return false;
    }
    res.flag = std::move(*flag);
    std::string type(element);
    uint32_t formats = 0;
    bool canBeItem = true;
    bool canBeBag = true;
    if (element == "item") {
      canBeBag = false;
      formats = kFormatAny;
      std::optional<std::string_view> itemType = nonEmptyAttribute(el, "type");
      if (!itemType) {
        error(el, "<item> must have a 'type' attribute");
        return false;
      }
      type = std::string(*itemType);
      if (std::optional<std::string_view> format = nonEmptyAttribute(el, "format")) {
        formats = formatOf(*format);
        if (formats == 0) {
          error(el, "'" + std::string(*format) + "' is an invalid format");
          return false;
        }
      }
    } else if (element == "bag") {
      // A bag of the type it names: <bag type="style"> is a <style>.
      canBeItem = false;
      std::optional<std::string_view> bagType = nonEmptyAttribute(el, "type");
      if (!bagType) {
        error(el, "<bag> must have a 'type' attribute");
        return false;
      }
      type = std::string(*bagType);
    }

    const std::optional<std::string_view> name = nonEmptyAttribute(el, "name");
    auto needName = [&]() {
      if (name) {
        res.name = std::string(*name);
        return true;
      }
      error(el, "<" + std::string(element) + "> missing 'name' attribute");
      return false;
    };

    if (type == "id") {
      if (!needName()) return false;
      res.type = ResType::Id;
      if (!parseItem(el, res, formats)) return false;
      ParsedItem& item = std::get<ParsedItem>(res.value);
      const bool empty =
          (item.kind == ParsedItem::Kind::String && item.text.empty()) ||
          (item.kind == ParsedItem::Kind::Literal && item.literal.kind() == ValueKind::Null);
      if (empty) {
        item.kind = ParsedItem::Kind::Id;
      } else if (item.kind != ParsedItem::Kind::Reference || item.ref.type != ResType::Id) {
        // aapt2 names the element its parser is at once the value is read, which is none where the
        // XML breaks off in it (#350).
        error(el, "<" + (doc_.isUnclosed(el) ? "" : std::string(element)) +
                      "> inner element must either be a resource reference or empty");
        return false;
      }
      return true;
    }
    if (type == "macro") {
      if (needName()) parseMacro(el, res);
      return false;  // no resource of the table
    }
    for (std::string_view unsupported : kUnsupported) {
      if (type == unsupported) {
        error(el, "<" + type + "> is not supported yet");
        return false;
      }
    }

    if (canBeItem) {
      for (const auto& item : kItemElements) {
        if (type != item.element) continue;
        if (!needName()) return false;
        res.type = item.type;
        return parseItem(el, res, formats != 0 ? formats : item.formats);
      }
    }
    if (canBeBag) {
      if (type == "array") return needName() && parseArray(el, res);
      if (type == "integer-array") return needName() && parseArray(el, res, kFormatInteger);
      if (type == "string-array") return needName() && parseArray(el, res, kFormatString);
      if (type == "attr") return needName() && parseAttr(el, res, /*weak=*/false);
      if (type == "declare-styleable") return needName() && parseDeclareStyleable(el, res);
      if (type == "plurals") return needName() && parsePlurals(el, res);
      if (type == "style") return needName() && parseStyle(el, res);
      if (type == "public") return needName() && parsePublic(el, res);
      if (type == "java-symbol" || type == "symbol") return needName() && parseSymbol(el, res);
      for (const auto& group : kPublicGroups) {
        if (type == group.element) return parsePublicGroup(el, group);
      }
    }
    if (canBeItem) {
      // <item type="layout"> and the like can only be references.
      if (std::optional<ResType> refType = parseResType(type)) {
        if (!needName()) return false;
        res.type = *refType;
        std::optional<ParsedItem> item = parseXml(el, kFormatReference, /*allowRaw=*/false);
        if (!item) {
          error(el, "invalid value for type '" + type + "'. Expected a reference");
          return false;
        }
        res.value = std::move(*item);
        return true;
      }
    }
    error(el, "unknown resource type '" + type + "'");
    return false;
  }

  // ParseMacro. aapt2 takes no notice of its android:featureFlag.
  void parseMacro(pugi::xml_node el, const ParsedResource& res) {
    if (config_ != Config{}) {
      error(el,
            "<macro> tags cannot be declared in configurations other than the default "
            "configuration'");  // the ' is aapt2's
      return;
    }
    std::optional<Flattened> flat = flatten(el);
    if (!flat) return;
    if (!res.product.empty() && res.product != "default") {
      error(el, "<macro> with a product is not supported yet");
      return;
    }
    const std::string name = "resource 'macro/" + res.name + "'";
    if (!isValidEntryName(res.name)) {
      error(el, name + " has invalid entry name '" + res.name + "'");
      return;
    }
    if (std::any_of(out_.macros.begin(), out_.macros.end(), [&](const ParsedMacro& m) {
          return m.name == res.name && m.source.file == res.source.file;
        })) {
      error(el, "duplicate value for " + name + " with config ''");
      return;
    }
    ParsedMacro macro;
    macro.name = res.name;
    macro.source = res.source;
    ParsedItem& contents = macro.contents;
    contents.source = res.source;
    if (!flat->styled.spans.empty()) {
      contents.kind = ParsedItem::Kind::StyledString;
      contents.text = std::move(flat->styled.text);
      contents.spans = std::move(flat->styled.spans);
    } else {
      // An @+id/ makes no id here, as aapt2 reads the contents only once the ids are made.
      if (!tryParseItem(el, flat->raw, 0, contents, /*makeId=*/false)) {
        contents.kind = ParsedItem::Kind::Raw;
      }
      contents.text = std::string(trim(flat->raw));
      macro.string = std::move(flat->styled.text);
    }
    out_.macros.push_back(std::move(macro));
  }

  // ParseItem, and ParseString for a string.
  bool parseItem(pugi::xml_node el, ParsedResource& res, uint32_t formats) {
    if (formats == kFormatString) return parseString(el, res);
    std::optional<ParsedItem> item = parseXml(el, formats, /*allowRaw=*/false);
    if (!item) {
      error(el, "invalid " + std::string(toString(res.type)));
      return false;
    }
    res.value = std::move(*item);
    return true;
  }

  bool parseString(pugi::xml_node el, ParsedResource& res) {
    bool formatted = true;
    bool translatable = translatable_;
    if (std::optional<std::string_view> v = attribute(el, "formatted")) {
      std::optional<bool> b = boolOf(*v);
      if (!b) {
        error(el, "invalid value for 'formatted'. Must be a boolean");
        return false;
      }
      formatted = *b;
    }
    if (std::optional<std::string_view> v = attribute(el, "translatable")) {
      std::optional<bool> b = boolOf(*v);
      if (!b) {
        error(el, "invalid value for 'translatable'. Must be a boolean");
        return false;
      }
      translatable = *b;
    }
    std::optional<ParsedItem> item = parseXml(el, kFormatString, /*allowRaw=*/false);
    if (!item) {
      error(el, "not a valid string");
      return false;
    }
    if (item->kind == ParsedItem::Kind::String && formatted && translatable &&
        !verifyJavaStringFormat(item->text)) {
      error(el,
            "multiple substitutions specified in non-positional format; did you mean to add "
            "the formatted=\"false\" attribute?");
      return false;
    }
    res.value = std::move(*item);
    return true;
  }

  // ResourceParser::ParseXml: a value element as a styled string if it has tags, else as a
  // literal or reference `formats` allows, else as a string if they allow one, else (`allowRaw`)
  // as text to read later, else as @null if there is no text. nullopt if none of these.
  std::optional<ParsedItem> parseXml(pugi::xml_node el, uint32_t formats, bool allowRaw) {
    std::optional<Flattened> flat = flatten(el);
    if (!flat) return std::nullopt;
    ParsedItem item;
    item.source = at(el);
    if (!flat->styled.spans.empty()) {
      item.kind = ParsedItem::Kind::StyledString;
      item.text = std::move(flat->styled.text);
      item.spans = std::move(flat->styled.spans);
      return item;
    }
    if (tryParseItem(el, flat->raw, formats, item)) return item;
    if (formats & kFormatString) {
      item.kind = ParsedItem::Kind::String;
      item.text = std::move(flat->styled.text);
      return item;
    }
    if (allowRaw) {
      item.kind = ParsedItem::Kind::Raw;
      item.text = std::string(trim(flat->raw));
      return item;
    }
    if (trim(flat->raw).empty()) {
      item.literal = Value::null();
      return item;
    }
    return std::nullopt;
  }

  // ResourceUtils::TryParseItemForAttribute by format: @null, @empty, a reference, then the
  // literals `formats` allows.
  bool tryParseItem(pugi::xml_node el, std::string_view raw, uint32_t formats, ParsedItem& item,
                    bool makeId = true) {
    const std::string_view t = trim(raw);
    if (t == "@null" || t == "@empty") {
      item.literal = t == "@null" ? Value::null() : Value::empty();
      return true;
    }
    std::optional<ParsedReference> ref = parseReference(raw);
    // The id is in the package as written, not resolved as the reference is, as
    // ResourceParser::ParseXml makes it, which the table builder keeps only in that package
    // (#131).
    if (ref && ref->create && makeId) {
      addId(ref->name.entry, item.source, ref->name.package, ref->name.otherType);
    }
    // @+id/ of a name no id can have is not a reference: <string>@+id/1x</string> is that text.
    if (ref && (!ref->create || isValidEntryName(ref->name.entry))) {
      item.kind = ref->attr ? ParsedItem::Kind::AttrRef : ParsedItem::Kind::Reference;
      item.ref = std::move(ref->name);
      item.formats = formats;
      resolvePackage(el, item.ref);
      return true;
    }
    if (std::optional<Value> v = parseLiteral(raw, formats)) {
      item.literal = *v;
      return true;
    }
    return false;
  }

  // Goes through the tags in one another, of any depth, without calling itself for each, which
  // would run out of stack (#334).
  std::optional<Flattened> flatten(pugi::xml_node el) {
    struct OpenTag {
      pugi::xml_node element;
      bool span;
      bool xliffG;
    };
    Flattened out;
    std::vector<FlatPiece> pieces;
    std::string current;
    std::optional<size_t> first;  // the first piece of text, and the last
    std::optional<size_t> last;
    bool sawSpan = false;
    bool inXliffG = false;

    auto flush = [&] {
      if (current.empty()) return;
      last = pieces.size();
      if (!first) first = last;
      pieces.push_back({FlatPiece::Kind::Text, std::move(current)});
      current.clear();
    };
    std::vector<OpenTag> open;
    std::optional<NamespaceScope> namespaces;  // once there is a tag
    for (pugi::xml_node node = el.first_child(); node || !open.empty();) {
      if (!node) {  // the end of the innermost tag
        const OpenTag tag = open.back();
        open.pop_back();
        flush();
        if (tag.span) pieces.push_back({FlatPiece::Kind::SpanEnd, {}});
        if (tag.xliffG) inXliffG = false;
        namespaces->leave(tag.element);
        node = tag.element.next_sibling();
        continue;
      }
      if (node.type() == pugi::node_pcdata || node.type() == pugi::node_cdata) {
        current += node.value();
        out.raw += node.value();
      }
      if (node.type() != pugi::node_element) {
        node = node.next_sibling();
        continue;
      }
      flush();
      if (!namespaces) namespaces.emplace(el);
      namespaces->enter(node);
      const std::string_view ns = namespaces->ofElement(node);
      const bool span = ns.empty();
      const bool xliffG = ns == kXliffNamespace && localName(node.name()) == "g";
      if (span) {
        // An HTML tag, which is a span named for it and its attributes, in the order
        // XmlPullParser keeps them in: by namespace, then by name.
        std::string name = node.name();
        std::vector<std::tuple<std::string_view, std::string_view, const char*>> attributes;
        for (pugi::xml_attribute a : node.attributes()) {
          if (isNamespaceDeclaration(a)) continue;
          attributes.emplace_back(namespaces->ofAttribute(a), localName(a.name()), a.value());
        }
        std::sort(attributes.begin(), attributes.end(), [](const auto& a, const auto& b) {
          return std::tie(std::get<0>(a), std::get<1>(a)) <
                 std::tie(std::get<0>(b), std::get<1>(b));
        });
        for (const auto& [uri, attribute, value] : attributes) {
          name += ';';
          name += attribute;
          name += '=';
          name += value;
        }
        pieces.push_back({FlatPiece::Kind::Span, std::move(name)});
        sawSpan = true;
      } else if (xliffG) {
        if (inXliffG) {
          error(node, "illegal nested XLIFF 'g' tag");
          return std::nullopt;
        }
        inXliffG = true;
      }
      // Any other tag (another XLIFF tag, or another namespace) only keeps its text.
      open.push_back({node, span, xliffG});
      node = node.first_child();
    }
    // Where the XML breaks off in `el`, FlattenXmlSubtree stops with the text since the last tag
    // in `raw` alone: <string>it's</b> has no error of its own, and <dimen>x</b> has (#350).
    if (!doc_.isUnclosed(el)) flush();

    // With no tags, the first piece of text loses its leading whitespace and the last its
    // trailing whitespace, as written: before \-escapes and "quotes" are read.
    if (!sawSpan && first) {
      pieces[*first].data = std::string(trimLeading(pieces[*first].data));
      pieces[*last].data = std::string(trimTrailing(pieces[*last].data));
    }

    StringBuilder builder;
    std::vector<size_t> spans;  // those not ended yet
    for (FlatPiece& piece : pieces) {
      switch (piece.kind) {
        case FlatPiece::Kind::Text: builder.appendText(piece.data); break;
        case FlatPiece::Kind::Span:
          spans.push_back(builder.startSpan(std::move(piece.data)));
          break;
        case FlatPiece::Kind::SpanEnd:
          builder.endSpan(spans.back());
          spans.pop_back();
          break;
      }
    }
    if (!builder.error().empty()) {
      error(el, builder.error());
      return std::nullopt;
    }
    out.styled.text = std::move(builder.text());
    out.styled.spans = std::move(builder.spans());
    return out;
  }

  // The elements of a bag that hold its items: other elements fail it, but for <skip> and
  // <eat-comment>; text and comments are ignored.
  template <typename Fn>
  bool forEachItem(pugi::xml_node el, const char* itemName, Fn&& fn) {
    bool ok = true;
    for (pugi::xml_node child : el.children()) {
      if (child.type() != pugi::node_element) continue;
      const bool plain = elementNamespace(child).empty();
      const std::string_view name = child.name();
      if (plain && name == itemName) {
        ok &= fn(child);
      } else if (!(plain && (name == "skip" || name == "eat-comment"))) {
        error(child, "unknown tag <" + std::string(name) + "> in <" + el.name() + ">");
        ok = false;
      }
    }
    return ok;
  }

  bool parseArray(pugi::xml_node el, ParsedResource& res, uint32_t formats = 0) {
    res.type = ResType::Array;
    if (formats == 0) {
      formats = kFormatAny;
      if (std::optional<std::string_view> format = nonEmptyAttribute(el, "format")) {
        formats = formatOf(*format);
        if (formats == 0) {
          error(el, "'" + std::string(*format) + "' is an invalid format");
          return false;
        }
      }
    }
    if (std::optional<std::string_view> v = attribute(el, "translatable"); v && !boolOf(*v)) {
      error(el, "invalid value for 'translatable'. Must be a boolean");
      return false;
    }
    ParsedArray array;
    const bool ok = forEachItem(el, "item", [&](pugi::xml_node item) {
      std::optional<ParsedItem> value = parseXml(item, formats, /*allowRaw=*/false);
      if (!value) {
        error(item, "could not parse array item");
        return false;
      }
      std::string why;
      const std::optional<Flag> flag = flagOf(item, &why);
      if (!flag) {
        error(item, why);
        return false;
      }
      array.items.push_back({std::move(*value), flag->status == FlagStatus::Disabled});
      return true;
    });
    res.value = std::move(array);
    return ok;
  }

  bool parsePlurals(pugi::xml_node el, ParsedResource& res) {
    res.type = ResType::Plurals;
    static constexpr std::string_view kQuantities[] = {"zero", "one",  "two",
                                                       "few",  "many", "other"};
    ParsedPlurals plurals;
    const bool ok = forEachItem(el, "item", [&](pugi::xml_node item) {
      std::optional<std::string_view> quantity = nonEmptyAttribute(item, "quantity");
      if (!quantity) {
        error(item, "<item> in <plurals> requires attribute 'quantity'");
        return false;
      }
      size_t index = 0;
      while (index < 6 && kQuantities[index] != *quantity) index++;
      if (index == 6) {
        error(item, "<item> in <plural> has invalid value '" + std::string(*quantity) +
                        "' for attribute 'quantity'");
        return false;
      }
      if (plurals.items[index]) {
        error(item, "duplicate quantity '" + std::string(*quantity) + "'");
        return false;
      }
      plurals.items[index] = parseXml(item, kFormatString, /*allowRaw=*/false);
      return plurals.items[index].has_value();
    });
    res.value = std::move(plurals);
    return ok;
  }

  bool parseStyle(pugi::xml_node el, ParsedResource& res) {
    res.type = ResType::Style;
    ParsedStyle style;
    if (std::optional<std::string_view> parent = attribute(el, "parent")) {
      // parent="" is no parent, nor is one inferred then; aapt2 takes parent=" " for it too.
      parent = trim(*parent);
      if (!parent->empty()) {
        std::string why;
        style.parent = parseStyleParent(*parent, &why);
        if (!style.parent) {
          error(el, why);
          return false;
        }
        resolvePackage(el, *style.parent);
      }
    } else if (const size_t dot = res.name.rfind('.'); dot != std::string::npos) {
      style.parent = ResName{"", ResType::Style, res.name.substr(0, dot)};
    }
    const bool ok = forEachItem(el, "item", [&](pugi::xml_node item) {
      std::optional<std::string_view> name = nonEmptyAttribute(item, "name");
      if (!name) {
        error(item, "<item> must have a 'name' attribute");
        return false;
      }
      ResName attr = attributeName(item, *name);
      std::optional<ParsedItem> value = parseXml(item, 0, /*allowRaw=*/true);
      if (!value) {
        error(item, "could not parse style item");
        return false;
      }
      std::string why;
      const std::optional<Flag> flag = flagOf(item, &why);
      if (!flag) {
        error(item, why);
        return false;
      }
      // Unlike that of an array, a disabled item is not so much as linked.
      if (flag->status == FlagStatus::Disabled) return true;
      style.items.push_back({std::move(attr), std::move(*value)});
      return true;
    });
    res.value = std::move(style);
    return ok;
  }

  // ResourceUtils::ParseStyleParentReference: [@|?][*][package:][style/]entry, where a type
  // needs the @ or ? or a package. An empty package or type is as none.
  static std::optional<ResName> parseStyleParent(std::string_view s, std::string* why) {
    std::string_view name = s;
    bool leading = false;
    if (name[0] == '@' || name[0] == '?') {
      leading = true;
      name.remove_prefix(1);
    }
    const bool priv = !name.empty() && name[0] == '*';
    if (priv) name.remove_prefix(1);
    std::string_view package;
    std::string_view type;
    std::string_view entry;
    extractResourceName(name, &package, &type, &entry);
    if (!type.empty() && parseResType(type) != ResType::Style) {
      *why = "invalid resource type '" + std::string(type) + "' for parent of style";
      return std::nullopt;
    }
    if (!leading && package.empty() && !type.empty()) {
      *why = "invalid parent reference '" + std::string(s) + "'";
      return std::nullopt;
    }
    ResName parent{std::string(package), ResType::Style, std::string(entry)};
    parent.privateReference = priv;
    return parent;
  }

  static ResName attributeName(pugi::xml_node el, std::string_view s) {
    ResName name = parseAttributeName(s);
    resolvePackage(el, name);
    return name;
  }

  bool parseAttr(pugi::xml_node el, ParsedResource& res, bool weak) {
    res.type = ResType::Attr;
    res.config = Config{};  // aapt2 warns and keeps an <attr> in the default configuration only
    ParsedAttr attr;
    attr.weak = weak;
    uint32_t formats = 0;
    if (std::optional<std::string_view> format = attribute(el, "format")) {
      formats = formatsOf(*format);
      if (formats == 0) {
        error(el, "invalid attribute format '" + std::string(*format) + "'");
        return false;
      }
    }
    std::optional<int32_t> limits[2];
    const char* const kLimits[] = {"min", "max"};
    for (int i = 0; i < 2; i++) {
      std::optional<std::string_view> v = attribute(el, kLimits[i]);
      if (!v) continue;
      const std::string_view t = trim(*v);
      if (std::optional<Value> n = t.empty() ? std::nullopt : parseInteger(t)) {
        limits[i] = n->intValue();
      } else {
        error(el, "invalid '" + std::string(kLimits[i]) + "' value '" + std::string(t) + "'");
        return false;
      }
    }
    if ((limits[0] || limits[1]) && !(formats & kFormatInteger)) {
      error(el, "'min' and 'max' can only be used when format='integer'");
      return false;
    }
    if (limits[0]) attr.min = *limits[0];
    if (limits[1]) attr.max = *limits[1];

    bool ok = true;
    for (pugi::xml_node child : el.children()) {
      if (child.type() != pugi::node_element) continue;
      const std::string_view name = child.name();
      const bool plain = elementNamespace(child).empty();
      if (plain && (name == "enum" || name == "flag")) {
        const bool isEnum = name == "enum";
        if (formats & (isEnum ? kFormatFlags : kFormatEnum)) {
          error(child, isEnum ? "can not define an <enum>; already defined a <flag>"
                              : "can not define a <flag>; already defined an <enum>");
          ok = false;
          continue;
        }
        formats |= isEnum ? kFormatEnum : kFormatFlags;
        std::optional<std::string_view> symbol = nonEmptyAttribute(child, "name");
        std::optional<std::string_view> value = nonEmptyAttribute(child, "value");
        std::optional<Value> number = value ? parseInteger(*value) : std::nullopt;
        if (!symbol || !value || !number) {
          error(child, !symbol  ? "no attribute 'name' found for tag <" + std::string(name) + ">"
                       : !value ? "no attribute 'value' found for tag <" + std::string(name) + ">"
                                : "invalid value '" + std::string(*value) + "' for <" +
                                      std::string(name) + ">; must be an integer");
          ok = false;
          continue;
        }
        ParsedAttr::Symbol s{std::string(*symbol), static_cast<uint32_t>(number->intValue()),
                             number->intFormat(), at(child)};
        auto pos = attr.symbols.begin();
        while (pos != attr.symbols.end() && pos->name < s.name) ++pos;
        if (pos != attr.symbols.end() && pos->name == s.name) {
          error(child, "duplicate symbol '" + s.name + "'");
          ok = false;
          continue;
        }
        children_.push_back({makeIdResource(s.name, s.source)});
        attr.symbols.insert(pos, std::move(s));
      } else if (!(plain && (name == "skip" || name == "eat-comment"))) {
        error(child, "unknown tag <" + std::string(name) + "> in <attr>");
        ok = false;
      }
    }
    if (!ok) return false;
    attr.formats = formats != 0 ? formats : kFormatAny;
    res.value = std::move(attr);
    return true;
  }

  bool parseDeclareStyleable(pugi::xml_node el, ParsedResource& res) {
    res.type = ResType::Styleable;
    res.config = Config{};  // as for <attr>
    ParsedStyleable styleable;
    const bool ok = forEachItem(el, "attr", [&](pugi::xml_node child) {
      std::optional<std::string_view> name = nonEmptyAttribute(child, "name");
      if (!name) {
        error(child, "<attr> tag must have a 'name' attribute");
        return false;
      }
      ResName ref = attributeName(child, *name);
      ParsedResource attr;
      attr.name = ref.entry;
      attr.package = ref.package;
      attr.source = at(child);
      const size_t ids = children_.size();
      if (!parseAttr(child, attr, /*weak=*/true)) return false;
      // An <attr> with no format only refers to one defined elsewhere. One with a package is
      // defined in that package, as ParseDeclareStyleable names it, which the table builder sees
      // is the one being loaded (#109). It comes before the ids of its <enum>s and <flag>s.
      if (std::get<ParsedAttr>(attr.value).formats != kFormatAny) {
        attr.children = children_.size() - ids;
        children_.insert(children_.begin() + static_cast<ptrdiff_t>(ids), std::move(attr));
      }
      styleable.attrs.push_back({std::move(ref), at(child)});
      return true;
    });
    res.value = std::move(styleable);
    return ok;
  }

  bool parsePublic(pugi::xml_node el, ParsedResource& res) {
    std::optional<std::string_view> type = nonEmptyAttribute(el, "type");
    if (!type) {
      error(el, "<public> must have a 'type' attribute");
      return false;
    }
    std::optional<ResType> t = parseResType(*type);
    if (!t) {
      error(el, "invalid resource type '" + std::string(*type) + "' in <public>");
      return false;
    }
    std::optional<ResId> id;
    if (std::optional<std::string_view> text = nonEmptyAttribute(el, "id")) {
      id = resourceIdOf(*text);
      if (!id) {
        error(el, "invalid resource ID '" + std::string(*text) + "' in <public>");
        return false;
      }
    }
    SymbolDecl symbol;
    symbol.type = *t;
    symbol.name = res.name;
    symbol.visibility = Visibility::Public;
    symbol.id = id;
    addSymbol(std::move(symbol), res.source);
    // A public id is also its definition, which aapt2 keeps in the configuration of the folder,
    // as it does a value of any resource there, and only warns of the <public> (#82). It has the
    // product of the <public> (#136). aapt2 adds both as one resource, whose name the table
    // builder checks once, with the symbol (#162).
    if (*t == ResType::Id) {
      out_.resources.push_back(makeIdResource(res.name, res.source, config_, res.product));
      out_.resources.back().flag = res.flag;
    }
    return false;  // nothing more to add
  }

  // ResourceUtils::ParseResourceId: hex, as ResTable::stringToInt reads it, of a type other than
  // 0. The package is checked when ids are given, as aapt2 link does (#154).
  static std::optional<ResId> resourceIdOf(std::string_view text) {
    const std::optional<Value> v = parseInteger(text);
    if (!v || v->intFormat() != IntFormat::Hex) return std::nullopt;
    const auto id = static_cast<ResId>(v->intValue());
    if (typeId(id) == 0) return std::nullopt;
    return id;
  }

  void addSymbol(SymbolDecl symbol, const Source& source) {
    symbol.source = source;
    symbol.position = out_.resources.size();
    out_.symbols.push_back(std::move(symbol));
  }

  // ParseGroupImpl: each <public name=""/> of the group takes the next id from first-id="" on, one
  // named removed_ too, which is left out. A public of the type id is not its definition, as one
  // outside a group is. Any problem in the group leaves all of it out.
  template <typename Group>
  bool parsePublicGroup(pugi::xml_node el, const Group& group) {
    const std::string tag = "<" + std::string(group.element) + ">";
    const std::optional<std::string_view> type = nonEmptyAttribute(el, "type");
    if (!type) {
      error(el, tag + " must have a 'type' attribute");
      return false;
    }
    const std::optional<ResType> t = parseResType(*type);
    if (!t) {
      error(el, "invalid resource type '" + std::string(*type) + "' in " + tag);
      return false;
    }
    const std::optional<std::string_view> first = nonEmptyAttribute(el, "first-id");
    if (!first) {
      error(el, tag + " must have a 'first-id' attribute");
      return false;
    }
    std::optional<ResId> next = resourceIdOf(*first);
    if (!next) {
      error(el, "invalid resource ID '" + std::string(*first) + "' in " + tag);
      return false;
    }
    std::vector<SymbolDecl> symbols;
    bool ok = true;
    for (pugi::xml_node child : el.children()) {
      if (child.type() != pugi::node_element) continue;
      const bool plain = elementNamespace(child).empty();
      const std::string_view childName = child.name();
      if (!plain || childName != "public") {
        if (plain && (childName == "skip" || childName == "eat-comment")) continue;
        error(child, "unknown tag <" + std::string(childName) + "> in " + tag);
        ok = false;
        continue;
      }
      const std::optional<std::string_view> name = nonEmptyAttribute(child, "name");
      std::string why;
      if (!name) {
        why = "<public> must have a 'name' attribute";
      } else if (nonEmptyAttribute(child, "id")) {
        why = "'id' is ignored within " + tag;
      } else if (nonEmptyAttribute(child, "type")) {
        why = "'type' is ignored within " + tag;
      }
      if (!why.empty()) {
        error(child, why);
        ok = false;
        continue;
      }
      const ResId id = (*next)++;
      if (name->rfind("removed_", 0) == 0) continue;
      SymbolDecl symbol;
      symbol.type = *t;
      symbol.name = std::string(*name);
      symbol.visibility = group.visibility;
      symbol.staged = group.staged;
      // AddResourcesToTable leaves out an id of the type 0, which 0x7f000000 after 0x7effffff is:
      // the <public> is one with no id="" then (#294). It does not look at the one of an alias.
      if (group.alias) {
        symbol.stagedId = id;
      } else if (typeId(id) != 0) {
        symbol.id = id;
      }
      symbol.source = at(child);
      symbols.push_back(std::move(symbol));
    }
    if (ok) {
      for (SymbolDecl& symbol : symbols) {
        const Source source = symbol.source;
        addSymbol(std::move(symbol), source);
      }
    }
    return false;  // nothing more to add
  }

  bool parseSymbol(pugi::xml_node el, const ParsedResource& res) {
    std::optional<std::string_view> type = nonEmptyAttribute(el, "type");
    if (!type) {
      error(el, "<" + std::string(el.name()) + "> must have a 'type' attribute");
      return false;
    }
    std::optional<ResType> t = parseResType(*type);
    if (!t) {
      error(el, "invalid resource type '" + std::string(*type) + "' in <" + el.name() + ">");
      return false;
    }
    // It marks the resource private, which no table or dump shows, but it must exist.
    SymbolDecl symbol;
    symbol.type = *t;
    symbol.name = res.name;
    symbol.visibility = Visibility::Private;
    addSymbol(std::move(symbol), res.source);
    return false;
  }

  const XmlDocument& doc_;
  const SourceFile file_;
  const Config& config_;
  const LoadOptions& options_;
  ParsedFolder& out_;
  Diagnostics& diag_;
  // Whether a string that does not say so is to be translated, and so to have a format that can be:
  // not in a file whose name starts with "donottranslate", as aapt2 compile has it.
  const bool translatable_;
  // aapt2's child_resources of the element being read, in the order AddResourcesToTable adds them
  // after the element's resource: the <attr>s of a <declare-styleable>, each followed by its own
  // children, and the ids of <enum>s and <flag>s. A resource's children go in only if it is read
  // (#156), and the table builder adds them only if it adds it (#159).
  std::vector<ParsedResource> children_;
};

}  // namespace

bool isValidEntryName(std::string_view name) {
  if (name.empty()) return false;
  Utf8Reader reader(name);
  for (bool first = true; reader.hasNext(); first = false) {
    const uint32_t c = reader.next();
    if (c < 0x80) {
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') continue;
      if (first || !((c >= '0' && c <= '9') || c == '.' || c == '-')) return false;
    } else if (reader.invalid() || !(first ? isXidStart(c) : isXidContinue(c))) {
      // No name has bytes that are not UTF-8, as expat gives only UTF-8, whatever the encoding of
      // the file (#78). aapt2 reads them as some character or other, or as the end of the name.
      return false;
    }
  }
  return true;
}

ParsedResource makeIdResource(std::string name, const Source& source, const Config& config,
                              std::string product) {
  ParsedResource id;
  id.type = ResType::Id;
  id.name = std::move(name);
  id.config = config;
  id.product = std::move(product);
  ParsedItem item;
  item.kind = ParsedItem::Kind::Id;
  item.source = source;
  id.value = std::move(item);
  id.source = source;
  return id;
}

void parseValues(std::string_view xml, const std::filesystem::path& file, const Config& config,
                 const LoadOptions& options, ParsedFolder& out, Diagnostics& diag) {
  XmlDocument doc;
  std::string why;
  int line = 0;
  const bool wellFormed = doc.load(xml, XmlExtent::RootElement, &why, &line);
  // aapt2 reads the elements as XmlPullParser gives them, and so gives the errors of those before
  // the place where the XML breaks off, and of the ones it breaks off in as if they ended there,
  // before the error of the XML itself. Of a wrong root, it reads no further (#350).
  if (const pugi::xml_node root = doc.root()) {
    if (!elementNamespace(root).empty() || std::string_view(root.name()) != "resources") {
      diag.error({file, doc.line(root)}, "root element must be <resources>");
      return;
    }
    Parser(doc, file, config, options, out, diag).parseResources(root);
  }
  if (!wellFormed) diag.error({file, line}, "xml parser error: " + why);
}

ResName parseAttributeName(std::string_view text) {
  const std::string_view trimmed = trim(text);
  std::string_view s = trimmed;
  const bool priv = !s.empty() && s[0] == '*';
  if (priv) s.remove_prefix(1);
  ResName name{"", ResType::Attr, std::string(trimmed)};
  name.privateReference = priv;
  if (const size_t colon = s.find(':'); colon != std::string_view::npos) {
    name.package = std::string(s.substr(0, colon));
    if (colon + 1 < s.size()) name.entry = std::string(s.substr(colon + 1));
  }
  return name;
}

std::optional<ResName> parseResourceName(std::string_view text) {
  ResName name;
  name.privateReference = !text.empty() && text[0] == '*';
  if (name.privateReference) text.remove_prefix(1);
  std::string_view package;
  std::string_view type;
  std::string_view entry;
  if (!extractResourceName(text, &package, &type, &entry)) return std::nullopt;
  if (!parseRefType(type, &name.type, &name.otherType) || entry.empty()) return std::nullopt;
  name.package = std::string(package);
  name.entry = std::string(entry);
  return name;
}

std::optional<ParsedReference> parseReference(std::string_view text) {
  const std::string_view t = trim(text);
  if (t.empty()) return std::nullopt;
  ParsedReference ref;
  if (t[0] == '@') {
    std::string_view rest = t.substr(1);
    if (!rest.empty() && rest[0] == '+') {
      ref.create = true;
      rest.remove_prefix(1);
    }
    std::optional<ResName> name = parseResourceName(rest);
    if (!name) return std::nullopt;
    if (ref.create && (name->privateReference || name->type != ResType::Id)) return std::nullopt;
    ref.name = std::move(*name);
    return ref;
  }
  if (t[0] == '?') {
    std::string_view package;
    std::string_view type;
    std::string_view entry;
    if (!extractResourceName(t.substr(1), &package, &type, &entry)) return std::nullopt;
    if ((!type.empty() && type != "attr") || entry.empty()) return std::nullopt;
    ref.attr = true;
    ref.name = {std::string(package), ResType::Attr, std::string(entry)};
    return ref;
  }
  return std::nullopt;
}

std::optional<std::string> buildString(std::string_view raw, std::string* error) {
  StringBuilder builder;
  builder.appendText(raw);
  if (!builder.error().empty()) {
    *error = builder.error();
    return std::nullopt;
  }
  return std::move(builder.text());
}

std::string buildXmlString(std::string_view raw) {
  StringBuilder builder(/*preserveSpaces=*/true);
  builder.appendText(raw);
  return std::move(builder.text());
}

}  // namespace hydroid::res::detail
