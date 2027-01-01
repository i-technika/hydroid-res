#include "hydroid/res/Resources.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/LocaleData.h"
#include "core/LocalePack.h"
#include "core/PluralRules.h"
#include "core/ResourcesLock.h"
#include "hydroid/res/Version.h"

namespace hydroid::res {
namespace {

using Lang = std::array<char, 4>;

constexpr Lang kEn = {'e', 'n'};
constexpr Lang kAr = {'a', 'r'};
constexpr Lang kTl = {'t', 'l'};
constexpr Lang kFil = {'f', 'i', 'l'};

// The languages with two codes: the old one, which Android's resources go by, and the one
// java.util.Locale and BCP 47 give them now.
constexpr std::pair<Lang, Lang> kOldAndNewCodes[] = {
    {{'i', 'w'}, {'h', 'e'}},
    {{'i', 'n'}, {'i', 'd'}},
    {{'j', 'i'}, {'y', 'i'}},
};

// ResourcesImpl.adjustLanguageTag: the language under its old code.
Lang oldCode(const Lang& lang) {
  for (const auto& [oldLang, newLang] : kOldAndNewCodes) {
    if (lang == newLang) return oldLang;
  }
  return lang;
}

// The language as a java.util.Locale holds it, under its new code.
Lang newCode(const Lang& lang) {
  for (const auto& [oldLang, newLang] : kOldAndNewCodes) {
    if (lang == oldLang) return newLang;
  }
  return lang;
}

// The locale of a Config alone.
struct Locale {
  Lang lang{};
  std::array<char, 4> region{};
  std::array<char, 4> script{};
  std::array<char, 8> variant{};

