#include "hydroid/res/Theme.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <utility>

#include "core/ResourcesLock.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res {

struct Theme::Impl {
  explicit Impl(const Resources& of) : resources(&of) {}

  // Adds the items of `bag` as AssetManager2's Theme::ApplyStyle does. Nothing is changed if it
  // throws.
  void add(const StyleBag& bag, bool force) {
    std::vector<StyleBag::Item> kept = items;
    std::vector<StyleBag::Item> added;
    for (const StyleBag::Item& item : bag.items) {
      const auto it =
          std::lower_bound(kept.begin(), kept.end(), item.attr,
                           [](const StyleBag::Item& i, ResId attr) { return i.attr < attr; });
      if (it == kept.end() || it->attr != item.attr) {
        added.push_back(item);
      } else if (force) {
        *it = item;
      }
    }
    std::vector<StyleBag::Item> merged;
    merged.reserve(kept.size() + added.size());
    std::merge(kept.begin(), kept.end(), added.begin(), added.end(), std::back_inserter(merged),
               [](const StyleBag::Item& a, const StyleBag::Item& b) { return a.attr < b.attr; });
    items.swap(merged);
  }

  // Makes the items again of the styles, if they are not of what `lock` holds, at its generation.
  // The old ones are not looked at: the table they point into may be gone.
  void sync(const ResourcesLock& lock) {
    if (serial == lock.serial() && generation == lock.generation()) return;
    generation.reset();
    items.clear();
    for (const Applied& style : styles) {
      const StyleBag* bag = lock.bag(style.id);
      if (bag != nullptr && bag->isStyle) add(*bag, style.force);
    }
    serial = lock.serial();
    generation = lock.generation();
  }

  // AssetManager2's Theme::GetAttribute: the item that has the value of `attr`, or nullptr.
  const StyleBag::Item* find(ResId attr) const {
    constexpr int kMaxIterations = 20;
    for (int i = 0; i <= kMaxIterations; i++) {
      const auto it =
          std::lower_bound(items.begin(), items.end(), attr,
                           [](const StyleBag::Item& item, ResId id) { return item.attr < id; });
      if (it == items.end() || it->attr != attr) return nullptr;
      if (it->value.kind() != ValueKind::AttrRef) return &*it;
      attr = it->value.ref();
    }
    return nullptr;
  }

  // What `value`, of `package`, is without a theme: with its references followed, if it is one. One
  // that leads nowhere is still of `package`, as ResolveReference leaves it its cookie.
  static ResourcesLock::Followed follow(const ResourcesLock& lock, const Value& value,
                                        const Package* package) {
    if (value.kind() != ValueKind::Reference) return {{value, package, 0, nullptr}, false};
    ResourcesLock::Followed out = lock.follow(value);
    if (out.broken && out.value.package == nullptr) out.value.package = package;
    return out;
  }

  // Theme::ResolveAttributeReference.
  ResolvedValue resolve(const ResourcesLock& lock, const Value& value,
                        const Package* package) const {
    if (value.kind() != ValueKind::AttrRef) return follow(lock, value, package).value;
    if (const StyleBag::Item* item = find(value.ref())) {
      const ResourcesLock::Followed followed = follow(lock, item->value, item->package);
      if (!followed.broken) return followed.value;
    }
    return {value, package, 0, nullptr};
  }

  // AssetManager2::ResolveBag, of the value the theme gives `attr`.
  const StyleBag* bag(const ResourcesLock& lock, ResId attr) const {
    const StyleBag::Item* item = find(attr);
    if (item == nullptr || item->value.kind() != ValueKind::Reference) return nullptr;
    return lock.bag(item->value.ref());
  }

  // Theme.ThemeKey: every style applied, there or not, each once for each `force`, in the order
  // they were last applied in.
  struct Applied {
    ResId id;
    bool force;
  };

  const Resources* resources;
  std::vector<Applied> styles;
  // Made of `styles` for `serial` and `generation`, by const members too: guarded by a
  // ResourcesLock of `resources`, as all else here is.
  std::vector<StyleBag::Item> items;  // in the order of their attributes
  uint64_t serial = 0;
  std::optional<uint32_t> generation;
};

struct ThemeAccess {
  static Theme::Impl& impl(const Theme& theme) { return *theme.impl_; }
};

