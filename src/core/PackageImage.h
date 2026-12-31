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
#include <vector>

#include "core/PackageData.h"
#include "hydroid/res/Packed.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::detail {

// The format of 1.2, which every later 1.x reads too (#468). Of the formats before it, only 1.0 and
// 1.1 read theirs, 1, and nothing reads that now. So what is below stays as it is, as do the
// structs of ResourceTable.h, Config and Value included, and the numbers of their enums:
//   - What a package gets more of is a List, or a number, at the start of ImageHeader::room, which
//     is 0 in a file of before, and so is empty there. What a Config gets more of is at the start
//     of ConfigSlot::room, and 0 where it says nothing.
//   - A library passes over what is in a room, as it does not know it. A file with something that
//     must be known to be read right has a flag for it, and a library refuses a file with a flag
//     that it does not know. What has the id of a resource always must, as relink would not
//     change it.
//   - A new number of an enum comes after those there are, also where aapt2 has its own order.
// The test Hrt.ReadsTheFilesOfEveryVersion holds each version to this.
constexpr uint32_t kHrtVersion = 2;

// As that of a PNG: a file that a transfer as text has changed does not start with it.
constexpr char kHrtMagic[8] = {'\x89', 'H', 'R', 'T', '\r', '\n', '\x1a', '\n'};

// The name of an <enum> or a <flag> that a value is written by, of which the value has the number
// alone.
struct NeededSymbol {
  Text name;
  uint32_t value;
  IntFormat format;
};

// A resource of another package that this one names, as it was when this one was compiled.
struct Needed {
  ResId id;
  Text name;
  uint32_t formats;            // AttrDecl::formats of an <attr>; else 0
  List<NeededSymbol> symbols;  // of an <attr>, in the order of their names
  ResType type;                // Attr for one of ^attr-private that is found as an attr
  bool isPublic;
};

// A package that this one was compiled with, and names something of.
struct Dependency {
  alignas(8) uint64_t hash;  // the ImageHeader::hash of it
  Text name;
  List<Needed> needs;  // in the order of their types, and then of their names
  uint8_t id;
};

struct ConfigSlot {
  Config config;
  char room[24];
};

struct ImageHeader {
  char magic[8];
  uint32_t version;
  uint32_t size;             // of it all
  alignas(8) uint64_t hash;  // the xxh64 of all that follows it
  uint32_t flags;
  List<ConfigSlot> configs;       // of the candidates, each once
  List<Dependency> dependencies;  // in the order of their names
  Package package;
  char room[64];
};

// ImageHeader::flags: PackageData::leftAndroidAlone.
constexpr uint32_t kLeftAndroidAlone = 1;
// All that this library knows.
constexpr uint32_t kKnownFlags = kLeftAndroidAlone;

// Where the hash starts.
constexpr size_t kHashedFrom = 24;

// What a file has must be laid out alike by every compiler. 32-bit x86 Linux aligns a uint64_t of a
// struct to 4 bytes, but for the alignas above.
static_assert(std::is_standard_layout_v<ImageHeader> && sizeof(ImageHeader) == 200 &&
              alignof(ImageHeader) == 8 && offsetof(ImageHeader, flags) == kHashedFrom &&
              offsetof(ImageHeader, package) == 44 && offsetof(ImageHeader, room) == 136);
static_assert(std::is_standard_layout_v<Dependency> && sizeof(Dependency) == 32);
static_assert(std::is_standard_layout_v<Needed> && sizeof(Needed) == 28);
static_assert(std::is_standard_layout_v<NeededSymbol> && sizeof(NeededSymbol) == 16);
static_assert(std::is_standard_layout_v<ConfigSlot> && sizeof(ConfigSlot) == 80 &&
              alignof(ConfigSlot) == 2);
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

// The last of the enums that a file has numbers of, in the order that 1.2 has them.
static_assert(static_cast<int>(ResType::Xml) == 24 && static_cast<int>(FileType::Png) == 2 &&
              static_cast<int>(ValueKind::StyleableDecl) == 18);

// The header a package of a table is in.
inline const ImageHeader& headerOf(const Package& package) {
  return *static_cast<const ImageHeader*>(static_cast<const void*>(
      reinterpret_cast<const char*>(&package) - offsetof(ImageHeader, package)));
}

// `package` as one piece of memory, compiled with those of `deps`. nullptr if it takes 2 GB or
// more.
std::shared_ptr<const Package> pack(const PackageData& package, const ResourceTable& deps);

// The package of the .hrt file whose `size` bytes are at `data`, aligned to 8, and stay there for
// as long as `owner` does, or nullptr with why in `why`. All that the library reads of a package
// without looking is checked first, so that a file that is damaged, or made to be, is an error here
// and nothing else later.
std::shared_ptr<const Package> openImage(std::shared_ptr<const void> owner, const char* data,
                                         size_t size, std::string* why);

// That of the file `file`, mapped. With `mayChange`, relink() may be given it.
std::shared_ptr<const Package> openHrt(const std::filesystem::path& file, bool mayChange,
                                       std::string* why);

// Why `package` cannot be added to `table`: what it was compiled with is not there, or another is.
// "" if it can.
std::string unmetDependency(const Package& package, const ResourceTable& table);

// Makes `package`, which is in no table yet and in memory that may be written to, what it would be
// if it were compiled, with the package id `id`, with those of `table`: finds what it names of them
// by name, gives it the ids that has there, and puts what is in the order of ids in that of the new
// ones. The result is none, or why it cannot, each reason by itself, and then the package is not to
// be used. Only the bytes that differ are written, so that of a mapped file no page is copied but
// those.
std::vector<std::string> relink(const Package& package, const ResourceTable& table, uint8_t id);

}  // namespace hydroid::res::detail
