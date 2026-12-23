#include "core/PackageImage.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/Hash.h"
#include "core/MappedFile.h"
#include "hydroid/res/Version.h"

namespace hydroid::res {

std::ostream& operator<<(std::ostream& os, const Text& text) { return os << text.view(); }

std::string_view toHrt(const Package& package) {
  const detail::ImageHeader& header = detail::headerOf(package);
  return {reinterpret_cast<const char*>(&header), header.size};
}

namespace detail {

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

bool isRef(const Value& v) {
  return v.kind() == ValueKind::Reference || v.kind() == ValueKind::AttrRef;
}

// The ids of the packages that `package` names something of.
std::set<uint8_t> packagesNamed(const PackageData& package) {
  std::set<uint8_t> out;
  const auto id = [&](ResId of) { out.insert(packageId(of)); };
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
  out.erase(package.id);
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
    configsAt_ = list<Config>(offsetof(ImageHeader, configs), all.size());
    for (size_t i = 0; i < all.size(); i++) {
      std::memcpy(bytes_.data() + configsAt_ + i * sizeof(Config), all[i].data(), sizeof(Config));
    }
  }

  void dependencies() {
    std::vector<const Package*> named;
    for (const uint8_t id : packagesNamed(from_)) {
      if (const Package* package = deps_.package(id)) named.push_back(package);
    }
    list<Dependency>(offsetof(ImageHeader, dependencies), named,
                     [&](size_t at, const Package* package) {
                       as<Dependency>(at).hash = headerOf(*package).hash;
                       as<Dependency>(at).id = package->id;
                       text(at + offsetof(Dependency, name), package->name);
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
                      const size_t place = configsAt_ + configOf_[candidate_++] * sizeof(Config);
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
  Checker(const char* data, size_t size) : data_(data), size_(size), left_(size) {}

  // Throws Damage.
  void check() {
    const auto& header = *static_cast<const ImageHeader*>(static_cast<const void*>(data_));
    package_ = &header.package;
    take(sizeof header);
    require((header.flags & ~kLeftAndroidAlone) == 0, "a flag");
    for (const Config& c : list(header.configs)) config(c);
    configs_ = &header.configs;
    for (const Dependency& d : list(header.dependencies)) text(d.name);
    package(*package_);
  }

 private:
  // Every byte is of one string or list alone, so that what there is to check is no more than the
  // file: one made to have many of them share a long one would take very long.
  void take(size_t size) {
    require(size <= left_, "a string or a list that is of another too");
    left_ -= size;
  }

  // Whether `size` bytes from `offset` past `from` are in the image, aligned to `align`.
  void inside(const void* from, int32_t offset, size_t size, size_t align) const {
    const ptrdiff_t at = static_cast<const char*>(from) - data_ + offset;
    require(at >= 0 && static_cast<size_t>(at) <= size_ && size <= size_ - static_cast<size_t>(at),
            "a string or a list past the end");
    require(static_cast<size_t>(at) % align == 0, "a list that is not aligned");
  }

  template <typename T>
  const List<T>& list(const List<T>& l) {
    require(l.size() <= size_ / sizeof(T), "a list past the end");
    inside(&l, PackedAccess::offset(l), l.size() * sizeof(T), alignof(T));
    take(l.size() * sizeof(T));
    return l;
  }

  void text(const Text& t) {
    require(t.size() < size_, "a string past the end");
    inside(&t, PackedAccess::offset(t), t.size() + 1, 1);
    take(t.size() + 1);
    require(t.data()[t.size()] == '\0', "a string with no end");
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
    const ptrdiff_t at = reinterpret_cast<const char*>(&c) + PackedAccess::offset(c) -
                         reinterpret_cast<const char*>(configs_->data());
    constexpr auto kSize = static_cast<ptrdiff_t>(sizeof(Config));
    require(at >= 0 && at % kSize == 0 && static_cast<size_t>(at / kSize) < configs_->size(),
            "the configuration of a value");
  }

  void string(uint32_t index) const {
    require(index < package_->strings.size(), "the place of a string");
  }

  // One that is of an item: anything but what has items itself.
  void item(const Value& v) const {
    bool sound = true;
    switch (v.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty:
      case ValueKind::Id:
      case ValueKind::Dimension:
      case ValueKind::Fraction:
      case ValueKind::Float: break;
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
  const Package* package_ = nullptr;
  const List<Config>* configs_ = nullptr;
  std::vector<uint32_t> open_;  // the elements a node is in
};

}  // namespace

std::shared_ptr<const Package> pack(const PackageData& package, const ResourceTable& deps) {
  try {
    return Packer(package, deps).pack();
  } catch (const TooLarge&) {
    return nullptr;
  }
}

std::shared_ptr<const Package> openHrt(const std::filesystem::path& path, std::string* why) {
  const std::shared_ptr<const MappedFile> file = MappedFile::open(path);
  if (!file) {
    *why = "cannot read the file";
    return nullptr;
  }
  const char* const data = file->data();
  // The start of the header, which is the same in every version.
  constexpr size_t kStart = offsetof(ImageHeader, hash);
  if (file->size() < kStart || std::memcmp(data, kHrtMagic, sizeof kHrtMagic) != 0) {
    *why = "not a .hrt file";
    return nullptr;
  }
  const auto& header = *static_cast<const ImageHeader*>(static_cast<const void*>(data));
  if (header.version != kHrtVersion) {
    *why = "a .hrt file of the format " + std::to_string(header.version) + ", where hydroid-res " +
           version() + " reads the format " + std::to_string(kHrtVersion) +
           ": compile it again with the hydroid-rc of this version";
    return nullptr;
  }
  try {
    require(file->size() == header.size && header.size >= sizeof(ImageHeader), "its size");
    require(xxh64(data + kHashedFrom, file->size() - kHashedFrom) == header.hash, "its hash");
    Checker(data, file->size()).check();
  } catch (const Damage& damage) {
    *why = std::string("the .hrt file is damaged: ") + damage.what + " is wrong";
    return nullptr;
  }
  return {file, &header.package};
}

std::string unmetDependency(const Package& package, const ResourceTable& table) {
  const ImageHeader& header = headerOf(package);
  for (const Dependency& needed : header.dependencies) {
    const std::string name(needed.name);
    const Package* const loaded = table.package(needed.name);
    if (!loaded) {
      return "it was compiled with the package " + name + ", which must be loaded before it";
    }
    if (loaded->id != needed.id || headerOf(*loaded).hash != needed.hash) {
      return "it was compiled with another package " + name +
             " than the one that is loaded: compile it again with that";
    }
  }
  if ((header.flags & kLeftAndroidAlone) != 0 && table.package("android")) {
    return "it was compiled without the package android, which is loaded, and its XML files name "
           "something in that: compile it again with it";
  }
  return "";
}

}  // namespace detail
}  // namespace hydroid::res