Theme::Theme(const Resources& resources) : impl_(std::make_unique<Impl>(resources)) {}
Theme::~Theme() = default;
Theme::Theme(Theme&& other) noexcept = default;
Theme& Theme::operator=(Theme&& other) noexcept = default;

Theme::Theme(const Theme& other) {
  const ResourcesLock lock(*other.impl_->resources);
  impl_ = std::make_unique<Impl>(*other.impl_);
}

Theme& Theme::operator=(const Theme& other) {
  if (this != &other) *this = Theme(other);
  return *this;
}

bool Theme::applyStyle(ResId style, bool force) {
  const ResourcesLock lock(*impl_->resources);
  impl_->sync(lock);
  const StyleBag* bag = lock.bag(style);
  const bool applies = bag != nullptr && bag->isStyle;
  // ThemeKey.append: one applied before, with the same `force`, is moved to the end.
  std::vector<Impl::Applied>& styles = impl_->styles;
  const auto before = std::find_if(styles.begin(), styles.end(), [&](const Impl::Applied& a) {
    return a.id == style && a.force == force;
  });
  if (before != styles.end()) {
    std::rotate(before, before + 1, styles.end());
  } else {
    styles.push_back({style, force});
  }
  if (!applies) return false;
  // The next look makes the items of all the styles, if this one's could not be added.
  impl_->generation.reset();
  impl_->add(*bag, force);
  impl_->generation = lock.generation();
  return true;
}

void Theme::clear() {
  const ResourcesLock lock(*impl_->resources);
  impl_->styles.clear();
  impl_->items.clear();
}

const Resources& Theme::resources() const { return *impl_->resources; }

std::optional<ResolvedValue> Theme::attr(ResId attr, References references,
                                         uint32_t* generation) const {
  const ResourcesLock lock(*impl_->resources);
  impl_->sync(lock);
  if (generation != nullptr) *generation = lock.generation();
  const StyleBag::Item* item = impl_->find(attr);
  if (item == nullptr) return std::nullopt;
  if (references == References::Keep) return ResolvedValue{item->value, item->package, 0, nullptr};
  const ResourcesLock::Followed followed = Impl::follow(lock, item->value, item->package);
  return followed.broken ? std::nullopt : std::make_optional(followed.value);
}

TypedArray obtainStyledAttributes(const Theme& theme, const AttributeSet* set,
                                  const std::vector<ResId>& attrs, ResId defStyleAttr,
                                  ResId defStyleRes, uint32_t* generation) {
  Theme::Impl& impl = ThemeAccess::impl(theme);
  const ResourcesLock lock(*impl.resources);
  impl.sync(lock);
  if (generation != nullptr) *generation = lock.generation();

  const StyleBag* defStyle = defStyleAttr != 0 ? impl.bag(lock, defStyleAttr) : nullptr;
  if (defStyle == nullptr && defStyleRes != 0) defStyle = lock.bag(defStyleRes);
  const StyleBag* setStyle = nullptr;
  if (set != nullptr) {
    if (set->style.kind() == ValueKind::AttrRef) setStyle = impl.bag(lock, set->style.ref());
    if (set->style.kind() == ValueKind::Reference) setStyle = lock.bag(set->style.ref());
  }

  TypedArray out;
  out.items_.reserve(attrs.size());
  for (const ResId attr : attrs) {
    TypedArray::Item item;
    const Attribute* written = nullptr;
    if (set != nullptr) {
      const auto it = std::find_if(set->attributes.begin(), set->attributes.end(),
                                   [&](const Attribute& a) { return a.attr == attr; });
      if (it != set->attributes.end()) written = &*it;
    }
    const StyleBag::Item* styled = nullptr;
    if (written == nullptr && setStyle != nullptr) styled = setStyle->find(attr);
    if (written == nullptr && styled == nullptr && defStyle != nullptr) {
      styled = defStyle->find(attr);
    }
    if (written != nullptr) {
      item.source = set->source;
      if (written->value.kind() == ValueKind::String) {
        item.value.value = Value::string(static_cast<uint32_t>(out.strings_.size()));
        out.strings_.push_back(written->text);
      } else {
        item.value = impl.resolve(lock, written->value, nullptr);
      }
    } else if (styled != nullptr) {
      item.source = styled->style;
      item.value = impl.resolve(lock, styled->value, styled->package);
    } else if (const StyleBag::Item* own = impl.find(attr)) {
      item.value = Theme::Impl::follow(lock, own->value, own->package).value;
    }
    if (item.value.value.kind() != ValueKind::Null) out.indices_.push_back(out.items_.size());
    out.items_.push_back(item);
  }
  return out;
}

