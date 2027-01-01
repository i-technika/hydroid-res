#include "core/PackageImage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/Formats.h"
#include "core/Hash.h"
#include "core/MappedFile.h"
#include "core/Whitespace.h"
#include "hydroid/res/Complex.h"
#include "hydroid/res/Version.h"

// hydroid-rc may have this file too (its CMakeLists.txt), so nothing that is marked HYDROID_RES_API
// is defined here.
namespace hydroid::res::detail {

// What packs and checks the types of Packed.h, which only it sees the inside of.
struct PackedAccess {
  static void set(Text& text, size_t offset, size_t size) {
    text.offset_ = static_cast<int32_t>(offset);
    text.size_ = static_cast<uint32_t>(size);
  }
  template <typename T>
  static void set(List<T>& list, size_t offset, size_t size) {
    list.offset_ = static_cast<int32_t>(offset);
    list.size_ = static_cast<uint32_t>(size);
  }
  static void set(ConfigRef& config, ptrdiff_t offset) {
    config.offset_ = static_cast<int32_t>(offset);
  }
  static Value& value(OptionalValue& value) { return value.value_; }
  static void setHas(OptionalValue& value, bool has) { value.has_ = has; }

  static int32_t offset(const Text& text) { return text.offset_; }
  template <typename T>
  static int32_t offset(const List<T>& list) {
    return list.offset_;
  }
  static int32_t offset(const ConfigRef& config) { return config.offset_; }
  static const bool& has(const OptionalValue& value) { return value.has_; }
};

namespace {

// Offsets are of 31 bits, and a sign.
constexpr size_t kMaxSize = std::numeric_limits<int32_t>::max();

struct TooLarge {};

// Where a Value has its number: what it refers to, if it does.
constexpr size_t kDataOfValue = 4;

bool isRef(const Value& v) {
  return v.kind() == ValueKind::Reference || v.kind() == ValueKind::AttrRef;
}

// The ids of the resources of other packages that `package` names.
std::set<ResId> othersNamed(const PackageData& package) {
  std::set<ResId> out;
  const auto id = [&](ResId of) {
    if (of != 0 && packageId(of) != package.id) out.insert(of);
  };
  const auto value = [&](const Value& v) {
    if (isRef(v)) id(v.ref());
  };
  for (const TypeData& type : package.types) {
    for (const EntryData& entry : type.entries) {
      for (const CandidateData& c : entry.candidates) value(c.value);
    }
  }
  for (const XmlTreeData& tree : package.xmlTrees) {
    for (const XmlTree::Attribute& a : tree.attributes) {
      id(a.attr);
      value(a.value);
    }
  }
  for (const StyleData& style : package.styles) {
    id(style.parent);
    for (const Style::Item& item : style.items) {
      id(item.attr);
      value(item.value);
    }
  }
  for (const ArrayData& array : package.arrays) {
    for (const Value& v : array.items) value(v);
  }
  for (const PluralsData& plurals : package.plurals) {
    for (const std::optional<Value>& v : plurals.items) {
      if (v) value(*v);
    }
  }
  for (const StyleableData& styleable : package.styleables) {
    for (const ResId attr : styleable.attrs) id(attr);
  }
  return out;
}

// The <attr> that `entry` of `package` is, or nullptr.
const AttrDecl* attrOf(const Package& package, const Entry& entry) {
  for (const Candidate& c : entry.candidates) {
    if (c.value.kind() == ValueKind::AttrDecl) return &package.attrs[c.value.index()];
  }
  return nullptr;
}

using Symbols = std::unordered_map<std::string_view, const AttrDecl::Symbol*>;

// The <enum>s and <flag>s of `attr`, of a package of `table`, by their names. Of more than one of a
// name, that with the lowest id, as the linker takes it.
Symbols symbolsOf(const ResourceTable& table, const AttrDecl& attr) {
  Symbols out;
  for (const AttrDecl::Symbol& s : attr.symbols) {
    const Entry* const named = table.entry(s.id);
    if (!named) continue;
    const auto [it, added] = out.emplace(named->name.view(), &s);
    if (!added && s.id < it->second->id) it->second = &s;
  }
  return out;
}

// Lays a package out from its header on, each list followed by what its elements hold. All it
// has no field for is 0. A place is a position in `bytes_`, which moves as it grows; what points
// from one to another is relative, and stays.
class Packer {
 public:
  Packer(const PackageData& from, const ResourceTable& deps) : from_(from), deps_(deps) {}

  std::shared_ptr<const Package> pack() {
    room(sizeof(ImageHeader), alignof(ImageHeader));
    std::memcpy(as<ImageHeader>(0).magic, kHrtMagic, sizeof kHrtMagic);
    as<ImageHeader>(0).version = kHrtVersion;
    as<ImageHeader>(0).flags = from_.leftAndroidAlone ? kLeftAndroidAlone : 0;
    configs();
    dependencies();
    package(offsetof(ImageHeader, package));
    as<ImageHeader>(0).size = static_cast<uint32_t>(bytes_.size());
    as<ImageHeader>(0).hash = xxh64(bytes_.data() + kHashedFrom, bytes_.size() - kHashedFrom);
    // Of its size alone, where bytes_ has room for more. Not by shrink_to_fit(), which may do
    // nothing, and does where there is no memory.
    const auto image = std::make_shared<const std::vector<char>>(bytes_.begin(), bytes_.end());
    const void* const at = image->data() + offsetof(ImageHeader, package);
    return {image, static_cast<const Package*>(at)};
  }

 private:
  template <typename T>
  T& as(size_t at) {
    return *static_cast<T*>(static_cast<void*>(bytes_.data() + at));
  }

  size_t room(size_t size, size_t align) {
    const size_t at = (bytes_.size() + align - 1) / align * align;
    if (at > kMaxSize || size > kMaxSize - at) throw TooLarge();
    bytes_.resize(at + size);
    return at;
  }

  // Room for the elements of the list at `field`, whose place it returns.
  template <typename T>
  size_t list(size_t field, size_t count) {
    if (count > kMaxSize / sizeof(T)) throw TooLarge();
    const size_t at = room(count * sizeof(T), alignof(T));
    PackedAccess::set(as<List<T>>(field), at - field, count);
    return at;
  }

  // The list of what `put` makes of each of `from`, given it and its place.
  template <typename T, typename From, typename Put>
  void list(size_t field, const std::vector<From>& from, Put put) {
    const size_t at = list<T>(field, from.size());
    for (size_t i = 0; i < from.size(); i++) put(at + i * sizeof(T), from[i]);
  }

