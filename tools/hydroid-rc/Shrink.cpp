#include "Shrink.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <unordered_set>
#include <utility>

#include "core/PackageData.h"
#include "core/PackageImage.h"
#include "hydroid/res/Value.h"
#include "hydroid/res/Version.h"

namespace hydroid::rc {
namespace {

using res::Candidate;
using res::Entry;
using res::List;
using res::Package;
using res::ResId;
using res::ResType;
using res::TypeTable;
using res::Value;
using res::ValueKind;
using res::XmlTree;

// Which of the elements of a list of a Package stay, and where each then is.
class Places {
 public:
  explicit Places(size_t size) : places_(size) {}

  // Whether it did not stay before.
  bool keep(uint32_t index) {
    const bool isNew = places_[index] == 0;
    places_[index] = 1;
    return isNew;
  }

  // Once all that stay are known: they are in the order they were in.
  void count() {
    uint32_t next = 0;
    for (uint32_t& place : places_) {
      if (place != 0) place = ++next;
    }
  }

  bool has(size_t index) const { return places_[index] != 0; }
  uint32_t operator[](uint32_t index) const { return places_[index] - 1; }

 private:
  std::vector<uint32_t> places_;  // from 1, or 0 for one that does not stay
};

class Shrinker {
 public:
  explicit Shrinker(const Package& from)
      : from_(from),
        strings_(from.strings.size()),
        styledStrings_(from.styledStrings.size()),
        files_(from.files.size()),
        xmlTrees_(from.xmlTrees.size()),
        styles_(from.styles.size()),
        arrays_(from.arrays.size()),
        plurals_(from.plurals.size()),
        attrs_(from.attrs.size()),
        styleables_(from.styleables.size()) {}

  void keep(ResId id) {
    const Entry* const entry = from_.entry(id);
    if (entry && ids_.insert(id).second) next_.push_back(entry);
  }

  // All that what was given to keep() leads to. Not as it is given, as that may be deep.
  void follow() {
    while (!next_.empty()) {
      const Entry* const entry = next_.back();
      next_.pop_back();
      for (const Candidate& c : entry->candidates) keep(c.value);
    }
  }

  res::detail::PackageData result() {
    for (Places* const places : {&strings_, &styledStrings_, &files_, &xmlTrees_, &styles_,
                                 &arrays_, &plurals_, &attrs_, &styleables_}) {
      places->count();
    }
    res::detail::PackageData to;
    to.id = from_.id;
    to.name = from_.name;
    types(to);
    strings(to);
    files(to);
    values(to);
    return to;
  }

 private:
  void keep(const Value& v) {
    switch (v.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty:
      case ValueKind::Id:
      case ValueKind::Color:
      case ValueKind::Int:
      case ValueKind::Bool:
      case ValueKind::Float:
      case ValueKind::Dimension:
      case ValueKind::Fraction: break;
      case ValueKind::Reference:
      case ValueKind::AttrRef: keep(v.ref()); break;
      case ValueKind::String: strings_.keep(v.index()); break;
      case ValueKind::StyledString: styledStrings_.keep(v.index()); break;
      case ValueKind::File: keepFile(v.index()); break;
      case ValueKind::Style:
        if (styles_.keep(v.index())) {
          const res::Style& style = from_.styles[v.index()];
          keep(style.parent);
          for (const res::Style::Item& item : style.items) {
            keep(item.attr);
            keep(item.value);
          }
        }
        break;
      case ValueKind::Array:
        if (arrays_.keep(v.index())) {
          for (const Value& item : from_.arrays[v.index()].items) keep(item);
        }
        break;
      case ValueKind::Plurals:
        if (plurals_.keep(v.index())) {
          for (const res::OptionalValue& item : from_.plurals[v.index()].items) {
            if (item) keep(*item);
          }
        }
        break;
      case ValueKind::AttrDecl:
        if (attrs_.keep(v.index())) {
          for (const res::AttrDecl::Symbol& s : from_.attrs[v.index()].symbols) keep(s.id);
        }
        break;
      case ValueKind::StyleableDecl:
        if (styleables_.keep(v.index())) {
          for (const ResId attr : from_.styleables[v.index()].attrs) keep(attr);
        }
        break;
    }
  }

  void keepFile(uint32_t index) {
    if (!files_.keep(index)) return;
    const uint32_t tree = from_.files[index].xmlTree;
    if (tree == res::detail::kNoXmlTree || !xmlTrees_.keep(tree)) return;
    for (const XmlTree::Node& node : from_.xmlTrees[tree].nodes) {
      strings_.keep(node.ns);
      strings_.keep(node.name);
    }
    for (const XmlTree::Namespace& ns : from_.xmlTrees[tree].namespaces) {
      strings_.keep(ns.prefix);
      strings_.keep(ns.uri);
    }
    for (const XmlTree::Attribute& attribute : from_.xmlTrees[tree].attributes) {
      strings_.keep(attribute.ns);
      strings_.keep(attribute.name);
      keep(attribute.attr);
      keep(attribute.value);
    }
  }