std::optional<TypedArray> obtainTypedArray(const Resources& resources, ResId id,
                                           uint32_t* generation) {
  const ResourcesLock lock(resources);
  if (generation != nullptr) *generation = lock.generation();
  const std::optional<ResolvedValue> found = lock.get(id);
  if (!found || found->candidate->value.kind() != ValueKind::Array) return std::nullopt;
  const Package* package = found->package;
  const Array& array = package->arrays[found->candidate->value.index()];

  // AssetManager.getResourceArray. It sets mIndices[0], how many places have a value, to 0, so
  // `indices_` has none.
  TypedArray out;
  out.items_.reserve(array.items.size());
  for (const Value& value : array.items) {
    TypedArray::Item item;
    if (value.kind() == ValueKind::Reference) {
      const ResourcesLock::Followed followed = lock.follow(value);
      if (followed.broken) return std::nullopt;
      item.value = followed.value;
    } else {
      item.value = ResolvedValue{value, package, 0, nullptr};
    }
    out.items_.push_back(item);
  }
  return out;
}

namespace {

// The data of a value of a type Android has among its ints (TYPE_FIRST_INT to TYPE_LAST_INT).
std::optional<uint32_t> intData(const Value& value) {
  switch (value.kind()) {
    case ValueKind::Id: return 0;
    case ValueKind::Color: return value.argb();
    case ValueKind::Int: return static_cast<uint32_t>(value.intValue());
    case ValueKind::Bool: return value.boolValue() ? 0xffffffffu : 0;
    default: return std::nullopt;
  }
}

// Integer.parseInt.
std::optional<int32_t> parseJavaInt(std::string_view s, uint32_t base) {
  const bool negative = !s.empty() && s[0] == '-';
  if (negative || (!s.empty() && s[0] == '+')) s.remove_prefix(1);
  if (s.empty()) return std::nullopt;
  const int64_t limit = negative ? int64_t{1} << 31 : std::numeric_limits<int32_t>::max();
  int64_t out = 0;
  for (const char c : s) {
    uint32_t digit = base;
    if (c >= '0' && c <= '9') digit = static_cast<uint32_t>(c - '0');
    if (c >= 'a' && c <= 'f') digit = static_cast<uint32_t>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') digit = static_cast<uint32_t>(c - 'A') + 10;
    if (digit >= base) return std::nullopt;
    out = out * base + digit;
    if (out > limit) return std::nullopt;
  }
  return static_cast<int32_t>(negative ? -out : out);
}

// XmlUtils.convertValueToInt, which reads what Integer.decode does.
std::optional<int32_t> textToInt(std::string_view s) {
  const bool negative = !s.empty() && s[0] == '-';
  if (negative) s.remove_prefix(1);
  if (s.empty()) return std::nullopt;
  if (s == "0") return 0;
  uint32_t base = 10;
  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    s.remove_prefix(2);
  } else if (s[0] == '0') {
    base = 8;
    s.remove_prefix(1);
  } else if (s[0] == '#') {
    base = 16;
    s.remove_prefix(1);
  }
  const std::optional<int32_t> value = parseJavaInt(s, base);
  if (!value || !negative) return value;
  return static_cast<int32_t>(0u - static_cast<uint32_t>(*value));  // "--2147483648" wraps
}

// Float.parseFloat, but for the texts parseFloatValue does not take (ValueParser.h). Java takes a
// hex number too, but only with an exponent: "0x1p4" is 16, and "0x10" none.
std::optional<float> textToFloat(std::string_view s) {
  while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
  while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
  if (s.empty()) return std::nullopt;
  if (s.back() == 'f' || s.back() == 'F' || s.back() == 'd' || s.back() == 'D') s.remove_suffix(1);
  if (s.empty() || (s.back() != '.' && (s.back() < '0' || s.back() > '9'))) return std::nullopt;
  if (s.find_first_of("xX") != s.npos && s.find_first_of("pP") == s.npos) return std::nullopt;
  const std::optional<Value> value = parseFloatValue(s);
  if (!value || value->kind() != ValueKind::Float) return std::nullopt;
  return value->floatValue();
}

}  // namespace