  // One of numbers.
  template <typename T>
  void numbers(size_t field, const std::vector<T>& from) {
    list<T>(field, from, [&](size_t at, T number) { as<T>(at) = number; });
  }

  void text(size_t field, std::string_view s) {
    if (s.size() >= kMaxSize) throw TooLarge();
    const size_t at = room(s.size() + 1, 1);
    if (!s.empty()) std::memcpy(bytes_.data() + at, s.data(), s.size());
    PackedAccess::set(as<Text>(field), at - field, s.size());
  }

  // By its bytes, as a copy of a Value has whatever its other bytes have.
  void value(size_t at, const Value& v) {
    uint32_t data = 0;
    uint8_t format = 0;
    switch (v.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty:
      case ValueKind::Id: break;
      case ValueKind::Reference:
      case ValueKind::AttrRef: data = v.ref(); break;
      case ValueKind::Color:
        data = v.argb();
        format = static_cast<uint8_t>(v.colorFormat());
        break;
      case ValueKind::Int:
        data = static_cast<uint32_t>(v.intValue());
        format = static_cast<uint8_t>(v.intFormat());
        break;
      case ValueKind::Bool: bytes_[at + 4] = v.boolValue() ? 1 : 0; break;
      case ValueKind::Float: {
        const float f = v.floatValue();
        static_assert(sizeof f == sizeof data);
        std::memcpy(&data, &f, sizeof f);
        break;
      }
      case ValueKind::Dimension:
      case ValueKind::Fraction: data = v.complexData(); break;
      case ValueKind::String:
      case ValueKind::StyledString:
      case ValueKind::File:
      case ValueKind::Style:
      case ValueKind::Array:
      case ValueKind::Plurals:
      case ValueKind::AttrDecl:
      case ValueKind::StyleableDecl: data = v.index(); break;
    }
    bytes_[at] = static_cast<char>(v.kind());
    if (v.kind() != ValueKind::Bool) std::memcpy(bytes_.data() + at + 4, &data, sizeof data);
    bytes_[at + 8] = static_cast<char>(format);
  }

  using ConfigBytes = std::array<char, sizeof(Config)>;

  static ConfigBytes bytesOf(const Config& config) {
    ConfigBytes out;
    std::memcpy(out.data(), &config, sizeof config);
    out[kConfigPadding] = 0;
    return out;
  }

  // Every Config of the package, in the order they come, and which each candidate has, in the
  // order of the candidates.
  void configs() {
    std::map<ConfigBytes, uint32_t> places;
    std::vector<ConfigBytes> all;
    for (const TypeData& type : from_.types) {
      for (const EntryData& entry : type.entries) {
        for (const CandidateData& candidate : entry.candidates) {
          const ConfigBytes config = bytesOf(candidate.config);
          const auto [it, added] = places.emplace(config, static_cast<uint32_t>(all.size()));
          if (added) all.push_back(config);
          configOf_.push_back(it->second);
        }
      }
    }
    configsAt_ = list<ConfigSlot>(offsetof(ImageHeader, configs), all.size());
    for (size_t i = 0; i < all.size(); i++) {
      std::memcpy(bytes_.data() + configsAt_ + i * sizeof(ConfigSlot), all[i].data(),
                  sizeof(Config));
    }
  }

  struct Named {
    ResType type;
    std::string_view name;
    ResId id;
    const Entry* entry;
  };
  struct NamedOf {
    const Package* package;
    std::vector<Named> resources;
  };

  // In an order that no id changes, so that relink() makes the same bytes.
  void dependencies() {
    std::map<std::string_view, NamedOf> byName;
    for (const ResId id : othersNamed(from_)) {
      const Package* const package = deps_.package(packageId(id));
      const Entry* const entry = package ? package->entry(id) : nullptr;
      if (!entry) continue;  // the linker finds each in one of `deps_`
      ResType type = package->typeWithId(typeId(id))->type;
      if (type == ResType::AttrPrivate &&
          deps_.find(package->name, ResType::Attr, entry->name) == id) {
        type = ResType::Attr;
      }
      NamedOf& of = byName[package->name];
      of.package = package;
      of.resources.push_back({type, entry->name, id, entry});
    }
    std::vector<NamedOf> named;
    for (auto& [name, of] : byName) {
      std::sort(of.resources.begin(), of.resources.end(), [](const Named& a, const Named& b) {
        return std::tie(a.type, a.name) < std::tie(b.type, b.name);
      });
      named.push_back(std::move(of));
    }
    list<Dependency>(offsetof(ImageHeader, dependencies), named, [&](size_t at, const NamedOf& of) {
      as<Dependency>(at).hash = headerOf(*of.package).hash;
      as<Dependency>(at).id = of.package->id;
      text(at + offsetof(Dependency, name), of.package->name);
      list<Needed>(at + offsetof(Dependency, needs), of.resources,
                   [&](size_t to, const Named& n) { needed(to, *of.package, n); });
    });
  }

  void needed(size_t at, const Package& package, const Named& named) {
    const AttrDecl* const attr = attrOf(package, *named.entry);
    as<Needed>(at).id = named.id;
    as<Needed>(at).formats = attr ? attr->formats : 0;
    as<Needed>(at).type = named.type;
    as<Needed>(at).isPublic = named.entry->isPublic;
    text(at + offsetof(Needed, name), named.name);
    std::vector<std::pair<std::string_view, const AttrDecl::Symbol*>> symbols;
    if (const auto used = from_.symbolsUsed.find(named.id);
        attr && used != from_.symbolsUsed.end()) {
      const Symbols all = symbolsOf(deps_, *attr);
      for (const std::string& name : used->second) {
        if (const auto s = all.find(name); s != all.end()) symbols.emplace_back(name, s->second);
      }
    }
    list<NeededSymbol>(at + offsetof(Needed, symbols), symbols, [&](size_t to, const auto& symbol) {
      as<NeededSymbol>(to).value = symbol.second->value;
      as<NeededSymbol>(to).format = symbol.second->format;
      text(to + offsetof(NeededSymbol, name), symbol.first);
    });
  }