  auto fields() const { return std::tie(lang, region, script, variant); }
  bool operator==(const Locale& o) const { return fields() == o.fields(); }
  bool operator<(const Locale& o) const { return fields() < o.fields(); }
};

// As a java.util.Locale has it, which is how LocaleList compares locales.
Locale javaLocaleOf(const Config& c) { return {newCode(c.lang), c.region, c.script, c.variant}; }

// LocaleList.isPseudoLocale: en-XA and ar-XB, the locales of made-up text to test layouts with.
bool isPseudoLocale(const Locale& l) {
  if (l.script[0] != '\0' || l.variant[0] != '\0') return false;
  return (l.lang == kEn && l.region == std::array<char, 4>{'X', 'A'}) ||
         (l.lang == kAr && l.region == std::array<char, 4>{'X', 'B'});
}

// LocaleList.getLikelyScript: the script the locale names, or the one its language is most likely
// written in. Android asks ICU for that; this asks the tables Android matches resources by, which
// are made from ICU's.
detail::ScriptCode likelyScript(const Locale& l) {
  if (l.script[0] != '\0') return l.script;
  return detail::computeScript(detail::packLanguage(l.lang), detail::packRegion(l.region));
}

// LocaleList.matchesLanguageAndScript.
bool matchesLanguageAndScript(const Locale& supported, const Locale& desired) {
  if (supported == desired) return true;
  if (supported.lang != desired.lang) return false;
  if (isPseudoLocale(supported) || isPseudoLocale(desired)) return false;
  const detail::ScriptCode supportedScript = likelyScript(supported);
  if (supportedScript[0] == '\0') {
    // Nothing is known of the language: the regions must be the same, as before Android 7, unless
    // the table's names none.
    return supported.region[0] == '\0' || supported.region == desired.region;
  }
  return supportedScript == likelyScript(desired);
}

constexpr size_t kNoMatch = static_cast<size_t>(-1);

// LocaleList.findFirstMatchIndex.
size_t findFirstMatchIndex(const std::vector<Locale>& desired, const Locale& supported) {
  for (size_t i = 0; i < desired.size(); i++) {
    if (matchesLanguageAndScript(supported, desired[i])) return i;
  }
  return kNoMatch;
}

// LocaleList.computeFirstMatchIndex, with English taken to be supported: of the locales the user
// wants, which are more than one, the first that one of `supported` matches.
size_t computeFirstMatchIndex(const std::vector<Locale>& desired,
                              const std::set<Locale>& supported) {
  size_t best = findFirstMatchIndex(desired, Locale{kEn, {}, {'L', 'a', 't', 'n'}, {}});
  if (best == 0) return 0;
  for (const Locale& locale : supported) {
    const size_t index = findFirstMatchIndex(desired, locale);
    if (index == 0) return 0;
    if (index < best) best = index;
  }
  return best == kNoMatch ? 0 : best;
}

// The locales the values of a table are for, as AssetManager2::GetResourceLocales gives them to
// AssetManager.getNonSystemLocales and getLocales: with Tagalog as Filipino
// (ResTable_config::getBcp47Locale, canonicalizing).
struct TableLocales {
  std::set<Locale> app;     // of the packages other than android (kFrameworkPackageId)
  std::set<Locale> system;  // of the package android
};

// Goes through every value of the table, so each Resources makes it once for each revision of it.
TableLocales localesOf(const ResourceTable& table) {
  TableLocales locales;
  for (const Package& package : table.packages()) {
    std::set<Locale>& into = package.id == kFrameworkPackageId ? locales.system : locales.app;
    for (const TypeTable& type : package.types) {
      for (const Entry& entry : type.entries) {
        for (const Candidate& candidate : entry.candidates) {
          const Config& c = candidate.config;
          if (c.lang[0] == '\0') continue;
          Locale locale = javaLocaleOf(c);
          if (locale.lang == kTl) locale.lang = kFil;
          into.insert(locale);
        }
      }
    }
  }
  return locales;
}

// LocaleList.isPseudoLocalesOnly.
bool isPseudoLocalesOnly(const std::set<Locale>& locales) {
  for (const Locale& locale : locales) {
    if (!isPseudoLocale(locale)) return false;
  }
  return true;
}

// ResourcesImpl.updateConfiguration: the index of the one of `locales`, which are more than one,
// that the resources of a table of `available` locales are read in, or kNoMatch if the table has
// no locales but pseudo-locales, of the app's or the system's.
size_t chooseLocaleIndex(const std::vector<Config>& locales, const TableLocales& available) {
  const std::set<Locale>* supported = &available.app;
  std::set<Locale> all;
  if (isPseudoLocalesOnly(available.app)) {
    // No locales of the app's own, so the system's.
    all = available.app;
    all.insert(available.system.begin(), available.system.end());
    if (isPseudoLocalesOnly(all)) return kNoMatch;
    supported = &all;
  }
  std::vector<Locale> desired;
  desired.reserve(locales.size());
  for (const Config& locale : locales) desired.push_back(javaLocaleOf(locale));
  return computeFirstMatchIndex(desired, *supported);
}

// LocaleList.getIntersection: the indexes of those of `locales` that one of `supported` matches
// by language and script, in their order.
std::vector<size_t> intersection(const std::vector<Config>& locales,
                                 const std::vector<Config>& supported) {
  std::vector<size_t> out;
  for (size_t i = 0; i < locales.size(); i++) {
    const Locale desired = javaLocaleOf(locales[i]);
    for (const Config& s : supported) {
      if (matchesLanguageAndScript(javaLocaleOf(s), desired)) {
        out.push_back(i);
        break;
      }
    }
  }
  return out;
}

// ResTable_config::isBetterThanBeforeLocale: whether `a` is better than `b` for `device` by what
// comes before the locale, the mcc and mnc.
bool isBetterThanBeforeLocale(const Config& a, const Config& b, const Config& device) {
  if (a.mcc != 0 || a.mnc != 0 || b.mcc != 0 || b.mnc != 0) {
    if (a.mcc != b.mcc && device.mcc != 0) return a.mcc != 0;
    if (a.mnc != b.mnc && device.mnc != 0) return a.mnc != 0;
  }
  return false;
}

// The configuration setConfiguration makes of a device's state and the locale chosen for it, if
// there is one.
Config effectiveConfig(const Config& device, const Config* locale) {
  Config config = device;
  if (locale != nullptr) {
    config.lang = locale->lang;
    config.region = locale->region;
    config.script = locale->script;
    config.variant = locale->variant;
  }
  config.lang = oldCode(config.lang);
  if (config.sdkVersion == 0 && config.minorVersion == 0) {
    config.sdkVersion = static_cast<uint16_t>(kEmulatedSdkVersion);
    config.minorVersion = static_cast<uint16_t>(kEmulatedMinorVersion);
  }
  // ResourcesImpl.updateConfiguration gives the display its longer side as the width, however the
  // device is held, and AssetManager.setConfiguration takes no navigationHidden.
  if (config.screenWidth < config.screenHeight) std::swap(config.screenWidth, config.screenHeight);
  config.navHidden = NavHidden::Any;
  return config;
}

// `config` with the script of its locale, where it names none and the tables know one, which
// matches and isBetterThan otherwise work out for every value they are asked about.
Config withScript(const Config& config) {
  Config out = config;
  if (out.script[0] == 0) {
    out.script =
        detail::computeScript(detail::packLanguage(out.lang), detail::packRegion(out.region));
  }
  return out;
}

// The default locale of `config`, as ResourcesImpl gives it to AssetManager2: a locale alone,
// under its old code.
std::optional<Config> defaultLocaleOf(const LocaleConfig& config) {
  if (!config.defaultLocale) return std::nullopt;
  Config locale;
  locale.lang = oldCode(config.defaultLocale->lang);
  locale.region = config.defaultLocale->region;
  locale.script = config.defaultLocale->script;
  locale.variant = config.defaultLocale->variant;
  return locale;
}

// Whether a value is one that Android keeps as a map of values, a bag, and gives by its own calls.
bool isBag(const Value& value) {
  switch (value.kind()) {
    case ValueKind::Style:
    case ValueKind::Array:
    case ValueKind::Plurals:
    case ValueKind::AttrDecl: return true;
    default: return false;
  }
}

// ResourcesLock::serial of the next Resources::Impl. An address would not do, as that of one that
// is gone may be given to another.
uint64_t nextSerial() noexcept {
  static std::atomic<uint64_t> last{0};
  return ++last;
}

// Resources::generation as what is picked changes, in any of the Resources: one that no other has,
// until 2^32 of them have gone by.
uint32_t nextGeneration() noexcept {
  static std::atomic<uint32_t> last{0};
  return ++last;
}

bool isReference(const Value& value) { return value.kind() == ValueKind::Reference; }

// `own` merged with `parent` as AssetManager2::GetBag merges the items of a style with those of its
// parent: its own before the parent's of the same attribute, each of which takes the place of one.
// `item` makes a StyleBag::Item of one of `own`. Of three, it is the same which two are merged
// first.
template <typename Own, typename MakeItem>
std::vector<StyleBag::Item> mergeItems(const Own& own, const std::vector<StyleBag::Item>& parent,
                                       MakeItem item) {
  std::vector<StyleBag::Item> out;
  out.reserve(own.size() + parent.size());
  auto inherited = parent.begin();
  for (const auto& i : own) {
    while (inherited != parent.end() && inherited->attr < i.attr) out.push_back(*inherited++);
    out.push_back(item(i));
    if (inherited != parent.end() && inherited->attr == i.attr) ++inherited;
  }
  out.insert(out.end(), inherited, parent.end());
  return out;
}

// A style on the way from one to its parents, or what is no style at the end of it.
struct StyleLink {
  ResId id;
  const Package* package;
  const Style* style;  // nullptr for what is no style, which has no items
};

// The items of the first of the `count` styles at `links`, each the child of the next, the last of
// which inherits `parent`. By halves, as one after the other would copy the items of the last
// `count` times.
std::vector<StyleBag::Item> mergeStyles(const StyleLink* links, size_t count,
                                        const std::vector<StyleBag::Item>& parent) {
  if (count > 1) {
    const size_t half = count / 2;
    return mergeItems(mergeStyles(links, half, {}), mergeStyles(links + half, count - half, parent),
                      [](const StyleBag::Item& i) { return i; });
  }
  if (links->style == nullptr) return {};
  return mergeItems(links->style->items, parent, [&](const Style::Item& i) {
    return StyleBag::Item{i.attr, links->id, i.value, links->package};
  });
}

}  // namespace

const Candidate* bestCandidate(const Entry& entry, const Config& device) {
  const Candidate* best = nullptr;
  for (const Candidate& candidate : entry.candidates) {
    if (!matches(candidate.config, device)) continue;
    if (best == nullptr || isBetterThan(candidate.config, best->config, device)) best = &candidate;
  }
  return best;
}

struct Resources::Impl {
  explicit Impl(const ResourceTable& t) : table(t), tableRevision(t.revision()) {
    prepare(nullptr, 0, device);
    configs.swap(spareConfigs);
    matchConfigs.swap(spareMatchConfigs);
  }

