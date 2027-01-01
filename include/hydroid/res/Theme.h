#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/Complex.h"
#include "hydroid/res/Export.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Value.h"

// Themes, the attributes of a view, and the items of an array, as Android's Resources.Theme,
// Theme.obtainStyledAttributes and Resources.obtainTypedArray work them out (AssetManager2.cpp,
// AttributeResolution.cpp and android_util_AssetManager.cpp). golden/styles/data holds what Android
// gave TextView and Button under several themes, and GoldenStyleTest checks these against it.

namespace hydroid::res {

// The styles applied to a theme, and the value they give each attribute.
//
// A style has the items of its parents too, its own before those of its parent. The parent of a
// style, the configuration and each value are those of the Resources the theme is of: when that
// one's generation changes, or another Resources is assigned to it, the next call makes the theme
// again of the same styles, in their order, as Android's Theme.rebase does. They are the same by
// their ids. So after ResourceTable::replaceHrt, which may give a style another id, clear() it, and
// apply those that are found again by their names.
//
// A const member may be called from any thread at any time, as those of Resources may, but not
// while the theme itself changes (applyStyle, clear, an assignment), the table does, or another
// Resources is assigned to its own.
class Theme {
 public:
  // Of `resources`, which must outlive this and stay where it is, with no style. The table of one
  // that is assigned another need not outlive the assignment.
  HYDROID_RES_API explicit Theme(const Resources& resources);
  HYDROID_RES_API ~Theme();
  // The same styles, of the same Resources: Theme.setTo.
  HYDROID_RES_API Theme(const Theme& other);
  HYDROID_RES_API Theme& operator=(const Theme& other);
  HYDROID_RES_API Theme(Theme&& other) noexcept;
  HYDROID_RES_API Theme& operator=(Theme&& other) noexcept;

  // Theme.applyStyle: adds what the style gives. An attribute the theme already has keeps its
  // value, or with `force` takes that of the style. An item that is @null is a value as any other.
  // false if there is nothing to add: `style` is no style, the table has none of that id for the
  // configuration, or has not one of its parents. It is still kept, as Android keeps it, and
  // applied when the theme is made again for a configuration that has it.
  // One applied before with the same `force` is kept once, in its new place, as Android keeps it.
  // So the values can change as the theme is made again, though those of the styles do not: of A, B
  // and A again, all without `force`, A's come first until then, and B's from then on.
  HYDROID_RES_API bool applyStyle(ResId style, bool force);

  // Theme.clear, with the styles forgotten.
  HYDROID_RES_API void clear();

  HYDROID_RES_API const Resources& resources() const;

  // Theme.resolveAttribute: the value the theme gives `attr`. One that is ?attr/x is what the theme
  // gives x, and so on; then, unless `references` is Keep, a reference is followed as
  // Resources::getValue follows it. nullopt if the theme has no such attribute, if the attributes
  // go on after the first and twenty more, or if a reference leads to nothing. A reference may
  // lead to a resource that is ?attr/x in turn: Android stops there, and so does this.
  // `id` of the result is 0 if no reference was followed. `generation`, if given, is set to the
  // generation of the Resources the answer is of.
  HYDROID_RES_API std::optional<ResolvedValue> attr(ResId attr,
                                                    References references = References::Follow,
                                                    uint32_t* generation = nullptr) const;

  struct Impl;  // of the library alone