  void package(size_t at) {
    as<Package>(at).id = from_.id;
    text(at + offsetof(Package, name), from_.name);
    list<TypeTable>(at + offsetof(Package, types), from_.types,
                    [&](size_t to, const TypeData& type) { typeTable(to, type); });
    list<Text>(at + offsetof(Package, strings), from_.strings,
               [&](size_t to, const std::string& s) { text(to, s); });
    list<StyledString>(at + offsetof(Package, styledStrings), from_.styledStrings,
                       [&](size_t to, const StyledStringData& s) { styledString(to, s); });
    list<FileRef>(at + offsetof(Package, files), from_.files,
                  [&](size_t to, const FileData& file) { fileRef(to, file); });
    list<XmlTree>(at + offsetof(Package, xmlTrees), from_.xmlTrees,
                  [&](size_t to, const XmlTreeData& tree) { xmlTree(to, tree); });
    list<Style>(at + offsetof(Package, styles), from_.styles,
                [&](size_t to, const StyleData& style) {
                  as<Style>(to).parent = style.parent;
                  list<Style::Item>(to + offsetof(Style, items), style.items,
                                    [&](size_t of, const Style::Item& item) {
                                      as<Style::Item>(of).attr = item.attr;
                                      value(of + offsetof(Style::Item, value), item.value);
                                    });
                });
    list<Array>(at + offsetof(Package, arrays), from_.arrays,
                [&](size_t to, const ArrayData& array) {
                  list<Value>(to + offsetof(Array, items), array.items,
                              [&](size_t of, const Value& v) { value(of, v); });
                });
    list<Plurals>(at + offsetof(Package, plurals), from_.plurals,
                  [&](size_t to, const PluralsData& plurals) { pluralsAt(to, plurals); });
    list<AttrDecl>(at + offsetof(Package, attrs), from_.attrs,
                   [&](size_t to, const AttrData& attr) { attrDecl(to, attr); });
    list<StyleableDecl>(at + offsetof(Package, styleables), from_.styleables,
                        [&](size_t to, const StyleableData& styleable) {
                          numbers<ResId>(to + offsetof(StyleableDecl, attrs), styleable.attrs);
                        });
  }

  void typeTable(size_t at, const TypeData& type) {
    as<TypeTable>(at).type = type.type;
    as<TypeTable>(at).id = type.id;
    list<Entry>(at + offsetof(TypeTable, entries), type.entries,
                [&](size_t to, const EntryData& e) { entry(to, e); });
    std::vector<uint16_t> byName(type.entries.size());
    std::iota(byName.begin(), byName.end(), static_cast<uint16_t>(0));
    std::sort(byName.begin(), byName.end(), [&](uint16_t a, uint16_t b) {
      const int c = type.entries[a].name.compare(type.entries[b].name);
      return c != 0 ? c < 0 : a < b;
    });
    numbers<uint16_t>(at + offsetof(TypeTable, byName), byName);
  }

  void entry(size_t at, const EntryData& entry) {
    as<Entry>(at).stagedId = entry.stagedId;
    as<Entry>(at).id = entry.id;
    as<Entry>(at).isPublic = entry.isPublic;
    as<Entry>(at).isStaged = entry.isStaged;
    text(at + offsetof(Entry, name), entry.name);
    list<Candidate>(at + offsetof(Entry, candidates), entry.candidates,
                    [&](size_t to, const CandidateData& candidate) {
                      const size_t config = to + offsetof(Candidate, config);
                      const size_t place =
                          configsAt_ + configOf_[candidate_++] * sizeof(ConfigSlot);
                      PackedAccess::set(as<ConfigRef>(config), static_cast<ptrdiff_t>(place) -
                                                                   static_cast<ptrdiff_t>(config));
                      value(to + offsetof(Candidate, value), candidate.value);
                    });
  }

  void styledString(size_t at, const StyledStringData& s) {
    text(at + offsetof(StyledString, text), s.text);
    list<Span>(at + offsetof(StyledString, spans), s.spans, [&](size_t to, const SpanData& span) {
      as<Span>(to).firstChar = span.firstChar;
      as<Span>(to).lastChar = span.lastChar;
      text(to + offsetof(Span, name), span.name);
    });
  }

  void fileRef(size_t at, const FileData& file) {
    as<FileRef>(at).type = file.type;
    as<FileRef>(at).xmlTree = file.xmlTree;
    text(at + offsetof(FileRef, path), file.path);
    text(at + offsetof(FileRef, source), file.source);
    numbers<uint32_t>(at + offsetof(FileRef, inlined), file.inlined);
  }

  void xmlTree(size_t at, const XmlTreeData& tree) {
    list<XmlTree::Node>(at + offsetof(XmlTree, nodes), tree.nodes,
                        [&](size_t to, const XmlTree::Node& from) {
                          XmlTree::Node& node = as<XmlTree::Node>(to);
                          node.kind = from.kind;
                          node.line = from.line;
                          node.ns = from.ns;
                          node.name = from.name;
                          node.parent = from.parent;
                          node.end = from.end;
                          node.firstNamespace = from.firstNamespace;
                          node.firstAttribute = from.firstAttribute;
                        });
    list<XmlTree::Namespace>(
        at + offsetof(XmlTree, namespaces), tree.namespaces,
        [&](size_t to, const XmlTree::Namespace& from) { as<XmlTree::Namespace>(to) = from; });
    list<XmlTree::Attribute>(at + offsetof(XmlTree, attributes), tree.attributes,
                             [&](size_t to, const XmlTree::Attribute& from) {
                               as<XmlTree::Attribute>(to).ns = from.ns;
                               as<XmlTree::Attribute>(to).name = from.name;
                               as<XmlTree::Attribute>(to).attr = from.attr;
                               value(to + offsetof(XmlTree::Attribute, value), from.value);
                             });
  }

  void pluralsAt(size_t at, const PluralsData& plurals) {
    const size_t items = at + offsetof(Plurals, items);
    for (size_t i = 0; i < plurals.items.size(); i++) {
      const size_t to = items + i * sizeof(OptionalValue);
      const std::optional<Value>& v = plurals.items[i];
      PackedAccess::setHas(as<OptionalValue>(to), v.has_value());
      const void* const held = &PackedAccess::value(as<OptionalValue>(to));
      value(static_cast<size_t>(static_cast<const char*>(held) - bytes_.data()),
            v ? *v : Value::null());
    }
  }

