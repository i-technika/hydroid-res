// The color of a given lightness, as Android's CAM16 has it (ColorUtils.CAMToColor).

#pragma once

#include <cstdint>

namespace hydroid::res::detail {

// `argb` with the L* of L*a*b* `lStar`, from 0 to 100, and its own hue and chroma, or where no sRGB
// color has those the most chroma there is. Its alpha is ff.
uint32_t withLStar(uint32_t argb, float lStar);

}  // namespace hydroid::res::detail
