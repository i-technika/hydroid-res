// `aapt2 dump resources`, as aapt2's Debug::PrintTable and its value printers write it.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <iterator>
#include <locale>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/Parsed.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/ValueParser.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

// text::Printer: indents each line it starts with something on it, two spaces a level, newlines
// inside a string included.
class Printer {
 public:
  explicit Printer(std::ostream& os) : os_(os) {}

  Printer& print(std::string_view s) {
    while (!s.empty()) {
      const size_t newline = s.find('\n');
      const std::string_view line = s.substr(0, newline);
      if (!line.empty()) {
        if (needsIndent_) {
          for (int i = 0; i < indent_; i++) os_ << "  ";
          needsIndent_ = false;
        }
        os_ << line;
      }
      if (newline == std::string_view::npos) break;
      os_ << '\n';
      needsIndent_ = true;
      s.remove_prefix(newline + 1);
    }
    return *this;
  }
  Printer& println(std::string_view s = {}) { return print(s).print("\n"); }
  void indent() { indent_++; }
  void undent() { indent_--; }

 private:
  std::ostream& os_;
  int indent_ = 0;
  bool needsIndent_ = true;
};

// printf's %f, %e and %g with 6 digits, in the C locale whatever the global one is.
std::string formatDouble(double d, std::ios_base::fmtflags floatfield) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out.setf(floatfield, std::ios_base::floatfield);
  out << std::setprecision(6) << d;
  return out.str();
}

std::string hex8(uint32_t x) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%08x", static_cast<unsigned>(x));
  return buf;
}

std::string hex2(uint32_t x) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%02x", static_cast<unsigned>(x));
  return buf;
}

// How aapt2 37.0.0 prints a float: %e under 1e-10 and past 2^63 in magnitude, 0 included; an
// integer as one where an int64_t holds it; %g otherwise.
std::string floatText(float f) {
  const double d = f;
  constexpr double kTwo63 = 9223372036854775808.0;
  if (std::fabs(f) < 1e-10f || std::fabs(d) > kTwo63) {
    return formatDouble(d, std::ios_base::scientific);
  }
  if (d >= -kTwo63 && d < kTwo63 && d == std::trunc(d)) {
    return std::to_string(static_cast<int64_t>(d));
  }
  return formatDouble(d, std::ios_base::fmtflags{});
}

// libandroidfw's complex_value, which the dump prints: unlike TypedValue.complexToFloat it reads
// the mantissa unsigned, so -1.5dp prints as 510.500000dp.
float dumpedComplex(uint32_t data) {
  constexpr float kMultipliers[] = {1.0f / (1 << 8), 1.0f / (1 << 7) / (1 << 8),
                                    1.0f / (1 << 15) / (1 << 8), 1.0f / (1 << 23) / (1 << 8)};
  return static_cast<float>(data & (kComplexMantissaMask << kComplexMantissaShift)) *
         kMultipliers[(data >> kComplexRadixShift) & kComplexRadixMask];
}

class ValuePrinter {
 public:
  // `type` is that of the entry the value is of. Without `names` a resource is printed by its id
  // alone, as in the dump of an XML file, which aapt2 reads with no table.
  ValuePrinter(Printer& p, const Package& package, ResType type, bool names = true)
      : p_(p), package_(package), type_(type), names_(names) {}

  // What follows the configuration, on its line.
  void headline(const Value& v) {
    switch (v.kind()) {
      case ValueKind::Style: {
        const Style& style = package_.styles[v.index()];
        p_.print("(style) size=" + std::to_string(style.items.size()));
        if (style.parent != 0) {
          p_.print(" parent=");
          if (const Entry* e = ownEntry(style.parent)) {
            p_.print("style/" + e->name + " (" + hex8(style.parent) + ")");
          } else {
            p_.print(hex8(style.parent));
          }
        }
        break;
      }
      case ValueKind::Array:
        p_.print("(array) size=" + std::to_string(package_.arrays[v.index()].items.size()));
        break;
      case ValueKind::Plurals: {
        size_t n = 0;
        for (const auto& slot : package_.plurals[v.index()].items) n += slot.has_value();
        p_.print("(plurals) size=" + std::to_string(n));
        break;
      }
      case ValueKind::AttrDecl: {
        const AttrDecl& attr = package_.attrs[v.index()];
        p_.print("(attr) type=" + detail::formatsToString(attr.formats));
        if (!attr.symbols.empty()) p_.print(" size=" + std::to_string(attr.symbols.size()));
        break;
      }
      case ValueKind::StyleableDecl:
        p_.print("(styleable) size=" + std::to_string(package_.styleables[v.index()].attrs.size()));
        break;
      default: item(v); break;
    }
  }