  void attrDecl(size_t at, const AttrData& attr) {
    as<AttrDecl>(at).formats = attr.formats;
    as<AttrDecl>(at).min = attr.min;
    as<AttrDecl>(at).max = attr.max;
    list<AttrDecl::Symbol>(at + offsetof(AttrDecl, symbols), attr.symbols,
                           [&](size_t to, const AttrDecl::Symbol& from) {
                             AttrDecl::Symbol& symbol = as<AttrDecl::Symbol>(to);
                             symbol.id = from.id;
                             symbol.value = from.value;
                             symbol.format = from.format;
                           });
  }

  const PackageData& from_;
  const ResourceTable& deps_;
  std::vector<char> bytes_;
  size_t configsAt_ = 0;
  std::vector<uint32_t> configOf_;  // by candidate
  size_t candidate_ = 0;            // the next one
};

// What is wrong with a file.
struct Damage {
  const char* what;
};

void require(bool sound, const char* what) {
  if (!sound) throw Damage{what};
}

std::string damaged(const char* what) {
  return std::string("the .hrt file is damaged: ") + what + " is wrong";
}

constexpr const char* kShared = "a string or a list that is of another too";

// What a file has of a later version that this one must know.
struct Later {};

// The bytes of a string, of a list or of the header.
struct Piece {
  size_t at;
  size_t size;
};

template <typename E>
bool upTo(E value, E last) {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(last);
}

// Checks an image, whose size and hash are right, for what the library takes for granted of a
// package: that all is in it, that a number that is a place is one, that an enum has a value of
// its own and that what is searched is in order. It says nothing of what a compiler would not have
// written that reads as something, as an empty list of candidates.
class Checker {
 public:
  // Each piece of the image goes to `pieces`, if it is given.
  Checker(const char* data, size_t size, std::vector<Piece>* pieces = nullptr)
      : data_(data), size_(size), left_(size), pieces_(pieces) {}

  // Throws Damage, or Later.
  void check() {
    const auto& header = *static_cast<const ImageHeader*>(static_cast<const void*>(data_));
    package_ = &header.package;
    take(0, sizeof header);
    for (const ConfigSlot& c : list(header.configs)) {
      config(c.config);
      for (const char more : c.room) {
        if (more != 0) throw Later{};
      }
    }
    configs_ = &header.configs;
    dependencies(header.dependencies);
    package(*package_);
  }

 private:
  // All of them together are no larger than the file, so that what there is to check is not: one
  // made to have many share a long one would take very long. That no two are of one byte is for
  // relink() to look at (apart).
  void take(size_t at, size_t size) {
    require(size <= left_, kShared);
    left_ -= size;
    if (pieces_ && size > 0) pieces_->push_back({at, size});
  }

  // The `size` bytes from `offset` past `from`, which must be in the image, aligned to `align`. The
  // sum may be past what 32 bits hold.
  void take(const void* from, int32_t offset, size_t size, size_t align) {
    const int64_t at = int64_t{static_cast<const char*>(from) - data_} + offset;
    require(
        at >= 0 && static_cast<uint64_t>(at) <= size_ && size <= size_ - static_cast<size_t>(at),
        "a string or a list past the end");
    require(static_cast<size_t>(at) % align == 0, "a list that is not aligned");
    take(static_cast<size_t>(at), size);
  }

  template <typename T>
  const List<T>& list(const List<T>& l) {
    require(l.size() <= size_ / sizeof(T), "a list past the end");
    take(&l, PackedAccess::offset(l), l.size() * sizeof(T), alignof(T));
    return l;
  }

  void text(const Text& t) {
    require(t.size() < size_, "a string past the end");
    take(&t, PackedAccess::offset(t), t.size() + 1, 1);
    require(t.data()[t.size()] == '\0', "a string with no end");
  }

  // Each package, each resource of one and each symbol of an attr is there once, in order, so that
  // relink() looks for none twice.
  void dependencies(const List<Dependency>& all) {
    std::array<bool, 256> ids{};
    ids[package_->id] = true;
    const Dependency* before = nullptr;
    for (const Dependency& d : list(all)) {
      text(d.name);
      require(!before || before->name.view() < d.name.view(), "the order of the packages it names");
      require(!ids[d.id], "the id of a package it names");
      ids[d.id] = true;
      needs(d);
      before = &d;
    }
  }

  void needs(const Dependency& d) {
    const Needed* before = nullptr;
    for (const Needed& n : list(d.needs)) {
      text(n.name);
      require(upTo(n.type, ResType::Xml), "a type");
      require(!before || before->type < n.type ||
                  (before->type == n.type && before->name.view() < n.name.view()),
              "the order of the resources it names");
      require(packageId(n.id) == d.id, "the id of a resource it names");
      formats(n.formats);
      boolean(&n.isPublic);
      const NeededSymbol* last = nullptr;
      for (const NeededSymbol& s : list(n.symbols)) {
        text(s.name);
        require(!last || last->name.view() < s.name.view(), "the order of the enums it names");
        require(s.format == IntFormat::Dec || s.format == IntFormat::Hex, "the value of an enum");
        last = &s;
      }
      before = &n;
    }
  }

  // Whether a bool is one: of any other byte even to read it is undefined.
  static void boolean(const void* at) {
    require(*static_cast<const unsigned char*>(at) <= 1, "a bool");
  }

  static void config(const Config& c) {
    require(c.lang.back() == '\0' && c.region.back() == '\0', "a configuration");
    require(upTo(c.grammaticalGender, GrammaticalGender::Masculine) &&
                upTo(c.layoutDir, LayoutDir::Rtl) && upTo(c.screenSize, ScreenSize::XLarge) &&
                upTo(c.screenLong, ScreenLong::Yes) && upTo(c.screenRound, ScreenRound::Yes) &&
                upTo(c.wideColorGamut, WideColorGamut::Yes) && upTo(c.hdr, Hdr::Yes) &&
                upTo(c.orientation, Orientation::Square) &&
                upTo(c.uiModeType, UiModeType::VrHeadset) &&
                upTo(c.uiModeNight, UiModeNight::Yes) && upTo(c.touchscreen, Touchscreen::Finger) &&
                upTo(c.keysHidden, KeysHidden::Soft) && upTo(c.keyboard, Keyboard::TwelveKey) &&
                upTo(c.navHidden, NavHidden::Yes) && upTo(c.navigation, Navigation::Wheel),
            "a configuration");
  }

