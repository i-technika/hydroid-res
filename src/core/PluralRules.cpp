#include "core/PluralRules.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <string_view>

namespace hydroid::res::detail {
namespace {

struct PluralLocale {
  std::string_view locale;
  Quantity (*select)(uint32_t n);
};

constexpr bool in(uint32_t n, uint32_t first, uint32_t last) { return n >= first && n <= last; }

#include "core/PluralRulesTables.inc"

template <size_t N>
void append(std::string& out, const std::array<char, N>& part) {
  if (part[0] == '\0') return;
  if (!out.empty()) out += '_';
  out.append(part.begin(), std::find(part.begin(), part.end(), '\0'));
}

}  // namespace

// PluralRulesLoader.forLocale: the rules of the whole locale, or else of what is left of it without
// its last part, and so on.
Quantity selectQuantity(const Config& config, int32_t quantity) {
  std::string locale;
  append(locale, config.lang);
  append(locale, config.script);
  append(locale, config.region);
  const auto n = static_cast<uint32_t>(quantity);
  while (!locale.empty()) {
    const auto it = std::lower_bound(
        std::begin(kPluralLocales), std::end(kPluralLocales), std::string_view(locale),
        [](const PluralLocale& l, std::string_view name) { return l.locale < name; });
    // A number below 0 is of its magnitude.
    if (it != std::end(kPluralLocales) && it->locale == locale) {
      return it->select(quantity < 0 ? 0u - n : n);
    }
    const size_t end = locale.rfind('_');
    locale.resize(end == std::string::npos ? 0 : end);
  }
  return Quantity::Other;
}

}  // namespace hydroid::res::detail
