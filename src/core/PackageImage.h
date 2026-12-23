// The one piece of memory a Package is, which is what a .hrt file holds: a header, with the package
// in it, and then the strings and lists of the package, each once and by itself, but for the
// Configs, which candidates share. The numbers are as this machine has them, which on any that
// hydroid runs on is little-endian. The bytes between the fields are 0, so that a res/ folder is
// always the same file.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <type_traits>

#include "core/PackageData.h"
#include "hydroid/res/Packed.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::detail {

// Raised by any change of what follows, of the structs of ResourceTable.h, Config and Value
// included, and of what the numbers of an enum of theirs mean.
constexpr uint32_t kHrtVersion = 1;

// As that of a PNG: a file that a transfer as text has changed does not start with it.
constexpr char kHrtMagic[8] = {'\x89', 'H', 'R', 'T', '\r', '\n', '\x1a', '\n'};

// A package that this one was compiled with, and names something of.
struct Dependency {
  alignas(8) uint64_t hash;  // the ImageHeader::hash of it
  Text name;
  uint8_t id;
};

struct ImageHeader {
  char magic[8];
  uint32_t version;
  uint32_t size;             // of it all
  alignas(8) uint64_t hash;  // the xxh64 of all that follows it
  uint32_t flags;
  List<Config> configs;  // of the candidates, each once
  List<Dependency> dependencies;
  Package package;
};

// ImageHeader::flags: PackageData::leftAndroidAlone.
constexpr uint32_t kLeftAndroidAlone = 1;

// Where the hash starts.
constexpr size_t kHashedFrom = 24;

// What a file has must be laid out alike by every compiler. 32-bit x86 Linux aligns a uint64_t of a
// struct to 4 bytes, but for the alignas above.
static_assert(std::is_standard_layout_v<ImageHeader> && sizeof(ImageHeader) == 136 &&
              alignof(ImageHeader) == 8 && offsetof(ImageHeader, flags) == kHashedFrom &&
              offsetof(ImageHeader, package) == 44);
static_assert(std::is_standard_layout_v<Dependency> && sizeof(Dependency) == 24);
static_assert(std::is_standard_layout_v<Package> && sizeof(Package) == 92);
static_assert(std::is_standard_layout_v<TypeTable> && sizeof(TypeTable) == 20);
static_assert(std::is_standard_layout_v<Entry> && sizeof(Entry) == 24);
static_assert(std::is_standard_layout_v<Candidate> && sizeof(Candidate) == 16);
static_assert(std::is_standard_layout_v<StyledString> && sizeof(StyledString) == 16);
static_assert(std::is_standard_layout_v<Span> && sizeof(Span) == 16);
static_assert(std::is_standard_layout_v<FileRef> && sizeof(FileRef) == 32);
static_assert(std::is_standard_layout_v<XmlTree> && sizeof(XmlTree) == 24);
static_assert(std::is_standard_layout_v<XmlTree::Node> && sizeof(XmlTree::Node) == 32);
static_assert(std::is_standard_layout_v<XmlTree::Namespace> && sizeof(XmlTree::Namespace) == 12);
static_assert(std::is_standard_layout_v<XmlTree::Attribute> && sizeof(XmlTree::Attribute) == 24);
static_assert(std::is_standard_layout_v<Style> && sizeof(Style) == 12);
static_assert(std::is_standard_layout_v<Style::Item> && sizeof(Style::Item) == 16);
static_assert(std::is_standard_layout_v<Array> && sizeof(Array) == 8);
static_assert(std::is_standard_layout_v<Plurals> && sizeof(Plurals) == 96);
static_assert(std::is_standard_layout_v<AttrDecl> && sizeof(AttrDecl) == 20);
static_assert(std::is_standard_layout_v<AttrDecl::Symbol> && sizeof(AttrDecl::Symbol) == 12);
static_assert(std::is_standard_layout_v<StyleableDecl> && sizeof(StyleableDecl) == 8);
static_assert(std::is_standard_layout_v<Value> && std::is_trivially_copyable_v<Value> &&
              sizeof(Value) == 12 && alignof(Value) == 4);
static_assert(std::is_standard_layout_v<Config> && std::is_trivially_copyable_v<Config> &&
              sizeof(Config) == 56 && alignof(Config) == 2);
// Config's one byte that no field has.
constexpr size_t kConfigPadding = 47;
static_assert(offsetof(Config, navigation) + 1 == kConfigPadding &&
              offsetof(Config, screenWidth) == kConfigPadding + 1);

// The header a package of a table is in.
inline const ImageHeader& headerOf(const Package& package) {
  return *static_cast<const ImageHeader*>(static_cast<const void*>(
      reinterpret_cast<const char*>(&package) - offsetof(ImageHeader, package)));
}

// `package` as one piece of memory, compiled with those of `deps`. nullptr if it takes 2 GB or
// more.
std::shared_ptr<const Package> pack(const PackageData& package, const ResourceTable& deps);

// The package of the .hrt file `file`, mapped, or nullptr with why in `why`. All that the library
// reads of a package without looking is checked first, so that a file that is damaged, or made to
// be, is an error here and nothing else later.
std::shared_ptr<const Package> openHrt(const std::filesystem::path& file, std::string* why);

// Why `package` cannot be added to `table`: what it was compiled with is not there, or another is.
// "" if it can.
std::string unmetDependency(const Package& package, const ResourceTable& table);

}  // namespace hydroid::res::detail