  // Makes into `spareConfigs` effectiveConfig of `d` and each of the `n` locales at `l`, or of `d`
  // alone, and into `spareMatchConfigs` withScript of each: what a call makes before it changes
  // anything, so that one that throws leaves all as it was. They hold the configurations before
  // the last that changed them, so one that changes only the device has the room it needs, and
  // allocates nothing.
  void prepare(const Config* l, size_t n, const Config& d) {
    spareConfigs.clear();
    spareMatchConfigs.clear();
    if (n == 0) {
      spareConfigs.push_back(effectiveConfig(d, nullptr));
    } else {
      for (size_t i = 0; i < n; i++) spareConfigs.push_back(effectiveConfig(d, &l[i]));
    }
    for (const Config& config : spareConfigs) spareMatchConfigs.push_back(withScript(config));
    // The room the configurations before need to become the spare ones, which reserve() makes
    // without changing what they hold, if it throws.
    configs.reserve(spareConfigs.size());
    matchConfigs.reserve(spareMatchConfigs.size());
  }

  // Makes those prepare() made what the values are picked for, with the default locale
  // `newDefault`. That changes what is picked if the configurations, or the default locale they
  // are read with, are not those already, or the table has changed since.
  void commit(const std::optional<Config>& newDefault, uint64_t revision) noexcept {
    const bool sameDefault = newDefault == defaultLocale || spareConfigs.size() == 1;
    defaultLocale = newDefault;
    if (spareConfigs == configs && sameDefault && revision == tableRevision) return;
    configs.swap(spareConfigs);
    matchConfigs.swap(spareMatchConfigs);
    tableRevision = revision;
    clearCaches();
    generation = nextGeneration();
  }