bool TypedArray::hasValue(size_t index) const {
  return hasValueOrEmpty(index) && items_[index].value.value.kind() != ValueKind::Empty;
}

bool TypedArray::hasValueOrEmpty(size_t index) const {
  return items_[index].value.value.kind() != ValueKind::Null;
}

std::optional<std::string_view> TypedArray::getString(size_t index) const {
  const Value& value = items_[index].value.value;
  const Package* package = items_[index].value.package;
  std::string_view text;
  if (value.kind() == ValueKind::String) {
    text = package != nullptr ? package->strings[value.index()].view()
                              : std::string_view(strings_[value.index()]);
  } else if (package != nullptr && value.kind() == ValueKind::StyledString) {
    text = package->styledStrings[value.index()].text;
  } else if (package != nullptr && value.kind() == ValueKind::File) {
    text = package->files[value.index()].path;
  } else {
    return std::nullopt;
  }
  // StringBlock makes its String of a C string (NewStringUTF), which ends at the first NUL.
  return text.substr(0, text.find('\0'));
}

std::optional<bool> TypedArray::getBoolean(size_t index) const {
  if (!hasValue(index)) return std::nullopt;
  const Value& value = items_[index].value.value;
  if (const std::optional<uint32_t> data = intData(value)) return *data != 0;
  const std::optional<std::string_view> text = getString(index);
  if (text && text->empty()) return std::nullopt;
  // A text with spans is no String to Java, and so equal to none.
  return value.kind() == ValueKind::String && (*text == "1" || *text == "true" || *text == "TRUE");
}

std::optional<int32_t> TypedArray::getInt(size_t index) const {
  if (const std::optional<int32_t> value = getInteger(index)) return value;
  const std::optional<std::string_view> text = getString(index);
  return text ? textToInt(*text) : std::nullopt;
}

std::optional<int32_t> TypedArray::getInteger(size_t index) const {
  const std::optional<uint32_t> data = intData(items_[index].value.value);
  return data ? std::make_optional(static_cast<int32_t>(*data)) : std::nullopt;
}

std::optional<float> TypedArray::getFloat(size_t index) const {
  const Value& value = items_[index].value.value;
  if (value.kind() == ValueKind::Float) return value.floatValue();
  if (const std::optional<int32_t> integer = getInteger(index)) return static_cast<float>(*integer);
  const std::optional<std::string_view> text = getString(index);
  return text ? textToFloat(*text) : std::nullopt;
}

std::optional<uint32_t> TypedArray::getColor(size_t index) const {
  return intData(items_[index].value.value);
}

std::optional<float> TypedArray::getDimension(size_t index, const DisplayMetrics& metrics) const {
  const Value& value = items_[index].value.value;
  if (value.kind() != ValueKind::Dimension) return std::nullopt;
  return complexToDimension(value.complexData(), metrics);
}

std::optional<int32_t> TypedArray::getDimensionPixelOffset(size_t index,
                                                           const DisplayMetrics& metrics) const {
  const Value& value = items_[index].value.value;
  if (value.kind() != ValueKind::Dimension) return std::nullopt;
  return complexToDimensionPixelOffset(value.complexData(), metrics);
}

std::optional<int32_t> TypedArray::getDimensionPixelSize(size_t index,
                                                         const DisplayMetrics& metrics) const {
  const Value& value = items_[index].value.value;
  if (value.kind() != ValueKind::Dimension) return std::nullopt;
  return complexToDimensionPixelSize(value.complexData(), metrics);
}

std::optional<int32_t> TypedArray::getLayoutDimension(size_t index,
                                                      const DisplayMetrics& metrics) const {
  if (const std::optional<int32_t> value = getInteger(index)) return value;
  return getDimensionPixelSize(index, metrics);
}

std::optional<float> TypedArray::getFraction(size_t index, float base, float parentBase) const {
  const Value& value = items_[index].value.value;
  if (value.kind() != ValueKind::Fraction) return std::nullopt;
  return complexToFraction(value.complexData(), base, parentBase);
}

std::optional<ResId> TypedArray::getResourceId(size_t index) const {
  const ResId id = items_[index].value.id;
  return hasValue(index) && id != 0 ? std::make_optional(id) : std::nullopt;
}

}  // namespace hydroid::res