 private:
  friend struct ThemeAccess;
  std::unique_ptr<Impl> impl_;
};

class ColorStateList;

// An attribute of an element of an XML file: android:text="@string/ok".
struct Attribute {
  ResId attr = 0;
  // What is written, as aapt2 compiles it for the formats of the attribute (parseLiteral,
  // ValueParser.h): a reference, a color, a dimension, ... For a String the text is `text`, and
  // Value::index is not read.
  Value value;
  std::string text;
};

// What obtainStyledAttributes reads of an element of a layout XML, as android.util.AttributeSet.
struct AttributeSet {
  // In any order. Of two of the same attribute, which an XML file cannot have, the first counts.
  std::vector<Attribute> attributes;
  // What style="" is: a reference to a style, or an AttrRef of an attribute whose value in the
  // theme is one. Null, or any other value, for none.
  Value style;
  // The resource of the XML file, @layout/x, which TypedArray::sourceId says a value is from.
  ResId source = 0;
};

// The values of a list of attributes (obtainStyledAttributes), or the items of an array
// (obtainTypedArray), as android.content.res.TypedArray, by their place in it. What it points to is
// of the table, and good for as long as any pointer into that (ResourceTable), but for the texts of
// the AttributeSet, those of an element of an XML file too (attributeSet, XmlTree.h), which it has
// copies of.
//
// The get functions give nullopt where Android's take their default, for a value that is @null,
// @empty or not there, and also where they throw, for a value of a kind they do not read. So
// `getColor(i).value_or(0)` is Android's getColor(i, 0) but that a wrong kind is 0 too; hasValue()
// tells the two apart.
class TypedArray {
 public:
  struct Item {
    // Null if there is none, or it is @null. A Reference is one to a style or an array, as in
    // Resources::getValue, or one that leads to nothing, which Android leaves so: the last that was
    // read, with `id` the resource that is not there, and `candidate` what it was read from, or
    // nullptr if it is the one written in the style, the theme or the AttributeSet. An AttrRef is
    // one the theme has no value of, or whose value there leads to nothing: the one that is
    // written, with an `id` of 0; or what a reference led to (Theme::attr). An item of an array
    // that is ?attr/x is always left so, as there is no theme to look in.
    // `package` is nullptr for a value of the AttributeSet itself. Its text, if it is a String, is
    // kept here, and getString gives it as that of any other.
    ResolvedValue value;
    // TypedArray.getSourceResourceId: the style that has the value, or the source of the
    // AttributeSet. 0 for none, for a value the theme itself has, and for an item of an array.
    ResId source = 0;
  };

  size_t size() const { return items_.size(); }
  // getIndexCount and getIndex: the places with a value, in order. @null is none, and @empty is.
  // Empty for the items of an array, whatever they are: obtainTypedArray counts none in Android.
  const std::vector<size_t>& indices() const { return indices_; }
  // `index` is less than size(), here and in all that follows.
  const Item& operator[](size_t index) const { return items_[index]; }

  // The value is there and is neither @null nor @empty; or it may be @empty.
  HYDROID_RES_API bool hasValue(size_t index) const;
  HYDROID_RES_API bool hasValueOrEmpty(size_t index) const;

  // getString, of a String, a StyledString without its spans, or a File, whose path it is, as in
  // Android. Android also gives a value that is no text one, "16.0dip", which this does not. A text
  // ends before its first NUL, as Android's String does, here and in all that reads one below: of
  // "12\u0000x", which the table has whole (Package::strings), it is "12", and getInt 12. That is
  // so of a StyledString too, where Android throws for some spans that end past it. A text of the
  // AttributeSet itself goes with the TypedArray, and any other is of the table, as said above.
  HYDROID_RES_API std::optional<std::string_view> getString(size_t index) const;
  // getBoolean: whether an Int, a Bool or a Color is not 0, or a text is "1", "true" or "TRUE".
  // Any other value is false, but an empty text is none.
  HYDROID_RES_API std::optional<bool> getBoolean(size_t index) const;
  // getInt: an Int, a Color's 0xAARRGGBB, or a Bool, which is -1 for true, as aapt2 writes it; or a
  // text read as an integer, decimal, 0x or # hex, or octal after a 0. getInteger: not a text.
  HYDROID_RES_API std::optional<int32_t> getInt(size_t index) const;
  HYDROID_RES_API std::optional<int32_t> getInteger(size_t index) const;
  // getFloat: a Float, what getInteger gives, or a text that is a number, decimal or as 0x1p4.
  HYDROID_RES_API std::optional<float> getFloat(size_t index) const;
  // getColor: 0xAARRGGBB, of what getInteger reads. A color that is a file, a <selector> of
  // colors, is nullopt: to read one takes the theme, and a TypedArray keeps values only.
  HYDROID_RES_API std::optional<uint32_t> getColor(size_t index) const;
  // The same, and of a <selector> its default color, and getColorStateList, of a Color or a
  // <selector> (ColorStateList.h). `theme` is the one this is of, which Android's TypedArray keeps,
  // and the table and configuration are as they were. An item of an array is of no theme, and one
  // with no style is not the same, as with it the style="" of an <item> of a <selector> counts:
  // Android gives what getColor and getColorStateList of ColorStateList.h do of the Resources and
  // the `id` of the item, and of a color written in the array itself, whose `id` is 0, what
  // getColor(index) does.
  HYDROID_RES_API std::optional<uint32_t> getColor(size_t index, const Theme& theme) const;
  HYDROID_RES_API std::optional<ColorStateList> getColorStateList(size_t index,
                                                                  const Theme& theme) const;
  // getDimension, getDimensionPixelOffset, which cuts the fraction off, and getDimensionPixelSize,
  // which rounds, and is 1 or -1 for a size that is not 0 and would round to it.
  HYDROID_RES_API std::optional<float> getDimension(size_t index,
                                                    const DisplayMetrics& metrics) const;
  HYDROID_RES_API std::optional<int32_t> getDimensionPixelOffset(
      size_t index, const DisplayMetrics& metrics) const;
  HYDROID_RES_API std::optional<int32_t> getDimensionPixelSize(size_t index,
                                                               const DisplayMetrics& metrics) const;
  // getLayoutDimension: what getInteger gives, as match_parent (-1), or a pixel size.
  HYDROID_RES_API std::optional<int32_t> getLayoutDimension(size_t index,
                                                            const DisplayMetrics& metrics) const;
  // getFraction: "%" of `base`, "%p" of `parentBase`.
  HYDROID_RES_API std::optional<float> getFraction(size_t index, float base,
                                                   float parentBase) const;
  // getResourceId: the resource the value is of, the last that a reference led to. For a style, an
  // array or a file, what names it.
  HYDROID_RES_API std::optional<ResId> getResourceId(size_t index) const;