  // ResourcesImpl.updateConfiguration, for the locales `of` given and the LocaleConfig `app`, with
  // Android's configuration's locales `before` the update, if `changed` is not already known to
  // be so: the locales the configuration has after it, and those the resources are read in,
  // which leave nothing changed if it throws but the locales of the table it keeps.
  struct Choice {
    std::vector<Config> configLocales;
    std::vector<Config> readIn;
  };

  Choice choose(const std::vector<Config>& of, const std::vector<Config>& before, bool changed,
                uint64_t revision, const LocaleConfig& app) {
    Choice out;
    changed = changed || of != before;
    out.configLocales = changed ? of : before;
    bool chosen = false;
    if (changed && of.size() > 1) {
      // Of the locales the app supports, those of the list, which the configuration is made of.
      if (app.defaultLocale) {
        for (const size_t i : intersection(of, app.supported)) out.readIn.push_back(of[i]);
        if (!out.readIn.empty()) {
          out.configLocales = out.readIn;
          chosen = true;
        }
      }
      if (!chosen) {
        if (!tableLocales || tableLocalesRevision != revision) {
          tableLocales = localesOf(table);
          tableLocalesRevision = revision;
        }
        const size_t index = chooseLocaleIndex(of, *tableLocales);
        if (index != kNoMatch) {
          out.readIn = {of[index]};
          chosen = true;
          // The one chosen first in the configuration, if it is not already.
          if (index != 0) {
            out.configLocales.clear();
            out.configLocales.push_back(of[index]);
            for (size_t i = 0; i < of.size(); i++) {
              if (i != index) out.configLocales.push_back(of[i]);
            }
          }
        }
      }
    }
    // Locales that are as they were, one, or a table of none but pseudo-locales: all of the
    // configuration's with a default locale, or its first.
    if (!chosen && !out.configLocales.empty()) {
      if (app.defaultLocale) {
        out.readIn = out.configLocales;
      } else {
        out.readIn = {out.configLocales.front()};
      }
    }
    return out;
  }

