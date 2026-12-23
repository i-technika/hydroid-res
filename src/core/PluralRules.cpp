#include "core/PluralRules.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>

namespace hydroid::res::detail {
namespace {

struct PluralLocale {
  std::string_view locale;
  // Of the number, and of the same as ICU's int.
  Quantity (*select)(uint32_t n, int32_t i);
};

struct PluralAlias {
  std::string_view code;
  std::string_view language;
};

template <typename N>
constexpr bool in(N n, std::common_type_t<N> first, std::common_type_t<N> last) {
  return n >= first && n <= last;
}

#include "core/PluralRulesTables.inc"

template <size_t N>
void append(std::string& out, const std::array<char, N>& part) {
  if (part[0] == '\0') return;
  if (!out.empty()) out += '_';
  out.append(part.begin(), std::find(part.begin(), part.end(), '\0'));
}

// ULocale.canonicalize, as far as it leads to other rules: of the language with its variant first.
std::string canonicalLanguage(const Config& config) {
  std::string language;
  append(language, config.lang);
  std::string code = language;
  append(code, config.variant);
  for (const std::string_view of : {std::string_view(code), std::string_view(language)}) {
    const auto it = std::find_if(std::begin(kPluralAliases), std::end(kPluralAliases),
                                 [&](const PluralAlias& a) { return a.code == of; });
    if (it != std::end(kPluralAliases)) return std::string(it->language);
  }
  return language;
}

}  // namespace

// PluralRulesLoader.forLocale: the rules of the whole locale, or else of what is left of it without
// its last part, and so on.
Quantity selectQuantity(const Config& config, int32_t quantity) {
  std::string locale = canonicalLanguage(config);
  append(locale, config.script);
  append(locale, config.region);
  // A number below 0 is of its magnitude. That of the least int is no int, and ICU's operand i is
  // the least again, whose digits are below 0.
  const auto n = static_cast<uint32_t>(quantity);
  const uint32_t magnitude = quantity < 0 ? 0u - n : n;
  while (!locale.empty()) {
    const auto it = std::lower_bound(
        std::begin(kPluralLocales), std::end(kPluralLocales), std::string_view(locale),
        [](const PluralLocale& l, std::string_view name) { return l.locale < name; });
    if (it != std::end(kPluralLocales) && it->locale == locale) {
      return it->select(magnitude, static_cast<int32_t>(magnitude));
    }
    const size_t end = locale.rfind('_');
    locale.resize(end == std::string::npos ? 0 : end);
  }
  return Quantity::Other;
}

}  // namespace hydroid::res::detail
