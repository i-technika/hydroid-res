// A package as the table builder makes it, before it is packed into the one piece of memory a
// Package is (PackageImage.h). Each is that of ResourceTable.h without the "Data", which says what
// it holds, in strings and vectors that can be added to.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "hydroid/res/Config.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Value.h"

namespace hydroid::res::detail {

// FileRef::xmlTree of a file that has none.
constexpr uint32_t kNoXmlTree = 0xffffffff;

struct SpanData {
  std::string name;
  uint32_t firstChar = 0;
  uint32_t lastChar = 0;
};

struct StyledStringData {
  std::string text;
  std::vector<SpanData> spans;
};

struct FileData {
  std::string path;
  FileType type = FileType::Other;
  std::string source;
  std::vector<uint32_t> inlined;
  uint32_t xmlTree = kNoXmlTree;
};

struct XmlTreeData {
  std::vector<XmlTree::Node> nodes;
  std::vector<XmlTree::Namespace> namespaces;
  std::vector<XmlTree::Attribute> attributes;
};

struct StyleData {
  ResId parent = 0;
  std::vector<Style::Item> items;
};

struct ArrayData {
  std::vector<Value> items;
};

struct PluralsData {
  std::array<std::optional<Value>, 6> items;
};

struct AttrData {
  uint32_t formats = 0;
  int32_t min = std::numeric_limits<int32_t>::min();
  int32_t max = std::numeric_limits<int32_t>::max();
  std::vector<AttrDecl::Symbol> symbols;
};

struct StyleableData {
  std::vector<ResId> attrs;
};

struct CandidateData {
  Config config;
  Value value;
};

struct EntryData {
  uint16_t id = 0;
  std::string name;
  bool isPublic = false;
  bool isStaged = false;
  ResId stagedId = 0;
  std::vector<CandidateData> candidates;
};

struct TypeData {
  ResType type = ResType::Anim;
  uint8_t id = 0;
  std::vector<EntryData> entries;
};

struct PackageData {
  uint8_t id = 0;
  std::string name;
  std::vector<TypeData> types;

  std::vector<std::string> strings;
  std::vector<StyledStringData> styledStrings;
  std::vector<FileData> files;
  std::vector<XmlTreeData> xmlTrees;
  std::vector<StyleData> styles;
  std::vector<ArrayData> arrays;
  std::vector<PluralsData> plurals;
  std::vector<AttrData> attrs;
  std::vector<StyleableData> styleables;

  // Whether an XML file names something in the package android that was left alone, as none was
  // loaded: with one it would be another package.
  bool leftAndroidAlone = false;

  // Of each <attr> of another package, the names of its <enum>s or <flag>s that a value here is
  // written by.
  std::map<ResId, std::set<std::string>> symbolsUsed;

  EntryData* entry(ResId resId) {
    if (packageId(resId) != id) return nullptr;
    for (TypeData& type : types) {
      if (type.id != typeId(resId)) continue;
      const auto it =
          std::lower_bound(type.entries.begin(), type.entries.end(), entryId(resId),
                           [](const EntryData& e, uint16_t entry) { return e.id < entry; });
      return it != type.entries.end() && it->id == entryId(resId) ? &*it : nullptr;
    }
    return nullptr;
  }
};

}  // namespace hydroid::res::detail