  void config(const ConfigRef& c) const {
    const int64_t at = int64_t{reinterpret_cast<const char*>(&c) -
                               reinterpret_cast<const char*>(configs_->data())} +
                       PackedAccess::offset(c);
    constexpr auto kSize = static_cast<int64_t>(sizeof(ConfigSlot));
    require(at >= 0 && at % kSize == 0 && static_cast<uint64_t>(at / kSize) < configs_->size(),
            "the configuration of a value");
  }

  void string(uint32_t index) const {
    require(index < package_->strings.size(), "the place of a string");
  }

  static void formats(uint32_t of) {
    require((of & ~(kFormatAny | kFormatEnum | kFormatFlags)) == 0, "a format of an attr");
  }

  // One that is of an item: anything but what has items itself.
  void item(const Value& v) const {
    bool sound = true;
    switch (v.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty:
      case ValueKind::Id:
      case ValueKind::Float: break;
      case ValueKind::Dimension:
        sound = complexUnit(v.complexData()) <= static_cast<uint32_t>(DimUnit::Mm);
        break;
      case ValueKind::Fraction:
        sound = complexUnit(v.complexData()) <= kComplexUnitFractionParent;
        break;
      case ValueKind::Reference:
      case ValueKind::AttrRef: sound = v.ref() != 0; break;
      case ValueKind::Color:
        sound = v.colorFormat() >= ColorFormat::Argb8 && v.colorFormat() <= ColorFormat::Rgb4;
        break;
      case ValueKind::Int:
        sound = v.intFormat() == IntFormat::Dec || v.intFormat() == IntFormat::Hex;
        break;
      case ValueKind::Bool: boolean(reinterpret_cast<const char*>(&v) + 4); break;
      case ValueKind::String: sound = v.index() < package_->strings.size(); break;
      case ValueKind::StyledString: sound = v.index() < package_->styledStrings.size(); break;
      case ValueKind::File: sound = v.index() < package_->files.size(); break;
      case ValueKind::Style:
      case ValueKind::Array:
      case ValueKind::Plurals:
      case ValueKind::AttrDecl:
      case ValueKind::StyleableDecl:
      default: sound = false; break;
    }
    require(sound, "a value");
  }

  void value(const Value& v) const {
    switch (v.kind()) {
      case ValueKind::Style:
        require(v.index() < package_->styles.size(), "the place of a style");
        break;
      case ValueKind::Array:
        require(v.index() < package_->arrays.size(), "the place of an array");
        break;
      case ValueKind::Plurals:
        require(v.index() < package_->plurals.size(), "the place of plurals");
        break;
      case ValueKind::AttrDecl:
        require(v.index() < package_->attrs.size(), "the place of an attr");
        break;
      case ValueKind::StyleableDecl:
        require(v.index() < package_->styleables.size(), "the place of a styleable");
        break;
      default: item(v); break;
    }
  }

  void package(const Package& p) {
    require(p.id != 0 && !p.name.empty(), "the name or the id of the package");
    text(p.name);
    for (const Text& s : list(p.strings)) text(s);
    for (const StyledString& s : list(p.styledStrings)) {
      text(s.text);
      for (const Span& span : list(s.spans)) text(span.name);
    }
    list(p.xmlTrees);
    for (const FileRef& file : list(p.files)) {
      text(file.path);
      text(file.source);
      list(file.inlined);
      require(upTo(file.type, FileType::Png), "the type of a file");
      require(file.xmlTree == kNoXmlTree || file.xmlTree < p.xmlTrees.size(),
              "the place of an XML tree");
    }
    for (const XmlTree& t : p.xmlTrees) tree(t);
    for (const Style& style : list(p.styles)) {
      ResId before = 0;
      for (const Style::Item& i : list(style.items)) {
        require(i.attr != 0, "the attr of an item of a style");
        require(i.attr >= before, "the order of the items of a style");
        before = i.attr;
        item(i.value);
      }
    }
    for (const Array& array : list(p.arrays)) {
      for (const Value& v : list(array.items)) item(v);
    }
    for (const Plurals& plurals : list(p.plurals)) {
      for (const OptionalValue& v : plurals.items) {
        boolean(&PackedAccess::has(v));
        item(*v);
      }
    }
    for (const AttrDecl& attr : list(p.attrs)) {
      formats(attr.formats);
      for (const AttrDecl::Symbol& s : list(attr.symbols)) {
        require(s.format == IntFormat::Dec || s.format == IntFormat::Hex, "the value of an enum");
      }
    }
    for (const StyleableDecl& styleable : list(p.styleables)) list(styleable.attrs);
    int before = 0;
    for (const TypeTable& t : list(p.types)) {
      require(t.id > before, "the order of the types");
      before = t.id;
      type(t);
    }
  }

  void type(const TypeTable& t) {
    require(upTo(t.type, ResType::Xml), "a type");
    int before = -1;
    for (const Entry& e : list(t.entries)) {
      require(e.id > before, "the order of the resources");
      before = e.id;
      text(e.name);
      boolean(&e.isPublic);
      boolean(&e.isStaged);
      for (const Candidate& c : list(e.candidates)) {
        config(c.config);
        value(c.value);
      }
    }
    require(list(t.byName).size() == t.entries.size(), "the order of the names");
    for (size_t i = 0; i < t.byName.size(); i++) {
      require(t.byName[i] < t.entries.size(), "the order of the names");
      if (i == 0) continue;
      const int c = t.entries[t.byName[i - 1]].name.view().compare(t.entries[t.byName[i]].name);
      require(c < 0 || (c == 0 && t.byName[i - 1] < t.byName[i]), "the order of the names");
    }
  }

  // Each node is in the last element before it that has not ended, and ends no later than that.
  void tree(const XmlTree& t) {
    list(t.nodes);
    for (const XmlTree::Namespace& n : list(t.namespaces)) {
      string(n.prefix);
      string(n.uri);
    }
    for (const XmlTree::Attribute& a : list(t.attributes)) {
      string(a.ns);
      string(a.name);
      item(a.value);
    }
    require(!t.nodes.empty() && t.nodes[0].kind == XmlTree::Kind::Element &&
                t.nodes[0].parent == 0 && t.nodes[0].end == t.nodes.size(),
            "the root of an XML tree");
    open_.clear();
    uint32_t firstNamespace = 0;
    uint32_t firstAttribute = 0;
    for (uint32_t i = 0; i < t.nodes.size(); i++) {
      const XmlTree::Node& node = t.nodes[i];
      string(node.ns);
      string(node.name);
      require(node.firstNamespace >= firstNamespace && node.firstNamespace <= t.namespaces.size() &&
                  node.firstAttribute >= firstAttribute &&
                  node.firstAttribute <= t.attributes.size(),
              "the attributes of an XML tree");
      firstNamespace = node.firstNamespace;
      firstAttribute = node.firstAttribute;
      if (i > 0) {
        // The root ends last, so that there is always one.
        while (t.nodes[open_.back()].end <= i) open_.pop_back();
        require(
            node.parent == open_.back() && node.end > i && node.end <= t.nodes[open_.back()].end,
            "the elements of an XML tree");
      }
      if (node.kind == XmlTree::Kind::Element) {
        open_.push_back(i);
      } else {
        require(node.kind == XmlTree::Kind::Text && node.end == i + 1, "the text of an XML tree");
      }
    }
  }

