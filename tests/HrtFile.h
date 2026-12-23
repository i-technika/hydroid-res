// Tables read back from .hrt files, for tests to compare with those the files were made of.

#pragma once

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::test {

inline void writeBytes(const std::filesystem::path& file, std::string_view bytes) {
  std::ofstream out(file, std::ios::binary);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  ASSERT_TRUE(out) << "cannot write " << file;
}

// Writes `package` to a .hrt file in `dir`, and adds that to `table`, which must go before `dir`:
// Windows deletes no file that is mapped.
inline void addThroughHrt(ResourceTable& table, const Package& package, const TempDir& dir) {
  const std::filesystem::path file = dir.path() / (std::to_string(package.id) + ".hrt");
  ASSERT_NO_FATAL_FAILURE(writeBytes(file, toHrt(package)));
  std::vector<Diagnostic> errors;
  const bool added = table.addHrt(file, &errors);
  std::ostringstream why;
  for (const Diagnostic& d : errors) why << "\n  " << d;
  ASSERT_TRUE(added) << why.str();
  EXPECT_TRUE(errors.empty()) << why.str();
}

// A table of the same packages as `from`, each from a .hrt file.
struct HrtTable {
  explicit HrtTable(const ResourceTable& from) {
    for (const Package& package : from.packages()) addThroughHrt(table, package, dir);
  }

  TempDir dir;  // before `table`, to go after it
  ResourceTable table;
};

}  // namespace hydroid::res::test
