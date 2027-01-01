#include "hydroid/res/ResourceTable.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <memory>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/FolderMerger.h"
#include "core/PackageImage.h"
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

// Why the package `name` with the id `id` cannot be added to `table`, which has one of that name or
// that id, or "" if it has none.
std::string whyTaken(const ResourceTable& table, std::string_view name, uint8_t id) {
  const Package* there = table.package(name);
  if (!there) there = table.package(id);
  if (!there) return "";
  const auto described = [](std::string_view of, uint8_t with) {
    char hex[16];
    std::snprintf(hex, sizeof hex, "0x%02x", static_cast<unsigned>(with));
    return std::string(of) + " with the package id " + hex;
  };
  return "cannot load " + described(name, id) + ": " + described(there->name, there->id) +
         " is already loaded";
}

// Gives an error for each folder that is given twice, of the app's `res` and its `libraries`, also
// where it is written in two ways. Its files would conflict with themselves.
void checkGivenOnce(const std::filesystem::path& res,
                    const std::vector<std::filesystem::path>& libraries,
                    detail::Diagnostics& diag) {
  const auto same = [](const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code error;  // of one that is not there, which the scanner gives
    return std::filesystem::equivalent(a, b, error) && !error;
  };
  for (auto library = libraries.begin(); library != libraries.end(); ++library) {
    if (same(*library, res)) {
      diag.error({*library, 0}, "the folder is given as a library and as the app's own");
    } else if (std::any_of(libraries.begin(), library, [&](const std::filesystem::path& before) {
                 return same(before, *library);
               })) {
      diag.error({*library, 0}, "the folder is given twice as a library");
    }
  }
}

// The id that a package compiled with `id` takes in `table`: that, or if it is another's, the
// lowest that is not of those Android gives a package it loads into an app, from 0x80 on, and then
// of those below an app's. nullopt if every one is taken, and for the framework, which has its own.
std::optional<uint8_t> freeId(const ResourceTable& table, uint8_t id) {
  if (!table.package(id)) return id;
  if (id == kFrameworkPackageId) return std::nullopt;
  for (const auto& [first, last] : {std::pair{0x80, 0xff}, std::pair{0x02, 0x7e}}) {
    for (int i = first; i <= last; i++) {
      if (!table.package(static_cast<uint8_t>(i))) return static_cast<uint8_t>(i);
    }
  }
  return std::nullopt;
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
      {"android.app.enable_incoming_call_light_colors", true},
      {"android.appwidget.flags.use_smaller_app_widget_system_radius", true},
      {"android.companion.virtualdevice.flags.support_single_app_mirroring", true},
      {"com.android.media.flags.enable_share_cast_in_media_chooser_dialog", false},
      {"com.android.window.flags.enable_tv_splash_screen", false},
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
  } else if (std::string why = whyTaken(*this, name, id); !why.empty()) {
    diag.error({}, std::move(why));
  } else {
    checkGivenOnce(res, options.libraries, diag);
  }
  std::shared_ptr<const Package> loaded;
  if (!diag.failed()) {
    const std::string packageName(name);
    detail::ParsedFolder folder;
    if (options.libraries.empty()) {
      // Compile goes on past an error of reading, which it gives among those of each file's table,
      // where it was read (#156).
      diag.track(&folder);
      detail::scanResFolder(res, packageName, options, folder, diag);
      diag.track(nullptr);
    } else {
      // From the last library, which every other is over, to the first, and then the app. The
      // errors of reading come before any other.
      std::vector<detail::ParsedFolder> folders;
      for (auto it = options.libraries.rbegin(); it != options.libraries.rend(); ++it) {
        detail::scanResFolder(*it, packageName, options, folders.emplace_back(), diag);
      }
      detail::scanResFolder(res, packageName, options, folders.emplace_back(), diag);
      folder = detail::mergeFolders(std::move(folders), packageName);
    }
    const std::optional<detail::PackageData> built =
        detail::buildPackage(std::move(folder), packageName, id, options, *this, diag);
    if (built && built->types.empty() && !mayBeEmpty) {
      diag.error({res, 0}, "no resources; expected the framework's res/ folder");
    } else if (built) {
      loaded = detail::pack(*built, *this);
      if (!loaded) diag.error({res, 0}, "the resources take 2 GB or more, which no package can");
    }
  }
  if (!loaded) {
    if (errors) errors->insert(errors->end(), diag.errors().begin(), diag.errors().end());
    return false;
  }
  add(std::move(loaded), diag.notices(), errors);
  return true;
}

bool ResourceTable::addHrt(const std::filesystem::path& file, std::vector<Diagnostic>* errors) {
  return addHrt(file, HrtOptions(), errors);
}

bool ResourceTable::addHrt(const std::filesystem::path& file, const HrtOptions& options,
                           std::vector<Diagnostic>* errors) {
  std::string why;
  std::vector<std::string> unlinked;
  std::shared_ptr<const Package> loaded = detail::openHrt(file, options.relink, &why);
  if (loaded) {
    why = whyTaken(*this, loaded->name, loaded->id);
    if (why.empty()) why = detail::unmetDependency(*loaded, *this);
    if (!why.empty() && options.relink && !package(loaded->name.view())) {
      if (const std::optional<uint8_t> id = freeId(*this, loaded->id)) {
        why.clear();
        unlinked = detail::relink(*loaded, *this, *id);
      }
    }
  }
  if (!why.empty()) unlinked.push_back(std::move(why));
  if (!unlinked.empty()) {
    if (errors) {
      for (std::string& each : unlinked) errors->push_back({file, 0, std::move(each)});
    }
    return false;
  }
  add(std::move(loaded), {}, errors);
  return true;
}

void ResourceTable::add(std::shared_ptr<const Package> package,
                        const std::vector<Diagnostic>& notices, std::vector<Diagnostic>* errors) {
  // The package last, as a push_back that fails leaves packages_ as it was (#257).
  const size_t given = errors ? errors->size() : 0;
  try {
    if (errors) {
      for (const Diagnostic& d : notices) errors->push_back(d);
    }
    packages_.packages_.push_back(std::move(package));
  } catch (...) {
    while (errors && errors->size() > given) errors->pop_back();
    throw;
  }
  revision_.value++;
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
  const Package* const p = this->package(package);
  if (!p) return std::nullopt;
  // Staged resources are of tables of their own, in which no name of another is.
  for (const TypeTable& t : p->types) {
    if (t.type != type) continue;
    const auto it = std::lower_bound(
        t.byName.begin(), t.byName.end(), name,
        [&](uint16_t at, std::string_view n) { return t.entries[at].name.view() < n; });
    if (it != t.byName.end() && t.entries[*it].name == name) {
      return makeResId(p->id, t.id, t.entries[*it].id);
    }
  }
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

std::ostream& operator<<(std::ostream& os, const Text& text) { return os << text.view(); }

std::string_view toHrt(const Package& package) {
  const detail::ImageHeader& header = detail::headerOf(package);
  return {reinterpret_cast<const char*>(&header), header.size};
}

}  // namespace hydroid::res
