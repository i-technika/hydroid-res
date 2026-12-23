#include "core/Xid.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace hydroid::res::detail {
namespace {

struct XidRange {
  uint16_t first;
  uint16_t last;
};

#include "core/XidTables.inc"

template <size_t N>
bool contains(const XidRange (&ranges)[N], uint32_t codePoint) {
  const auto it = std::lower_bound(std::begin(ranges), std::end(ranges), codePoint,
                                   [](const XidRange& r, uint32_t c) { return r.last < c; });
  return it != std::end(ranges) && codePoint >= it->first;
}

}  // namespace

bool isXidStart(uint32_t codePoint) { return contains(kXidStart, codePoint); }

bool isXidContinue(uint32_t codePoint) {
  return isXidStart(codePoint) || contains(kXidContinueOnly, codePoint);
}

}  // namespace hydroid::res::detail