  // A value that fits a Res_value, as Item::PrettyPrint writes it.
  void item(const Value& v) {
    switch (v.kind()) {
      case ValueKind::Null: p_.print("@null"); break;
      case ValueKind::Empty: p_.print("@empty"); break;
      case ValueKind::Id: p_.print("(id)"); break;
      case ValueKind::Reference: p_.print("@" + refName(v.ref())); break;
      case ValueKind::AttrRef: p_.print("?" + refName(v.ref())); break;
      case ValueKind::String: {
        // aapt2 reads a string that starts with res/ back from an APK as a file, but in a string.
        const std::string_view s = package_.strings[v.index()];
        if (type_ != ResType::String && s.rfind("res/", 0) == 0) {
          file(s);
        } else {
          p_.print("\"").print(s).print("\"");
        }
        break;
      }
      case ValueKind::StyledString: {
        const StyledString& s = package_.styledStrings[v.index()];
        p_.print("(styled string) \"" + s.text + "\"");
        for (const Span& span : s.spans) {
          p_.print(" " + span.name + ":" + std::to_string(span.firstChar) + "," +
                   std::to_string(span.lastChar));
        }
        break;
      }
      case ValueKind::Color: {
        char buf[16];
        std::snprintf(buf, sizeof buf, "#%08x", static_cast<unsigned>(v.argb()));
        p_.print(buf);
        break;
      }
      case ValueKind::Int:
        p_.print(v.intFormat() == IntFormat::Hex ? hex8(static_cast<uint32_t>(v.intValue()))
                                                 : std::to_string(v.intValue()));
        break;
      case ValueKind::Bool: p_.print(v.boolValue() ? "true" : "false"); break;
      case ValueKind::Float: p_.print(floatText(v.floatValue())); break;
      case ValueKind::Dimension: {
        static constexpr const char* kUnits[] = {"px", "dp", "sp", "pt", "in", "mm"};
        const uint32_t unit = complexUnit(v.complexData());
        p_.print(formatDouble(dumpedComplex(v.complexData()), std::ios_base::fixed) +
                 (unit < 6 ? kUnits[unit] : "???"));
        break;
      }
      case ValueKind::Fraction: {
        const uint32_t unit = complexUnit(v.complexData());
        p_.print(formatDouble(dumpedComplex(v.complexData()), std::ios_base::fixed) +
                 (unit == kComplexUnitFraction         ? "%"
                  : unit == kComplexUnitFractionParent ? "%p"
                                                       : "???"));
        break;
      }
      case ValueKind::File: file(package_.files[v.index()].path); break;
      case ValueKind::Style:
      case ValueKind::Array:
      case ValueKind::Plurals:
      case ValueKind::AttrDecl:
      case ValueKind::StyleableDecl: headline(v); break;
    }
  }

  // The lines under it, for a bag.
  void body(const Value& v) {
    switch (v.kind()) {
      case ValueKind::Style:
        for (const Style::Item& i : package_.styles[v.index()].items) {
          if (const Entry* e = ownEntry(i.attr)) {
            p_.print(e->name + "(" + hex8(i.attr) + ")");
          } else {
            p_.print(hex8(i.attr));
          }
          p_.print("=");
          item(i.value);
          p_.println();
        }
        break;
      case ValueKind::Array: {
        const List<Value>& items = package_.arrays[v.index()].items;
        p_.print("[");
        for (size_t i = 0; i < items.size(); i++) {
          if (i != 0 && i % 4 == 0) p_.println().print(" ");
          item(items[i]);
          if (i + 1 != items.size()) p_.print(", ");
        }
        p_.println("]");
        break;
      }
      case ValueKind::Plurals: {
        static constexpr const char* kNames[] = {"zero", "one", "two", "few", "many", "other"};
        const Plurals& plurals = package_.plurals[v.index()];
        for (size_t i = 0; i < plurals.items.size(); i++) {
          if (!plurals.items[i]) continue;
          p_.print(std::string(kNames[i]) + "=");
          item(*plurals.items[i]);
          p_.println();
        }
        break;
      }
      case ValueKind::AttrDecl: {
        const AttrDecl& attr = package_.attrs[v.index()];
        if (!(attr.formats & (kFormatEnum | kFormatFlags))) break;
        for (const AttrDecl::Symbol& s : attr.symbols) {
          if (const Entry* e = ownEntry(s.id)) {
            p_.print(e->name + "(" + hex8(s.id) + ")");
          } else {
            p_.print(hex8(s.id));
          }
          p_.println("=" + hex8(s.value));
        }
        break;
      }
      case ValueKind::StyleableDecl:
        for (ResId attr : package_.styleables[v.index()].attrs) {
          if (const Entry* e = ownEntry(attr)) p_.print(e->name + "(" + hex8(attr) + ")");
          p_.println(hex8(attr));
        }
        break;
      default: break;
    }
  }

