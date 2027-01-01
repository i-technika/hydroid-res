#include "core/FileOffsetBits.h"

#include "core/MappedFile.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "core/FullPath.h"
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <limits>

namespace hydroid::res::detail {

std::shared_ptr<const MappedFile> MappedFile::open(const std::filesystem::path& path,
                                                   bool mayChange) {
  const auto file = std::make_shared<MappedFile>();
  return file->map(path, mayChange) ? file : nullptr;
}

#ifdef _WIN32

bool MappedFile::map(const std::filesystem::path& path, bool mayChange) {
  // Of any length, as hydroid-rc compile writes one (#424).
  const std::filesystem::path at = extended(path, kLongestFile);
  // Shared with those who would delete or rename it too, which leaves what is mapped as it is.
  const HANDLE file = CreateFileW(at.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size{};
  bool mapped = GetFileType(file) == FILE_TYPE_DISK && GetFileSizeEx(file, &size) &&
                size.QuadPart <= std::numeric_limits<int32_t>::max();
  if (mapped && size.QuadPart > 0) {
    // The view keeps the mapping, and the mapping the file.
    const HANDLE mapping = CreateFileMappingW(
        file, nullptr, mayChange ? PAGE_WRITECOPY : PAGE_READONLY, 0, 0, nullptr);
    if (mapping) {
      data_ = static_cast<const char*>(
          MapViewOfFile(mapping, mayChange ? FILE_MAP_COPY : FILE_MAP_READ, 0, 0, 0));
      CloseHandle(mapping);
    }
    mapped = data_ != nullptr;
    if (mapped) size_ = static_cast<size_t>(size.QuadPart);
  }
  CloseHandle(file);
  return mapped;
}

MappedFile::~MappedFile() {
  if (data_) UnmapViewOfFile(data_);
}

#else

bool MappedFile::map(const std::filesystem::path& path, bool mayChange) {
  // O_NONBLOCK so as not to wait for who writes to a pipe.
  const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (file < 0) return false;
  struct stat info;
  static_assert(sizeof(info.st_ino) == 8, "FileOffsetBits.h is not the first include");
  bool mapped = ::fstat(file, &info) == 0 && S_ISREG(info.st_mode) &&
                info.st_size <= std::numeric_limits<int32_t>::max();
  if (mapped && info.st_size > 0) {
    const auto size = static_cast<size_t>(info.st_size);
    const int access = mayChange ? PROT_READ | PROT_WRITE : PROT_READ;
    void* const data = ::mmap(nullptr, size, access, MAP_PRIVATE, file, 0);
    mapped = data != MAP_FAILED;
    if (mapped) {
      data_ = static_cast<const char*>(data);
      size_ = size;
    }
  }
  ::close(file);
  return mapped;
}

MappedFile::~MappedFile() {
  if (data_) ::munmap(const_cast<char*>(data_), size_);
}

#endif

}  // namespace hydroid::res::detail
