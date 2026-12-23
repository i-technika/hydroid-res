#include "hydroid/res/ColorStateList.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string_view>
#include <utility>

#include "core/Cam16.h"

namespace hydroid::res {
namespace {

// Of the package android, for good (framework/res/values/public-final.xml).
constexpr ResId kColor = 0x010101a5;
constexpr ResId kAlpha = 0x0101031f;
constexpr ResId kLStar = 0x01010647;

constexpr uint32_t kMagenta = 0xffff00ffu;

// Java's (int) of a float.
int32_t toJavaInt(float x) {
  if (std::isnan(x)) return 0;
  if (x <= -2147483648.0f) return std::numeric_limits<int32_t>::min();
  if (x >= 2147483648.0f) return std::numeric_limits<int32_t>::max();
  return static_cast<int32_t>(x);
}

// ColorStateList.modulateColor.
uint32_t modulate(uint32_t color, float alphaMod, float lStar) {
  const bool validLStar = lStar >= 0.0f && lStar <= 100.0f;
  if (alphaMod == 1.0f && !validLStar) return color;
  const float baseAlpha = static_cast<float>(color >> 24);
  const auto alpha =
      static_cast<uint32_t>(std::clamp(toJavaInt(baseAlpha * alphaMod + 0.5f), 0, 255));
  if (validLStar) color = detail::withLStar(color, lStar);
  return (color & 0xffffff) | alpha << 24;
}

// StateSet.stateSetMatches.
bool matches(const std::vector<int32_t>& spec, const std::vector<ResId>& states) {
  const auto end = std::find(states.begin(), states.end(), 0u);
  for (const int32_t state : spec) {
    if (state == 0) return true;
    const bool wanted = state > 0;
    const uint32_t id = wanted ? static_cast<uint32_t>(state) : 0u - static_cast<uint32_t>(state);
    if ((std::find(states.begin(), end, id) != end) != wanted) return false;
  }
  return true;
}

// Whether XmlBlock's getAttributeBooleanValue has `value` as true, where it is false by default.
bool isTrue(const Value& value) {
  switch (value.kind()) {
    case ValueKind::Bool: return value.boolValue();
    case ValueKind::Int: return value.intValue() != 0;
    case ValueKind::Color: return value.argb() != 0;
    default: return false;
  }
}

// Reads the colors of a theme, or of none, each file once.
class Reader {
 public:
  Reader(const Theme& theme, bool themed) : theme_(theme), themed_(themed) {}

  // ResourcesImpl.loadColorStateList, of a value of a resource or an attribute.
  std::optional<ColorStateList> list(const ResolvedValue& value) {
    if (value.value.kind() == ValueKind::Color) return ColorStateList::of(value.value.argb());
    if (value.value.kind() != ValueKind::File || value.package == nullptr) return std::nullopt;
    const FileRef& file = value.package->files[value.value.index()];
    constexpr std::string_view kXml = ".xml";
    const std::string_view path = file.path;
    if (path.size() < kXml.size() || path.substr(path.size() - kXml.size()) != kXml) {
      return std::nullopt;
    }
    // One that is being read has no list yet, and so no list has it in it.
    const auto [found, isNew] = files_.try_emplace(&file);
    if (!isNew) return found->second;
    std::optional<ColorStateList> read = list(xmlRoot(*value.package, value.value), value.id);
    return files_[&file] = std::move(read);
  }

  // The color of `value`, as Resources.getColor and TypedArray.getColor have it.
  std::optional<uint32_t> color(const ResolvedValue& value) {
    switch (value.value.kind()) {
      case ValueKind::Color: return value.value.argb();
      case ValueKind::Int: return static_cast<uint32_t>(value.value.intValue());
      case ValueKind::Bool: return value.value.boolValue() ? 0xffffffffu : 0;
      case ValueKind::Id: return 0;
      default: break;
    }
    const std::optional<ColorStateList> colors = list(value);
    return colors ? std::make_optional(colors->defaultColor()) : std::nullopt;
  }

