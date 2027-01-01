// The res/ folders of AppCompat, Material Components and the libraries they use, which
// cmake/Dependencies.cmake fetches, and the app of golden/libraries, which has them merged in.

#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::test {

constexpr const char* kLibrariesPackage = "com.itechnika.hydroid.golden.libraries";
// That of golden/libraries/build.gradle.kts.
constexpr int kLibrariesMinSdk = 24;

// No library if the build fetched none, as it does not with HYDROID_RES_USE_SYSTEM_DEPS.
inline LoadOptions androidLibraries() {
  LoadOptions options;
  options.minSdk = kLibrariesMinSdk;
  std::istringstream dirs(HYDROID_LIBRARIES_RES_DIRS);
  for (std::string dir; std::getline(dirs, dir, '|');) {
    options.libraries.push_back(std::filesystem::u8path(dir));
  }
  return options;
}

// Adds the app to `table`, which has the framework.
inline void addLibrariesApp(ResourceTable& table, uint8_t id) {
  std::vector<Diagnostic> errors;
  EXPECT_TRUE(table.addPackage(HYDROID_LIBRARIES_APP_RES_DIR, kLibrariesPackage, id,
                               androidLibraries(), &errors));
  for (const Diagnostic& d : errors) ADD_FAILURE() << d;
}

}  // namespace hydroid::res::test
