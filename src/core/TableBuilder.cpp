#include "core/TableBuilder.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "core/Formats.h"
#include "core/ValuesParser.h"
#include "core/Whitespace.h"
#include "core/Xml.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res::detail {
namespace {

using Key = std::pair<ResType, std::string>;  // ordered as aapt2 gives ids: type, then name

struct PendingValue {
  Config config;
  std::string product;
  ParsedValue value;
  Source source;
  Flag flag;
};

struct PendingEntry {
  std::vector<PendingValue> values;
  Visibility visibility = Visibility::Undefined;
  bool staged = false;            // of the declaration that gave it that visibility
  Source visibilitySource;        // that declaration, the first
  std::optional<ResId> id;        // the one a <public id=""> or a group of them gives
  Source idSource;                // that <public>
  std::optional<ResId> stagedId;  // the one a <staging-public-group-final> gives
  Source stagedIdSource;
};

// The place of a resource among those a file is itself, not a values file's: an XML file is one,
// and then one for each <aapt:attr> in it, in the order read. kNotAFile, after them all, is that of
// any other resource, as of the ids of the XML file.
constexpr size_t kNotAFile = std::numeric_limits<size_t>::max();

// The table aapt2 compile makes of a file: of each such place, package as written ("" before any
// other), type and name, one value for each configuration and product.
using FileKey = std::tuple<size_t, std::string, Key>;
using FileTable = std::map<FileKey, PendingEntry>;

// The most bytes a string of a pool of an APK can have, as aapt2 writes it, and what it writes in
// place of a longer one (StringPool's EncodeString, #385).
constexpr size_t kMaxPooledBytes = 0x7fff;
constexpr const char* kTooLarge = "STRING_TOO_LARGE";

// The bytes of `s` in a pool, in Java's modified UTF-8: a code point past U+FFFF, of 4 bytes in
// UTF-8, is two surrogates of 3 each.
size_t pooledBytes(const std::string& s) {
  return s.size() + 2 * static_cast<size_t>(std::count_if(s.begin(), s.end(), [](char c) {
                      return static_cast<unsigned char>(c) >= 0xf0;
                    }));
}

bool isTooLarge(const std::string& s) {
  // Most need no count: those that fit if every code point of them is of 4 bytes.
  return s.size() > kMaxPooledBytes / 3 * 2 && pooledBytes(s) > kMaxPooledBytes;
}

// aapt2's words, and then of what `s`, which is too large, is: "it", "the name of the resource".
std::string tooLargeMessage(const std::string& s, const std::string& what) {
  return std::string("string too large to encode using UTF-8 written instead as '") + kTooLarge +
         "': " + what + " has " + std::to_string(pooledBytes(s)) + " bytes, more than " +
         std::to_string(kMaxPooledBytes);
}

// `s` as a pool of an APK has it: aapt2 copies it up to its first NUL, and every byte it has room
// for after that stays NUL, 6 for a code point past U+FFFF (#396). Only a \u0000 makes one.
void clearAfterNul(std::string& s) {
  const size_t nul = s.find('\0');
  if (nul == std::string::npos) return;
  const size_t cleared = pooledBytes(s.substr(nul));
  s.resize(nul);
  s.append(cleared, '\0');
}

std::string nameOf(ResType type, const std::string& entry) {
  return std::string(toString(type)) + "/" + entry;
}

// `x` as printf's `format` writes it.
std::string hex(const char* format, uint32_t x) {
  char buf[16];
  std::snprintf(buf, sizeof buf, format, static_cast<unsigned>(x));
  return buf;
}

// Android 10, up to which XmlReferenceLinker gives a <gradient> an android:angle.
constexpr int kLastSdkOfAngle = 29;

// Where two values of one configuration and product meet: in one file, which aapt2 compile turns
// into a table of its own, or in two, whose tables aapt2 link merges. The Android Gradle plugin
// gives link the values of each configuration as an overlay (-R) of those before them, whatever
// folders it has made them of (ParsedFolder::mergedValues).
enum class Stage : uint8_t { Compile, Link, Overlay };

// Ids and, in the file that defines them, the <attr>s of <declare-styleable>s, which yield to any
// other value. aapt2 link sees no <attr> as weak (#81): of two that agree, it keeps the first.
bool isWeak(const ParsedValue& v, Stage stage) {
  if (const auto* item = std::get_if<ParsedItem>(&v)) return item->kind == ParsedItem::Kind::Id;
  if (const auto* attr = std::get_if<ParsedAttr>(&v)) return attr->weak && stage == Stage::Compile;
  return false;
}

// Attribute::IsCompatibleWith: two plain attributes of the same formats, but for reference.
bool compatible(const ParsedAttr& a, const ParsedAttr& b) {
  if ((a.formats & ~kFormatAny) != 0 || (b.formats & ~kFormatAny) != 0) return false;
  return (a.formats | kFormatReference) == (b.formats | kFormatReference);
}

enum class Collision : uint8_t { KeepOriginal, TakeNew, Conflict };

// ResourceTable::ResolveValueCollision, for two values of one configuration and product.
Collision resolveCollision(const ParsedValue& existing, const ParsedValue& incoming, Stage stage) {
  const auto* existingAttr = std::get_if<ParsedAttr>(&existing);
  const auto* incomingAttr = std::get_if<ParsedAttr>(&incoming);
  const bool existingWeak = isWeak(existing, stage);
  const bool incomingWeak = isWeak(incoming, stage);
  if (!incomingAttr) {
    if (incomingWeak) return Collision::KeepOriginal;
    return existingWeak ? Collision::TakeNew : Collision::Conflict;
  }
  if (!existingAttr) return existingWeak ? Collision::TakeNew : Collision::Conflict;
  if (compatible(*existingAttr, *incomingAttr)) {
    return existingWeak ? Collision::TakeNew : Collision::KeepOriginal;
  }
  if (existingWeak && existingAttr->formats == kFormatAny) return Collision::TakeNew;
  if (incomingWeak && incomingAttr->formats == kFormatAny) return Collision::KeepOriginal;
  return Collision::Conflict;
}

// ResourceTable::ResolveFlagCollision: of two values, the one an enabled flag is on stays, then the
// one with no flag, or neither, nullopt, where both are alike.
std::optional<Collision> resolveFlags(FlagStatus existing, FlagStatus incoming) {
  if (existing == incoming) return std::nullopt;
  const bool takeNew = existing == FlagStatus::Disabled || incoming == FlagStatus::Enabled;
  return takeNew ? Collision::TakeNew : Collision::KeepOriginal;
}

// Whether the files at `a` and `b` are in one res/ folder.
bool inOneFolder(const Source& a, const Source& b) {
  const std::filesystem::path& pathA = a.file;
  const std::filesystem::path& pathB = b.file;
  return pathA.parent_path().parent_path() == pathB.parent_path().parent_path();
}

// Styleable::MergeWith, which aapt2 calls of an overlay: the attributes of both, in the order of
// package, "" first, and name.
void addAttrs(ParsedStyleable& into, std::vector<ParsedStyleable::Attr> from) {
  std::map<std::pair<std::string, std::string>, ParsedStyleable::Attr> byName;
  for (std::vector<ParsedStyleable::Attr>* attrs : {&into.attrs, &from}) {
    for (ParsedStyleable::Attr& attr : *attrs) {
      std::pair<std::string, std::string> name(attr.name.package, attr.name.entry);
      byName.try_emplace(std::move(name), std::move(attr));
    }
  }
  into.attrs.clear();
  for (auto& [name, attr] : byName) into.attrs.push_back(std::move(attr));
}

// Puts `incoming` among the `values` of one entry, as `stage` resolves its collision with the value
// of its configuration and product. False on a conflict, `incoming` left as it was. Link takes the
// value of a later res/ folder over one it conflicts with, as aapt2 does of its overlays (-R). An
// Overlay is over the values before it, but the plugin fails on a file and a value of one folder.
bool merge(std::vector<PendingValue>& values, PendingValue& incoming, Stage stage) {
  const auto same = std::find_if(values.begin(), values.end(), [&](const PendingValue& v) {
    return v.config == incoming.config && v.product == incoming.product;
  });
  if (same == values.end()) {
    values.push_back(std::move(incoming));
    return true;
  }
  const std::optional<Collision> byFlags = resolveFlags(same->flag.status, incoming.flag.status);
  if (!byFlags && stage == Stage::Overlay) {
    auto* styleable = std::get_if<ParsedStyleable>(&same->value);
    auto* more = std::get_if<ParsedStyleable>(&incoming.value);
    if (styleable && more) {
      addAttrs(*styleable, std::move(more->attrs));
      return true;
    }
  }
  switch (byFlags ? *byFlags : resolveCollision(same->value, incoming.value, stage)) {
    case Collision::KeepOriginal: return true;
    case Collision::TakeNew: *same = std::move(incoming); return true;
    case Collision::Conflict:
      if (stage == Stage::Compile) return false;
      if (inOneFolder(same->source, incoming.source) &&
          (stage == Stage::Link || std::holds_alternative<FileData>(same->value))) {
        return false;
      }
      *same = std::move(incoming);
      return true;
  }
  return false;
}

// The order aapt2's ResourceEntry keeps its values in.
bool valueBefore(const PendingValue& a, const PendingValue& b) {
  const int c = compareConfigs(a.config, b.config);
  return c != 0 ? c < 0 : a.product < b.product;
}

// `name` as aapt2 writes it (ResourceName::to_string): [package:]type/entry.
std::string nameOf(const ResName& name) {
  return (name.package.empty() ? "" : name.package + ":") + name.typeName() + "/" + name.entry;
}

// The name of a reference as link reads it back from the file compile wrote
// (DeserializeReferenceFromPb): the whole of it is written and read again, by ParseResourceName. It
// drops a * before the package, though that makes the reference no private one, and then an @.
// Compile has resolved the xmlns prefixes by then, and none starts with either, so that
// ?*com.probe:attr/a names com.probe, and ?*p:attr/a a package p, whatever xmlns:p is (#292). And a
// ':' or '/' in a part may end another than it did: "*" and "com.probe:a" of ?*:com.probe:a are
// written *:attr/com.probe:a, which is com.probe:attr/a. False if that is no name. The ids an XML
// file makes are read so too, from the header of the file (DeserializeCompiledFileFromPb), but not
// what its attributes refer to, which stays as written.
bool readBack(ResName& name) {
  std::optional<ResName> read = parseResourceName(nameOf(name));
  if (!read) return false;
  read->privateReference = name.privateReference;
  name = std::move(*read);
  return true;
}

// Where the type of `name` is in aapt2's order (ResourceType), which has two that no ResType stands
// for: each comes right after the ResType it is given here with true.
std::pair<ResType, bool> typeOrder(const ResName& name) {
  const std::string base = name.otherType.substr(0, name.otherType.find('.'));
  if (base == "configVarying") return {ResType::Color, true};
  if (base == "macro") return {ResType::Layout, true};
  return {name.type, false};
}

// readBack() of each reference of a value of the package `own` written at `source`, in the order
// link reads them. False at the first that has no name, with aapt2's error, which has no line
// there. Of an attribute of a <declare-styleable> aapt2 does not ask, and keeps one that names
// nothing: it is left out.
bool readBack(ParsedValue& value, const std::string& own, const Source& source, Diagnostics& diag) {
  const auto name = [&](ResName& ref, const Source& at) {
    if (readBack(ref)) return true;
    // With no package where it is this one, as the other errors.
    if (ref.package == own) ref.package.clear();
    diag.error(at, "failed to deserialize resource table: reference has invalid resource name '" +
                       nameOf(ref) + "'");
    return false;
  };
  const auto item = [&](ParsedItem& i) {
    const bool refers =
        i.kind == ParsedItem::Kind::Reference || i.kind == ParsedItem::Kind::AttrRef;
    return !refers || name(i.ref, i.source);
  };
  if (auto* one = std::get_if<ParsedItem>(&value)) return item(*one);
  if (auto* style = std::get_if<ParsedStyle>(&value)) {
    if (style->parent && !name(*style->parent, source)) return false;
    for (ParsedStyle::Item& i : style->items) {
      if (!name(i.attr, i.value.source) || !item(i.value)) return false;
    }
  } else if (auto* array = std::get_if<ParsedArray>(&value)) {
    for (ParsedArray::Item& i : array->items) {
      if (!item(i.value)) return false;
    }
  } else if (auto* plurals = std::get_if<ParsedPlurals>(&value)) {
    for (std::optional<ParsedItem>& i : plurals->items) {
      if (i && !item(*i)) return false;
    }
  } else if (auto* styleable = std::get_if<ParsedStyleable>(&value)) {
    std::vector<ParsedStyleable::Attr> named;
    for (ParsedStyleable::Attr& attr : styleable->attrs) {
      if (readBack(attr.name)) named.push_back(std::move(attr));
    }
    styleable->attrs = std::move(named);
  }
  return true;
}

// The kinds of value a Value is, as attribute formats (AndroidTypeToAttributeTypeMask of the
// Res_value it flattens to).
uint32_t formatsOfValue(const Value& v) {
  switch (v.kind()) {
    case ValueKind::Null:
    case ValueKind::Empty:
    case ValueKind::Reference:
    case ValueKind::AttrRef: return kFormatReference;
    case ValueKind::String:
    case ValueKind::StyledString:
    case ValueKind::File: return kFormatString;
    case ValueKind::Id:
    case ValueKind::Bool: return kFormatBoolean;
    case ValueKind::Color: return kFormatColor;
    case ValueKind::Dimension: return kFormatDimension;
    case ValueKind::Fraction: return kFormatFraction;
    case ValueKind::Float: return kFormatFloat;
    case ValueKind::Int: return kFormatInteger | kFormatEnum | kFormatFlags;
    case ValueKind::Style:
    case ValueKind::Array:
    case ValueKind::Plurals:
    case ValueKind::AttrDecl:
    case ValueKind::StyleableDecl: return 0;
  }
  return 0;
}

// What a style item is read against: an <attr> of this package or another.
struct AttrInfo {
  struct Symbol {
    std::string name;
    uint32_t value;
    IntFormat format;
  };
  ResId other = 0;  // the id of one of another package
  uint32_t formats = kFormatAny;
  int32_t min = std::numeric_limits<int32_t>::min();
  int32_t max = std::numeric_limits<int32_t>::max();
  std::vector<Symbol> symbols;
};

// Attribute::Print, as an error names an attribute: "(attr) enum [x=1, y=2] min=0", each symbol's
// value as the uint32_t it is. aapt2 adds " [weak]" to a weak one, which link sees none as (#81).
std::string printed(const AttrInfo& attr) {
  std::string out = "(attr) " + formatsToString(attr.formats);
  if (!attr.symbols.empty()) {
    out += " [";
    for (size_t i = 0; i < attr.symbols.size(); ++i) {
      if (i) out += ", ";
      out += attr.symbols[i].name + "=" + std::to_string(attr.symbols[i].value);
    }
    out += ']';
  }
  if (attr.min != std::numeric_limits<int32_t>::min()) out += " min=" + std::to_string(attr.min);
  if (attr.max != std::numeric_limits<int32_t>::max()) out += " max=" + std::to_string(attr.max);
  return out;
}

// "expected color reference", as aapt2's BuildAttributeMismatchMessage names the formats of an
// attribute, in the order of their names, not as Attribute::MaskString does (formatsToString).
std::string expectedFormats(uint32_t formats) {
  static constexpr std::pair<uint32_t, const char*> kNames[] = {
      {kFormatBoolean, "boolean"},   {kFormatColor, "color"},     {kFormatDimension, "dimension"},
      {kFormatEnum, "enum"},         {kFormatFlags, "flags"},     {kFormatFloat, "float"},
      {kFormatFraction, "fraction"}, {kFormatInteger, "integer"}, {kFormatReference, "reference"},
      {kFormatString, "string"},
  };
  std::string out = "expected";
  for (const auto& [bit, name] : kNames) {
    if (formats & bit) out += std::string(" ") + name;
  }
  return out;
}

// The macros of the package, by name.
using Macros = std::map<std::string, ParsedMacro>;

class Linker {
 public:
  Linker(PackageData& package, const std::map<Key, std::vector<PendingValue>>& entries,
         const std::map<Key, ResId>& ids, const Macros& macros, const ResourceTable& deps,
         Diagnostics& diag)
      : package_(package),
        entries_(entries),
        ids_(ids),
        macros_(macros),
        deps_(deps),
        diag_(diag) {}

