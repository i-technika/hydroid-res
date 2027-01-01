// The formats of an <attr> as text. In a header, as hydroid-rc has it too, which a
// shared library gives only what include/ marks HYDROID_RES_API.

#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "hydroid/res/ValueParser.h"

namespace hydroid::res::detail {

// Attribute::MaskString: "reference|color", "any" for kFormatAny.
inline std::string formatsToString(uint32_t formats) {
  if (formats == kFormatAny) return "any";
  static constexpr std::pair<uint32_t, const char*> kNames[] = {
      {kFormatReference, "reference"}, {kFormatString, "string"},     {kFormatInteger, "integer"},
      {kFormatBoolean, "boolean"},     {kFormatColor, "color"},       {kFormatFloat, "float"},
      {kFormatDimension, "dimension"}, {kFormatFraction, "fraction"}, {kFormatEnum, "enum"},
      {kFormatFlags, "flags"},
  };
  std::string out;
  for (const auto& [bit, name] : kNames) {
    if (!(formats & bit)) continue;
    if (!out.empty()) out += '|';
    out += name;
  }
  return out;
}

}  // namespace hydroid::res::detail
