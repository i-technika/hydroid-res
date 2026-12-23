#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "hydroid/res/Export.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/XmlTree.h"

// Colors that depend on the state of a view, as android.content.res.ColorStateList: the <selector>
// of a color resource, res/color/x.xml.
//
//   <selector xmlns:android="http://schemas.android.com/apk/res/android">
//     <item android:state_enabled="false" android:color="?android:attr/colorForeground"
//           android:alpha="0.38"/>
//     <item android:color="?android:attr/colorAccent"/>
//   </selector>
//
// The attributes are those of the package android, which the table must have for them to have an id
// (ResourceTable::addFramework). golden/trees/data holds what Android made of such files, and
// GoldenTreeTest checks these against it.

namespace hydroid::res {

class ColorStateList {
 public:
  struct Item {
    // The states it is for: the attribute of each, android:attr/state_pressed, or the negative of
    // one the view must not be in. An attribute with no id is a 0, and Android looks at none after
    // it.
    std::vector<int32_t> states;
    uint32_t color = 0;  // 0xAARRGGBB, with the android:alpha and android:lStar of the item
  };

  // ColorStateList.valueOf: `color` in every state.
  HYDROID_RES_API static ColorStateList of(uint32_t color);

  ColorStateList() = default;
  HYDROID_RES_API explicit ColorStateList(std::vector<Item> items);

  // In the order written. The first whose states are all as it wants them is that of a view.
  const std::vector<Item>& items() const { return items_; }

  // getDefaultColor: of the last item that is for every state, or of the first if there is none.
  // Red for a list of no item.
  uint32_t defaultColor() const { return defaultColor_; }
  // getColorForState: of a view that is in `states`, the ids of their attributes, or `fallback` if
  // no item is for it.
  HYDROID_RES_API uint32_t colorForState(const std::vector<ResId>& states, uint32_t fallback) const;
  // Whether the first item is for some states only, and so whether a view may have to look again as
  // its own change.
  bool isStateful() const { return !items_.empty() && !items_.front().states.empty(); }
  // Whether every color is opaque.
  HYDROID_RES_API bool isOpaque() const;

 private:
  std::vector<Item> items_;
  uint32_t defaultColor_ = 0xffff0000u;  // Color.RED
};

// The functions below give nullopt where Android's throw: for a resource that is not there or is no
// color, for a file whose root is no <selector>, as a <gradient>, which is no list of colors and is
// left to what draws it (xmlRoot), and for one with an android:color, android:alpha or
// android:lStar that cannot be read. A color that names itself through others is nullopt too. One
// that leads to its own through any number of files has it, and the stack of the thread need not be
// larger for that.
//
// What a file names with ?attr/x is what the theme gives x, and a color it has none for is
// magenta. Without a theme, every one is, and so is one that is a resource that is itself ?attr/x.
// That is what Android gives when it first reads the file. It keeps it, and gives it the theme
// again each time it is asked for: that resource then has the color of the theme, and a color it
// has none for the alpha of its item once more. That is not done here, where nothing depends on
// what was asked before. The file and all it names are read for the configuration of the moment.
// `generation`, if given, is set to the generation of the Resources before any was read: what is
// kept by it is at worst thrown away too early (Resources::generation).

// Resources.getColorStateList(id, theme), of the Resources of `theme`. A color that is no file is
// that color in every state.
HYDROID_RES_API std::optional<ColorStateList> getColorStateList(const Theme& theme, ResId id,
                                                                uint32_t* generation = nullptr);
// getColorStateList(id), with no theme.
HYDROID_RES_API std::optional<ColorStateList> getColorStateList(const Resources& resources,
                                                                ResId id,
                                                                uint32_t* generation = nullptr);
// ColorStateList.createFromXml: what the element `selector` is.
HYDROID_RES_API std::optional<ColorStateList> getColorStateList(const Theme& theme,
                                                                const XmlNode& selector,
                                                                uint32_t* generation = nullptr);

// Resources.getColor(id, theme): the color, or the default one of a list. An int or a bool, which
// is no list, is read as a color.
HYDROID_RES_API std::optional<uint32_t> getColor(const Theme& theme, ResId id,
                                                 uint32_t* generation = nullptr);
HYDROID_RES_API std::optional<uint32_t> getColor(const Resources& resources, ResId id,
                                                 uint32_t* generation = nullptr);

}  // namespace hydroid::res