  std::optional<Value> link(const ParsedValue& value, const Source& source) {
    struct Visitor {
      Linker& l;
      const Source& source;
      std::optional<Value> operator()(const ParsedItem& v) { return l.linkItem(v); }
      std::optional<Value> operator()(const ParsedStyle& v) { return l.linkStyle(v, source); }
      std::optional<Value> operator()(const ParsedArray& v) { return l.linkArray(v); }
      std::optional<Value> operator()(const ParsedPlurals& v) { return l.linkPlurals(v); }
      std::optional<Value> operator()(const ParsedAttr& v) { return l.linkAttr(v, source); }
      std::optional<Value> operator()(const ParsedStyleable& v) { return l.linkStyleable(v); }
      std::optional<Value> operator()(const FileData& v) {
        l.package_.files.push_back(v);
        return Value::file(static_cast<uint32_t>(l.package_.files.size() - 1));
      }
    };
    return std::visit(Visitor{*this, source}, value);
  }

  // ResourceFileFlattener for the XML files, in the order it links them. It reads all of a type, by
  // name and then configuration, before it links any of them, and stops at one it cannot read
  // (#300). The tree of each goes to its FileRef, and `files` lose theirs as they are linked.
  void linkXmlFiles(std::vector<ParsedXmlFile>& files, int minSdk) {
    for (auto file = files.begin(); file != files.end();) {
      const auto end = std::find_if(file, files.end(), [type = file->type](const ParsedXmlFile& f) {
        return f.type != type;
      });
      const ParsedXmlFile* unreadable = nullptr;
      for (auto it = file; it != end; ++it) {
        if (it->unreadable && (!unreadable || it->name < unreadable->name)) unreadable = &*it;
      }
      if (unreadable) {
        const Diagnostic& why = *unreadable->unreadable;
        diag_.error({why.file, why.line}, why.message);
        return;
      }
      for (; file != end; ++file) {
        // aapt2 writes each file, with a string pool of its own, as soon as it has linked it, if it
        // links, and so gives the errors of its strings before those of the next file.
        const size_t errors = diag_.errors().size();
        linkXmlFile(*file, minSdk);
        const std::vector<Diagnostic> tooLarge = takeTooLarge();
        if (diag_.errors().size() == errors) {
          for (const Diagnostic& d : tooLarge) diag_.notice({d.file, d.line}, d.message);
        }
        *file = ParsedXmlFile();
      }
    }
  }

  // The strings linked since the last call that are too large for a pool, each once for a file,
  // where it is first. They are in the package as written until buildPackage() replaces them, as
  // aapt2 still sorts by them.
  std::vector<Diagnostic> takeTooLarge() {
    seenTooLarge_.clear();
    return std::exchange(tooLarge_, {});
  }

