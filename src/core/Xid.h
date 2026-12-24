#pragma once

#include <cstdint>

// Which characters past ASCII can be in the name of a resource, as aapt2 has it (#338): its
// text/Unicode.cpp (frameworks/base/tools/aapt2, android17-qpr2-release) over the table of its
// Unicode_data.cpp, which scripts/gen_xid_tables.py writes to XidTables.inc. The table ends at
// U+FFFF, so no character after it is either, though Unicode has XID_Start ones there.

namespace hydroid::res::detail {

// IsXidStart and IsXidContinue, for a code point that is not ASCII. Every XID_Start character is
// XID_Continue too.
bool isXidStart(uint32_t codePoint);
bool isXidContinue(uint32_t codePoint);

}  // namespace hydroid::res::detail
