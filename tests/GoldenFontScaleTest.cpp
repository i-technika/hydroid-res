// Golden check for sizes in sp: what hydroid makes of them under a font scale, and of pixels the
// other way, against what Android's TypedValue and Resources gave on the emulator
// (golden/fontscale/data), to the last bit, by the C API too.

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "hydroid/res/Complex.h"
#include "hydroid_res.h"

namespace hydroid::res {
namespace {

using nlohmann::json;

float floatOf(const json& j) { return static_cast<float>(j.get<double>()); }

// Calls fn(densityDpi, head, scales) for each golden/fontscale/data/*.json, a list of the sizes and
// what is of no scale, and then an object for each.
template <typename Fn>
void forEachDensity(Fn&& fn) {
  std::set<uint32_t> densities;
  for (const auto& file : std::filesystem::directory_iterator(HYDROID_GOLDEN_FONTSCALE_DIR)) {
    if (file.path().extension() != ".json") continue;
    SCOPED_TRACE(file.path().filename().string());
    std::ifstream in(file.path());
    const json golden = json::parse(in);
    const uint32_t dpi = golden.at(0).at("condition").at("densityDpi").get<uint32_t>();
    EXPECT_EQ(file.path().stem().string(), std::to_string(dpi) + "dpi");
    densities.insert(dpi);
    fn(dpi, golden.at(0), std::vector<json>(golden.begin() + 1, golden.end()));
  }
  EXPECT_EQ(densities, (std::set<uint32_t>{160, 213, 420}));
}

TEST(GoldenFontScale, ScalesSpAsAndroid) {
  forEachDensity([](uint32_t dpi, const json& head, const std::vector<json>& scales) {
    const json& sizes = head.at("sizes");
    EXPECT_EQ(sizes.size(), 54u);
    EXPECT_EQ(scales.size(), 30u);
    size_t curves = 0;
    for (const json& golden : scales) {
      const float fontScale = floatOf(golden.at("fontScale"));
      SCOPED_TRACE(fontScale);
      const DisplayMetrics metrics = DisplayMetrics::forDensity(dpi, fontScale);
      const auto sp = static_cast<uint32_t>(DimUnit::Sp);
      // As a program in C fills it in, by what hydroid_res.h says.
      const hydroid_res_scaled_metrics c = {static_cast<float>(dpi) * (1.0f / 160), fontScale,
                                            static_cast<float>(dpi)};
      EXPECT_EQ(metrics.scaledDensity, floatOf(golden.at("scaledDensity")));
      EXPECT_EQ(metrics.fontScaleConverter.has_value(), golden.at("curve").get<bool>());
      if (metrics.fontScaleConverter) curves++;
      ASSERT_EQ(golden.at("px").size(), sizes.size());
      ASSERT_EQ(golden.at("sp").size(), sizes.size());
      for (size_t i = 0; i < sizes.size(); i++) {
        const float size = floatOf(sizes[i]);
        EXPECT_EQ(applyDimension(DimUnit::Sp, size, metrics), floatOf(golden.at("px")[i]))
            << size << "sp";
        EXPECT_EQ(deriveDimension(DimUnit::Sp, size, metrics), floatOf(golden.at("sp")[i]))
            << size << "px";
        EXPECT_EQ(hydroid_res_apply_dimension_scaled(sp, size, &c), floatOf(golden.at("px")[i]))
            << size << "sp in C";
        EXPECT_EQ(hydroid_res_derive_dimension_scaled(sp, size, &c), floatOf(golden.at("sp")[i]))
            << size << "px in C";
      }
      EXPECT_EQ(golden.at("dimens").size(), 2u);
      for (const auto& [name, dimen] : golden.at("dimens").items()) {
        const auto data = static_cast<uint32_t>(dimen.at(0).get<int64_t>());
        EXPECT_EQ(complexToDimension(data, metrics), floatOf(dimen.at(1))) << name;
        EXPECT_EQ(complexToDimensionPixelOffset(data, metrics), dimen.at(2).get<int32_t>()) << name;
        EXPECT_EQ(complexToDimensionPixelSize(data, metrics), dimen.at(3).get<int32_t>()) << name;
        EXPECT_EQ(hydroid_res_complex_to_dimension_scaled(data, &c), floatOf(dimen.at(1)))
            << name << " in C";
        EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_offset_scaled(data, &c),
                  dimen.at(2).get<int32_t>())
            << name << " in C";
        EXPECT_EQ(hydroid_res_complex_to_dimension_pixel_size_scaled(data, &c),
                  dimen.at(3).get<int32_t>())
            << name << " in C";
      }
    }
    EXPECT_EQ(curves, 26u);  // all but the four below 1.03
  });
}

TEST(GoldenFontScale, DerivesTheOtherUnitsAsAndroid) {
  const std::vector<std::pair<const char*, DimUnit>> units = {{"px", DimUnit::Px},
                                                              {"dp", DimUnit::Dp},
                                                              {"pt", DimUnit::Pt},
                                                              {"in", DimUnit::In},
                                                              {"mm", DimUnit::Mm}};
  forEachDensity([&](uint32_t dpi, const json& head, const std::vector<json>&) {
    DisplayMetrics metrics = DisplayMetrics::forDensity(dpi);
    metrics.xdpi = floatOf(head.at("metrics").at("xdpi"));
    const hydroid_res_scaled_metrics c = {metrics.density, 1.0f, metrics.xdpi};
    const json& sizes = head.at("sizes");
    EXPECT_EQ(head.at("derived").size(), units.size());
    for (const auto& [name, unit] : units) {
      const json& golden = head.at("derived").at(name);
      ASSERT_EQ(golden.size(), sizes.size());
      for (size_t i = 0; i < sizes.size(); i++) {
        EXPECT_EQ(deriveDimension(unit, floatOf(sizes[i]), metrics), floatOf(golden[i]))
            << sizes[i] << "px in " << name;
        EXPECT_EQ(
            hydroid_res_derive_dimension_scaled(static_cast<uint32_t>(unit), floatOf(sizes[i]), &c),
            floatOf(golden[i]))
            << sizes[i] << "px in " << name << " in C";
      }
    }
  });
}

}  // namespace
}  // namespace hydroid::res