 private:
  // ResourceFileFlattener for one XML file: FeatureFlagsFilter, and XmlReferenceLinker only if that
  // finds no error (#298).
  void linkXmlFile(const ParsedXmlFile& file, int minSdk) {
    for (const Diagnostic& d : file.flagErrors) diag_.error({d.file, d.line}, d.message);
    if (!file.flagErrors.empty()) return;
    callSite_ = file.package;
    XmlTreeData tree;
    tree.nodes.reserve(file.nodes.size() + 1);
    tree.attributes.reserve(file.attributes.size());
    auto attribute = file.attributes.begin();
    for (const ParsedXmlNode& parsed : file.nodes) {
      XmlTree::Node node;
      node.kind = parsed.kind;
      node.line = parsed.line;
      node.ns = pooled(parsed.ns, file.source, parsed.line);
      node.name = pooled(parsed.name, file.source, parsed.line);
      node.parent = parsed.parent;
      node.firstNamespace = static_cast<uint32_t>(tree.namespaces.size());
      node.firstAttribute = static_cast<uint32_t>(tree.attributes.size());
      for (const ParsedXmlNode::Namespace& n : parsed.namespaces) {
        tree.namespaces.push_back(
            {pooled(n.prefix, file.source, n.line), pooled(n.uri, file.source, n.line), n.line});
      }
      bool angle = false;
      for (const auto end = attribute + static_cast<ptrdiff_t>(parsed.attributes); attribute != end;
           ++attribute) {
        angle |= attribute->ns == kAndroidNamespace && attribute->name == "angle";
        if (auto linked = linkXmlAttribute(*attribute)) tree.attributes.push_back(*linked);
      }
      if (parsed.kind == XmlTree::Kind::Element && parsed.name == "gradient" && !angle &&
          minSdk <= kLastSdkOfAngle) {
        ParsedXmlAttribute added;
        added.ns = kAndroidNamespace;
        added.name = "angle";
        added.attr = ResName("android", ResType::Attr, "angle");
        added.value.kind = ParsedItem::Kind::Raw;
        added.value.text = "0";
        added.value.source = {file.source, parsed.line};
        if (auto linked = linkXmlAttribute(added)) tree.attributes.push_back(*linked);
      }
      // XmlFlattener: those with an id come first, by it, and then the others, by namespace and
      // name.
      std::stable_sort(tree.attributes.begin() + node.firstAttribute, tree.attributes.end(),
                       [&](const XmlTree::Attribute& a, const XmlTree::Attribute& b) {
                         if (a.attr != 0 && b.attr != 0) return a.attr < b.attr;
                         if (a.attr != 0 || b.attr != 0) return a.attr != 0;
                         const std::vector<std::string>& s = package_.strings;
                         return std::tie(s[a.ns], s[a.name]) < std::tie(s[b.ns], s[b.name]);
                       });
      tree.nodes.push_back(node);
    }
    // Each ends where the next that is no deeper begins: from the last, which every node ends by
    // that has none in it, back to the root.
    const auto count = static_cast<uint32_t>(tree.nodes.size());
    for (uint32_t i = count; i-- > 0;) {
      XmlTree::Node& node = tree.nodes[i];
      node.end = std::max(node.end, i + 1);
      XmlTree::Node& parent = tree.nodes[node.parent];
      parent.end = std::max(parent.end, node.end);
    }
    const auto id = ids_.find({file.type, file.name});
    const EntryData* entry = id == ids_.end() ? nullptr : package_.entry(id->second);
    if (!entry) return;
    for (const CandidateData& c : entry->candidates) {
      if (c.config != file.config || c.value.kind() != ValueKind::File) continue;
      package_.files[c.value.index()].xmlTree = static_cast<uint32_t>(package_.xmlTrees.size());
      package_.xmlTrees.push_back(std::move(tree));
      return;
    }
  }

  // XmlReferenceLinker for one attribute of an XML file: the <attr> its namespace names must be
  // found, a reference in its value must resolve, and any other value must be one the <attr>
  // takes. An attribute of no package's namespace takes anything but an enum or flags name, and
  // so takes any text, as a string. Unlike a style item's, the value is not checked against the
  // <attr>'s min and max, nor its type against a reference's. Problems go to the diagnostics, and
  // give nullopt. What names android while it is not loaded is left as it is written: the attribute
  // as one of no package, and a reference as text.
  std::optional<XmlTree::Attribute> linkXmlAttribute(const ParsedXmlAttribute& attribute) {
    const Source& source = attribute.value.source;
    XmlTree::Attribute out;
    out.ns = pooled(attribute.ns, source);
    out.name = pooled(attribute.name, source);
    const AttrInfo* info = nullptr;
    if (attribute.attr && linksInto(attribute.attr->package)) {
      const ResName& attr = *attribute.attr;
      const std::optional<ResId> id = resolve(attr, source, Naming::XmlAttribute);
      if (!id) return std::nullopt;
      info = attrInfo(attr, *id);
      if (!info) {
        notAnAttr(attr, source, Naming::XmlAttribute);
        return std::nullopt;
      }
      out.attr = *id;
    }
    std::optional<ParsedItem> contents;
    if (isMacro(attribute.value) && linksInto(attribute.value.ref.package)) {
      contents = expand(attribute.value, info ? info->formats : kFormatAny, /*allowRaw=*/false);
      if (!contents) return std::nullopt;
    }
    const ParsedItem& value = contents ? *contents : attribute.value;
    switch (value.kind) {
      case ParsedItem::Kind::Reference:
      case ParsedItem::Kind::AttrRef:
        if (linksInto(value.ref.package)) {
          const std::optional<Value> linked = linkItem(value);
          if (!linked) return std::nullopt;
          out.value = *linked;
        } else {
          out.value = Value::string(pooled(value.text, value.source));
        }
        return out;
      case ParsedItem::Kind::Raw:
        if (const std::optional<Value> parsed =
                info ? parseForAttr(value.text, *info) : parseLiteral(value.text, kFormatAny)) {
          out.value = *parsed;
          return out;
        }
        // aapt2 names the attribute here by its local name, with no package, as layout_width for
        // android:layout_width, where its "not found" gives the package (#167).
        if (info && !(info->formats & kFormatString)) {
          diag_.error(value.source, "'" + value.text + "' is incompatible with attribute " +
                                        attribute.attr->entry + " " + printed(*info));
          return std::nullopt;
        }
        out.value = Value::string(pooled(buildXmlString(value.text), value.source));
        return out;
      case ParsedItem::Kind::Literal: out.value = value.literal; return out;
      // Only of a macro. Of one with tags aapt2 writes another string of the file, by mistake, as
      // an XML file has no styled strings; hydroid keeps the text.
      case ParsedItem::Kind::String:
      case ParsedItem::Kind::StyledString:
        out.value = Value::string(pooled(value.text, source));
        return out;
      case ParsedItem::Kind::Id: break;  // of values files alone
    }
    return std::nullopt;
  }

  bool own(const std::string& package) const { return package.empty() || package == package_.name; }

  // Whether what an XML file names in `package` is linked. aapt2 links every app against
  // android.jar, but a table may have no package android (ResourceTable::addFramework): what an XML
  // file names in it, as the attribute android:text, is then left alone. A reference of a values
  // file is not, as it becomes a value of the table, which needs its id.
  bool linksInto(const std::string& package) const {
    if (own(package) || package != "android" || deps_.package(package)) return true;
    package_.leftAndroidAlone = true;
    return false;
  }

  // What a reference resolve() fails to find stands for, which its error names as aapt2 does.
  enum class Naming {
    Resource,        // "resource string/s"
    XmlAttribute,    // "attribute foo": WriteAttributeName leaves out the type
    StyleAttribute,  // "style attribute 'attr/foo'", quoted
  };

  // The package of `name` as an error gives it, with its ':': none if it is this one, or the one
  // whose file an XML file is taken for.
  std::string writtenPackage(const ResName& name) const {
    return own(name.package) || name.package == callSite_ ? "" : name.package + ":";
  }

  // `name` as an error names it.
  std::string written(const ResName& name) const {
    return writtenPackage(name) + name.typeName() + "/" + name.entry;
  }

  // What `naming` makes of `name` in "... not found".
  std::string described(const ResName& name, Naming naming) const {
    switch (naming) {
      case Naming::Resource: return "resource " + written(name);
      case Naming::XmlAttribute: return "attribute " + writtenPackage(name) + name.entry;
      case Naming::StyleAttribute: return "style attribute '" + written(name) + "'";
    }
    return {};
  }

  // The entry of this package `name` names, or ids_.end(). An attr moved to ^attr-private is found
  // by its own type too, as ResourceTableSymbolSource looks for it there next.
  std::map<Key, ResId>::const_iterator findOwn(const ResName& name) const {
    const auto it = ids_.find({name.type, name.entry});
    if (it != ids_.end() || name.type != ResType::Attr) return it;
    return ids_.find({ResType::AttrPrivate, name.entry});
  }

  // Whether aapt2's symbol table leaves out an attr of this package that it has an id for (#175).
  // ResourceTableSymbolSource has one with a value of the default configuration and no product
  // only for an <attr>, which is always of it: <item type='attr' name='r'> in values/ it does not
  // find, by any reference, where one in values-land/ only, or of product='default', which
  // ProductFilter keeps as it is, it finds, with no <attr>.
  bool unfound(const Key& key) const {
    if (key.first != ResType::Attr && key.first != ResType::AttrPrivate) return false;
    const std::vector<PendingValue>& values = entries_.at(key);
    return std::any_of(values.begin(), values.end(), [](const PendingValue& v) {
      return v.config == Config{} && v.product.empty() &&
             !std::holds_alternative<ParsedAttr>(v.value);
    });
  }

