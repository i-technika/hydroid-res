#include "hydroid/res/FontScaleConverter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "core/JavaInt.h"

// A port of FontScaleConverterFactory.java and FontScaleConverterImpl.java (frameworks/base
// core/java/android/content/res, android17-qpr2-release), with what they use of MathUtils.java.
// Each step is a float, in the order it has there, and src/CMakeLists.txt keeps the compiler from
// fusing a product and a sum, so that the results are Android's to the last bit.

namespace hydroid::res {
namespace {

using Sizes = std::array<float, 9>;

// sLookupTables: the dp of each size of kSp at the fontScale.
struct Table {
  float fontScale;
  Sizes dp;
};
constexpr Sizes kSp = {8, 10, 12, 14, 18, 20, 24, 30, 100};
constexpr std::array<Table, 8> kTables = {{
    {1.05f, {8.4f, 10.5f, 12.6f, 14.8f, 18.6f, 20.6f, 24.4f, 30, 100}},
    {1.1f, {8.8f, 11, 13.2f, 15.6f, 19.2f, 21.2f, 24.8f, 30, 100}},
    {1.15f, {9.2f, 11.5f, 13.8f, 16.4f, 19.8f, 21.8f, 25.2f, 30, 100}},
    {1.2f, {9.6f, 12, 14.4f, 17.2f, 20.4f, 22.4f, 25.6f, 30, 100}},
    {1.3f, {10.4f, 13, 15.6f, 18.8f, 21.6f, 23.6f, 26.4f, 30, 100}},
    {1.5f, {12, 15, 18, 22, 24, 26, 28, 30, 100}},
    {1.8f, {14.4f, 18, 21.6f, 24.4f, 27.6f, 30.8f, 32.8f, 34.8f, 100}},
    {2, {16, 20, 24, 26, 30, 34, 36, 38, 100}},
}};

// getKey and getScaleFromKey: a table is found by its scale times 100, cut off. That of 1.05f is
// 104, as 1.05f is a little less than 1.05, so the curves start at 1.04f - 0.01f.
constexpr float kKeyMultiplier = 100;
int32_t keyOf(float fontScale) { return detail::toJavaInt(fontScale * kKeyMultiplier); }
float scaleOfKey(int32_t key) { return static_cast<float>(key) / kKeyMultiplier; }

float lerp(float start, float stop, float amount) { return start + (stop - start) * amount; }

float constrainedMap(float rangeMin, float rangeMax, float valueMin, float valueMax, float value) {
  const float amount = valueMin != valueMax ? (value - valueMin) / (valueMax - valueMin) : 0;
  return lerp(rangeMin, rangeMax, amount < 0 ? 0 : amount > 1 ? 1 : amount);
}

// Math.signum: 0, -0 and a NaN are themselves.
float signum(float value) { return value > 0 ? 1.0f : value < 0 ? -1.0f : value; }

float lookupAndInterpolate(float value, const Sizes& from, const Sizes& to, size_t size) {
  const float positive = std::abs(value);
  const float sign = signum(value);
  // The first that is not below it. None is for a NaN, which Arrays.binarySearch has after all.
  size_t index = 0;
  while (index < size && !(positive <= from[index])) index++;
  if (index == size) return value * (to[size - 1] / from[size - 1]);
  if (from[index] == positive) return sign * to[index];
  const float startFrom = index == 0 ? 0 : from[index - 1];
  const float startTo = index == 0 ? 0 : to[index - 1];
  return sign * constrainedMap(startTo, to[index], startFrom, from[index], positive);
}

}  // namespace

std::optional<FontScaleConverter> FontScaleConverter::forScale(float fontScale) {
  if (!(fontScale >= scaleOfKey(keyOf(kTables.front().fontScale)) - 0.01f)) return std::nullopt;
  const int32_t key = keyOf(fontScale);
  // The first table of that key or a higher one.
  const auto* const higher =
      std::find_if(kTables.data(), kTables.data() + kTables.size(),
                   [&](const Table& table) { return keyOf(table.fontScale) >= key; });

  FontScaleConverter converter;
  if (higher != kTables.data() + kTables.size() && keyOf(higher->fontScale) == key) {
    converter.sp_ = kSp;
    converter.dp_ = higher->dp;
    converter.size_ = kSp.size();
  } else if (higher == kTables.data() || higher == kTables.data() + kTables.size()) {
    // Nothing to go between: a size past the only one there is has its ratio.
    converter.sp_[0] = 1;
    converter.dp_[0] = fontScale;
    converter.size_ = 1;
  } else {
    const Table& lower = *(higher - 1);
    const float amount = constrainedMap(0, 1, scaleOfKey(keyOf(lower.fontScale)),
                                        scaleOfKey(keyOf(higher->fontScale)), fontScale);
    converter.sp_ = kSp;
    for (size_t i = 0; i < kSp.size(); i++) {
      converter.dp_[i] = lerp(lower.dp[i], higher->dp[i], amount);
    }
    converter.size_ = kSp.size();
  }
  return converter;
}

float FontScaleConverter::convertSpToDp(float sp) const {
  return lookupAndInterpolate(sp, sp_, dp_, size_);
}

float FontScaleConverter::convertDpToSp(float dp) const {
  return lookupAndInterpolate(dp, dp_, sp_, size_);
}

}  // namespace hydroid::res