  const char* data_;
  size_t size_;
  size_t left_;  // of the bytes, those that nothing is in yet
  std::vector<Piece>* pieces_;
  const Package* package_ = nullptr;
  const List<ConfigSlot>* configs_ = nullptr;
  std::vector<uint32_t> open_;  // the elements a node is in
};

constexpr const char* kLeftAlone =
    "it was compiled without the package android, which is loaded, and its XML files name "
    "something "
    "in that: compile it again with it";

std::string notLoaded(const Dependency& needed) {
  return "it was compiled with the package " + needed.name + ", which must be loaded before it";
}

// Whether no two of `pieces` have a byte that is of both.
bool apart(std::vector<Piece> pieces) {
  std::sort(pieces.begin(), pieces.end(),
            [](const Piece& a, const Piece& b) { return a.at < b.at; });
  size_t end = 0;
  for (const Piece& p : pieces) {
    if (p.at < end) return false;
    end = p.at + p.size;
  }
  return true;
}

// The number of an <enum> or <flag> as it is written.
std::string written(uint32_t value, IntFormat format) {
  if (format == IntFormat::Dec) return std::to_string(static_cast<int32_t>(value));
  char hex[16];
  std::snprintf(hex, sizeof hex, "0x%x", static_cast<unsigned>(value));
  return hex;
}

// "" if the `size` bytes at `data` are an image that the library can read, or else why not.
std::string unreadable(const char* data, size_t size) {
  // The start of the header, which is the same in every version.
  constexpr size_t kStart = offsetof(ImageHeader, hash);
  if (size < kStart || std::memcmp(data, kHrtMagic, sizeof kHrtMagic) != 0) {
    return "not a .hrt file";
  }
  const auto& header = *static_cast<const ImageHeader*>(static_cast<const void*>(data));
  if (header.version < kHrtVersion) {
    return "a .hrt file of the format " + std::to_string(header.version) +
           ", from before hydroid-res 1.2, where hydroid-res " + version() + " reads the format " +
           std::to_string(kHrtVersion) + ": compile it again with the hydroid-rc of this version";
  }
  const auto later = [] {
    return std::string("a .hrt file of a later hydroid-res, which has what hydroid-res ") +
           version() +
           " does not know: compile it again with the hydroid-rc of this version, or load it "
           "with a later one";
  };
  if (header.version > kHrtVersion) return later();
  try {
    require(size == header.size && size >= sizeof(ImageHeader), "its size");
    require(xxh64(data + kHashedFrom, size - kHashedFrom) == header.hash, "its hash");
    if ((header.flags & kFlagsToRead & ~kKnownFlags) != 0) return later();
    Checker(data, size).check();
  } catch (const Damage& damage) {
    return damaged(damage.what);
  } catch (const Later&) {
    return later();
  }
  return "";
}

// A copy of `bytes`, aligned as operator new does, which is more than an image needs. Not of const
// bytes, as relink() writes to them.
std::shared_ptr<const char> copied(std::string_view bytes) {
  const auto copy = std::make_shared<std::vector<char>>(bytes.begin(), bytes.end());
  return {copy, copy->data()};
}

// Calls `sorted` with the items of each style of `package` and the attributes of each XML element,
// which are in the order of ids: with the first of them, and how many there are.
template <typename Sorted>
void eachSorted(const Package& package, Sorted sorted) {
  for (const XmlTree& tree : package.xmlTrees) {
    for (size_t i = 0; i < tree.nodes.size(); i++) {
      const size_t begin = tree.nodes[i].firstAttribute;
      const size_t end =
          i + 1 < tree.nodes.size() ? tree.nodes[i + 1].firstAttribute : tree.attributes.size();
      sorted(tree.attributes.data() + begin, end - begin);
    }
  }
  for (const Style& style : package.styles) sorted(style.items.data(), style.items.size());
}

// Finds all first, by the image as it was opened, and writes after that, only to lists that nothing
// else is in: what it writes is an id for an id, so the image stays one that unreadable() takes.
class Relinker {
 public:
  Relinker(const Package& package, const ResourceTable& table, uint8_t id)
      : package_(package), table_(table), id_(id) {}

  std::vector<std::string> relink() {
    if (std::string why = whyNotRelinked(package_); !why.empty()) return {std::move(why)};
    const ImageHeader& header = headerOf(package_);
    if ((header.flags & kLeftAndroidAlone) != 0 && table_.package("android")) {
      problems_.emplace_back(kLeftAlone);
    }
    for (const Dependency& d : header.dependencies) find(d);
    findTexts();
    if (!problems_.empty()) return std::move(problems_);

    const size_t size = header.size;
    const char* const data = reinterpret_cast<const char*>(&header);
    std::vector<Piece> pieces;
    Checker(data, size, &pieces).check();
    if (!apart(std::move(pieces))) return {damaged(kShared)};
    // Only a file made so names what it has no Needed of.
    if (!namesAreKnown()) {
      return {"the .hrt file is damaged: it does not say what a resource that it names is"};
    }
    changeIds();
    for (const Dependency& d : header.dependencies) change(d);
    change(&package_.id, id_);

    for (const Change& c : changes_) {
      std::memcpy(const_cast<void*>(c.at), changed_.data() + c.from, c.size);
    }
    const uint64_t hash = xxh64(data + kHashedFrom, size - kHashedFrom);
    std::memcpy(const_cast<char*>(data) + offsetof(ImageHeader, hash), &hash, sizeof hash);
    return {};
  }

 private:
  // Bytes of changed_ that go to `at`.
  struct Change {
    const void* at;
    size_t from;
    size_t size;
  };

  // An <attr> with <enum>s or <flag>s, as it is now.
  struct Attr {
    std::string name;
    std::string in;  // where that is, for an error
    uint32_t formats;
    Symbols symbols;
  };