  // An attr found where a style item or an XML attribute names an <attr>, which is not one (#166).
  // resolve() has not found any other: this one is of this package, with no value of the default
  // configuration and no product: an <item type='attr'> in values-land/ only, or an attr of
  // product='default', an <attr> or not (#178). An <attr> in values-land/ is of the default
  // configuration, where compile puts it.
  void notAnAttr(const ResName& name, const Source& source, Naming naming) {
    diag_.error(source, described(name, naming) + " is not an attribute");
  }

  std::optional<ResId> resolve(const ResName& name, const Source& source,
                               Naming naming = Naming::Resource) {
    // aapt2 looks for a macro to put its contents in place of the reference, in any package, and
    // says so when there is none.
    if (name.otherType == "macro" || name.otherType.rfind("macro.", 0) == 0) {
      diag_.error(source, "failed to find definition for " + written(name) + lookedIn(name));
      return std::nullopt;
    }
    const std::string what = described(name, naming);
    // No package hydroid loads has a resource of a type no ResType stands for (#142, #293), so that
    // a reference of one is not looked for.
    const bool kept = name.otherType.empty();
    if (own(name.package)) {
      const auto it = kept ? findOwn(name) : ids_.end();
      if (it != ids_.end() && !unfound(it->first)) {
        if (callSite_.empty() || name.privateReference || package_.entry(it->second)->isPublic) {
          return it->second;
        }
        diag_.error(source, what + " is private to the file, taken for one of the package '" +
                                callSite_ + "' by the '$' in its name");
        return std::nullopt;
      }
    } else if (!deps_.package(name.package)) {
      diag_.error(source, what + " not found: no package '" + name.package + "' is loaded" +
                              (name.package == callSite_
                                   ? ", which the file is taken for one of by the '$' in its name"
                                   : ""));
      return std::nullopt;
    } else if (kept && name.type != ResType::Styleable) {
      // aapt2 reads another package from its APK, which has no styleables, so a <declare-styleable>
      // of one is not found, by a private reference either (#295).
      if (std::optional<ResId> id = deps_.find(name.package, name.type, name.entry)) {
        // An attr of another package that is not an <attr> aapt2 does not find, by any reference
        // (#175), before it asks whether the reference may name it: AssetManagerSymbolSource
        // finds an attr only with the bag of one.
        if (name.type == ResType::Attr && !attrInfo(name, *id)) {
          diag_.error(source, what + " not found" + lookedIn(name));
          return std::nullopt;
        }
        // ReferenceLinker::IsSymbolVisible: what another package does not make <public> only a
        // private reference may name (#141).
        if (name.privateReference || name.package == callSite_ || deps_.entry(*id)->isPublic) {
          return id;
        }
        diag_.error(source, what + " is private");
        return std::nullopt;
      }
    }
    diag_.error(source, what + " not found" + lookedIn(name));
    return std::nullopt;
  }

  // Where resolve() has looked for `name`, for the errors that writtenPackage() leaves the package
  // out of, if that is not this one: the name may well be in this one (#343).
  std::string lookedIn(const ResName& name) const {
    if (own(name.package) || name.package != callSite_) return "";
    return " in package '" + callSite_ +
           "', which the file is taken for one of by the '$' in its name";
  }

  // Notes `s`, which goes into a pool, if it is too large for one.
  void checkSize(const std::string& s, const SourceFile& file, int line) {
    if (!isTooLarge(s)) return;
    const std::filesystem::path& path = file;
    if (seenTooLarge_.emplace(path, s).second) {
      tooLarge_.push_back({path, line, tooLargeMessage(s, "it")});
    }
  }

  uint32_t pooled(const std::string& s, const Source& where) {
    return pooled(s, where.file, where.line);
  }

  uint32_t pooled(const std::string& s, const SourceFile& file, int line) {
    checkSize(s, file, line);
    const auto [it, added] =
        stringIndex_.emplace(s, static_cast<uint32_t>(package_.strings.size()));
    if (added) package_.strings.push_back(s);
    return it->second;
  }

  static bool isMacro(const ParsedItem& item) {
    return item.kind == ParsedItem::Kind::Reference && item.ref.otherType == "macro";
  }

  // ReferenceLinker::LinkReference for a reference to a macro: what the macro holds, read as one of
  // `formats`, or, for a style item (`allowRaw`), as the item would be with it in place of the
  // reference. Problems go to the diagnostics, and give nullopt.
  std::optional<ParsedItem> expand(ParsedItem item, uint32_t formats, bool allowRaw) {
    std::set<std::string> seen;
    while (isMacro(item)) {
      const auto it = own(item.ref.package) ? macros_.find(item.ref.entry) : macros_.end();
      if (it == macros_.end()) {
        resolve(item.ref, item.source);  // for its error
        return std::nullopt;
      }
      // aapt2 runs out of stack here.
      if (!seen.insert(it->first).second) {
        diag_.error(item.source, written(item.ref) + " refers to itself");
        return std::nullopt;
      }
      const ParsedMacro& macro = it->second;
      const std::string name = written(item.ref);
      const Source source = item.source;
      item = macro.contents;
      item.source = source;
      if (item.kind != ParsedItem::Kind::Raw || allowRaw) continue;
      if (std::optional<Value> v = parseLiteral(item.text, formats)) {
        item.kind = ParsedItem::Kind::Literal;
        item.literal = *v;
      } else if (formats & kFormatString) {
        item.kind = ParsedItem::Kind::String;
        item.text = macro.string;
      } else if (item.text.empty()) {
        item.kind = ParsedItem::Kind::Literal;
        item.literal = Value::null();
      } else {
        diag_.error(source, "failed to substitute macro " + name +
                                ": failed to parse contents as one of type(s) " +
                                formatsToString(formats));
        return std::nullopt;
      }
    }
    return item;
  }

  std::optional<Value> linkItem(const ParsedItem& item) {
    if (isMacro(item)) {
      const std::optional<ParsedItem> contents = expand(item, item.formats, /*allowRaw=*/false);
      return contents ? linkItem(*contents) : std::nullopt;
    }
    switch (item.kind) {
      case ParsedItem::Kind::Literal: return item.literal;
      case ParsedItem::Kind::Reference:
      case ParsedItem::Kind::AttrRef: {
        const std::optional<ResId> id = resolve(item.ref, item.source);
        if (!id) return std::nullopt;
        return item.kind == ParsedItem::Kind::Reference ? Value::reference(*id)
                                                        : Value::attrRef(*id);
      }
      case ParsedItem::Kind::String: return Value::string(pooled(item.text, item.source));
      case ParsedItem::Kind::StyledString:
        checkSize(item.text, item.source.file, item.source.line);
        for (const SpanData& span : item.spans) {
          checkSize(span.name, item.source.file, item.source.line);
        }
        package_.styledStrings.push_back({item.text, item.spans});
        return Value::styledString(static_cast<uint32_t>(package_.styledStrings.size() - 1));
      case ParsedItem::Kind::Id: return Value::id();
      case ParsedItem::Kind::Raw: break;
    }
    diag_.error(item.source, "text to read against an attribute, outside a style");
    return std::nullopt;
  }

  // The <attr> a reference of type attr names, or null if `id` is not one. Each is read once, as an
  // app's styles name the same <attr>s in many items (#92).
  const AttrInfo* attrInfo(const ResName& name, ResId id) {
    const auto [it, added] = attrInfos_.try_emplace(id);
    if (added) it->second = readAttrInfo(name, id);
    return it->second ? &*it->second : nullptr;
  }

  // Of this package, as unfound(), only the value of the default configuration and no product is
  // read: aapt2's symbol table takes an <attr> of product='default', which ProductFilter keeps as
  // it is, for none (#178).
  std::optional<AttrInfo> readAttrInfo(const ResName& name, ResId id) const {
    AttrInfo info;
    if (own(name.package)) {
      for (const PendingValue& v : entries_.at(findOwn(name)->first)) {
        const auto* attr = std::get_if<ParsedAttr>(&v.value);
        if (!attr || v.config != Config{} || !v.product.empty()) continue;
        info.formats = attr->formats;
        info.min = attr->min;
        info.max = attr->max;
        for (const ParsedAttr::Symbol& s : attr->symbols) {
          info.symbols.push_back({s.name, s.value, s.format});
        }
        return info;
      }
      return std::nullopt;
    }
    const Entry* entry = deps_.entry(id);
    const Package* package = deps_.package(packageId(id));
    for (const Candidate& c : entry->candidates) {
      if (c.value.kind() != ValueKind::AttrDecl) continue;
      const AttrDecl& attr = package->attrs[c.value.index()];
      info.other = id;
      info.formats = attr.formats;
      info.min = attr.min;
      info.max = attr.max;
      // aapt2 reads it from the bag of an APK, which has the symbols in the order of their ids, not
      // of their names as one of this package has them (#297).
      std::vector<AttrDecl::Symbol> symbols(attr.symbols.begin(), attr.symbols.end());
      std::sort(symbols.begin(), symbols.end(),
                [](const AttrDecl::Symbol& a, const AttrDecl::Symbol& b) { return a.id < b.id; });
      for (const AttrDecl::Symbol& s : symbols) {
        // One made by addPackage has them all, but a .hrt file may have been made to have others.
        const Entry* const named = deps_.entry(s.id);
        if (named) info.symbols.push_back({std::string(named->name), s.value, s.format});
      }
      return info;
    }
    return std::nullopt;
  }

  // TryParseItemForAttribute but for references: `text` as the literal, enum or flags `attr`
  // takes, each read with whitespace around.
  std::optional<Value> parseForAttr(std::string_view text, const AttrInfo& attr) {
    if (std::optional<Value> v = parseLiteral(text, attr.formats)) return v;
    const std::string_view t = trim(text);
    if (attr.formats & kFormatEnum) {
      for (const AttrInfo::Symbol& s : attr.symbols) {
        if (s.name != t) continue;
        if (attr.other != 0) package_.symbolsUsed[attr.other].insert(s.name);
        return Value::integer(static_cast<int32_t>(s.value), s.format);
      }
    }
    if (attr.formats & kFormatFlags) {
      if (std::optional<uint32_t> flags = flagsOf(t, attr)) {
        return Value::integer(static_cast<int32_t>(*flags), IntFormat::Hex);
      }
    }
    return std::nullopt;
  }