  // The locales the resources are read in at an update that gives the same locales as the last,
  // where nothing else has changed but the device: what choose() would make of them, without
  // allocating. Where they are the configuration's, as they are left, all of these or the first;
  // otherwise, as it would choose the same again, those it chose.
  std::pair<const Config*, size_t> sameAgain() const {
    if (locales != configLocales || locales.empty()) return {readIn.data(), readIn.size()};
    if (chosenWith.defaultLocale) return {configLocales.data(), configLocales.size()};
    return {configLocales.data(), 1};
  }

  // Makes `c` the choice, made with the LocaleConfig `with`, once prepare() has made its
  // configurations.
  void commitChoice(Choice& c, uint64_t revision, LocaleConfig& with) noexcept {
    configLocales.swap(c.configLocales);
    readIn.swap(c.readIn);
    chosenWith.supported.swap(with.supported);
    chosenWith.defaultLocale = with.defaultLocale;
    commit(defaultLocaleOf(chosenWith), revision);
  }

  // Takes in what the table has changed since the last call, as the packages it has added: what
  // was picked from it is gone. Android makes a new ResourcesImpl for new assets, which chooses
  // for the locales asked for as if given afresh and before it has a LocaleConfig, and is given
  // the app's after (ResourcesManager, Resources.setImpl), for the next update. So here: one
  // locale is chosen for the whole table, and the LocaleConfig waits for setConfiguration.
  void syncWithTable() {
    const uint64_t revision = table.revision();
    if (revision == tableRevision) return;
    LocaleConfig none;
    Choice c = choose(locales, {}, /*changed=*/true, revision, none);
    prepare(c.readIn.data(), c.readIn.size(), device);
    commitChoice(c, revision, none);
    stale = localeConfig.defaultLocale.has_value() || !localeConfig.supported.empty();
  }

  void clearCaches() {
    cache.clear();
    densityCaches.clear();
    bags.clear();
  }

  // AssetManager2::FindEntry: the value of `entry` for `matchConfigs` with the density `density`,
  // 0 being their own.
  const Candidate* find(const Entry& entry, uint16_t density) const {
    const Candidate* best = nullptr;
    bool bestHasLocale = false;
    for (const Config& config : matchConfigs) {
      Config overridden;
      const Config* desired = &config;
      if (density != 0 && density != config.density) {
        overridden = config;
        overridden.density = density;
        desired = &overridden;
      }
      const Candidate* found = bestCandidate(entry, *desired);
      // A locale of them for which no value matches has the resource found for none.
      if (found == nullptr) return nullptr;
      if (matchConfigs.size() == 1) return found;
      // A value without a locale is of the default locale, for the locale it is in.
      const bool hasLocale =
          found->config->lang[0] != '\0' || (defaultLocale && matches(*defaultLocale, config));
      if (best == nullptr || isBetterThanBeforeLocale(found->config, best->config, *desired) ||
          (!isBetterThanBeforeLocale(best->config, found->config, *desired) && hasLocale &&
           !bestHasLocale)) {
        best = found;
        bestHasLocale = hasLocale;
      }
    }
    return best;
  }