  // `v` with its place among what stays.
  Value moved(const Value& v) const {
    switch (v.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty:
      case ValueKind::Id:
      case ValueKind::Color:
      case ValueKind::Int:
      case ValueKind::Bool:
      case ValueKind::Float:
      case ValueKind::Dimension:
      case ValueKind::Fraction:
      case ValueKind::Reference:
      case ValueKind::AttrRef: break;
      case ValueKind::String: return Value::string(strings_[v.index()]);
      case ValueKind::StyledString: return Value::styledString(styledStrings_[v.index()]);
      case ValueKind::File: return Value::file(files_[v.index()]);
      case ValueKind::Style: return Value::style(styles_[v.index()]);
      case ValueKind::Array: return Value::array(arrays_[v.index()]);
      case ValueKind::Plurals: return Value::plurals(plurals_[v.index()]);
      case ValueKind::AttrDecl: return Value::attrDecl(attrs_[v.index()]);
      case ValueKind::StyleableDecl: return Value::styleableDecl(styleables_[v.index()]);
    }
    return v;
  }

  void types(res::detail::PackageData& to) const {
    for (const TypeTable& type : from_.types) {
      res::detail::TypeData made;
      made.type = type.type;
      made.id = type.id;
      for (const Entry& entry : type.entries) {
        if (ids_.count(res::makeResId(from_.id, type.id, entry.id)) == 0) continue;
        res::detail::EntryData& e = made.entries.emplace_back();
        e.id = entry.id;
        e.name = entry.name;
        e.isPublic = entry.isPublic;
        e.isStaged = entry.isStaged;
        e.stagedId = entry.stagedId;
        for (const Candidate& c : entry.candidates) {
          e.candidates.push_back({c.config, moved(c.value)});
        }
      }
      if (!made.entries.empty()) to.types.push_back(std::move(made));
    }
  }

  void strings(res::detail::PackageData& to) const {
    for (size_t i = 0; i < from_.strings.size(); i++) {
      if (strings_.has(i)) to.strings.emplace_back(from_.strings[i]);
    }
    for (size_t i = 0; i < from_.styledStrings.size(); i++) {
      if (!styledStrings_.has(i)) continue;
      const res::StyledString& s = from_.styledStrings[i];
      res::detail::StyledStringData& made = to.styledStrings.emplace_back();
      made.text = s.text;
      for (const res::Span& span : s.spans) {
        made.spans.push_back({std::string(span.name), span.firstChar, span.lastChar});
      }
    }
  }

  void files(res::detail::PackageData& to) const {
    for (size_t i = 0; i < from_.files.size(); i++) {
      if (!files_.has(i)) continue;
      const res::FileRef& file = from_.files[i];
      res::detail::FileData& made = to.files.emplace_back();
      made.path = file.path;
      made.type = file.type;
      made.source = file.source;
      made.inlined.assign(file.inlined.begin(), file.inlined.end());
      if (file.xmlTree != res::detail::kNoXmlTree) made.xmlTree = xmlTrees_[file.xmlTree];
    }
    for (size_t i = 0; i < from_.xmlTrees.size(); i++) {
      if (!xmlTrees_.has(i)) continue;
      const XmlTree& tree = from_.xmlTrees[i];
      res::detail::XmlTreeData& made = to.xmlTrees.emplace_back();
      made.nodes.assign(tree.nodes.begin(), tree.nodes.end());
      for (XmlTree::Node& node : made.nodes) {
        node.ns = strings_[node.ns];
        node.name = strings_[node.name];
      }
      made.namespaces.assign(tree.namespaces.begin(), tree.namespaces.end());
      for (XmlTree::Namespace& ns : made.namespaces) {
        ns.prefix = strings_[ns.prefix];
        ns.uri = strings_[ns.uri];
      }
      made.attributes.assign(tree.attributes.begin(), tree.attributes.end());
      for (XmlTree::Attribute& attribute : made.attributes) {
        attribute.ns = strings_[attribute.ns];
        attribute.name = strings_[attribute.name];
        attribute.value = moved(attribute.value);
      }
    }
  }

