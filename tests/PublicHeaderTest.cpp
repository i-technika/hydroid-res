// Public headers are ASCII only (#15). This project builds with /utf-8, but a project that
// includes them may not: MSVC then reads them in the system code page, warns C4819 on CP949 for
// bytes it can't map, and /WX turns that into a build failure.
//
// Every directory hydroid::res puts on its consumers' include path is checked, so the headers
// generated in the build tree are too (#13).
//
// And every pointer of a struct of hydroid_res.h says that it may be NULL (#429).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace hydroid::res {
namespace {

namespace fs = std::filesystem;

TEST(PublicHeaders, AreAscii) {
  // hydroid-res's INTERFACE_INCLUDE_DIRECTORIES, joined with '|' (tests/CMakeLists.txt).
  std::istringstream dirs(HYDROID_PUBLIC_INCLUDE_DIRS);
  std::string dir;
  int dirCount = 0;
  while (std::getline(dirs, dir, '|')) {
    ++dirCount;
    int files = 0;
    for (const auto& entry : fs::recursive_directory_iterator(dir)) {
      if (!entry.is_regular_file()) continue;
      ++files;
      const std::string name = entry.path().generic_string();
      std::ifstream in(entry.path(), std::ios::binary);
      std::string line;
      for (int n = 1; std::getline(in, line); ++n) {
        auto bad =
            std::find_if(line.begin(), line.end(), [](unsigned char c) { return c >= 0x80; });
        if (bad != line.end()) {
          ADD_FAILURE() << name << ":" << n << ":" << (bad - line.begin() + 1)
                        << ": non-ASCII byte in a public header";
        }
      }
    }
    EXPECT_GT(files, 0) << "no files under " << dir;
  }
  // The source include/ and the generated one.
  EXPECT_GE(dirCount, 2) << "include directories: " << HYDROID_PUBLIC_INCLUDE_DIRS;
}

// One with no mark is one that may not, by the header's assume_nonnull, and no compiler here says
// so: Swift then has no hydroid_res_value() of all 0, and to mark it later breaks what is written
// against it. Of a pointer to a pointer, Clang itself says which has none.
TEST(PublicHeaders, MarkEachPointerOfACStruct) {
  std::istringstream dirs(HYDROID_PUBLIC_INCLUDE_DIRS);
  std::string dir;
  std::string header;
  while (std::getline(dirs, dir, '|')) {
    std::ifstream in(fs::path(dir) / "hydroid_res.h", std::ios::binary);
    if (in) header.assign(std::istreambuf_iterator<char>(in), {});
  }
  ASSERT_FALSE(header.empty());
  for (size_t at = 0; (at = header.find("/*", at)) != std::string::npos;) {
    header.erase(at, header.find("*/", at + 2) + 2 - at);
  }
  std::istringstream lines(header);
  std::string line;
  bool inStruct = false;
  int pointers = 0;
  while (std::getline(lines, line)) {
    if (line.rfind("typedef struct", 0) == 0) inStruct = line.find('{') != std::string::npos;
    if (line.rfind('}', 0) == 0) inStruct = false;
    if (!inStruct || line.find('*') == std::string::npos) continue;
    pointers++;
    EXPECT_NE(line.find("* HYDROID_RES_NULLABLE "), std::string::npos) << line;
  }
  EXPECT_GT(pointers, 0);
}

}  // namespace
}  // namespace hydroid::res