  // Not one to what is there, so as not to copy its page for nothing.
  template <typename T>
  void change(const void* at, const T& to) {
    if (std::memcmp(at, &to, sizeof to) == 0) return;
    changes_.push_back({at, changed_.size(), sizeof to});
    const char* const bytes = reinterpret_cast<const char*>(&to);
    changed_.insert(changed_.end(), bytes, bytes + sizeof to);
  }

  // The id that what had `id` as the package was compiled has now, or nullopt if the package does
  // not say what that was.
  std::optional<ResId> now(ResId id) const {
    if (id == 0) return id;
    if (packageId(id) == package_.id) return makeResId(id_, typeId(id), entryId(id));
    const auto it = ids_.find(id);
    return it == ids_.end() ? std::nullopt : std::optional<ResId>(it->second);
  }

  // Finds what is named of `d` in the package of that name.
  void find(const Dependency& d) {
    const Package* const loaded = table_.package(d.name);
    if (!loaded) {
      problems_.push_back(notLoaded(d));
      return;
    }
    if (loaded->id == d.id && headerOf(*loaded).hash == d.hash) {
      for (const Needed& n : d.needs) ids_.emplace(n.id, n.id);
      return;
    }
    const std::string in = " in the package " + d.name + " that is loaded";
    for (const Needed& n : d.needs) {
      const std::string name = d.name + ":" + toString(n.type) + "/" + n.name;
      const std::optional<ResId> id = table_.find(d.name, n.type, n.name);
      const Entry* const entry = id ? loaded->entry(*id) : nullptr;
      if (!entry) {
        problems_.push_back(name + ", which it names, is not" + in);
        continue;
      }
      ids_.emplace(n.id, *id);
      const AttrDecl* const attr = attrOf(*loaded, *entry);
      if (const uint32_t formats = attr ? attr->formats : 0; formats != n.formats) {
        problems_.push_back(name + ", which it names, takes " + taken(formats) + in +
                            ", and took " + taken(n.formats) + " in the one it was compiled with");
      } else if ((formats & (kFormatEnum | kFormatFlags)) != 0) {
        const Attr& linked =
            attrs_.emplace(n.id, Attr{name, in, formats, symbolsOf(table_, *attr)}).first->second;
        for (const NeededSymbol& s : n.symbols) find(s, linked);
      }
    }
  }

  static std::string taken(uint32_t formats) {
    return formats == 0 ? "no value" : formatsToString(formats);
  }

  // A value of flags is written as a hexadecimal number whatever each of them is.
  void find(const NeededSymbol& s, const Attr& attr) {
    const auto it = attr.symbols.find(s.name);
    const AttrDecl::Symbol* const found = it == attr.symbols.end() ? nullptr : it->second;
    const std::string name = "\"" + s.name + "\" of " + attr.name + ", which it names, is ";
    if (!found) {
      problems_.push_back(name + "not" + attr.in);
    } else if (found->value != s.value ||
               ((attr.formats & kFormatEnum) != 0 && found->format != s.format)) {
      problems_.push_back(name + written(found->value, found->format) + attr.in + ", and was " +
                          written(s.value, s.format) + " in the one it was compiled with");
    }
  }

  // Finds the texts that would be numbers now, as an <attr> that takes any text has a new <enum> or
  // <flag> of that name. The file does not say how a text was written, so one in quotes, which
  // would stay a text, is found too.
  void findTexts() {
    for (const GivenText& given : textsGiven(package_)) {
      const auto attr = attrs_.find(given.attr);
      if (attr == attrs_.end() || !isSymbol(given.text, attr->second)) continue;
      problems_.push_back("the text \"" + std::string(given.text) + "\", which it gives " +
                          attr->second.name + ", is the name of a value of that" + attr->second.in);
    }
  }

  // As TableBuilder's parseForAttr and flagsOf read one.
  static bool isSymbol(std::string_view text, const Attr& attr) {
    if ((attr.formats & kFormatEnum) != 0 && attr.symbols.count(trim(text)) > 0) return true;
    if ((attr.formats & kFormatFlags) == 0) return false;
    while (true) {
      const size_t bar = text.find('|');
      if (attr.symbols.count(trim(text.substr(0, bar))) == 0) return false;
      if (bar == std::string_view::npos) return true;
      text.remove_prefix(bar + 1);
    }
  }

  // Calls `id` with each id of a resource in the package, and `value` with each Value, but for
  // those of Dependency, and for the items of a style and the attributes of an XML element, which
  // eachSorted() calls `sorted` with.
  template <typename Id, typename OfValue, typename Sorted>
  void each(Id id, OfValue value, Sorted sorted) const {
    for (const TypeTable& type : package_.types) {
      for (const Entry& entry : type.entries) {
        id(entry.stagedId);
        for (const Candidate& c : entry.candidates) value(c.value);
      }
    }
    for (const Style& style : package_.styles) id(style.parent);
    eachSorted(package_, sorted);
    for (const Array& array : package_.arrays) {
      for (const Value& v : array.items) value(v);
    }
    for (const Plurals& plurals : package_.plurals) {
      for (const OptionalValue& v : plurals.items) {
        if (v) value(*v);
      }
    }
    for (const AttrDecl& attr : package_.attrs) {
      for (const AttrDecl::Symbol& s : attr.symbols) id(s.id);
    }
    for (const StyleableDecl& styleable : package_.styleables) {
      for (const ResId& attr : styleable.attrs) id(attr);
    }
  }

  bool namesAreKnown() const {
    bool all = true;
    const auto id = [&](const ResId& of) { all = all && now(of).has_value(); };
    const auto value = [&](const Value& v) {
      if (isRef(v)) id(v.ref());
    };
    each(id, value, [&](const auto* items, size_t count) {
      for (size_t i = 0; i < count; i++) {
        id(items[i].attr);
        value(items[i].value);
      }
    });
    return all;
  }

  void changeIds() {
    each([&](const ResId& id) { change(&id, now(id).value_or(id)); },
         [&](const Value& v) {
           if (!isRef(v)) return;
           change(reinterpret_cast<const char*>(&v) + kDataOfValue, now(v.ref()).value_or(v.ref()));
         },
         [&](const auto* items, size_t count) { changeSorted(items, count); });
  }

