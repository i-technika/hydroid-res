#include "hydroid/res/FontFamily.h"

#include <string_view>
#include <utility>

#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

// Of the package android, for good (framework/res/values/public-final.xml).
constexpr ResId kFont = 0x01010532;
constexpr ResId kFontWeight = 0x01010533;
constexpr ResId kFontStyle = 0x0101053f;
constexpr ResId kFontProviderAuthority = 0x01010550;
constexpr ResId kFontProviderQuery = 0x01010551;
constexpr ResId kFontProviderPackage = 0x01010557;
constexpr ResId kFontProviderCerts = 0x0101055d;
constexpr ResId kTtcIndex = 0x0101056f;
constexpr ResId kFontVariationSettings = 0x01010570;
constexpr ResId kFontProviderSystemFontFamily = 0x01010622;

// Resources.obtainAttributes, which looks at no style="".
TypedArray obtain(const Theme& none, const XmlNode& element, const std::vector<ResId>& attrs) {
  AttributeSet set = attributeSet(element);
  set.style = Value();
  return obtainStyledAttributes(none, &set, attrs);
}

std::optional<std::string> text(const TypedArray& values, size_t index) {
  const std::optional<std::string_view> s = values.getString(index);
  return s ? std::make_optional<std::string>(*s) : std::nullopt;
}

const FileRef* fileOf(const ResolvedValue& value) {
  return value.value.kind() == ValueKind::File && value.package != nullptr
             ? &value.package->files[value.value.index()]
             : nullptr;
}

// FontResourcesParser.readFamily.
std::optional<FontFamily> readFamily(const Resources& resources, const XmlNode& root) {
  if (!root || root.name() != "font-family") return std::nullopt;
  const Theme none(resources);
  FontFamily out;
  const TypedArray family =
      obtain(none, root,
             {kFontProviderAuthority, kFontProviderPackage, kFontProviderQuery, kFontProviderCerts,
              kFontProviderSystemFontFamily});
  std::optional<std::string> authority = text(family, 0);
  std::optional<std::string> package = text(family, 1);
  std::optional<std::string> query = text(family, 2);
  if (authority && package && query) {
    out.provider =
        FontFamily::Provider{std::move(*authority), std::move(*package), std::move(*query),
                             text(family, 4), family.getResourceId(3).value_or(0)};
    return out;
  }
  for (XmlNode node = root.firstElement(); node; node = node.nextElement()) {
    if (node.name() != "font") continue;
    const TypedArray values =
        obtain(none, node, {kFont, kFontWeight, kFontStyle, kTtcIndex, kFontVariationSettings});
    std::optional<std::string> path = text(values, 0);
    if (!path) continue;
    FontFamily::Font font;
    font.path = std::move(*path);
    font.file = fileOf(values[0].value);
    if (font.file != nullptr) font.id = values[0].value.id;
    font.weight = values.getInt(1).value_or(FontFamily::kByFontTable);
    font.italic = values.getInt(2).value_or(FontFamily::kByFontTable);
    font.ttcIndex = values.getInt(3).value_or(0);
    font.variationSettings = text(values, 4);
    out.fonts.push_back(std::move(font));
  }
  if (out.fonts.empty()) return std::nullopt;
  return out;
}

}  // namespace

std::optional<FontFamily> getFontFamily(const Resources& resources, ResId id,
                                        uint32_t* generation) {
  const std::optional<ResolvedValue> value = resources.getValue(id, 0, generation);
  const FileRef* file = value ? fileOf(*value) : nullptr;
  if (file == nullptr) return std::nullopt;
  if (file->type == FileType::Xml) {
    return readFamily(resources, xmlRoot(*value->package, value->value));
  }
  FontFamily out;
  out.fonts.emplace_back();
  out.fonts.back().path = file->path;
  out.fonts.back().file = file;
  out.fonts.back().id = value->id;
  return out;
}

}  // namespace hydroid::res
