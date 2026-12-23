// A path as Windows opens it whatever its length, for the library and tools/hydroid-rc.

#pragma once

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

namespace hydroid::res::detail {

// `path` as an absolute one, or as it is if there is none. On Windows it is as the system reads it,
// with no / or .. in it, nor the dots and spaces that end a name, which are no part of it.
inline std::filesystem::path fullPath(const std::filesystem::path& path) {
#ifdef _WIN32
  // Not by std::filesystem::absolute, which in MinGW's libstdc++ takes \\server\share and \\?\ for
  // folders of the current drive.
  const std::unique_ptr<wchar_t, void (*)(void*)> full(_wfullpath(nullptr, path.c_str(), 0),
                                                       &std::free);
  return full ? std::filesystem::path(full.get()) : path;
#else
  std::error_code error;
  std::filesystem::path full = std::filesystem::absolute(path, error);
  return error ? path : full;
#endif
}

// Of a file, and of a folder to make, the longest full path that Windows takes as it is.
constexpr size_t kLongestFile = 259;
constexpr size_t kLongestFolder = 247;

// `path`, or on Windows, if its full path is longer than `longest`, the one with \\?\ that is taken
// whatever its length. With a `longest`, one that has \\?\ already is left as it is: there a dot or
// a space at the end of a name is part of it, which fullPath() takes off.
inline std::filesystem::path extended(const std::filesystem::path& path, size_t longest = 0) {
#ifdef _WIN32
  if (longest > 0 && path.native().rfind(L"\\\\?\\", 0) == 0) return path;
  const std::filesystem::path full = fullPath(path);
  const std::wstring& name = full.native();
  if (name.size() <= longest) return path;
  if (name.rfind(L"\\\\?\\", 0) == 0 || name.rfind(L"\\\\.\\", 0) == 0) return full;
  if (name.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC" + name.substr(1);  // \\server\share
  return name.find(L':') == 1 ? std::filesystem::path(L"\\\\?\\" + name) : full;
#else
  (void)longest;
  return path;
#endif
}

}  // namespace hydroid::res::detail