 private:
  // The entry of `id` if it is of this package and in its APK, which a styleable is not (viewOf):
  // the dump of an APK knows the names of no others.
  const Entry* ownEntry(ResId id) const {
    if (!names_ || packageId(id) != package_.id) return nullptr;
    const TypeTable* type = package_.typeWithId(typeId(id));
    if (type == nullptr || type->type == ResType::Styleable) return nullptr;
    return package_.entry(id);
  }

  std::string refName(ResId id) const {
    if (const Entry* e = ownEntry(id)) {
      return std::string(toString(package_.typeWithId(typeId(id))->type)) + "/" + e->name;
    }
    return hex8(id);
  }

  // A file as aapt2 reads it back from an APK: XML or PNG by the end of its path, whatever it
  // compiled, and neither in raw/.
  void file(std::string_view path) {
    p_.print("(file) ").print(path);
    if (type_ == ResType::Raw) return;
    const auto endsWith = [&](std::string_view end) {
      return path.size() >= end.size() &&
             path.compare(path.size() - end.size(), end.size(), end) == 0;
    };
    if (endsWith(".xml")) {
      p_.print(" type=XML");
    } else if (endsWith(".png")) {
      p_.print(" type=PNG");
    }
  }

  Printer& p_;
  const Package& package_;
  ResType type_;
  bool names_;
};

}  // namespace

namespace detail {

std::string formatsToString(uint32_t formats) {
  if (formats == kFormatAny) return "any";
  static constexpr std::pair<uint32_t, const char*> kNames[] = {
      {kFormatReference, "reference"}, {kFormatString, "string"},     {kFormatInteger, "integer"},
      {kFormatBoolean, "boolean"},     {kFormatColor, "color"},       {kFormatFloat, "float"},
      {kFormatDimension, "dimension"}, {kFormatFraction, "fraction"}, {kFormatEnum, "enum"},
      {kFormatFlags, "flags"},
  };
  std::string out;
  for (const auto& [bit, name] : kNames) {
    if (!(formats & bit)) continue;
    if (!out.empty()) out += '|';
    out += name;
  }
  return out;
}

}  // namespace detail

namespace {

// A line "resource" of the dump: an entry, by its id or by the one it had while staged.
struct EntryView {
  const Entry* entry;
  uint16_t id;
  bool alias;
};

struct TypeView {
  ResType type;
  std::vector<EntryView> entries;
};

// The type ids of `types`, each group those of one "Package name=", in the order aapt2 writes them
// and prints them (ResourceTable::GetPartitionedView): each type by its lowest id in the first, by
// its second in the last, by its third in the one before that, and so on.
std::vector<std::vector<uint8_t>> partition(const std::map<uint8_t, TypeView>& types) {
  std::vector<std::vector<uint8_t>> groups(1);
  std::map<ResType, size_t> seen;
  for (const auto& [id, type] : types) {
    const size_t group = seen[type.type]++;
    if (group == groups.size()) groups.emplace_back();
    groups[group].push_back(id);
  }
  std::reverse(groups.begin() + 1, groups.end());
  return groups;
}

// What an APK of `package` holds, by type id. aapt2 writes an entry with a staged id by both, then,
// as it reads the APK, takes the one by the staged id out: all of it if it has read it already, but
// only its first value if it reads it after.
std::map<uint8_t, TypeView> viewOf(const Package& package) {
  std::map<uint8_t, TypeView> types;
  const auto add = [&](uint8_t type, ResType of, const EntryView& entry) {
    TypeView& view = types[type];
    view.type = of;
    view.entries.push_back(entry);
  };
  for (const TypeTable& type : package.types) {
    if (type.type == ResType::Styleable) continue;  // not in an APK's resources.arsc
    for (const Entry& e : type.entries) {
      add(type.id, type.type, {&e, e.id, false});
      if (e.stagedId != 0) add(typeId(e.stagedId), type.type, {&e, entryId(e.stagedId), true});
    }
  }
  std::map<uint8_t, size_t> place;  // of the group each type id is in
  const std::vector<std::vector<uint8_t>> groups = partition(types);
  for (size_t i = 0; i < groups.size(); i++) {
    for (const uint8_t type : groups[i]) place[type] = i;
  }
  std::map<const Entry*, size_t> own;  // that of each entry with a staged id, by its own
  for (const auto& [id, type] : types) {
    for (const EntryView& e : type.entries) {
      if (!e.alias && e.entry->stagedId != 0) own[e.entry] = place[id];
    }
  }
  for (auto it = types.begin(); it != types.end();) {
    std::vector<EntryView>& entries = it->second.entries;
    const size_t at = place[it->first];
    const auto gone = [&](const EntryView& e) {
      return e.alias && (e.entry->candidates.size() < 2 || at < own[e.entry]);
    };
    entries.erase(std::remove_if(entries.begin(), entries.end(), gone), entries.end());
    std::sort(entries.begin(), entries.end(),
              [](const EntryView& a, const EntryView& b) { return a.id < b.id; });
    it = entries.empty() ? types.erase(it) : std::next(it);
  }
  return types;
}

}  // namespace

