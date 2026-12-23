// Which quantity of a <plurals> a number is, as android.icu.text.PluralRules has it by CLDR's
// rules, which scripts/gen_plural_rules.py writes to PluralRulesTables.inc.

#pragma once

#include <cstdint>

#include "hydroid/res/Config.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::detail {

// PluralRules.forLocale(locale).select(quantity), of the locale of `config`: Other for every
// number if there is none, or no rule for its language.
Quantity selectQuantity(const Config& config, int32_t quantity);

}  // namespace hydroid::res::detail
