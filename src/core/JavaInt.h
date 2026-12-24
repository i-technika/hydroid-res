#pragma once

#include <cmath>
#include <cstdint>

namespace hydroid::res::detail {

// Java's (int) of a float: the fraction cut off, the nearest int of one out of range, and 0 of a
// NaN.
inline int32_t toJavaInt(float value) {
  if (std::isnan(value)) return 0;
  if (value >= 2147483648.0f) return INT32_MAX;
  if (value < -2147483648.0f) return INT32_MIN;
  return static_cast<int32_t>(value);
}

}  // namespace hydroid::res::detail