 private:
  friend HYDROID_RES_API TypedArray obtainStyledAttributes(const Theme& theme,
                                                           const AttributeSet* set,
                                                           const std::vector<ResId>& attrs,
                                                           ResId defStyleAttr, ResId defStyleRes,
                                                           uint32_t* generation);
  friend HYDROID_RES_API std::optional<TypedArray> obtainTypedArray(const Resources& resources,
                                                                    ResId id, uint32_t* generation);
  friend struct TypedArrayAccess;  // of the library alone: reads `strings_` for the C API

  std::vector<Item> items_;
  std::vector<size_t> indices_;
  std::vector<std::string> strings_;  // of the AttributeSet
};

// Theme.obtainStyledAttributes: the value of each of `attrs`, the first there is of
//   1. the attribute in `set`, if given;
//   2. the style of `set`;
//   3. the style the theme gives the attribute `defStyleAttr`, as ?android:attr/buttonStyle;
//   4. the style `defStyleRes`, only if 3 has none: `defStyleAttr` is 0, the theme has no value of
//      it, that is no reference to a style, or another bag such as an array, or the table has not
//      that one for the configuration, or not one of its parents;
//   5. the theme's own.
// A value that is ?attr/x is what the theme gives x, and then references are followed, as
// Theme::attr says; one that cannot be is left as TypedArray::Item says. @null, wherever it is, is
// no value and ends the search: a view with android:background="@null" has none, whatever its style
// says. `attrs` may be in any order, as that of a <declare-styleable> is (StyleableDecl). Android's
// must be in that of their ids, and it finds only some of others. Resources.obtainAttributes, of a
// view without a theme, is this of a Theme with no style and of a `set` with no `style`, which it
// does not look at. `set` is not needed once it returns. `generation`, if given, is set to the
// generation of the Resources the values are of.
HYDROID_RES_API TypedArray obtainStyledAttributes(const Theme& theme, const AttributeSet* set,
                                                  const std::vector<ResId>& attrs,
                                                  ResId defStyleAttr = 0, ResId defStyleRes = 0,
                                                  uint32_t* generation = nullptr);

// Resources.obtainTypedArray: the items of the array `id`, an <array>, a <string-array> or an
// <integer-array>, in the order written, for the configuration of `resources`. A reference is
// followed as Resources::getValue follows it, and ?attr/x is left as it is.
// nullopt if `id` is no array, or has none for the configuration, where Android throws; so too for
// one that is written as a reference to an array, <item type="array">@array/x</item>. `generation`,
// if given, is set to the generation of `resources` the items are of.
// It is nullopt also in two cases where Android gives something:
//   - The reference of an item leads to nothing. Android's TypedArray then has a length of -1, but
//     the items before that one are in it, and are read by their place, as getString(0) does not
//     look at the length. From that one on there is nothing, or what the TypedArray had when it was
//     last used, as they are kept for that. Resources::candidate(id) has an Array here, and has not
//     where there is none.
//   - `id` is a style, plurals or an attribute, whose entries Android gives as those of an array.
HYDROID_RES_API std::optional<TypedArray> obtainTypedArray(const Resources& resources, ResId id,
                                                           uint32_t* generation = nullptr);

}  // namespace hydroid::res