  void values(res::detail::PackageData& to) const {
    for (size_t i = 0; i < from_.styles.size(); i++) {
      if (!styles_.has(i)) continue;
      res::detail::StyleData& made = to.styles.emplace_back();
      made.parent = from_.styles[i].parent;
      for (const res::Style::Item& item : from_.styles[i].items) {
        made.items.push_back({item.attr, moved(item.value)});
      }
    }
    for (size_t i = 0; i < from_.arrays.size(); i++) {
      if (!arrays_.has(i)) continue;
      res::detail::ArrayData& made = to.arrays.emplace_back();
      for (const Value& item : from_.arrays[i].items) made.items.push_back(moved(item));
    }
    for (size_t i = 0; i < from_.plurals.size(); i++) {
      if (!plurals_.has(i)) continue;
      res::detail::PluralsData& made = to.plurals.emplace_back();
      for (size_t quantity = 0; quantity < made.items.size(); quantity++) {
        const res::OptionalValue& item = from_.plurals[i].items[quantity];
        if (item) made.items[quantity] = moved(*item);
      }
    }
    for (size_t i = 0; i < from_.attrs.size(); i++) {
      if (!attrs_.has(i)) continue;
      const res::AttrDecl& attr = from_.attrs[i];
      res::detail::AttrData& made = to.attrs.emplace_back();
      made.formats = attr.formats;
      made.min = attr.min;
      made.max = attr.max;
      made.symbols.assign(attr.symbols.begin(), attr.symbols.end());
    }
    for (size_t i = 0; i < from_.styleables.size(); i++) {
      if (!styleables_.has(i)) continue;
      const List<ResId>& attrs = from_.styleables[i].attrs;
      to.styleables.emplace_back().attrs.assign(attrs.begin(), attrs.end());
    }
  }

  const Package& from_;
  std::unordered_set<ResId> ids_;
  std::vector<const Entry*> next_;
  Places strings_;
  Places styledStrings_;
  Places files_;
  Places xmlTrees_;
  Places styles_;
  Places arrays_;
  Places plurals_;
  Places attrs_;
  Places styleables_;
};

}  // namespace

std::string whyNotShrunk(const Package& package) {
  const res::detail::ImageHeader& header = res::detail::headerOf(package);
  const bool isKnown =
      (header.flags & ~res::detail::kKnownFlags) == 0 &&
      std::all_of(std::begin(header.room), std::end(header.room), [](char c) { return c == 0; });
  if (isKnown) return "";
  return std::string("a .hrt file of a later hydroid-res, which has what hydroid-rc ") +
         res::version() + " would lose: take the hydroid-rc of its version";
}

std::shared_ptr<const Package> shrunk(const Package& package, const std::vector<ResId>& keep) {
  Shrinker shrinker(package);
  for (const TypeTable& type : package.types) {
    for (const Entry& entry : type.entries) {
      if (entry.isPublic) shrinker.keep(res::makeResId(package.id, type.id, entry.id));
    }
  }
  for (const ResId id : keep) shrinker.keep(id);
  shrinker.follow();
  res::detail::PackageData data = shrinker.result();
  data.leftAndroidAlone =
      (res::detail::headerOf(package).flags & res::detail::kLeftAndroidAlone) != 0;
  return res::detail::pack(data, res::ResourceTable());
}

std::vector<ResId> namedIn(std::string_view text, const res::ResourceTable& table,
                           const Package& package,
                           const std::function<void(int line, const std::string& why)>& wrong) {
  if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
  std::vector<ResId> ids;
  for (int line = 1; !text.empty(); line++) {
    const size_t end = std::min(text.find('\n'), text.size());
    const std::string_view name = text.substr(0, std::min(end, text.find_first_of(" \t\r\n")));
    text.remove_prefix(std::min(end + 1, text.size()));
    if (name.empty() || name[0] == '#') continue;
    std::string_view of = name;
    if (of[0] == '@') of.remove_prefix(of.substr(0, 2) == "@*" ? 2 : 1);
    const size_t colon = of.find(':');
    const size_t slash = of.find('/');
    const std::optional<ResType> type =
        colon != std::string_view::npos && slash != std::string_view::npos && colon < slash
            ? res::parseResType(of.substr(colon + 1, slash - colon - 1))
            : std::nullopt;
    if (!type || colon == 0) {
      wrong(line, "'" + std::string(name) + "' is not the name of a resource, as " +
                      std::string(package.name) + ":string/ok");
      continue;
    }
    if (package.name != of.substr(0, colon)) continue;
    if (const std::optional<ResId> id = table.find(package.name, *type, of.substr(slash + 1))) {
      ids.push_back(*id);
    } else {
      wrong(line, "there is no " + std::string(of));
    }
  }
  return ids;
}

}  // namespace hydroid::rc