  // ColorStateList.inflate.
  std::optional<ColorStateList> list(const XmlNode& selector, ResId source) {
    if (!selector || selector.name() != "selector") return std::nullopt;
    std::vector<ColorStateList::Item> items;
    for (XmlNode node = selector.firstElement(); node; node = node.nextElement()) {
      if (node.name() != "item") continue;
      AttributeSet set = attributeSet(node, source);
      // Resources.obtainAttributes looks at no style="".
      if (!themed_) set.style = Value();
      static const std::vector<ResId> kAttrs = {kColor, kAlpha, kLStar};
      const TypedArray values = obtainStyledAttributes(theme_, &set, kAttrs);
      // One the theme has no value of is as one that is not there (TypedArray.extractThemeAttrs).
      const auto isSet = [&](size_t i) {
        return values.hasValue(i) && values[i].value.value.kind() != ValueKind::AttrRef;
      };
      const std::optional<uint32_t> base = isSet(0) ? color(values[0].value) : kMagenta;
      const std::optional<float> alpha = isSet(1) ? values.getFloat(1) : 1.0f;
      const std::optional<float> lStar = isSet(2) ? values.getFloat(2) : -1.0f;
      if (!base || !alpha || !lStar) return std::nullopt;
      ColorStateList::Item item;
      item.color = modulate(*base, *alpha, *lStar);
      const size_t count = node.attributeCount();
      for (size_t i = 0; i < count; i++) {
        const XmlAttribute a = node.attribute(i);
        if (a.attr == kColor || a.attr == kAlpha || a.attr == kLStar) continue;
        item.states.push_back(static_cast<int32_t>(isTrue(a.value) ? a.attr : 0u - a.attr));
      }
      items.push_back(std::move(item));
    }
    return ColorStateList(std::move(items));
  }

 private:
  const Theme& theme_;
  bool themed_;
  std::map<const FileRef*, std::optional<ColorStateList>> files_;
};

void setGeneration(const Theme& theme, uint32_t* generation) {
  if (generation != nullptr) *generation = theme.resources().generation();
}

std::optional<ColorStateList> listOf(const Theme& theme, bool themed, ResId id,
                                     uint32_t* generation) {
  setGeneration(theme, generation);
  const std::optional<ResolvedValue> value = theme.resources().getValue(id);
  return value ? Reader(theme, themed).list(*value) : std::nullopt;
}

std::optional<uint32_t> colorOf(const Theme& theme, bool themed, ResId id, uint32_t* generation) {
  setGeneration(theme, generation);
  const std::optional<ResolvedValue> value = theme.resources().getValue(id);
  return value ? Reader(theme, themed).color(*value) : std::nullopt;
}

}  // namespace

ColorStateList ColorStateList::of(uint32_t color) {
  std::vector<Item> items(1);
  items.front().color = color;
  return ColorStateList(std::move(items));
}

// onColorsChanged.
ColorStateList::ColorStateList(std::vector<Item> items) : items_(std::move(items)) {
  if (items_.empty()) return;
  const auto last = std::find_if(items_.rbegin(), items_.rend(),
                                 [](const Item& item) { return item.states.empty(); });
  defaultColor_ = (last != items_.rend() ? *last : items_.front()).color;
}

uint32_t ColorStateList::colorForState(const std::vector<ResId>& states, uint32_t fallback) const {
  for (const Item& item : items_) {
    if (matches(item.states, states)) return item.color;
  }
  return fallback;
}

bool ColorStateList::isOpaque() const {
  return std::all_of(items_.begin(), items_.end(),
                     [](const Item& item) { return item.color >> 24 == 0xff; });
}

std::optional<ColorStateList> getColorStateList(const Theme& theme, ResId id,
                                                uint32_t* generation) {
  return listOf(theme, /*themed=*/true, id, generation);
}

std::optional<ColorStateList> getColorStateList(const Resources& resources, ResId id,
                                                uint32_t* generation) {
  return listOf(Theme(resources), /*themed=*/false, id, generation);
}

std::optional<ColorStateList> getColorStateList(const Theme& theme, const XmlNode& selector,
                                                uint32_t* generation) {
  setGeneration(theme, generation);
  return Reader(theme, /*themed=*/true).list(selector, 0);
}

std::optional<uint32_t> getColor(const Theme& theme, ResId id, uint32_t* generation) {
  return colorOf(theme, /*themed=*/true, id, generation);
}

std::optional<uint32_t> getColor(const Resources& resources, ResId id, uint32_t* generation) {
  return colorOf(Theme(resources), /*themed=*/false, id, generation);
}

std::optional<uint32_t> TypedArray::getColor(size_t index, const Theme& theme) const {
  if (!hasValue(index)) return std::nullopt;
  return Reader(theme, /*themed=*/true).color(items_[index].value);
}

std::optional<ColorStateList> TypedArray::getColorStateList(size_t index,
                                                            const Theme& theme) const {
  if (!hasValue(index)) return std::nullopt;
  return Reader(theme, /*themed=*/true).list(items_[index].value);
}

}  // namespace hydroid::res