void dump(std::ostream& os, const Package& package) {
  Printer p(os);
  const std::map<uint8_t, TypeView> types = viewOf(package);
  // aapt2 writes no package of which an APK holds nothing: none, or only styleables.
  if (types.empty()) return;
  for (const std::vector<uint8_t>& group : partition(types)) {
    p.println("Package name=" + package.name + " id=" + hex2(package.id));
    p.indent();
    for (const uint8_t typeOf : group) {
      const TypeView& type = types.at(typeOf);
      p.println("type " + std::string(toString(type.type)) + " id=" + hex2(typeOf) +
                " entryCount=" + std::to_string(type.entries.size()));
      p.indent();
      for (const EntryView& view : type.entries) {
        const Entry& entry = *view.entry;
        std::string line = "resource " + hex8(makeResId(package.id, typeOf, view.id)) + " " +
                           toString(type.type) + "/" + entry.name;
        if (entry.isPublic) line += entry.isStaged ? " PUBLIC STAGED" : " PUBLIC";
        if (!view.alias && entry.stagedId != 0) line += " STAGED_ID=" + hex8(entry.stagedId);
        p.println(line);
        p.indent();
        for (size_t i = view.alias ? 1 : 0; i < entry.candidates.size(); i++) {
          const Candidate& c = entry.candidates[i];
          ValuePrinter values(p, package, type.type);
          p.print("(" + toString(c.config) + ") ");
          values.headline(c.value);
          p.println();
          p.indent();
          values.body(c.value);
          p.undent();
        }
        p.undent();
      }
      p.undent();
    }
    p.undent();
  }
}

void dump(std::ostream& os, const ResourceTable& table) {
  for (const Package& package : table.packages()) dump(os, package);
}

void dump(std::ostream& os, const XmlNode& root) {
  if (!root) return;
  Printer p(os);
  // Of an attribute or an element, "uri:name".
  const auto name = [&](std::string_view ns, std::string_view local) {
    if (!ns.empty()) p.print(ns).print(":");
    p.print(local);
  };
  // The elements `node` is in, each with how far it has indented what is in it. No function here
  // calls itself for the elements in one, as a tree a program makes may be of any depth.
  std::vector<std::pair<XmlNode, int>> open;
  const auto closeTo = [&](const XmlNode& parent) {
    while (!open.empty() && open.back().first != parent) {
      for (int i = 0; i < open.back().second; i++) p.undent();
      open.pop_back();
    }
  };
  for (XmlNode node = root; node; node = node.next(root)) {
    closeTo(node == root ? XmlNode() : node.parent());
    if (node.isText()) {
      // ResTable::normalizeForOutput.
      std::string text;
      for (const char c : node.text()) {
        if (c == '\\' || c == '"') text += '\\';
        if (c == '\n') {
          text += "\\n";
        } else {
          text += c;
        }
      }
      p.println("T: '" + text + "'");
      continue;
    }
    for (size_t i = 0; i < node.namespaceCount(); i++) {
      const XmlNamespace n = node.namespaceAt(i);
      p.print("N: ").print(n.prefix).print("=").print(n.uri);
      p.println(" (line=" + std::to_string(n.line) + ")");
      p.indent();
    }
    p.print("E: ");
    name(node.ns(), node.name());
    p.println(" (line=" + std::to_string(node.line()) + ")");
    p.indent();
    ValuePrinter values(p, node.package(), ResType::Anim, /*names=*/false);
    for (size_t i = 0; i < node.attributeCount(); i++) {
      const XmlAttribute a = node.attribute(i);
      p.print("A: ");
      name(a.ns, a.name);
      if (a.attr != 0) p.print("(" + hex8(a.attr) + ")");
      p.print("=");
      if (a.value.kind() == ValueKind::String) {
        p.print("\"").print(a.text).print("\"");
        if (!a.text.empty()) p.print(" (Raw: \"").print(a.text).print("\")");
      } else {
        values.item(a.value);
      }
      p.println();
    }
    p.indent();
    open.emplace_back(node, static_cast<int>(node.namespaceCount()) + 2);
  }
}

std::string describe(const Package& package, ResType type, const Value& value) {
  std::ostringstream out;
  Printer p(out);
  ValuePrinter values(p, package, type);
  values.headline(value);
  p.println();
  values.body(value);
  std::string s = out.str();
  s.pop_back();  // the newline after the last line
  return s;
}

}  // namespace hydroid::res