  // ReferenceLinker's ParseValueWithAttribute: a style item's text as the literal, reference,
  // enum or flags its attribute takes, else a string if it takes one.
  std::optional<Value> coerce(const ParsedItem& raw, const AttrInfo& attr) {
    const std::string& text = raw.text;
    // Compile has read @null, @empty and every reference but @+id/ of a name no id can have (#91).
    // aapt2 reads that one here, after it has resolved references, so it stays unresolved and
    // flattens to 0: @null.
    if (parseReference(text)) return Value::null();
    if (std::optional<Value> v = parseForAttr(text, attr)) return v;
    if (attr.formats & kFormatString) {
      // aapt2 keeps the text as written when it is not a valid string, an apostrophe and all.
      std::string why;
      const std::optional<std::string> s = buildString(text, &why);
      return Value::string(pooled(s ? *s : text, raw.source));
    }
    // RawString::Print.
    diag_.error(raw.source, expectedFormats(attr.formats) + " but got (raw string) " + text);
    return std::nullopt;
  }

  // TryParseFlagSymbol: names of flags joined by '|', each with whitespace around; "" is none.
  std::optional<uint32_t> flagsOf(std::string_view text, const AttrInfo& attr) {
    uint32_t flags = 0;
    if (text.empty()) return flags;
    std::set<std::string> used;
    for (;;) {
      const size_t bar = text.find('|');
      const std::string_view part = trim(text.substr(0, bar));
      const auto symbol = std::find_if(attr.symbols.begin(), attr.symbols.end(),
                                       [&](const AttrInfo::Symbol& s) { return s.name == part; });
      if (symbol == attr.symbols.end()) return std::nullopt;
      flags |= symbol->value;
      if (attr.other != 0) used.insert(symbol->name);
      if (bar == std::string_view::npos) {
        if (!used.empty()) package_.symbolsUsed[attr.other].merge(used);
        return flags;
      }
      text.remove_prefix(bar + 1);
    }
  }

  // Attribute::Matches.
  static bool matches(const AttrInfo& attr, const Value& v, std::string* why) {
    if ((formatsOfValue(v) & (attr.formats | kFormatReference)) == 0) {
      *why = expectedFormats(attr.formats);
      return false;
    }
    if (v.kind() != ValueKind::Int) return true;
    const auto data = static_cast<uint32_t>(v.intValue());
    if (attr.formats & kFormatEnum) {
      for (const AttrInfo::Symbol& s : attr.symbols) {
        if (s.value == data) return true;
      }
      if (!(attr.formats & kFormatInteger)) {
        *why = "not a valid enum";
        return false;
      }
    }
    if (attr.formats & kFormatFlags) {
      uint32_t mask = 0;
      for (const AttrInfo::Symbol& s : attr.symbols) mask |= s.value;
      if ((mask & data) == data) return true;
      if (!(attr.formats & kFormatInteger)) {
        *why = "not a valid flag";
        return false;
      }
    }
    if (attr.formats & kFormatInteger) {
      if (v.intValue() < attr.min) {
        *why = "less than the minimum " + std::to_string(attr.min);
        return false;
      }
      if (v.intValue() > attr.max) {
        *why = "greater than the maximum " + std::to_string(attr.max);
        return false;
      }
    }
    return true;
  }

  static bool isReference(const ParsedItem& item) {
    return item.kind == ParsedItem::Kind::Reference || item.kind == ParsedItem::Kind::AttrRef;
  }

  std::optional<Value> linkStyle(const ParsedStyle& parsed, const Source& source) {
    StyleData out;
    bool ok = true;
    // aapt2 links the references among the values of the items before the parent and the attributes
    // (#330). It links one again once it has its attribute, and so gives its error twice, which
    // hydroid does not.
    std::vector<std::optional<Value>> references(parsed.items.size());
    std::map<size_t, ParsedItem> ofMacros;
    const auto valueOf = [&](size_t i) -> const ParsedItem& {
      const auto macro = ofMacros.find(i);
      return macro == ofMacros.end() ? parsed.items[i].value : macro->second;
    };
    for (size_t i = 0; i < parsed.items.size(); i++) {
      if (isMacro(parsed.items[i].value)) {
        auto contents = expand(parsed.items[i].value, 0, /*allowRaw=*/true);
        if (!contents) {
          ok = false;
          continue;
        }
        ofMacros.emplace(i, std::move(*contents));
      }
      const ParsedItem& value = valueOf(i);
      if (!isReference(value)) continue;
      references[i] = linkItem(value);
      ok &= references[i].has_value();
    }
    if (parsed.parent) {
      if (std::optional<ResId> parent = resolve(*parsed.parent, source)) {
        out.parent = *parent;
      } else {
        ok = false;
      }
    }
    for (size_t i = 0; i < parsed.items.size(); i++) {
      const ParsedStyle::Item& item = parsed.items[i];
      const std::optional<ResId> attrId =
          resolve(item.attr, item.value.source, Naming::StyleAttribute);
      if (!attrId) {
        ok = false;
        continue;
      }
      const AttrInfo* info = attrInfo(item.attr, *attrId);
      if (!info) {
        notAnAttr(item.attr, item.value.source, Naming::StyleAttribute);
        ok = false;
        continue;
      }
      const ParsedItem& unlinked = valueOf(i);
      std::optional<Value> value = unlinked.kind == ParsedItem::Kind::Raw ? coerce(unlinked, *info)
                                   : isReference(unlinked)                ? references[i]
                                                                          : linkItem(unlinked);
      if (!value) {
        ok = false;
        continue;
      }
      std::string why;
      if (!matches(*info, *value, &why)) {
        diag_.error(item.value.source,
                    "style attribute " + nameOf(ResType::Attr, item.attr.entry) + ": " + why);
        ok = false;
        continue;
      }
      out.items.push_back({*attrId, *value});
    }
    if (!ok) return std::nullopt;
    std::stable_sort(out.items.begin(), out.items.end(),
                     [](const Style::Item& a, const Style::Item& b) { return a.attr < b.attr; });
    package_.styles.push_back(std::move(out));
    return Value::style(static_cast<uint32_t>(package_.styles.size() - 1));
  }

  std::optional<Value> linkArray(const ParsedArray& parsed) {
    ArrayData out;
    bool ok = true;
    for (const ParsedArray::Item& i : parsed.items) {
      if (i.disabled) {
        // Linked as the others, which only a reference can fail, and then left out.
        const std::optional<ParsedItem> item = expand(i.value, i.value.formats, false);
        ok &= item && (!isReference(*item) || resolve(item->ref, item->source).has_value());
        continue;
      }
      std::optional<Value> v = linkItem(i.value);
      ok &= v.has_value();
      if (v) out.items.push_back(*v);
    }
    if (!ok) return std::nullopt;
    package_.arrays.push_back(std::move(out));
    return Value::array(static_cast<uint32_t>(package_.arrays.size() - 1));
  }

  std::optional<Value> linkPlurals(const ParsedPlurals& parsed) {
    PluralsData out;
    bool ok = true;
    for (size_t i = 0; i < parsed.items.size(); i++) {
      if (!parsed.items[i]) continue;
      out.items[i] = linkItem(*parsed.items[i]);
      ok &= out.items[i].has_value();
    }
    if (!ok) return std::nullopt;
    package_.plurals.push_back(std::move(out));
    return Value::plurals(static_cast<uint32_t>(package_.plurals.size() - 1));
  }

  std::optional<Value> linkAttr(const ParsedAttr& parsed, const Source& source) {
    AttrData out;
    out.formats = parsed.formats;
    out.min = parsed.min;
    out.max = parsed.max;
    for (const ParsedAttr::Symbol& s : parsed.symbols) {
      const std::optional<ResId> id = resolve({"", ResType::Id, s.name}, source);
      if (!id) return std::nullopt;
      out.symbols.push_back({*id, s.value, s.format});
    }
    package_.attrs.push_back(std::move(out));
    return Value::attrDecl(static_cast<uint32_t>(package_.attrs.size() - 1));
  }

  std::optional<Value> linkStyleable(const ParsedStyleable& parsed) {
    StyleableData out;
    bool ok = true;
    for (const ParsedStyleable::Attr& attr : parsed.attrs) {
      const std::optional<ResId> id = resolve(attr.name, attr.source);
      ok &= id.has_value();
      if (id) out.attrs.push_back(*id);
    }
    if (!ok) return std::nullopt;
    package_.styleables.push_back(std::move(out));
    return Value::styleableDecl(static_cast<uint32_t>(package_.styleables.size() - 1));
  }