  // Of what is in the order of its attrs, with those of none, 0, last: those that come to be alike
  // stay in the order they were in. By the bytes, as those between the fields are 0 and stay so.
  template <typename T>
  void changeSorted(const T* items, size_t count) {
    using Bytes = std::array<char, sizeof(T)>;
    std::vector<std::pair<ResId, Bytes>> to(count);
    for (size_t i = 0; i < count; i++) {
      auto& [attr, bytes] = to[i];
      attr = now(items[i].attr).value_or(items[i].attr);
      std::memcpy(bytes.data(), static_cast<const void*>(items + i), sizeof(T));
      std::memcpy(bytes.data() + offsetof(T, attr), &attr, sizeof attr);
      if (!isRef(items[i].value)) continue;
      const ResId ref = now(items[i].value.ref()).value_or(items[i].value.ref());
      std::memcpy(bytes.data() + offsetof(T, value) + kDataOfValue, &ref, sizeof ref);
    }
    const auto before = [](const auto& a, const auto& b) {
      return a.first != 0 && (b.first == 0 || a.first < b.first);
    };
    if (!std::is_sorted(to.begin(), to.end(), before)) {
      std::stable_sort(to.begin(), to.end(), before);
    }
    for (size_t i = 0; i < count; i++) change(items + i, to[i].second);
  }

  // What `d` says of the package as it was, to what it is.
  void change(const Dependency& d) {
    const Package& loaded = *table_.package(d.name);
    for (const Needed& n : d.needs) {
      const ResId id = now(n.id).value_or(n.id);
      change(&n.id, id);
      const Entry* const entry = loaded.entry(id);
      if (!entry) continue;
      change(&n.isPublic, entry->isPublic);
      const auto attr = attrs_.find(n.id);
      if (attr == attrs_.end()) continue;  // the package is the one it was
      for (const NeededSymbol& s : n.symbols) {
        const auto found = attr->second.symbols.find(s.name);
        if (found != attr->second.symbols.end()) change(&s.format, found->second->format);
      }
    }
    change(&d.hash, headerOf(loaded).hash);
    change(&d.id, loaded.id);
  }

  const Package& package_;
  const ResourceTable& table_;
  uint8_t id_;
  // Of the other packages, by the ids they had.
  std::unordered_map<ResId, ResId> ids_;
  std::unordered_map<ResId, Attr> attrs_;  // of those that are not the ones they were
  std::vector<std::string> problems_;
  std::vector<Change> changes_;
  std::vector<char> changed_;
};

}  // namespace

std::shared_ptr<const Package> pack(const PackageData& package, const ResourceTable& deps) {
  try {
    return Packer(package, deps).pack();
  } catch (const TooLarge&) {
    return nullptr;
  }
}

std::shared_ptr<const Package> openImage(std::shared_ptr<const void> owner, const char* data,
                                         size_t size, std::string* why) {
  *why = unreadable(data, size);
  if (!why->empty()) return nullptr;
  const auto* const header = static_cast<const ImageHeader*>(static_cast<const void*>(data));
  return {std::move(owner), &header->package};
}

std::shared_ptr<const Package> openHrt(const std::filesystem::path& path, bool mayChange,
                                       std::string* why) {
  std::shared_ptr<const MappedFile> file = MappedFile::open(path, mayChange);
  if (!file) {
    *why = "cannot read the file";
    return nullptr;
  }
  const char* const data = file->data();
  const size_t size = file->size();
  return openImage(std::move(file), data, size, why);
}

std::shared_ptr<const Package> openHrt(std::shared_ptr<const void> data, size_t size,
                                       std::string* why) {
  // No file is so large (MappedFile), nor copied below to find out.
  if (size > kMaxSize) {
    *why = damaged("its size");
    return nullptr;
  }
  if (!data) size = 0;
  if (reinterpret_cast<uintptr_t>(data.get()) % alignof(ImageHeader) != 0) {
    // What was given goes here.
    data = copied({static_cast<const char*>(data.get()), size});
  }
  const char* const at = static_cast<const char*>(data.get());
  return openImage(std::move(data), at, size, why);
}

std::string unmetDependency(const Package& package, const ResourceTable& table) {
  const ImageHeader& header = headerOf(package);
  for (const Dependency& needed : header.dependencies) {
    const Package* const loaded = table.package(needed.name);
    if (!loaded) return notLoaded(needed);
    if (loaded->id != needed.id || headerOf(*loaded).hash != needed.hash) {
      return "it was compiled with another package " + needed.name +
             " than the one that is loaded: compile it again with that";
    }
  }
  return (header.flags & kLeftAndroidAlone) != 0 && table.package("android") ? kLeftAlone : "";
}

bool dependsOn(const Package& package, std::string_view name) {
  const List<Dependency>& all = headerOf(package).dependencies;
  return std::any_of(all.begin(), all.end(), [&](const Dependency& d) { return d.name == name; });
}

std::shared_ptr<const Package> copyOf(const Package& package) {
  const std::shared_ptr<const char> image = copied(toHrt(package));
  const void* const at = image.get() + offsetof(ImageHeader, package);
  return {image, static_cast<const Package*>(at)};
}

std::string whyNotRelinked(const Package& package) {
  if ((headerOf(package).flags & kFlagsToRelink & ~kKnownFlags) == 0) return "";
  return std::string("a .hrt file of a later hydroid-res, which has what hydroid-res ") +
         version() +
         " cannot link again: compile it again with the packages that are loaded, or load it "
         "with a later hydroid-res";
}

std::vector<GivenText> textsGiven(const Package& package) {
  std::unordered_set<ResId> attrs;
  for (const Dependency& d : headerOf(package).dependencies) {
    for (const Needed& n : d.needs) {
      if ((n.formats & (kFormatEnum | kFormatFlags)) != 0) attrs.insert(n.id);
    }
  }
  std::vector<GivenText> out;
  std::set<std::pair<ResId, uint32_t>> seen;
  eachSorted(package, [&](const auto* items, size_t count) {
    for (size_t i = 0; i < count; i++) {
      const Value& v = items[i].value;
      if (v.kind() != ValueKind::String || attrs.count(items[i].attr) == 0) continue;
      if (!seen.emplace(items[i].attr, v.index()).second) continue;
      out.push_back({items[i].attr, package.strings[v.index()].view()});
    }
  });
  return out;
}

std::vector<std::string> relink(const Package& package, const ResourceTable& table, uint8_t id) {
  return Relinker(package, table, id).relink();
}

}  // namespace hydroid::res::detail
