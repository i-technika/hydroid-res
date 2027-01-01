#include "core/FolderMerger.h"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "core/PathUtf8.h"
#include "hydroid/res/ConfigParser.h"

namespace hydroid::res::detail {
namespace {

// A resource, and the ones it brings (ParsedResource::children).
using Family = std::vector<ParsedResource>;

// The folder a resource is written in, the type and the name: what the plugin knows it by. That is
// not always its configuration, as every <attr> is in the default one.
using Key = std::tuple<std::string, ResType, std::string>;

// The values of one configuration.
struct Values {
  std::vector<Family> resources;
  // The plugin writes them last, by name. Two of one name are of one folder, which is an error.
  std::multimap<std::string, Family> styleables;
};

// The folder of res/ a file is in.
class Folders {
 public:
  const ResDir& of(const SourceFile& file) {
    if (!dir_ || file != file_) {
      const std::filesystem::path& path = file;
      dir_ = parseResDir(utf8(path.parent_path().filename()));
      file_ = file;
    }
    return *dir_;  // the scanner has read it
  }

 private:
  SourceFile file_;
  std::optional<ResDir> dir_;
};

std::vector<ParsedStyleable::Attr>& attrsOf(Family& styleable) {
  return std::get<ParsedStyleable>(styleable.front().value).attrs;
}

// ResourceMerger::mergeItems of the plugin: adds to `into` the <attr>s of `from`, the styleable of
// that name in a folder over its own, that it does not name yet. One with a format brings the
// resource it defines, so that where `into` names it without, it is not defined here.
void addAttrs(Family& into, Family from) {
  std::set<std::pair<std::string, std::string>> named;
  for (const ParsedStyleable::Attr& attr : attrsOf(into)) {
    named.emplace(attr.name.package, attr.name.entry);
  }
  size_t child = 1;
  for (ParsedStyleable::Attr& attr : attrsOf(from)) {
    size_t end = child;
    if (child < from.size() && from[child].type == ResType::Attr &&
        from[child].name == attr.name.entry && from[child].package == attr.name.package &&
        from[child].source.line == attr.source.line) {
      end += 1 + from[child].children;
    }
    if (named.emplace(attr.name.package, attr.name.entry).second) {
      attrsOf(into).push_back(std::move(attr));
      std::move(from.begin() + static_cast<ptrdiff_t>(child),
                from.begin() + static_cast<ptrdiff_t>(end), std::back_inserter(into));
    }
    child = end;
  }
  into.front().children = into.size() - 1;
}

// The plugin takes no <public> from a library, nor the id one of the type id defines, which the
// scanner reads right after it.
void dropPublic(ParsedFolder& folder) {
  for (auto symbol = folder.symbols.rbegin(); symbol != folder.symbols.rend(); ++symbol) {
    if (symbol->type != ResType::Id || symbol->position >= folder.resources.size()) continue;
    const auto r = folder.resources.begin() + static_cast<ptrdiff_t>(symbol->position);
    if (r->type == ResType::Id && r->name == symbol->name &&
        r->source.line == symbol->source.line && r->source.file == symbol->source.file) {
      folder.resources.erase(r);
    }
  }
  folder.symbols.clear();
}

// The plugin's own compiler of values makes an <attr> with no format a resource too, of any format,
// which any other definition of it is taken over. aapt2 makes none, and fails on the styleable
// where there is no other. One is lost where two folders name it in one styleable (addAttrs). An
// <attr> of another package than `own`, as android:text, defines nothing in this one.
void defineAttrs(std::map<std::string, Values>& values, const std::string& own) {
  std::set<std::string> defined;
  const auto define = [&](const Family& family) {
    for (const ParsedResource& r : family) {
      if (r.type == ResType::Attr && (r.package.empty() || r.package == own)) {
        defined.insert(r.name);
      }
    }
  };
  for (const auto& [folder, of] : values) {
    for (const Family& family : of.resources) define(family);
    for (const auto& [name, family] : of.styleables) define(family);
  }
  for (auto& [folder, of] : values) {
    for (auto& [name, family] : of.styleables) {
      const std::vector<ParsedStyleable::Attr> attrs = attrsOf(family);
      for (const ParsedStyleable::Attr& attr : attrs) {
        if (!attr.name.package.empty() || !defined.insert(attr.name.entry).second) continue;
        ParsedAttr any;
        any.weak = true;
        ParsedResource r;
        r.type = ResType::Attr;
        r.name = attr.name.entry;
        r.checkName = true;
        r.value = std::move(any);
        r.source = attr.source;
        family.push_back(std::move(r));
        family.front().children++;
      }
    }
  }
}

}  // namespace

ParsedFolder mergeFolders(std::vector<ParsedFolder> folders, const std::string& name) {
  const size_t app = folders.size() - 1;
  for (size_t f = 0; f < app; f++) dropPublic(folders[f]);
  Folders dirs;
  const auto isValue = [&](const ParsedResource& r) {
    return dirs.of(r.source.file).type == "values";
  };
  const auto keyOf = [&](const ParsedResource& r) {
    return Key(toString(dirs.of(r.source.file).config), r.type, r.name);
  };
  // The last folder that has each value, the only one it is taken from: a style too is replaced,
  // not merged, and only the styleables of values/ itself are (ResourceMerger of the plugin). The
  // files of the app count here, but not those of a library, which the plugin compiles before it
  // merges the values, so that a value of any library is taken over them.
  std::map<Key, size_t> last;
  for (size_t f = 0; f < folders.size(); f++) {
    const std::deque<ParsedResource>& resources = folders[f].resources;
    for (size_t i = 0; i < resources.size(); i += 1 + resources[i].children) {
      const ParsedResource& r = resources[i];
      if (r.ofReference) continue;
      if (isValue(r) || (f == app && std::holds_alternative<FileData>(r.value))) last[keyOf(r)] = f;
    }
  }

  ParsedFolder out;
  // By the name the plugin's compiler gives the file of each, "values-land_" or "values_", in which
  // the default configuration comes last. The order only shows of what is in that configuration
  // wherever it is written, as an <attr>.
  std::map<std::string, Values> values;
  for (size_t f = 0; f < folders.size(); f++) {
    ParsedFolder& folder = folders[f];
    std::deque<ParsedResource>& resources = folder.resources;
    std::vector<Family> ids;  // what the @+id/s of the next value make, which are only with it
    std::set<Key> styleablesHere;
    while (!resources.empty()) {
      const auto end = resources.begin() + static_cast<ptrdiff_t>(1 + resources.front().children);
      Family family(std::move_iterator(resources.begin()), std::move_iterator(end));
      resources.erase(resources.begin(), end);
      const ParsedResource& r = family.front();
      if (!isValue(r)) {
        std::move(family.begin(), family.end(), std::back_inserter(out.resources));
        continue;
      }
      if (r.ofReference) {
        ids.push_back(std::move(family));
        continue;
      }
      const Config& config = dirs.of(r.source.file).config;
      const bool isDefault = config == Config{};
      const std::string file = (isDefault ? "" : "-" + toString(config)) + "_";
      if (std::holds_alternative<ParsedStyleable>(r.value)) {
        if (isDefault || last.at(keyOf(r)) == f) {
          const bool again = !styleablesHere.insert(keyOf(r)).second;
          std::multimap<std::string, Family>& styleables = values[file].styleables;
          const auto same = styleables.lower_bound(r.name);
          if (!again && same != styleables.end() && same->first == r.name) {
            addAttrs(same->second, std::move(family));
          } else {
            std::string styleable = r.name;
            styleables.emplace(std::move(styleable), std::move(family));
          }
        }
      } else if (last.at(keyOf(r)) == f) {
        std::vector<Family>& kept = values[file].resources;
        std::move(ids.begin(), ids.end(), std::back_inserter(kept));
        kept.push_back(std::move(family));
      }
      ids.clear();
    }
    std::move(folder.xmlFiles.begin(), folder.xmlFiles.end(), std::back_inserter(out.xmlFiles));
    std::move(folder.sameFlatName.begin(), folder.sameFlatName.end(),
              std::back_inserter(out.sameFlatName));
  }
  // A macro is a value as any other, but always of the default configuration.
  std::map<std::string, size_t> lastMacro;
  for (size_t f = 0; f < folders.size(); f++) {
    for (const ParsedMacro& macro : folders[f].macros) lastMacro[macro.name] = f;
  }
  for (size_t f = 0; f < folders.size(); f++) {
    for (ParsedMacro& macro : folders[f].macros) {
      if (lastMacro.at(macro.name) == f) out.macros.push_back(std::move(macro));
    }
  }
  defineAttrs(values, name);
  for (auto& [file, of] : values) {
    out.mergedValues.push_back(out.resources.size());
    for (Family& family : of.resources) {
      std::move(family.begin(), family.end(), std::back_inserter(out.resources));
    }
    for (auto& [styleable, family] : of.styleables) {
      std::move(family.begin(), family.end(), std::back_inserter(out.resources));
    }
  }
  out.symbols = std::move(folders[app].symbols);
  for (SymbolDecl& symbol : out.symbols) symbol.position = 0;
  return out;
}

}  // namespace hydroid::res::detail