  PackageData& package_;
  const std::map<Key, std::vector<PendingValue>>& entries_;
  const std::map<Key, ResId>& ids_;
  const Macros& macros_;
  const ResourceTable& deps_;
  Diagnostics& diag_;
  std::unordered_map<std::string, uint32_t> stringIndex_;
  // What takeTooLarge() gives, and the file and text of each.
  std::vector<Diagnostic> tooLarge_;
  std::set<std::pair<std::filesystem::path, std::string>> seenTooLarge_;
  // What attrInfo() has read of each <attr>, by its id: nullopt for an id that is not one.
  std::unordered_map<ResId, std::optional<AttrInfo>> attrInfos_;
  // aapt2's CallSite: the package the XML file being linked is taken for one of, or "" for this one
  // (ParsedXmlFile::package).
  std::string callSite_;
};

// PrivateAttributeMover: the attrs of the framework that are not <public> go to a type of their
// own, ^attr-private, if any is, which leaves the ids of attr to those that are. aapt2 stops on a
// check of its own where the type has entries already, as <item type="^attr-private">, with no
// error.
bool movePrivateAttrs(std::map<Key, PendingEntry>& entries, Diagnostics& diag) {
  const auto begin = entries.lower_bound({ResType::Attr, ""});
  const auto end = entries.lower_bound({ResType::AttrPrivate, ""});
  const auto isPublic = [](const auto& e) { return e.second.visibility == Visibility::Public; };
  if (std::none_of(begin, end, isPublic) || std::all_of(begin, end, isPublic)) return true;
  if (end != entries.end() && end->first.first == ResType::AttrPrivate) {
    const PendingEntry& entry = end->second;
    diag.error(entry.values.empty() ? entry.visibilitySource : entry.values.front().source,
               "resource " + nameOf(end->first.first, end->first.second) +
                   " is of the type that the attrs that are not public take");
    return false;
  }
  for (auto it = begin; it != end;) {
    const auto entry = it++;
    if (isPublic(*entry)) continue;
    auto node = entries.extract(entry);
    node.key().first = ResType::AttrPrivate;
    entries.insert(end, std::move(node));
  }
  return true;
}

// Ids, as aapt2's IdAssigner gives them (#154): first those the folder gives are reserved, in the
// order of type and name, and then the other entries take what is left.
class IdAssigner {
 public:
  // `macros` is whether the package has any: aapt2 gives their type a type id as any other, though
  // the table has no such type, so that the types after it get others.
  IdAssigner(uint8_t package, bool macros, Diagnostics& diag)
      : package_(package), macros_(macros), diag_(diag) {}

  // Takes `id` for `key`: it must be of this package, of a type id no other type has, and of no
  // other entry. Entries that are not staged are all of one type id, which no staged entry after
  // them may be of; staged ones, and the ids they had while staged, may be of any others. In
  // aapt2's words, which has no file or line for them.
  bool reserve(const Key& key, ResId id, bool staged, const Source& source) {
    const uint8_t type = typeId(id);
    const std::string cannot = "can't assign ID " + hex("0x%08x", id) + " to resource " +
                               nameOf(key.first, key.second) + " because ";
    // aapt2 names the package and type id of the id where it means those the package and type
    // already have.
    if (packageId(id) != package_) {
      diag_.error(source, cannot + "package already has ID " + hex("%x", packageId(id)));
      return false;
    }
    constexpr const char* kOverlap =
        "Staged public resource type IDs have conflict with non staged public resources type IDs, "
        "please restart staged resource type ID assignment at 0xff in public-staging.xml and also "
        "delete all the overlapping groups in public-final.xml";
    const auto owner = types_.emplace(type, key.first).first;
    if (owner->second != key.first) {
      const bool ownerStaged = !typeIds_.count(owner->second);
      diag_.error(source, "can't assign type ID " + hex("0x%02x", type) + " to " +
                              (staged ? "staged" : "non staged") + " type " + toString(key.first) +
                              " because this type ID have been assigned to " +
                              (ownerStaged ? "staged" : "non staged") + " type " +
                              toString(owner->second));
      if (staged || ownerStaged) diag_.error(source, kOverlap);
      return false;
    }
    if (!staged) {
      if (typeIds_.emplace(key.first, type).first->second != type) {
        diag_.error(source, cannot + "type already has ID " + hex("%x", type));
        return false;
      }
    } else if (const auto it = typeIds_.find(key.first);
               it != typeIds_.end() && it->second == type) {
      diag_.error(source, "can`t assign type ID " + hex("0x%02x", type) + " to staged type " +
                              toString(key.first) + " because type ID " + hex("0x%02x", type) +
                              " already has been assigned to a non staged resource type with the "
                              "same type name");
      diag_.error(source, kOverlap);
      return false;
    }
    const Key& other = *taken_.emplace(id, &key).first->second;
    if (other != key) {
      diag_.error(source,
                  cannot + "entry ID is already assigned to " + nameOf(other.first, other.second));
      return false;
    }
    if (type == 0 && !untyped_) {
      untyped_ = Diagnostic{source.file, source.line, cannot + "it has no type ID"};
    }
    return true;
  }

  // Once all are reserved: whether each has a type id. Only that of a <staging-public-group-final>
  // that runs on past the package before has none (#294), of which aapt2 gives the errors above
  // too, but then stops on a check of its own, or writes an APK it cannot dump.
  bool reserved() {
    if (untyped_) diag_.error({untyped_->file, untyped_->line}, untyped_->message);
    return !untyped_;
  }

  // The next id for `key`, once every other is reserved: of the type id of its type, or else the
  // lowest left from 1, and the lowest entry id left in that from 0. 0xffff is an entry id as any
  // other, here as in aapt2, which stops on a check of its own later, as it writes a binary table
  // that has it (#190). `source` is for the error.
  std::optional<ResId> next(const Key& key, const Source& source) {
    auto type = typeIds_.find(key.first);
    if (type == typeIds_.end()) {
      const auto skipTaken = [&] {
        while (nextType_ <= 0xff && types_.count(static_cast<uint8_t>(nextType_))) nextType_++;
      };
      skipTaken();
      if (macros_ && key.first > ResType::Layout) {
        macros_ = false;
        nextType_++;
        skipTaken();
      }
      if (nextType_ > 0xff) {
        // aapt2 stops on a check of its own here.
        diag_.error(source, "can't assign type ID to type " + std::string(toString(key.first)) +
                                " because every one is taken");
        return std::nullopt;
      }
      type = typeIds_.emplace(key.first, static_cast<uint8_t>(nextType_)).first;
      types_.emplace(type->second, key.first);
    }
    uint32_t& next = nextEntry_[key.first];
    const auto id = [&] { return makeResId(package_, type->second, static_cast<uint16_t>(next)); };
    while (next <= 0xffff && taken_.count(id())) next++;
    if (next > 0xffff) {
      // In aapt2's words (#188), which gives it no file or line.
      diag_.error(source, "can't assign resource ID to resource " + nameOf(key.first, key.second) +
                              " because resource type ID has exceeded the maximum number of "
                              "resource entries (65536)");
      return std::nullopt;
    }
    const ResId given = id();
    next++;
    return given;
  }

 private:
  uint8_t package_;
  bool macros_;  // whether their type is still to be given its type id
  Diagnostics& diag_;
  std::map<uint8_t, ResType> types_;    // the type each type id is of
  std::map<ResType, uint8_t> typeIds_;  // the type id of the entries of each that are not staged
  std::map<ResId, const Key*> taken_;
  std::optional<Diagnostic> untyped_;  // the error of the first id with no type id
  unsigned nextType_ = 1;
  std::map<ResType, uint32_t> nextEntry_;
};

}  // namespace

