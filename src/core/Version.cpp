#include "hydroid/res/Version.h"

#include "hydroid/res/AbiGuard.h"

namespace hydroid::res {

const char* version() { return HYDROID_RES_VERSION; }

}  // namespace hydroid::res

#if defined(_WIN32) && defined(HYDROID_RES_BUILDING)
// What a program that uses the C++ API needs of a DLL of its own minor version (AbiGuard.h).
extern "C" HYDROID_RES_API void __cdecl HYDROID_RES_CPP_ABI() {}
#endif
