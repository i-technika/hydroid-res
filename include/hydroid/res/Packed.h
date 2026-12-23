#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/Config.h"
#include "hydroid/res/Export.h"
#include "hydroid/res/Value.h"

// What the parts of a Package (ResourceTable.h) are held by. A package is one piece of memory,
// which a .hrt file has as it is, so that one is used where it is mapped, with nothing read out of
// it (ResourceTable::addHrt). Its strings and lists are in that piece too, each named by how far
// it is from what names it, and so none of these but OptionalValue can be made or copied, only
// read, where it is: a reference to one is good for as long as a pointer into the table
// (ResourceTable).

namespace hydroid::res {

namespace detail {
struct PackedAccess;
}  // namespace detail

// A string of a package, in UTF-8, which is a std::string_view wherever one is taken. A NUL
// follows it, so that c_str() is a C string of it, up to the first NUL it has itself. A copy is
// std::string(text), and what else a std::string has is that of text.view(). It turns into no
// std::string or path by itself where one is taken: a path of it is
// std::filesystem::u8path(text.view()). Give std::format text.view() too: of a Text, C++23 formats
// a list of its characters.
class Text {
 public:
  Text(const Text&) = delete;
  Text& operator=(const Text&) = delete;

  const char* data() const { return reinterpret_cast<const char*>(this) + offset_; }
  const char* c_str() const { return data(); }
  size_t size() const { return size_; }
  size_t length() const { return size_; }
  bool empty() const { return size_ == 0; }
  const char* begin() const { return data(); }
  const char* end() const { return data() + size_; }
  const char& operator[](size_t index) const { return data()[index]; }
  std::string_view view() const { return {data(), size_}; }
  operator std::string_view() const { return view(); }

  friend bool operator==(const Text& a, const Text& b) { return a.view() == b.view(); }
  friend bool operator==(const Text& a, std::string_view b) { return a.view() == b; }
  friend bool operator==(std::string_view a, const Text& b) { return a == b.view(); }
  friend bool operator!=(const Text& a, const Text& b) { return a.view() != b.view(); }
  friend bool operator!=(const Text& a, std::string_view b) { return a.view() != b; }
  friend bool operator!=(std::string_view a, const Text& b) { return a != b.view(); }
  friend bool operator<(const Text& a, const Text& b) { return a.view() < b.view(); }
  friend bool operator<(const Text& a, std::string_view b) { return a.view() < b; }
  friend bool operator<(std::string_view a, const Text& b) { return a < b.view(); }
  friend std::string operator+(std::string a, const Text& b) { return a.append(b.view()); }
  friend std::string operator+(const Text& a, std::string_view b) {
    return std::string(a.view()).append(b);
  }

 private:
  friend struct detail::PackedAccess;

  int32_t offset_;  // from this to the first byte
  uint32_t size_;
};

HYDROID_RES_API std::ostream& operator<<(std::ostream& os, const Text& text);

// A list of a package. Of a const std::vector it has the functions below, and no others. It is
// compared with another, and with a std::vector after it. A copy, where the elements can be copied,
// is std::vector<T>(list.begin(), list.end()).
template <typename T>
class List {
 public:
  using value_type = T;
  using size_type = size_t;
  using difference_type = ptrdiff_t;
  using const_reference = const T&;
  using reference = const_reference;
  using const_pointer = const T*;
  using pointer = const_pointer;
  using const_iterator = const T*;
  using iterator = const_iterator;
  using const_reverse_iterator = std::reverse_iterator<const_iterator>;
  using reverse_iterator = const_reverse_iterator;

  List(const List&) = delete;
  List& operator=(const List&) = delete;

  const T* data() const {
    return static_cast<const T*>(
        static_cast<const void*>(reinterpret_cast<const char*>(this) + offset_));
  }
  size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }
  const T* begin() const { return data(); }
  const T* end() const { return data() + size_; }
  const T* cbegin() const { return begin(); }
  const T* cend() const { return end(); }
  const_reverse_iterator rbegin() const { return const_reverse_iterator(end()); }
  const_reverse_iterator rend() const { return const_reverse_iterator(begin()); }
  const T& operator[](size_t index) const { return data()[index]; }
  // Throws std::out_of_range for an index past the end.
  const T& at(size_t index) const {
    if (index >= size_) throw std::out_of_range("hydroid::res::List::at");
    return data()[index];
  }
  const T& front() const { return data()[0]; }
  const T& back() const { return data()[size_ - 1]; }

 private:
  friend struct detail::PackedAccess;

  int32_t offset_;  // from this to the first element
  uint32_t size_;
};

template <typename T>
bool operator==(const List<T>& a, const List<T>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < b.size(); i++) {
    if (!(a[i] == b[i])) return false;
  }
  return true;
}
template <typename T>
bool operator!=(const List<T>& a, const List<T>& b) {
  return !(a == b);
}
template <typename T, typename U>
bool operator==(const List<T>& a, const std::vector<U>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < b.size(); i++) {
    if (!(a[i] == b[i])) return false;
  }
  return true;
}
template <typename T, typename U>
bool operator!=(const List<T>& a, const std::vector<U>& b) {
  return !(a == b);
}

// The Config of a Candidate, which is a const Config& wherever one is taken, and whose fields are
// read by ->. The candidates of one configuration share one, as a package has many of few.
class ConfigRef {
 public:
  ConfigRef(const ConfigRef&) = delete;
  ConfigRef& operator=(const ConfigRef&) = delete;

  const Config& get() const {
    return *static_cast<const Config*>(
        static_cast<const void*>(reinterpret_cast<const char*>(this) + offset_));
  }
  operator const Config&() const { return get(); }
  const Config* operator->() const { return &get(); }

 private:
  friend struct detail::PackedAccess;

  int32_t offset_;  // from this to the Config
};

// A Value or none, in place of a std::optional<Value>, whose layout is not the same everywhere, as
// that of a file must be. Of that it has the functions below, and no others.
class OptionalValue {
 public:
  bool has_value() const { return has_; }
  explicit operator bool() const { return has_; }
  const Value& operator*() const { return value_; }
  const Value* operator->() const { return &value_; }
  // Throws std::bad_optional_access for none.
  const Value& value() const {
    if (!has_) throw std::bad_optional_access();
    return value_;
  }
  Value value_or(const Value& other) const { return has_ ? value_ : other; }

 private:
  friend struct detail::PackedAccess;

  Value value_;
  bool has_ = false;
};

}  // namespace hydroid::res
