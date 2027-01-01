#pragma once

#include <array>
#include <cstddef>
#include <optional>

#include "hydroid/res/AbiGuard.h"
#include "hydroid/res/Export.h"

namespace hydroid::res {

// android.content.res.FontScaleConverter: from Android 14 on, a user who makes the text larger
// gets the large text less so. At a fontScale of 2, 12sp is 24dp, but 30sp is 38dp and 100sp is
// 100dp. DisplayMetrics has one, by which applyDimension and all that is made on it turn sp into
// pixels. golden/fontscale/data holds what Android gave, and GoldenFontScaleTest checks these
// against it.
class FontScaleConverter {
 public:
  // FontScaleConverterFactory.forScale: that of a Configuration.fontScale, or nullopt below 1.03,
  // where sp is scaled by the fontScale alone, and of a NaN. Android has tables for some scales and
  // makes those between them. Those below the first table, 1.04, and above the last, 2, scale every
  // size alike.
  //
  // This is what an app gets for the first scale its process is given. Android keeps each converter
  // it makes, for all scales that are the same to two decimals, and makes later ones of those next
  // to them, so what an app that has been through several scales gets may differ: by some tenths of
  // a dp from 1.04 to 2, or a few dp after the scale has come down in many small steps; by up to 1%
  // below 1.04; and by much above 2, where a scale after a higher one is no longer above the last
  // table: at 2.2, 200sp is 440dp here, and 320dp there after 2.5.
  HYDROID_RES_API static std::optional<FontScaleConverter> forScale(float fontScale);

  // A size in sp in dp, and back. A negative one is that of its absolute value, negated.
  HYDROID_RES_API float convertSpToDp(float sp) const;
  HYDROID_RES_API float convertDpToSp(float dp) const;

 private:
  FontScaleConverter() = default;

  // The first `size_` of each, ascending: sp_[i] is dp_[i], and a size between two of them is as
  // far between those of the other.
  std::array<float, 9> sp_{};
  std::array<float, 9> dp_{};
  size_t size_ = 0;
};

}  // namespace hydroid::res