  // The value of `id` with the density `density`, 0 being their own, from the cache of that
  // density, where it is put the first time.
  const Candidate* pick(ResId id, uint16_t density) {
    const bool own = density == 0 || density == matchConfigs.front().density;
    std::unordered_map<ResId, const Candidate*>& kept = own ? cache : densityCaches[density];
    if (const auto it = kept.find(id); it != kept.end()) return it->second;
    const Entry* entry = table.entry(id);
    if (entry == nullptr) return nullptr;
    const Candidate* best = find(*entry, own ? 0 : density);
    kept.emplace(id, best);
    return best;
  }

  // AssetManager2::GetResource, with may_be_bag: a bag is given as a reference to itself. A
  // styleable, which aapt2 gives an id, is no resource to Android whatever its value, a
  // <declare-styleable> or a reference: aapt2 leaves the type out of the APK.
  std::optional<ResolvedValue> get(ResId id, uint16_t density) {
    const Package* package = table.package(packageId(id));
    const TypeTable* type = package != nullptr ? package->typeWithId(typeId(id)) : nullptr;
    if (type == nullptr || type->type == ResType::Styleable) return std::nullopt;
    const Candidate* picked = pick(id, density);
    if (picked == nullptr) return std::nullopt;
    return ResolvedValue{isBag(picked->value) ? Value::reference(id) : picked->value, package, id,
                         picked};
  }

  // AssetManager2::ResolveReference: what `value`, a reference, leads to.
  ResourcesLock::Followed follow(const Value& value) {
    constexpr int kMaxIterations = 20;
    ResourcesLock::Followed out{{value, nullptr, 0, nullptr}, false};
    ResId id = value.ref();
    for (int i = 0;; i++) {
      const std::optional<ResolvedValue> found = get(id, 0);
      if (!found) {
        out.value.id = id;
        out.broken = true;
        return out;
      }
      out.value = *found;
      if (!isReference(found->value) || found->value.ref() == id || i == kMaxIterations) return out;
      id = found->value.ref();
    }
  }

  // As ResourcesLock::bag.
  const StyleBag* bag(ResId id) {
    // The styles from `id` up to one that is kept already, that has no parent, or whose parent is
    // one of these. In a circle it goes on to the one at `mark`, past some a second time, which
    // adds nothing: what they have, the first time gives. `mark` moves to the last each time their
    // number doubles, so it comes to be in the circle, and stays there long enough to be met again.
    std::vector<StyleLink> chain;
    size_t mark = 0;
    const StyleBag* parent = nullptr;
    bool circular = false;
    for (ResId at = id;;) {
      if (const auto kept = bags.find(at); kept != bags.end()) {
        parent = &kept->second;
        break;
      }
      const std::optional<ResolvedValue> found = get(at, 0);
      if (!found || !isBag(found->candidate->value)) return nullptr;
      const Value& value = found->candidate->value;
      const Style* style =
          value.kind() == ValueKind::Style ? &found->package->styles[value.index()] : nullptr;
      chain.push_back({at, found->package, style});
      if (style == nullptr || style->parent == 0) break;
      at = style->parent;
      if (chain.size() == 2 * (mark + 1)) mark = chain.size() - 1;
      circular = chain[mark].id == at;
      if (circular) break;
    }
    if (chain.empty()) return parent;

    // The parents are kept too, from the last on, as other styles have them, but only until they
    // have kMaxUnasked items: each has all it inherits, so those of a long chain would take the
    // square of its length (#415). In framework/res the parents of a style have 3,195 at most. What
    // a circle gives a style hangs on where it is entered, so of one only the style asked for is
    // kept.
    constexpr size_t kMaxUnasked = size_t{1} << 16;
    const std::vector<StyleBag::Item> none;
    const auto keep = [&](size_t first, size_t count) {
      StyleBag next;
      next.isStyle = chain[first].style != nullptr;
      next.items = mergeStyles(&chain[first], count, parent != nullptr ? parent->items : none);
      parent = &bags.emplace(chain[first].id, std::move(next)).first->second;
    };
    size_t left = chain.size();
    for (size_t unasked = 0; !circular && left > 1 && unasked < kMaxUnasked;) {
      keep(--left, 1);
      unasked += parent->items.size();
    }
    keep(0, left);
    return parent;
  }

