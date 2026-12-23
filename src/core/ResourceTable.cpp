#include "hydroid/res/ResourceTable.h"

#include <iterator>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "core/Parsed.h"
#include "core/PathUtf8.h"
#include "core/ResScanner.h"
#include "core/TableBuilder.h"
#include "core/ValuesParser.h"
#include "hydroid/res/Version.h"

namespace hydroid::res {
namespace {

// By ResType, aapt2's names of the types.
constexpr std::string_view kTypeNames[] = {
    "anim",     "animator", "array",      "attr",         "^attr-private",
    "bool",     "color",    "dimen",      "drawable",     "font",
    "fraction", "id",       "integer",    "interpolator", "layout",
    "menu",     "mipmap",   "navigation", "plurals",      "raw",
    "string",   "style",    "styleable",  "transition",   "xml",
};
static_assert(std::size(kTypeNames) == static_cast<size_t>(ResType::Xml) + 1,
              "every ResType has a name, and the last is Xml");

std::string key(std::string_view package, ResType type, std::string_view name) {
  std::string k(package);
  k += ':';
  k += toString(type);
  k += '/';
  k += name;
  return k;
}

}  // namespace

const char* toString(ResType type) {
  const auto i = static_cast<size_t>(type);
  return i < std::size(kTypeNames) ? kTypeNames[i].data() : "?";
}

std::optional<ResType> parseResType(std::string_view name) {
  for (size_t i = 0; i < std::size(kTypeNames); i++) {
    if (kTypeNames[i] == name) return static_cast<ResType>(i);
  }
  return std::nullopt;
}

std::ostream& operator<<(std::ostream& os, const Diagnostic& d) {
  if (!d.file.empty()) os << detail::utf8(d.file) << ':';
  if (d.line > 0) os << d.line << ':';
  if (!d.file.empty() || d.line > 0) os << ' ';
  return os << d.message;
}

bool ResourceTable::addPackage(const std::filesystem::path& res, std::string_view name, uint8_t id,
                               std::vector<Diagnostic>* errors) {
  return addPackage(res, name, id, LoadOptions(), errors);
}

bool ResourceTable::addFramework(const std::filesystem::path& res,
                                 std::vector<Diagnostic>* errors) {
  // The flags framework/res names, as they are in its release: android.jar has what they keep,
  // which gen_aapt2_table.py checks as it makes framework.tsv.
  LoadOptions options;
  options.minSdk = kEmulatedSdkVersion;  // that of the framework is its own version
  options.featureFlags = {
      {"android.app.api_notification_action_custom", true},
      {"android.appwidget.flags.use_smaller_app_widget_system_radius", true},
  };
  return load(res, "android", kFrameworkPackageId, options, false, errors);
}

bool ResourceTable::addPackage(const std::filesystem::path& res, std::string_view name, uint8_t id,
                               const LoadOptions& options, std::vector<Diagnostic>* errors) {
  return load(res, name, id, options, true, errors);
}

bool ResourceTable::load(const std::filesystem::path& res, std::string_view name, uint8_t id,
                         const LoadOptions& options, bool mayBeEmpty,
                         std::vector<Diagnostic>* errors) {
  detail::Diagnostics diag;
  if (name.empty() || id == 0) {
    diag.error({}, "a package needs a name and an id other than 0");
  } else if (package(name) || package(id)) {
    diag.error({}, "a package named " + std::string(name) + " or with the id " +
                       std::to_string(id) + " is already loaded");
  }
  std::optional<Package> loaded;
  if (!diag.failed()) {
    detail::ParsedFolder folder;
    // Compile goes on past an error of reading, which it gives among those of each file's table,
    // where it was read (#156).
    diag.track(&folder);
    const std::string packageName(name);
    detail::scanResFolder(res, packageName, options, folder, diag);
    diag.track(nullptr);
    loaded = detail::buildPackage(std::move(folder), packageName, id, options, *this, diag);
    if (loaded && loaded->types.empty() && !mayBeEmpty) {
      diag.error({res, 0}, "no resources; expected the framework's res/ folder");
      loaded.reset();
    }
  }
  if (!loaded) {
    if (errors) errors->insert(errors->end(), diag.errors().begin(), diag.errors().end());
    return false;
  }
  // What changes the table is undone if an allocation fails, so that a std::bad_alloc leaves it as
  // it was too (#257): the names are made first, then put in, and the package is put in last, as
  // a push_back that fails leaves packages_ where it was, and the pointers into it. None of the
  // names is in byName_ yet, as the package's name is new, so that taking out those put in takes
  // out nothing else.
  std::vector<std::pair<std::string, ResId>> names;
  for (const TypeTable& type : loaded->types) {
    for (const Entry& e : type.entries) {
      names.emplace_back(key(loaded->name, type.type, e.name), makeResId(id, type.id, e.id));
    }
  }
  size_t added = 0;
  const size_t given = errors ? errors->size() : 0;
  try {
    if (errors) {
      for (const Diagnostic& d : diag.notices()) errors->push_back(d);
    }
    for (; added < names.size(); added++) byName_.insert(names[added]);
    packages_.push_back(std::move(*loaded));
  } catch (...) {
    while (added > 0) byName_.erase(names[--added].first);
    while (errors && errors->size() > given) errors->pop_back();
    throw;
  }
  revision_.value++;
  return true;
}

const Package* ResourceTable::package(uint8_t id) const {
  for (const Package& p : packages_) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

const Package* ResourceTable::package(std::string_view name) const {
  for (const Package& p : packages_) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

std::optional<ResId> ResourceTable::find(std::string_view package, ResType type,
                                         std::string_view name) const {
  const auto it = byName_.find(key(package, type, name));
  if (it != byName_.end()) return it->second;
  // AssetManager2::GetResourceId, and aapt2's symbol table.
  if (type == ResType::Attr) return find(package, ResType::AttrPrivate, name);
  return std::nullopt;
}

std::optional<ResId> ResourceTable::find(std::string_view name,
                                         std::string_view defaultPackage) const {
  const std::string text =
      name.empty() || name[0] != '@' ? "@" + std::string(name) : std::string(name);
  const std::optional<detail::ParsedReference> ref = detail::parseReference(text);
  if (!ref || ref->create || !ref->name.otherType.empty()) return std::nullopt;
  return find(ref->name.package.empty() ? defaultPackage : ref->name.package, ref->name.type,
              ref->name.entry);
}

const Entry* ResourceTable::entry(ResId id) const {
  const Package* p = package(packageId(id));
  return p ? p->entry(id) : nullptr;
}

std::optional<std::string> ResourceTable::nameOf(ResId id) const {
  const Package* p = package(packageId(id));
  const Entry* e = p ? p->entry(id) : nullptr;
  if (!e) return std::nullopt;
  return key(p->name, p->typeWithId(typeId(id))->type, e->name);
}

}  // namespace hydroid::res
