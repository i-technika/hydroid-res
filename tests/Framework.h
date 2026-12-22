// A table with framework/res, the resources of the Android framework, in it. Reading them takes 10
// to 40 seconds in a debug build, and ctest runs each test in a process of its own, so a test takes
// it only for what needs the framework itself.

#pragma once

#include <gtest/gtest.h>

#include <vector>

#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::test {

// Read once, for the tests to copy and add their packages to.
inline const ResourceTable& frameworkTable() {
  static const ResourceTable table = [] {
    ResourceTable loaded;
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(loaded.addFramework(HYDROID_FRAMEWORK_RES_DIR, &errors));
    for (const Diagnostic& d : errors) ADD_FAILURE() << d;
    return loaded;
  }();
  return table;
}

}  // namespace hydroid::res::test