  const ResourceTable& table;
  const uint64_t serial = nextSerial();
  std::mutex mutex;             // guards all that follows
  uint64_t tableRevision;       // of the table as the choice, `configs` and `cache` were made of it
  Config device;                // as setConfiguration was given it
  std::vector<Config> locales;  // as setConfiguration was given them
  LocaleConfig localeConfig;    // as setLocaleConfig was given it
  LocaleConfig chosenWith;      // the last choice was made with: none after a table change
  // Whether `localeConfig` may not be the LocaleConfig of the last choice, which the next
  // setConfiguration takes in: as setLocaleConfig gives one, and as a table that changes has the
  // locales chosen without the app's.
  bool stale = false;
  std::vector<Config> configLocales;      // Android's configuration's, as the last choice left them
  std::vector<Config> readIn;             // of the last choice, which the resources are read in
  std::optional<Config> defaultLocale;    // defaultLocaleOf(chosenWith), which they are read with
  std::vector<Config> configs;            // effectiveConfig of those read in, one at least
  std::vector<Config> matchConfigs;       // withScript of each, which the values are picked by
  std::vector<Config> spareConfigs;       // as prepare() made them, or those before `configs`
  std::vector<Config> spareMatchConfigs;  // as prepare() made them, or those before
                                          // `matchConfigs`
  uint32_t generation = nextGeneration();
  std::unordered_map<ResId, const Candidate*> cache;  // of `configs`, in the table as it is
  // As `cache`, of `configs` with another density, by the density.
  std::unordered_map<uint16_t, std::unordered_map<ResId, const Candidate*>> densityCaches;
  // As `cache`, of the styles bag() was asked for, and some of their parents.
  std::unordered_map<ResId, StyleBag> bags;
  // The locales of the table at `tableLocalesRevision`, made when a choice first needs them.
  std::optional<TableLocales> tableLocales;
  uint64_t tableLocalesRevision = 0;
};

Resources::Resources(const ResourceTable& table) : impl_(std::make_unique<Impl>(table)) {}
Resources::~Resources() = default;
Resources::Resources(Resources&& other) noexcept = default;
Resources& Resources::operator=(Resources&& other) noexcept = default;

void Resources::setConfiguration(const Config& device, const std::vector<Config>& locales) {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  // A table that has changed is taken in first, as a call that reads would, so that what follows
  // is the same whether one came before or not.
  impl_->syncWithTable();
  const uint64_t tableRevision = impl_->tableRevision;
  if (locales == impl_->locales && !impl_->stale) {
    // The device alone: nothing is chosen again, and nothing allocated (#240), but by the first
    // call that, as one locale was chosen of the configuration's with a default, reads in all of
    // them, which needs room for them. No vector is so much as made here, as an empty one
    // allocates in MSVC's Debug library.
    const auto [l, n] = impl_->sameAgain();
    impl_->prepare(l, n, device);
    impl_->device = device;
    impl_->commit(impl_->defaultLocale, tableRevision);
    return;
  }
  // As ResourcesImpl.updateConfiguration, which compares the locales with those of its
  // configuration, as the last update left them.
  Impl::Choice c = impl_->choose(locales, impl_->configLocales, /*changed=*/false, tableRevision,
                                 impl_->localeConfig);
  std::vector<Config> copy = locales;
  LocaleConfig with = impl_->localeConfig;
  impl_->prepare(c.readIn.data(), c.readIn.size(), device);
  impl_->locales.swap(copy);
  impl_->device = device;
  impl_->commitChoice(c, tableRevision, with);
  impl_->stale = false;
}

void Resources::setLocaleConfig(const LocaleConfig& config) {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  // As ResourcesImpl.setLocaleConfig, which only keeps it for the next update.
  LocaleConfig copy = config;
  impl_->localeConfig.supported.swap(copy.supported);
  impl_->localeConfig.defaultLocale = copy.defaultLocale;
  impl_->stale = true;
}

Config Resources::configuration() const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  return impl_->configs.front();
}

