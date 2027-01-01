#pragma once

#include "hydroid/res/AbiGuard.h"
#include "hydroid/res/Export.h"
#include "hydroid/res/VersionNumber.h"

namespace hydroid::res {

// Version of the library that was built, "major.minor.patch". HYDROID_RES_VERSION is the
// version of these headers.
HYDROID_RES_API const char* version();

// Android API level the device Config pretends to be, 37.2: Config::sdkVersion and minorVersion of
// a device that gives no version (see the design doc linked from README.md, on pinning the device
// sdkVersion). Every reference hydroid is checked against uses this level, so that -vNN folders and
// anything else that depends on the SDK compare like for like: the golden dump runs on an API 37.2
// emulator and the golden app compiles with 37.2 and targets 37, the aapt2 golden files come from
// the build-tools and platform that BUILD_TOOLS and PLATFORM in scripts/golden/gen_aapt2_values.py
// pin, and the @android: framework resources (framework/) are those of android17-qpr2-release. The
// matching code (src/core/ConfigMatch.cpp, LocaleData.cpp) is ported from that release, and the
// locale tables (src/core/LocaleDataTables.inc) are made from the commit of it that framework/ is
// of and golden/aosp lists the folders of, which BRANCH and COMMIT in scripts/gen_locale_data.py
// pin. 37.2 is the newest level with a platform, an emulator and a release of AOSP; the build-tools
// have no minor release of their own. Raise them all together (SdkBaseline tests).
inline constexpr int kEmulatedSdkVersion = 37;
// Its minor version, since 1.1: up to 1.0 the level was 37.0, so that values-v37.1/ was of no
// device that gives no version.
inline constexpr int kEmulatedMinorVersion = 2;

}  // namespace hydroid::res