std::optional<PackageData> buildPackage(ParsedFolder folder, const std::string& name, uint8_t id,
                                        const LoadOptions& options, const ResourceTable& deps,
                                        Diagnostics& diag) {
  // The ids XML files make in other packages, by package, type (typeOrder, then otherType) and
  // name, each where first made.
  using ExternalId = std::tuple<std::string, std::pair<ResType, bool>, std::string, std::string>;
  std::map<ExternalId, Source> externalIds;
  // aapt2 compiles each file into a table of its own, where a weak value yields to another of the
  // file, then link merges the tables in the order of the files, where an <attr> is not weak
  // (#88). The resources of a file are together, in the order the files are read (#80), and its
  // symbols among them, as written. Compile fails before link starts, on the errors of every file
  // (#154). aapt2 adds each resource to the file's table as soon as it has read it, so the errors
  // of reading come among those of the table, where they were read (#156).
  const Diagnostics read = std::exchange(diag, Diagnostics());
  size_t e = 0;
  // Gives the errors of reading that came before the `i`th resource and the `s`th symbol.
  auto readBefore = [&](size_t i, size_t s) {
    for (; e < read.errors().size(); e++) {
      const Diagnostics::Position& at = read.positions()[e];
      if (at.resources > i || at.symbols > s) break;
      const Diagnostic& d = read.errors()[e];
      diag.error({d.file, d.line}, d.message);
    }
  };
  std::vector<FileTable> files;
  // The first id with no name of each XML file that makes one, by its place in `files` (readBack).
  std::map<size_t, Source> unnamedIds;
  // What names a value of a disabled flag in the file being read, of which it can have one:
  // package, type and name, configuration, product and flag.
  using Disabled = std::tuple<std::string, Key, std::string, std::string, std::string>;
  std::set<Disabled> disabled;
  SourceFile file;
  // Whether the `i`th resource, of the file `of`, is the first of its table. The merged values of
  // more folders than one, which come last, are of many files.
  auto merged = folder.mergedValues.cbegin();
  const auto startsTable = [&](size_t i, const SourceFile& of) {
    if (merged == folder.mergedValues.cend() || i < *merged) {
      return merged == folder.mergedValues.cbegin() && of != file;
    }
    ++merged;
    return true;
  };
  // Each resource leaves the folder as it goes into the table of its file, as those of the
  // framework take 100 MB in either (#310): the first one left is the `i`th of those read. MSVC's
  // deque keeps the room of those taken from it, which is freed after the loop.
  std::deque<ParsedResource>& resources = folder.resources;
  for (size_t i = 0, s = 0;; i++) {
    for (; s < folder.symbols.size() && folder.symbols[s].position <= i; s++) {
      readBefore(i, s);
      const SymbolDecl& symbol = folder.symbols[s];
      if (symbol.source.file != file) {
        files.emplace_back();
        disabled.clear();
      }
      file = symbol.source.file;
      // AddResourcesToTable adds it as it does a resource with a value, and fails on its name in
      // the same words (#162), once for a <public type="id">, the id of which goes in with it.
      // aapt2 gives the error of a symbol with no value no file or line, as it takes them from
      // the value; it is given where the symbol is written, as is that of a second id below.
      if (!isValidEntryName(symbol.name)) {
        diag.error(symbol.source, "resource '" + nameOf(symbol.type, symbol.name) +
                                      "' has invalid entry name '" + symbol.name + "'");
        continue;
      }
      PendingEntry& entry = files.back()[FileKey(kNotAFile, "", Key(symbol.type, symbol.name))];
      if (symbol.visibility > entry.visibility) {
        entry.visibility = symbol.visibility;
        entry.staged = symbol.staged;
        entry.visibilitySource = symbol.source;
      }
      if (symbol.stagedId) {
        entry.stagedId = symbol.stagedId;
        entry.stagedIdSource = symbol.source;
      }
      if (!symbol.id) continue;
      if (entry.id && *entry.id != *symbol.id) {
        diag.error(symbol.source, "trying to add resource '" + nameOf(symbol.type, symbol.name) +
                                      "' with ID " + hex("0x%08x", *symbol.id) +
                                      " but resource already has ID " + hex("0x%08x", *entry.id));
        continue;
      }
      entry.id = symbol.id;
      entry.idSource = symbol.source;
    }
    readBefore(i, s);
    if (resources.empty()) break;
    ParsedResource r = std::move(resources.front());
    resources.pop_front();
    const auto skipChildren = [&] {
      i += r.children;
      resources.erase(resources.begin(), resources.begin() + static_cast<ptrdiff_t>(r.children));
    };
    if (startsTable(i, r.source.file)) {
      files.emplace_back();
      disabled.clear();
    }
    file = r.source.file;
    // AddResourcesToTable: a resource whose name is not valid, or that is a duplicate, fails, and
    // its children, which follow it, are left out with no errors of their own (#159). Its errors
    // give the package written before its name unless that is this package, which the golden
    // cases take out of aapt2's words too, as compile does not know it (#161).
    const std::string resourceName =
        (r.package.empty() || r.package == name ? "" : r.package + ":") +
        (r.otherType.empty() ? toString(r.type) : r.otherType) + "/" + r.name;
    if (r.checkName && !isValidEntryName(r.name)) {
      const std::string why =
          "resource '" + resourceName + "' has invalid entry name '" + r.name + "'";
      if (r.ofReference) {
        diag.harmlessError(r.source, why);
      } else {
        diag.error(r.source, why);
      }
      skipChildren();
      continue;
    }
    if (r.inXmlFile) {
      // Which may be of another type then: @+id/string/com.probe:x is com.probe:string/id/x.
      ResName made{r.package, r.type, r.name, r.otherType};
      if (!readBack(made)) {
        unnamedIds.emplace(files.size() - 1, r.source);
        continue;
      }
      // An id an XML file makes in another package fails link, but in android, which it only warns
      // of (#83).
      if (!made.package.empty() && made.package != name) {
        if (made.package != "android") {
          externalIds.emplace(ExternalId(made.package, typeOrder(made), made.otherType, made.entry),
                              r.source);
        }
        continue;
      }
      r.package = std::move(made.package);
      r.type = made.type;
      r.name = std::move(made.entry);
      r.otherType = std::move(made.otherType);
    }
    // aapt2 makes an id @+id.x/ of a type of its own. With no other resource of type id it takes a
    // type id, so that without it the types after it would have others; with one it shares that
    // one's, and the APK aapt2 makes names its types wrong. So it is an error, whether anything
    // looks for the id or not (#293). One in another package is in no table.
    if (!r.otherType.empty()) {
      if (r.package.empty() || r.package == name) {
        diag.error(r.source, "@+" + r.otherType + "/ is not supported yet");
      }
      continue;
    }
    // aapt2 keeps every value of a disabled flag in a list of its own too, where no two may be of
    // one configuration, product and flag, though the table takes another value over them both.
    // Link merges these lists, and prints an error for two values that do not agree, but does not
    // fail on it, and so hydroid says nothing of it.
    if (r.flag.status == FlagStatus::Disabled &&
        !disabled
             .emplace(r.package, Key(r.type, r.name), toString(r.config), r.product, r.flag.name)
             .second) {
      diag.error(r.source, "duplicate flag disabled value for resource '" + resourceName +
                               "' with config '" + toString(r.config) + "' and flag '" +
                               r.flag.name + "'");
      skipChildren();
      continue;
    }
    const FileKey key(std::holds_alternative<FileData>(r.value) ? i : kNotAFile, r.package,
                      Key(r.type, r.name));
    PendingEntry& entry = files.back()[key];
    // ParseDeclareStyleable makes every <declare-styleable> public, one of a disabled flag too.
    // What an <item type="styleable"> or a <styleable> makes is not.
    if (std::holds_alternative<ParsedStyleable>(r.value) &&
        entry.visibility != Visibility::Public) {
      entry.visibility = Visibility::Public;
      entry.staged = false;
      entry.visibilitySource = r.source;
    }
    PendingValue value{r.config, r.product, std::move(r.value), r.source, std::move(r.flag)};
    if (!merge(entry.values, value, Stage::Compile)) {
      diag.error(r.source, "duplicate value for resource '" + resourceName + "' with config '" +
                               toString(r.config) + "'");
      skipChildren();
    }
  }
  if (diag.failed()) return std::nullopt;
  std::deque<ParsedResource>().swap(resources);
  // Link opens the archive compile wrote before it merges anything, and fails on one that holds a
  // name twice with no other error (#158).
  for (const Diagnostic& d : folder.sameFlatName) diag.error({d.file, d.line}, d.message);
  if (diag.failed()) return std::nullopt;

  Macros macros;
  for (ParsedMacro& macro : folder.macros) {
    std::string macroName = macro.name;
    if (!macros.try_emplace(std::move(macroName), std::move(macro)).second) {
      diag.error(macro.source, "resource 'macro/" + macro.name +
                                   "' has a conflicting value for configuration ()");
      return std::nullopt;
    }
  }

  // Every value of every entry, one for each configuration and product.
  std::map<Key, PendingEntry> entries;
  const size_t firstMerged = files.size() - folder.mergedValues.size();  // they come last
  for (size_t f = 0; f < files.size(); f++) {
    FileTable& table = files[f];
    const Stage stage = f < firstMerged ? Stage::Link : Stage::Overlay;
    // Link reads all of a file before it merges any of it, and stops at one it cannot read. The
    // error of an XML file names the resource it is, the first of its table, and not the id.
    if (const auto unnamed = unnamedIds.find(f); unnamed != unnamedIds.end()) {
      const Key& key = std::get<Key>(table.begin()->first);
      diag.error(unnamed->second,
                 "failed to read compiled header: invalid resource name for exported symbol in "
                 "compiled file header: " +
                     nameOf(key.first, key.second));
      return std::nullopt;
    }
    // aapt2 goes through a table in this order where no <public> gives an id. The types and entries
    // that have one come after those that do not, in the order of the ids, so that of two values it
    // cannot read it may give the error of the other.
    for (auto& [qualified, compiled] : table) {
      std::stable_sort(compiled.values.begin(), compiled.values.end(), valueBefore);
      for (PendingValue& value : compiled.values) {
        if (!readBack(value.value, name, value.source, diag)) return std::nullopt;
      }
    }
    for (auto& [qualified, compiled] : table) {
      const auto& [place, package, key] = qualified;
      // aapt2 link merges only what is defined in the package being linked, written or not, after
      // compile has resolved what the file defines in each (#109): an <attr> a
      // <declare-styleable> defines in another package is left out, and the styleable then finds
      // that package's attr, or fails to. So is an id @+pkg:id/ makes, and a reference to it
      // then fails (#131).
      if (!package.empty() && package != name) continue;
      PendingEntry& entry = entries[key];
      // TableMerger's MergeEntry, before the values: the higher visibility stays, and the id with
      // public, if any; of two public ones, both ids, if they have them, must be the same. So a
      // file that makes an entry public first, without an id, keeps the id a later one gives out
      // (#154).
      if (compiled.visibility > entry.visibility) {
        if (compiled.visibility == Visibility::Public) {
          entry.id = compiled.id;
          entry.idSource = compiled.idSource;
        }
        entry.visibility = compiled.visibility;
        entry.staged = compiled.staged;
        entry.visibilitySource = compiled.visibilitySource;
      } else if (compiled.visibility == Visibility::Public &&
                 entry.visibility == Visibility::Public && entry.id && compiled.id &&
                 *entry.id != *compiled.id) {
        diag.error(compiled.idSource,
                   "cannot merge entry '" + key.second + "': conflicting public IDs");
        continue;
      }
      // Of two files that give it, the last does. aapt2 prints "conflicting staged id declaration
      // for resource" where they differ, but does not fail on it.
      if (compiled.stagedId) {
        entry.stagedId = compiled.stagedId;
        entry.stagedIdSource = compiled.stagedIdSource;
      }
      for (PendingValue& value : compiled.values) {
        if (!merge(entry.values, value, stage)) {
          diag.error(value.source, "resource '" + nameOf(key.first, key.second) +
                                       "' has a conflicting value for configuration (" +
                                       toString(value.config) + ")");
          // Of an XML file and what its <aapt:attr>s hold, aapt2 merges one at a time too, the
          // file first, and stops at the first that fails (#302).
          if (place != kNotAFile) return std::nullopt;
        }
      }
    }
    // aapt2 link, given the .flat files one by one as the golden cases give them
    // (ordered_flats()), merges one at a time and stops at the first that fails to merge, with
    // every error of that file and none of those after it (#185), before
    // VerifyNoExternalPackages (#183). Given the archive of compile --dir, it goes on to the
    // files after it.
    if (diag.failed()) return std::nullopt;
    table.clear();  // frees what is merged before the next is (#310)
  }
  // One error for each such id, after merging and in the order of package, type and name, as
  // aapt2's VerifyNoExternalPackages gives them from the merged table.
  for (const auto& [external, source] : externalIds) {
    const auto& [package, type, otherType, entry] = external;
    diag.error(source, "defined resource '" +
                           nameOf(ResName{package, type.first, entry, otherType}) +
                           "' for external package '" + package + "'");
  }
  if (diag.failed()) return std::nullopt;
  if (id == kFrameworkPackageId && !movePrivateAttrs(entries, diag)) return std::nullopt;

  // Every value of each entry, in the order of configuration, then product, that aapt2's
  // ResourceEntry keeps them in, and link and ProductFilter go through them in. An entry a
  // <public>, <java-symbol> or <symbol> declares and nothing defines has none, and is given an id
  // as any other before link fails on it (#182).
  std::map<Key, std::vector<PendingValue>> all;
  for (auto& [key, entry] : entries) {
    std::vector<PendingValue>& values = all[key] = std::move(entry.values);
    std::stable_sort(values.begin(), values.end(), valueBefore);
  }

  // ProductFilter with no product asked for: of each configuration, the value with no product
  // or "default". aapt2 runs it after link, which links every value, those it leaves out too, so
  // that the errors of a reference come first (#180). Its own errors wait here till then. Of two
  // defaults, the error is of the second; of none, aapt2's has no file or line, and hydroid's is of
  // the first value.
  std::map<Key, std::vector<bool>> keep;
  Diagnostics products;
  for (const auto& [key, values] : all) {
    std::vector<bool>& kept = keep[key];
    kept.assign(values.size(), false);
    for (size_t begin = 0, end; begin < values.size(); begin = end) {
      for (end = begin + 1; end < values.size() && values[end].config == values[begin].config;) {
        end++;
      }
      std::optional<size_t> chosen;
      bool twice = false;
      for (size_t i = begin; i < end && !twice; i++) {
        if (!values[i].product.empty() && values[i].product != "default") continue;
        twice = chosen.has_value();
        if (twice) {
          products.error(values[i].source, "multiple default products defined for resource " +
                                               nameOf(key.first, key.second));
        }
        chosen = i;
      }
      if (!chosen) {
        products.error(values[begin].source,
                       "no default product defined for resource " + nameOf(key.first, key.second));
      } else if (!twice) {
        kept[*chosen] = true;
      }
    }
  }

  std::map<Key, ResId> ids;
  IdAssigner assigner(id, !macros.empty(), diag);
  for (const auto& [key, entry] : entries) {
    if (entry.id) {
      if (!assigner.reserve(key, *entry.id, entry.staged, entry.idSource)) return std::nullopt;
      ids[key] = *entry.id;
    }
    if (entry.stagedId &&
        !assigner.reserve(key, *entry.stagedId, /*staged=*/true, entry.stagedIdSource)) {
      return std::nullopt;
    }
  }
  if (!assigner.reserved()) return std::nullopt;
  for (const auto& [key, entry] : entries) {
    if (entry.id) continue;
    // Where the entry is written.
    const std::vector<PendingValue>& values = all[key];
    const std::optional<ResId> given =
        assigner.next(key, !values.empty()  ? values.front().source
                           : entry.stagedId ? entry.stagedIdSource
                                            : entry.visibilitySource);
    if (!given) return std::nullopt;
    ids[key] = *given;
  }

  PackageData package;
  package.id = id;
  package.name = name;
  // A type has a table for each type id of its entries, as staged ones are of others.
  std::map<uint8_t, TypeData> types;
  for (const auto& [key, resId] : ids) {
    TypeData& type = types[typeId(resId)];
    type.type = key.first;
    type.id = typeId(resId);
    const PendingEntry& pending = entries[key];
    EntryData entry;
    entry.id = entryId(resId);
    entry.name = key.second;
    entry.isPublic = pending.visibility == Visibility::Public;
    entry.isStaged = pending.staged;
    entry.stagedId = pending.stagedId.value_or(0);
    type.entries.push_back(std::move(entry));
  }
  for (auto& [number, type] : types) {
    std::sort(type.entries.begin(), type.entries.end(),
              [](const EntryData& a, const EntryData& b) { return a.id < b.id; });
    package.types.push_back(std::move(type));
  }

  Linker linker(package, all, ids, macros, deps, diag);
  // What ProductFilter leaves out, and the values of disabled flags, are linked into a package of
  // its own, for their errors only: aapt2 flattens only what is kept, so none of it is in the
  // table, nor its strings in the pool.
  PackageData left;
  left.id = id;
  left.name = name;
  Linker leftLinker(left, all, ids, macros, deps, diag);
  for (const auto& [key, values] : all) {
    EntryData& entry = *package.entry(ids[key]);
    // ReferenceLinker gives this of each entry before it links its values, so it comes after the
    // errors of ids, and among those of references in the order of the entries (#182): once for
    // an entry, where the first declaration of its visibility is written.
    const PendingEntry& declared = entries[key];
    if (declared.visibility != Visibility::Undefined && values.empty()) {
      diag.error(declared.visibilitySource,
                 "no definition for declared symbol '" + nameOf(key.first, key.second) + "'");
    }
    const std::vector<bool>& kept = keep[key];
    entry.candidates.reserve(static_cast<size_t>(std::count(kept.begin(), kept.end(), true)));
    for (size_t i = 0; i < values.size(); i++) {
      const PendingValue& v = values[i];
      if (!kept[i] || v.flag.status == FlagStatus::Disabled) {
        leftLinker.link(v.value, v.source);
      } else if (std::optional<Value> value = linker.link(v.value, v.source)) {
        // An id is a false in the APK, and only of the type id read as one (readBack).
        const bool isFalse = value->kind() == ValueKind::Id && key.first != ResType::Id;
        entry.candidates.push_back({v.config, isFalse ? Value::boolean(false) : *value});
      }
    }
  }
  // aapt2 link stops on "failed linking references." once the table has linked with errors, before
  // ProductFilter (#180) and before it links any XML file (#165). Every stage before has returned
  // on its errors, so these are the table's.
  if (diag.failed()) return std::nullopt;
  for (const Diagnostic& d : products.errors()) diag.error({d.file, d.line}, d.message);
  if (diag.failed()) return std::nullopt;
  // An entry left with no value, as every one it has is of a disabled flag, is not in the table,
  // though its id is taken, and no XML file finds it. In aapt2 one can, where a value named it
  // before: link still has it among the last symbols it looked up. hydroid does not copy that.
  for (TypeData& type : package.types) {
    const auto valueless =
        std::remove_if(type.entries.begin(), type.entries.end(),
                       [](const EntryData& entry) { return entry.candidates.empty(); });
    type.entries.erase(valueless, type.entries.end());
  }
  package.types.erase(std::remove_if(package.types.begin(), package.types.end(),
                                     [](const TypeData& t) { return t.entries.empty(); }),
                      package.types.end());
  for (auto it = ids.begin(); it != ids.end();) {
    it = package.entry(it->second) ? std::next(it) : ids.erase(it);
  }
  // aapt2 link links only the XML files that are in the table, not one a value of an enabled flag
  // has taken the place of (#329), nor one of a res/ folder under another that has it too. The ids
  // it makes and what its <aapt:attr>s hold stay.
  const auto replaced = [&](const ParsedXmlFile& xml) {
    const std::vector<PendingValue>& values = all[{xml.type, xml.name}];
    return std::none_of(values.begin(), values.end(), [&](const PendingValue& v) {
      return v.config == xml.config && std::holds_alternative<FileData>(v.value) &&
             v.source.file == xml.source;
    });
  };
  folder.xmlFiles.erase(std::remove_if(folder.xmlFiles.begin(), folder.xmlFiles.end(), replaced),
                        folder.xmlFiles.end());
  // In the order aapt2 link writes them in: by type, configuration and name, not path, in which
  // the '-' of a-b.xml comes before the '.' of a.xml (#303).
  std::stable_sort(folder.xmlFiles.begin(), folder.xmlFiles.end(),
                   [](const ParsedXmlFile& a, const ParsedXmlFile& b) {
                     if (a.type != b.type) return a.type < b.type;
                     const int c = compareConfigs(a.config, b.config);
                     return c != 0 ? c < 0 : a.name < b.name;
                   });
  const std::vector<Diagnostic> tooLarge = linker.takeTooLarge();
  linker.linkXmlFiles(folder.xmlFiles, options.minSdk);
  if (diag.failed()) return std::nullopt;
  // aapt2 link writes the table last: its values, and the names of its resources, but for those of
  // styleables, which it has none of.
  for (const Diagnostic& d : tooLarge) diag.notice({d.file, d.line}, d.message);
  for (TypeData& type : package.types) {
    if (type.type == ResType::Styleable) continue;
    for (EntryData& entry : type.entries) {
      if (!isTooLarge(entry.name)) continue;
      const std::string what = std::string("the name of the ") + toString(type.type);
      diag.notice(all.at({type.type, entry.name}).front().source,
                  tooLargeMessage(entry.name, what));
      entry.name = kTooLarge;
    }
  }
  for (std::string& s : package.strings) writeToPool(s);
  for (StyledStringData& s : package.styledStrings) {
    writeToPool(s.text);
    for (SpanData& span : s.spans) writeToPool(span.name);
  }
  return package;
}

void writeToPool(std::string& s) {
  if (isTooLarge(s)) {
    s = std::string(kTooLarge);
  } else {
    clearAfterNul(s);
  }
}

}  // namespace hydroid::res::detail