uint32_t Resources::generation() const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  return impl_->generation;
}

const Candidate* Resources::candidate(ResId id, uint32_t* generation) const {
  return candidateForDensity(id, 0, generation);
}

const Candidate* Resources::candidateForDensity(ResId id, uint16_t density,
                                                uint32_t* generation) const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  if (generation != nullptr) *generation = impl_->generation;
  return impl_->pick(id, density);
}

std::optional<ResolvedValue> Resources::getValue(ResId id, uint16_t density, uint32_t* generation,
                                                 References references) const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  if (generation != nullptr) *generation = impl_->generation;
  std::optional<ResolvedValue> found = impl_->get(id, density);
  if (!found || isBag(found->candidate->value)) return std::nullopt;
  if (references == References::Keep || !isReference(found->value)) return found;
  const ResourcesLock::Followed followed = impl_->follow(found->value);
  return followed.broken ? std::nullopt : std::make_optional(followed.value);
}

std::optional<ResolvedValue> Resources::getQuantityText(ResId id, int32_t quantity,
                                                        uint32_t* generation) const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  if (generation != nullptr) *generation = impl_->generation;
  const std::optional<ResolvedValue> found = impl_->get(id, 0);
  if (!found || found->candidate->value.kind() != ValueKind::Plurals) return std::nullopt;
  const Plurals& plurals = found->package->plurals[found->candidate->value.index()];
  // AssetManager.getResourceBagText.
  const auto text = [&](Quantity of) -> std::optional<ResolvedValue> {
    const OptionalValue& value = plurals.items[static_cast<size_t>(of)];
    if (!value) return std::nullopt;
    ResolvedValue out{*value, found->package, 0, nullptr};
    if (isReference(*value)) {
      const ResourcesLock::Followed followed = impl_->follow(*value);
      if (followed.broken) return std::nullopt;
      out = followed.value;
    }
    // @null, a reference to 0, has the text "@0" there, and does not leave it to the other
    // quantity.
    if (out.value.kind() == ValueKind::Empty) return std::nullopt;
    return out;
  };
  std::optional<ResolvedValue> out = text(detail::selectQuantity(impl_->configs.front(), quantity));
  return out ? out : text(Quantity::Other);
}

std::optional<ResolvedValue> Resources::resolve(const Package& package, const Value& value,
                                                uint32_t* generation) const {
  const std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->syncWithTable();
  if (generation != nullptr) *generation = impl_->generation;
  if (!isReference(value)) return ResolvedValue{value, &package, 0, nullptr};
  const ResourcesLock::Followed followed = impl_->follow(value);
  return followed.broken ? std::nullopt : std::make_optional(followed.value);
}

const StyleBag::Item* StyleBag::find(ResId attr) const {
  const auto it = std::lower_bound(items.begin(), items.end(), attr,
                                   [](const Item& item, ResId id) { return item.attr < id; });
  return it != items.end() && it->attr == attr ? &*it : nullptr;
}

ResourcesLock::ResourcesLock(const Resources& resources)
    : impl_(*resources.impl_), lock_(impl_.mutex) {
  impl_.syncWithTable();
}

uint64_t ResourcesLock::serial() const { return impl_.serial; }

uint32_t ResourcesLock::generation() const { return impl_.generation; }

std::optional<ResolvedValue> ResourcesLock::get(ResId id) const { return impl_.get(id, 0); }

const StyleBag* ResourcesLock::bag(ResId id) const { return impl_.bag(id); }

ResourcesLock::Followed ResourcesLock::follow(const Value& reference) const {
  return impl_.follow(reference);
}

}  // namespace hydroid::res
