// A file, read by mapping it into memory.

#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>

namespace hydroid::res::detail {

class MappedFile {
 public:
  // nullptr for one that cannot be read, that is no file but a folder or a pipe, or that is of 2 GB
  // or more, which no .hrt file is. With `mayChange` what is at data() may be written to, which the
  // file does not see, and which takes memory of its own for each page that is.
  static std::shared_ptr<const MappedFile> open(const std::filesystem::path& path,
                                                bool mayChange = false);

  MappedFile() = default;
  MappedFile(const MappedFile&) = delete;
  MappedFile& operator=(const MappedFile&) = delete;
  ~MappedFile();

  // At the start of a page. Of an empty file, nullptr.
  const char* data() const { return data_; }
  size_t size() const { return size_; }

 private:
  bool map(const std::filesystem::path& path, bool mayChange);

  const char* data_ = nullptr;
  size_t size_ = 0;
};

}  // namespace hydroid::res::detail
