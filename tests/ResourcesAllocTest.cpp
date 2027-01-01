// What Resources allocates, as the operator new of this program counts it (#240): that a call
// that changes only the device does not go through the table again (#206), and that one whose
// allocation fails leaves all as it was. A program of its own, as hydroid-res-tests keeps the
// operator new of the sanitizers, which checks that each delete is of a new.

#include <gtest/gtest.h>
#include <pugixml.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid_res.h"

namespace {

// Allocations are counted while `counting`, from 0, and the one of the count `failing` throws.
std::atomic<bool> counting{false};
std::atomic<long> allocations{0};
std::atomic<long> failing{-1};
std::atomic<size_t> allocatedBytes{0};  // of all those counted, freed since or not
std::atomic<long> live{0};  // of all that operator new gave, counted or not, and not freed

// pugixml's allocations, which it makes with malloc but for these (#263): counted while
// `counting`, apart from operator new's, and the one of the count `pugiFailing` given no memory,
// which pugixml says by an empty node or false rather than by throwing.
std::atomic<long> pugiAllocations{0};
std::atomic<long> pugiFailing{-1};

void* pugiAllocate(size_t size) {
  if (counting.load() && pugiAllocations.fetch_add(1) == pugiFailing.load()) return nullptr;
  return std::malloc(size);
}
void pugiDeallocate(void* p) { std::free(p); }

// Before main, and before anything pugixml allocates, which pugiDeallocate frees all the same.
[[maybe_unused]] const bool kPugiCounted = [] {
  pugi::set_memory_management_functions(pugiAllocate, pugiDeallocate);
  return true;
}();

}  // namespace

// Out of line, as GCC's optimizer calls it a mismatch when it inlines one of them into a test
// (-Wmismatched-new-delete, #258): a free there of what a call to operator new gave, or a call to
// operator delete there of what a malloc gave. With neither inlined, it sees the calls pair up.
#if defined(__GNUC__)
#define HYDROID_OUT_OF_LINE __attribute__((noinline))
#else
#define HYDROID_OUT_OF_LINE
#endif

HYDROID_OUT_OF_LINE void* operator new(std::size_t size) {
  if (counting.load()) {
    if (allocations.fetch_add(1) == failing.load()) throw std::bad_alloc();
    allocatedBytes += size;
  }
  if (void* p = std::malloc(size == 0 ? 1 : size)) {
    live++;
    return p;
  }
  throw std::bad_alloc();
}
// Not counted: what asks for memory so does without it where there is none, as std::stable_sort
// does for its buffer in libstdc++, sorting in place instead, so that failing it fails nothing.
HYDROID_OUT_OF_LINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
  void* const p = std::malloc(size == 0 ? 1 : size);
  if (p) live++;
  return p;
}
HYDROID_OUT_OF_LINE void operator delete(void* p) noexcept {
  if (p) live--;
  std::free(p);
}
HYDROID_OUT_OF_LINE void operator delete(void* p, std::size_t) noexcept {
  if (p) live--;
  std::free(p);
}

namespace hydroid::res {
namespace {

using test::TempDir;

// The allocations `f` makes, of which the one `failAt` throws std::bad_alloc, if it is not -1.
template <typename F>
long allocationsOf(F&& f, long failAt = -1) {
  struct Stop {
    ~Stop() {
      counting = false;
      failing = -1;
    }
  } stop;
  allocations = 0;
  allocatedBytes = 0;
  failing = failAt;
  counting = true;
  f();
  return allocations.load();
}

// The allocations pugixml makes as `f` runs, of which the one `failAt` gets no memory, if it is
// not -1; operator new fails none.
template <typename F>
long pugiAllocationsOf(F&& f, long failAt = -1) {
  struct Stop {
    ~Stop() {
      counting = false;
      pugiFailing = -1;
    }
  } stop;
  pugiAllocations = 0;
  pugiFailing = failAt;
  counting = true;
  f();
  return pugiAllocations.load();
}

// Stops the test where the library allocates out of sight of what counts them, as a DLL does,
// which has its own `what`, operator new or pugixml: what is counted would then be nothing,
// whatever the library did.
#define REQUIRE_COUNTED_BY(n, what)                            \
  do {                                                         \
    if ((n) == 0) {                                            \
      if constexpr (HYDROID_SHARED_LIBRARY) {                  \
        GTEST_SKIP() << "the library has its own " << (what);  \
      } else {                                                 \
        FAIL() << "the library's allocations are not counted"; \
      }                                                        \
    }                                                          \
  } while (0)
#define REQUIRE_COUNTED(n) REQUIRE_COUNTED_BY(n, "operator new")

// The checked iterators of MSVC's Debug library allocate in constructors that are noexcept, as an
// empty vector's, so a failed allocation there ends the program, wherever it is made. The tests
// that fail one are left out of such a build, as MSVC finds the code after a skip unreachable.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
#define HYDROID_NOEXCEPT_ALLOCATES 1
#else
#define HYDROID_NOEXCEPT_ALLOCATES 0
#endif

Config dev(const std::string& qualifiers) {
  Config c = parseConfig(qualifiers).value_or(Config{});
  c.sdkVersion = 0;
  return c;
}

std::vector<Config> tags(const std::vector<const char*>& languageTags) {
  std::vector<Config> locales;
  for (const char* tag : languageTags) locales.push_back(parseLanguageTag(tag).value_or(Config{}));
  return locales;
}

// A res/ folder `name` of a string in values/ and each values-<qualifiers>/ of `folders`.
std::filesystem::path writePackage(const TempDir& dir, const std::vector<const char*>& folders,
                                   const std::string& name) {
  const std::filesystem::path res = dir.path() / name;
  std::vector<std::string> all = {"values"};
  for (const char* folder : folders) all.push_back(std::string("values-") + folder);
  for (const std::string& folder : all) {
    std::filesystem::create_directories(res / folder);
    std::ofstream(res / folder / "strings.xml", std::ios::binary)
        << "<resources><string name=\"where\">" << folder << "</string></resources>";
  }
  return res;
}

// The allocations of adding a package of writePackage, which are all the library's.
long addPackage(ResourceTable& table, const TempDir& dir, const std::vector<const char*>& folders,
                const std::string& name = "com.example", uint8_t id = kAppPackageId) {
  const std::filesystem::path res = writePackage(dir, folders, name);
  bool added = false;
  const long n = allocationsOf([&] { added = table.addPackage(res, name, id); });
  EXPECT_TRUE(added) << name;
  return n;
}

// The locale Resources chose, as a folder would name it.
std::string chosen(const Resources& resources) {
  Config c = resources.configuration();
  c.sdkVersion = c.minorVersion = 0;
  return toString(c);
}

TEST(ResourcesAllocations, OnlyTheDeviceChangingAllocatesNothing) {
  TempDir dir;
  ResourceTable table;
  REQUIRE_COUNTED(addPackage(table, dir, {"ko", "ja", "night"}));
  Resources resources(table);
  const std::vector<Config> frKo = tags({"fr-FR", "ko-KR"});
  const Config night = dev("night");
  const Config day = dev("land-notnight");

  // The first call goes through the table for its locales.
  EXPECT_GT(allocationsOf([&] { resources.setConfiguration(night, frKo); }), 0);
  EXPECT_EQ(chosen(resources), "ko-rKR-night");

  // Not those after it, of the same locales and table.
  EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(night, frKo); }), 0);
  EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(day, frKo); }), 0);
  EXPECT_EQ(chosen(resources), "ko-rKR-land-notnight");
}

// The same with the app's default locale, which has more than one locale read in (#199): the
// first call after their number has grown has the room for them too.
TEST(ResourcesAllocations, OnlyTheDeviceChangingAllocatesNothingForSeveralLocales) {
  TempDir dir;
  ResourceTable table;
  REQUIRE_COUNTED(addPackage(table, dir, {"ko", "ja", "night"}));
  Resources resources(table);
  LocaleConfig app;
  app.supported = tags({"fr", "ko", "ja"});
  app.defaultLocale = app.supported[0];
  resources.setLocaleConfig(app);
  const std::vector<Config> frKoJa = tags({"fr-FR", "ko-KR", "ja-JP"});
  const Config night = dev("night");
  const Config day = dev("land-notnight");

  EXPECT_GT(allocationsOf([&] { resources.setConfiguration(night, frKoJa); }), 0);
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
  EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(day, frKoJa); }), 0);
  EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(night, frKoJa); }), 0);
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
}

// The same once the table has changed and been taken in: without a LocaleConfig, nothing is left
// for the next call to choose; with one, the next call takes it in again, and those after it
// allocate nothing (#249).
TEST(ResourcesAllocations, OnlyTheDeviceChangingAllocatesNothingAfterATableChange) {
  for (const bool withLocaleConfig : {false, true}) {
    SCOPED_TRACE(withLocaleConfig);
    TempDir dir;
    ResourceTable table;
    REQUIRE_COUNTED(addPackage(table, dir, {"ko", "night"}));
    Resources resources(table);
    if (withLocaleConfig) {
      LocaleConfig app;
      app.supported = tags({"fr", "ko"});
      app.defaultLocale = app.supported[0];
      resources.setLocaleConfig(app);
    }
    const std::vector<Config> frKo = tags({"fr-FR", "ko-KR"});
    const Config night = dev("night");
    const Config day = dev("land-notnight");
    resources.setConfiguration(night, frKo);
    addPackage(table, dir, {"ja"}, "com.example.lib", 0x7e);
    EXPECT_GT(allocationsOf([&] { resources.generation(); }), 0);
    if (withLocaleConfig) {
      EXPECT_GT(allocationsOf([&] { resources.setConfiguration(day, frKo); }), 0);
    }
    EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(night, frKo); }), 0);
    EXPECT_EQ(allocationsOf([&] { resources.setConfiguration(day, frKo); }), 0);
  }
}

// A res/ folder of `count` styles, S0 and so on, each with an item of its own, <attr> a0 and so on,
// and each after the first the child of the one before.
void writeStyleChain(const TempDir& dir, int count) {
  std::string xml = "<resources>";
  for (int i = 0; i < count; i++) {
    const std::string n = std::to_string(i);
    xml += "<attr name=\"a" + n + "\"/><style name=\"S" + n + "\" parent=\"" +
           (i == 0 ? "" : "S" + std::to_string(i - 1)) + "\"><item name=\"a" + n + "\">" + n +
           "</item></style>";
  }
  dir.write("values/v.xml", xml + "</resources>");
}

// A style at the end of a long chain of parents takes memory by the length of the chain, not by its
// square, as each of them kept with all it inherits would: 257 MB of this one (#415).
TEST(ResourcesAllocations, AStyleOfALongChainTakesMemoryByItsLength) {
  constexpr int kStyles = 4000;
  TempDir dir;
  writeStyleChain(dir, kStyles);
  ResourceTable table;
  REQUIRE_COUNTED(allocationsOf(
      [&] { ASSERT_TRUE(table.addPackage(dir.path(), "com.example", kAppPackageId)); }));
  const ResId last =
      table.find("com.example", ResType::Style, "S" + std::to_string(kStyles - 1)).value_or(0);
  const Resources resources(table);
  Theme theme(resources);
  bool applied = false;
  allocationsOf([&] { applied = theme.applyStyle(last, true); });
  EXPECT_TRUE(applied);
  EXPECT_LT(allocatedBytes.load(), size_t{16} << 20);
  for (const int i : {0, 1, kStyles / 2, kStyles - 1}) {
    const std::optional<ResolvedValue> v =
        theme.attr(table.find("com.example", ResType::Attr, "a" + std::to_string(i)).value_or(0));
    ASSERT_TRUE(v) << i;
    EXPECT_EQ(v->value.intValue(), i);
  }
}

// An allocation that fails on the way through a long chain leaves what is right to keep: the same
// call again gives the style all it has.
TEST(ResourcesAllocations, AFailedAllocationInALongChainLeavesNothingWrong) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  constexpr int kStyles = 450;
  TempDir dir;
  writeStyleChain(dir, kStyles);
  ResourceTable table;
  REQUIRE_COUNTED(allocationsOf(
      [&] { ASSERT_TRUE(table.addPackage(dir.path(), "com.example", kAppPackageId)); }));
  std::vector<ResId> attrs;
  for (int i = 0; i < kStyles; i++) {
    attrs.push_back(table.find("com.example", ResType::Attr, "a" + std::to_string(i)).value_or(0));
  }
  const ResId last =
      table.find("com.example", ResType::Style, "S" + std::to_string(kStyles - 1)).value_or(0);
  // Not each of the more than a thousand, which all take the same few ways.
  long failed = 0;
  for (long failAt = 0;; failAt += 7) {
    const Resources resources(table);
    Theme theme(resources);
    bool threw = false;
    try {
      allocationsOf([&] { theme.applyStyle(last, true); }, failAt);
    } catch (const std::bad_alloc&) {
      threw = true;
    }
    if (!threw) break;
    failed++;
    ASSERT_TRUE(theme.applyStyle(last, true)) << failAt;
    const TypedArray array = obtainStyledAttributes(theme, nullptr, attrs);
    for (size_t i = 0; i < attrs.size(); i++) {
      ASSERT_EQ(array.getInt(i), static_cast<int32_t>(i)) << failAt;
    }
  }
  EXPECT_GT(failed, 100);
#endif
}

// For each allocation of a setConfiguration that chooses a locale, a call in which it fails:
// what Resources answers is as before, it keeps not the device of the call, and the same call
// again chooses.
TEST(ResourcesAllocations, AFailedChoiceLeavesAllAsItWas) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const Config night = dev("night");
  const Config day = dev("land-notnight");
  const std::vector<Config> fr = tags({"fr-FR"});
  const std::vector<Config> frKo = tags({"fr-FR", "ko-KR"});
  for (long failAt = 0;; failAt++) {
    SCOPED_TRACE(failAt);
    ResourceTable table;
    REQUIRE_COUNTED(addPackage(table, dir, {"ko"}));
    Resources resources(table);
    // One locale, which is not chosen: the table's are not gathered yet.
    resources.setConfiguration(night, fr);
    const Config before = resources.configuration();
    const uint32_t generation = resources.generation();

    bool threw = false;
    try {
      allocationsOf([&] { resources.setConfiguration(day, frKo); }, failAt);
    } catch (const std::bad_alloc&) {
      threw = true;
    }
    if (!threw) {
      EXPECT_GT(failAt, 0) << "the call allocates nothing";
      EXPECT_EQ(chosen(resources), "ko-rKR-land-notnight");
      break;
    }
    EXPECT_EQ(resources.configuration(), before);
    EXPECT_EQ(resources.generation(), generation);
    // Nor the device of the call, which a table that changes would be taken in for.
    addPackage(table, dir, {"night"}, "com.example.lib", 0x7e);
    EXPECT_EQ(chosen(resources), "fr-rFR-night");
    resources.setConfiguration(day, frKo);
    EXPECT_EQ(chosen(resources), "ko-rKR-land-notnight");
  }
#endif
}

// The same after a choice, which the table's locales are gathered for: a call in which an
// allocation fails keeps nothing of its choice, so the locales before, given again, are of the
// choice before.
TEST(ResourcesAllocations, AFailedChoiceKeepsTheChoiceBefore) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  ResourceTable table;
  REQUIRE_COUNTED(addPackage(table, dir, {"ko"}));
  const Config night = dev("night");
  const std::vector<Config> deFr = tags({"de-DE", "fr-FR"});  // de-DE, as the table has neither
  const std::vector<Config> deKo = tags({"de-DE", "ko-KR"});  // ko-KR
  for (long failAt = 0;; failAt++) {
    SCOPED_TRACE(failAt);
    Resources resources(table);
    resources.setConfiguration(night, deFr);
    EXPECT_EQ(chosen(resources), "de-rDE-night");

    bool threw = false;
    try {
      allocationsOf([&] { resources.setConfiguration(night, deKo); }, failAt);
    } catch (const std::bad_alloc&) {
      threw = true;
    }
    if (!threw) {
      EXPECT_GT(failAt, 0) << "the call allocates nothing";
      EXPECT_EQ(chosen(resources), "ko-rKR-night");
      break;
    }
    resources.setConfiguration(night, deFr);
    EXPECT_EQ(chosen(resources), "de-rDE-night");
  }
#endif
}

// The same where it is the table that has changed, which the next call to Resources takes in:
// one whose allocation fails leaves the change for the call after it.
TEST(ResourcesAllocations, AFailedChoiceForAChangedTableLeavesItToTheNextCall) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const Config night = dev("night");
  const std::vector<Config> frKo = tags({"fr-FR", "ko-KR"});
  for (long failAt = 0;; failAt++) {
    SCOPED_TRACE(failAt);
    ResourceTable table;
    REQUIRE_COUNTED(addPackage(table, dir, {"night"}));
    Resources resources(table);
    resources.setConfiguration(night, frKo);
    EXPECT_EQ(chosen(resources), "fr-rFR-night");
    const uint32_t generation = resources.generation();
    addPackage(table, dir, {"ko"}, "com.example.lib", 0x7e);

    bool threw = false;
    try {
      allocationsOf([&] { resources.generation(); }, failAt);
    } catch (const std::bad_alloc&) {
      threw = true;
    }
    // Taken in once, by the call or the one after it.
    EXPECT_EQ(resources.generation(), generation + 1);
    EXPECT_EQ(chosen(resources), "ko-rKR-night");
    if (!threw) {
      EXPECT_GT(failAt, 0) << "taking in the table allocates nothing";
      break;
    }
  }
#endif
}

// parseLocaleConfig, which reads one XML file, for each allocation it makes, failing it: what
// fails as expat reads the file throws std::bad_alloc out of it (#256). Every handler of expat is
// read: namespaces, elements with attributes, text and CDATA. It sees an exception that a handler
// keeps and load() does not throw again; one let through expat as well, as the expat it is built
// with unwinds, on MSVC and on CI's GCC alike. addPackage, which reads XML too, has a test of its
// own below.
TEST(ResourcesAllocations, AFailedAllocationAsXmlIsReadThrows) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  dir.write("locales_config.xml",
            "<locale-config xmlns:android=\"http://schemas.android.com/apk/res/android\" "
            "android:defaultLocale=\"ko\">\n"
            "  <locale android:name=\"en-US\"/> text <![CDATA[ <cdata> ]]>\n"
            "  <locale android:name=\"ko\"/>\n"
            "</locale-config>");
  const std::filesystem::path file = dir.path() / "locales_config.xml";
  std::optional<LocaleConfig> parsed;
  const long all = allocationsOf([&] { parsed = parseLocaleConfig(file); });
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->supported.size(), 2u);
  REQUIRE_COUNTED(all);
  long threw = 0;
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    try {
      allocationsOf([&] { parseLocaleConfig(file); }, failAt);
    } catch (const std::bad_alloc&) {
      threw++;
    }
  }
  // parseLocaleConfig recovers from none.
  EXPECT_EQ(threw, all);
#endif
}

// addPackage, for each allocation it makes, failing it: the std::bad_alloc leaves it, on GCC as
// well, where an allocation that failed in libstdc++'s directory_iterator, as the folders of res/
// were listed, ended the program (#262), and leaves the table as it was, with none of the names of
// the package it did not load (#257), and those of the package it held. The same call again loads
// the package. It has values, an XML file whose ids are read and a file copied as it is.
TEST(ResourcesAllocations, AFailedAllocationAsAPackageLoadsThrows) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const std::filesystem::path lib = writePackage(dir, {}, "com.example.lib");
  const std::filesystem::path res = writePackage(dir, {"ko", "night"}, "com.example");
  std::filesystem::create_directories(res / "layout");
  std::ofstream(res / "layout" / "main.xml", std::ios::binary)
      << "<LinearLayout xmlns:android=\"http://schemas.android.com/apk/res/android\" "
         "android:id=\"@+id/root\" android:text=\"@string/where\"/>";
  std::filesystem::create_directories(res / "raw");
  std::ofstream(res / "raw" / "data.bin", std::ios::binary) << "data";
  bool added = false;
  long all = 0;
  // The names of the package, with their ids.
  std::vector<std::pair<std::string, ResId> > names;
  {
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(lib, "com.example.lib", 0x7e));
    all = allocationsOf([&] { added = table.addPackage(res, "com.example", kAppPackageId); });
    ASSERT_TRUE(added);
    for (const TypeTable& type : table.package(kAppPackageId)->types) {
      for (const Entry& e : type.entries) {
        const ResId id = makeResId(kAppPackageId, type.id, e.id);
        names.emplace_back(*table.nameOf(id), id);
      }
    }
  }
  REQUIRE_COUNTED(all);
  ASSERT_GT(names.size(), 3u);  // so that some fail as the names are put in
  long threw = 0;
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(lib, "com.example.lib", 0x7e));
    const uint64_t revision = table.revision();
    const std::optional<ResId> libWhere = table.find("com.example.lib:string/where");
    ASSERT_TRUE(libWhere);
    const Package* libPackage = table.package(0x7e);
    try {
      allocationsOf([&] { table.addPackage(res, "com.example", kAppPackageId); }, failAt);
    } catch (const std::bad_alloc&) {
      threw++;
    }
    ASSERT_EQ(table.packages().size(), 1u);
    // Where it was, so that a pointer into the table from before the call is one still.
    EXPECT_EQ(table.package(0x7e), libPackage);
    EXPECT_EQ(table.packages()[0].name, "com.example.lib");
    EXPECT_EQ(table.revision(), revision);
    EXPECT_EQ(table.find("com.example.lib:string/where"), libWhere);
    for (const auto& [name, id] : names) EXPECT_FALSE(table.find(name)) << name;

    ASSERT_TRUE(table.addPackage(res, "com.example", kAppPackageId));
    EXPECT_NE(table.revision(), revision);
    for (const auto& [name, id] : names) EXPECT_EQ(table.find(name), id) << name;
  }
  // addPackage recovers from none.
  EXPECT_EQ(threw, all);
#endif
}

// And addHrt, for each allocation it makes, failing it: the table is as it was, and takes the file
// after. Also as it links the file again, to the library with another id.
TEST(ResourcesAllocations, AddHrtThatFailsLeavesTheTableAsItWas) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const std::filesystem::path lib = writePackage(dir, {}, "com.example.lib");
  dir.write("app/values/v.xml",
            "<resources><string name='a'>@*com.example.lib:string/where</string></resources>");
  dir.write("app/layout/main.xml", "<a b='1'><c>text</c></a>");
  const std::filesystem::path file = dir.path() / "app.hrt";
  ResourceTable first;
  ASSERT_TRUE(first.addPackage(lib, "com.example.lib", 0x7e));
  {
    ResourceTable compiled = first;
    std::vector<Diagnostic> errors;
    ASSERT_TRUE(compiled.addPackage(dir.path() / "app", "com.example", kAppPackageId, &errors))
        << errors.at(0);
    const std::string_view bytes = toHrt(*compiled.package("com.example"));
    dir.write("app.hrt", bytes);
  }
  ResourceTable another;
  ASSERT_TRUE(another.addPackage(lib, "com.example.lib", 0x7d));
  HrtOptions options;
  for (const bool relink : {false, true}) {
    SCOPED_TRACE(relink);
    options.relink = relink;
    const ResourceTable& before = relink ? another : first;
    long all = 0;
    {
      ResourceTable table = before;
      bool added = false;
      all = allocationsOf([&] { added = table.addHrt(file, options); });
      ASSERT_TRUE(added);
    }
    REQUIRE_COUNTED(all);
    long threw = 0;
    for (long failAt = 0; failAt < all; failAt++) {
      SCOPED_TRACE(failAt);
      ResourceTable table = before;
      const uint64_t revision = table.revision();
      try {
        allocationsOf([&] { table.addHrt(file, options); }, failAt);
      } catch (const std::bad_alloc&) {
        threw++;
      }
      ASSERT_EQ(table.packages().size(), 1u);
      EXPECT_EQ(table.revision(), revision);
      EXPECT_FALSE(table.find("com.example:string/a"));
      ASSERT_TRUE(table.addHrt(file, options));
      EXPECT_TRUE(table.find("com.example:string/a"));
    }
    EXPECT_EQ(threw, all);
  }
#endif
}

// The same of a .hrt file in memory, added and in the place of a package, in C++ and in C. Its
// bytes are released once, whatever fails, and are as they were.
TEST(ResourcesAllocations, BytesOfAHrtFileAreReleasedOnceWhateverFails) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const std::filesystem::path lib = writePackage(dir, {}, "com.example.lib");
  dir.write("app/values/v.xml",
            "<resources><string name='a'>@*com.example.lib:string/where</string></resources>");
  std::string bytes;
  {
    ResourceTable compiled;
    ASSERT_TRUE(compiled.addPackage(lib, "com.example.lib", 0x7e));
    ASSERT_TRUE(compiled.addPackage(dir.path() / "app", "com.example", kAppPackageId));
    bytes = toHrt(*compiled.package("com.example"));
  }
  struct Owner {
    ~Owner() { hydroid_res_table_destroy(table); }
    hydroid_res_table* table;
  };

  const auto failEach = [&](bool replace, bool relink, size_t off) {
    const std::string given = std::string(off, ' ') + bytes;
    const char* const data = given.data() + off;
    ASSERT_EQ(reinterpret_cast<uintptr_t>(data) % 8, off);
    const bool inPlace = off == 0 && !relink;
    const uint8_t id = relink ? 0x7d : 0x7e;  // 0x7e is the one that it was compiled with
    HrtOptions options;
    options.relink = relink;
    ResourceTable before;
    ASSERT_TRUE(before.addPackage(lib, "com.example.lib", id));
    const Owner beforeInC{hydroid_res_table_create()};
    ASSERT_NE(beforeInC.table, nullptr);
    ASSERT_EQ(hydroid_res_table_add_package(beforeInC.table, lib.u8string().c_str(),
                                            "com.example.lib", id),
              1);
    if (replace) {
      const std::shared_ptr<const void> lent(data, [](const void*) {});
      ASSERT_TRUE(before.addHrt(lent, bytes.size(), options));
      ASSERT_EQ(hydroid_res_table_add_hrt_data(beforeInC.table, data, bytes.size(), relink, nullptr,
                                               nullptr),
                1);
    }

    // Each makes the change once, with the allocation `failAt` failing if it is not -1, and returns
    // how many there are.
    const auto inCpp = [&](long failAt) {
      int released = 0;
      long made = 0;
      {
        ResourceTable table = before;
        const uint64_t revision = table.revision();
        std::shared_ptr<const void> mine(data, [&](const void*) { released++; });
        bool done = false;
        bool threw = false;
        try {
          made = allocationsOf(
              [&] {
                done = replace ? table.replaceHrt(std::move(mine), bytes.size(), options)
                               : table.addHrt(std::move(mine), bytes.size(), options);
              },
              failAt);
        } catch (const std::bad_alloc&) {
          threw = true;
        }
        EXPECT_EQ(done, failAt < 0);
        EXPECT_EQ(threw, failAt >= 0);
        EXPECT_EQ(table.revision() != revision, done);
        EXPECT_EQ(table.packages().size(), before.packages().size() + (done && !replace ? 1 : 0));
        EXPECT_EQ(released, done && inPlace ? 0 : 1);
      }
      EXPECT_EQ(released, 1);
      return made;
    };
    const auto inC = [&](long failAt, bool release) {
      int released = 0;
      long made = 0;
      {
        const Owner copy{hydroid_res_table_copy(beforeInC.table)};
        EXPECT_NE(copy.table, nullptr);
        if (!copy.table) return made;
        const auto change =
            replace ? hydroid_res_table_replace_hrt_data : hydroid_res_table_add_hrt_data;
        void (*const count)(void*) = [](void* n) { ++*static_cast<int*>(n); };
        int done = 0;
        made = allocationsOf(
            [&] {
              done = change(copy.table, data, bytes.size(), relink, release ? count : nullptr,
                            &released);
            },
            failAt);
        EXPECT_EQ(done, failAt < 0 ? 1 : 0);
        EXPECT_STREQ(hydroid_res_table_error(copy.table), done ? "" : "out of memory\n");
        EXPECT_EQ(hydroid_res_table_find(copy.table, "com.example:string/a", nullptr) != 0,
                  done || replace);
        EXPECT_EQ(released, !release || (done && inPlace) ? 0 : 1);
      }
      EXPECT_EQ(released, release ? 1 : 0);
      return made;
    };

    const long all = inCpp(-1);
    REQUIRE_COUNTED(all);
    for (long failAt = 0; failAt < all; failAt++) {
      SCOPED_TRACE(failAt);
      inCpp(failAt);
    }
    for (const bool release : {false, true}) {
      SCOPED_TRACE(release ? "in C" : "in C, copied");
      const long allInC = inC(-1, release);
      for (long failAt = 0; failAt < allInC; failAt++) {
        SCOPED_TRACE(failAt);
        inC(failAt, release);
      }
    }
    EXPECT_TRUE(given.compare(off, std::string::npos, bytes) == 0) << "the bytes were written to";
  };
  for (const bool replace : {false, true}) {
    for (const bool relink : {false, true}) {
      for (const size_t off : {0u, 1u}) {
        SCOPED_TRACE(std::string(replace ? "replace" : "add") + (relink ? ", relinked" : "") +
                     (off ? ", not aligned" : ""));
        failEach(replace, relink, off);
      }
    }
  }
#endif
}

// A library, an app that names it, and the .hrt file of another library to take its place.
struct Replacing {
  explicit Replacing(const TempDir& dir) : file(dir.path() / "lib.hrt") {
    const std::filesystem::path lib = writePackage(dir, {}, "com.example.lib");
    dir.write("app/values/v.xml",
              "<resources><string name='a'>@*com.example.lib:string/where</string></resources>");
    EXPECT_TRUE(before.addPackage(lib, "com.example.lib", 0x7e));
    EXPECT_TRUE(before.addPackage(dir.path() / "app", "com.example", kAppPackageId));
    dir.write("other/values/v.xml",
              "<resources><bool name='first'>true</bool><string name='where'>other</string>"
              "</resources>");
    ResourceTable other;
    EXPECT_TRUE(other.addPackage(dir.path() / "other", "com.example.lib", 0x7e));
    dir.write("lib.hrt", toHrt(*other.package(0x7e)));
  }

  ResourceTable before;
  std::filesystem::path file;
};

// And replaceHrt, removePackage and a copy in C, for each allocation they make.
TEST(ResourcesAllocations, ReplacingThatFailsLeavesTheTableAsItWas) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const Replacing of(dir);
  const auto failEach = [&](const auto& change, size_t packages) {
    long all = 0;
    {
      ResourceTable table = of.before;
      bool changed = false;
      all = allocationsOf([&] { changed = change(table); });
      ASSERT_TRUE(changed);
      EXPECT_EQ(table.packages().size(), packages);
    }
    REQUIRE_COUNTED(all);
    long threw = 0;
    for (long failAt = 0; failAt < all; failAt++) {
      SCOPED_TRACE(failAt);
      ResourceTable table = of.before;
      const uint64_t revision = table.revision();
      try {
        allocationsOf([&] { change(table); }, failAt);
      } catch (const std::bad_alloc&) {
        threw++;
      }
      ASSERT_EQ(table.packages().size(), 2u);
      EXPECT_EQ(table.revision(), revision);
      for (size_t i = 0; i < 2; i++) EXPECT_EQ(&table.packages()[i], &of.before.packages()[i]);
      EXPECT_TRUE(change(table));
      EXPECT_EQ(table.packages().size(), packages);
    }
    EXPECT_EQ(threw, all);
  };
  {
    SCOPED_TRACE("replaceHrt");
    failEach([&](ResourceTable& table) { return table.replaceHrt(of.file); }, 2);
  }
  {
    SCOPED_TRACE("removePackage");
    failEach([&](ResourceTable& table) { return table.removePackage("com.example"); }, 1);
  }

  struct Owner {
    ~Owner() { hydroid_res_table_destroy(table); }
    hydroid_res_table* table;
  };
  const Owner made{hydroid_res_table_create()};
  hydroid_res_table* const table = made.table;
  ASSERT_NE(table, nullptr);
  const std::string file = of.file.u8string();
  ASSERT_EQ(hydroid_res_table_add_hrt(table, file.c_str()), 1) << hydroid_res_table_error(table);
  Owner copy{nullptr};
  const long all = allocationsOf([&] { copy.table = hydroid_res_table_copy(table); });
  ASSERT_NE(copy.table, nullptr);
  REQUIRE_COUNTED(all);
  for (long failAt = 0; failAt < all; failAt++) {
    hydroid_res_table* failed = nullptr;
    allocationsOf([&] { failed = hydroid_res_table_copy(table); }, failAt);
    EXPECT_EQ(failed, nullptr) << failAt;
  }
  int removed = -1;
  allocationsOf([&] { removed = hydroid_res_table_remove_package(table, "com.example.lib"); }, 0);
  EXPECT_EQ(removed, 0);
  EXPECT_STREQ(hydroid_res_table_error(table), "out of memory\n");
  EXPECT_NE(hydroid_res_table_find(table, "com.example.lib:string/where", nullptr), 0u);
  EXPECT_EQ(hydroid_res_table_remove_package(table, "com.example.lib"), 1);
  EXPECT_STREQ(hydroid_res_table_error(table), "");
#endif
}

// A table whose package is replaced over and over, with a Resources and a Theme that read on, and
// one that goes from copy to copy, have no more in memory than after the first times.
TEST(ResourcesAllocations, ReplacingAgainAndAgainKeepsNothing) {
  TempDir dir;
  const Replacing of(dir);
  ResourceTable table = of.before;
  const Resources resources(table);
  Theme theme(resources);
  bool first = false;
  const long counted = allocationsOf([&] { first = table.replaceHrt(of.file); });
  ASSERT_TRUE(first);
  REQUIRE_COUNTED(counted);
  long after[2] = {};
  for (int i = 0; i < 100; i++) {
    bool replaced = false;
    {
      replaced = table.replaceHrt(of.file);
      ResourceTable copy = table;
      replaced = copy.replaceHrt(of.file) && replaced;
      table = copy;
    }
    ASSERT_TRUE(replaced);
    const std::optional<ResId> id = table.find("com.example:string/a");
    ASSERT_TRUE(id);
    EXPECT_TRUE(resources.getValue(*id));
    theme.attr(*id);
    if (i == 9) after[0] = live;
    if (i == 99) after[1] = live;
  }
  EXPECT_EQ(after[0], after[1]);
}

// What pugixml has no memory for as expat reads a file, which it says by an empty node or false,
// throws std::bad_alloc out of parseLocaleConfig too (#263), rather than give what it read of a
// tree with an element or an attribute left out. A long element name, attribute name, attribute
// value and text each take an allocation of their own, past one of pugixml's pages. Not for a DLL,
// whose pugixml is not this program's.
TEST(ResourcesAllocations, PugixmlWithoutMemoryAsXmlIsReadThrows) {
  TempDir dir;
  const std::string filler(40000, 'x');
  dir.write("locales_config.xml",
            "<locale-config xmlns:android=\"http://schemas.android.com/apk/res/android\" "
            "android:defaultLocale=\"ko\" " +
                filler + "=\"name\" note=\"" + filler + "\">\n  <locale android:name=\"en-US\"/> " +
                filler + " <![CDATA[ <cdata> ]]>\n  <" + filler +
                "/>\n  <locale android:name=\"ko\"/>\n</locale-config>");
  const std::filesystem::path file = dir.path() / "locales_config.xml";
  std::optional<LocaleConfig> parsed;
  const long all = pugiAllocationsOf([&] { parsed = parseLocaleConfig(file); });
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->supported.size(), 2u);
  REQUIRE_COUNTED_BY(all, "pugixml");
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    EXPECT_THROW(pugiAllocationsOf([&] { parseLocaleConfig(file); }, failAt), std::bad_alloc);
  }
}

// And addPackage does not take such a tree as the file (#263): a layout whose @+id are read out of
// its attributes fails, rather than load without them.
TEST(ResourcesAllocations, PugixmlWithoutMemoryFailsAddPackage) {
  TempDir dir;
  const std::string filler(40000, 'x');
  dir.write("res/values/strings.xml",
            "<resources><string name=\"s\">" + filler + "</string></resources>");
  dir.write("res/layout/main.xml",
            "<LinearLayout xmlns:android=\"http://schemas.android.com/apk/res/android\" "
            "android:id=\"@+id/root\" android:tag=\"" +
                filler + "\">\n  <TextView android:id=\"@+id/text\"/>\n</LinearLayout>");
  const std::filesystem::path res = dir.path() / "res";
  long all = 0;
  {
    ResourceTable table;
    bool added = false;
    all = pugiAllocationsOf([&] { added = table.addPackage(res, "com.example", 0x7f); });
    ASSERT_TRUE(added);
    ASSERT_TRUE(table.find("com.example:id/text"));
  }
  REQUIRE_COUNTED_BY(all, "pugixml");
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    ResourceTable table;
    bool added = false;
    try {
      pugiAllocationsOf([&] { added = table.addPackage(res, "com.example", 0x7f); }, failAt);
    } catch (const std::bad_alloc&) {
    }
    EXPECT_FALSE(added);
    EXPECT_TRUE(table.packages().empty());
  }
}

// The C API (#203), for each allocation its calls make, failing it: no exception leaves a C
// function, and one that fails says so and leaves what it would have written as it was. The table
// changes before each call that reads the configuration, so that each takes the change in, if the
// package loaded.
TEST(ResourcesAllocations, NoExceptionLeavesTheCApi) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  const std::string framework = writePackage(dir, {}, "android").u8string();
  const std::string app = writePackage(dir, {"night"}, "com.example").u8string();
  dir.write("com.example/values/to.xml",
            "<resources><string name=\"to\">@string/where</string>"
            "<array name=\"list\"><item>@string/where</item></array></resources>");
  const std::string lib = writePackage(dir, {"ko"}, "com.example.lib").u8string();
  // Made here, as an allocation of the test that fails would throw from it.
  const std::vector<std::string> libs = {"com.example.lib0", "com.example.lib1", "com.example.lib2",
                                         "com.example.lib3", "com.example.lib4", "com.example.lib5",
                                         "com.example.lib6"};
  const char* locales[] = {"fr-FR", "ko-KR"};
  hydroid_res_config device{};
  device.ui_mode_night = 2;

  int failures = 0;  // of the calls, in one run
  // How often each of these said -1, in all the runs.
  int noConfigurationSet = 0;
  int noConfiguration = 0;
  int noGeneration = 0;
  int noClear = 0;
  int noArray = 0;
  const auto failed = [&](int result, int& times) {
    if (result == 1) return false;
    failures++;
    times++;
    EXPECT_EQ(result, -1);
    return true;
  };
  const auto run = [&] {
    failures = 0;
    hydroid_res_table* table = hydroid_res_table_create();
    if (!table) {
      failures++;
      return;
    }
    // One that fails says why, and leaves the package out (#274).
    const auto check = [&](int added, const char* name) {
      if (added == 1) return;
      failures++;
      EXPECT_EQ(added, 0) << name;
      EXPECT_STREQ(hydroid_res_table_error(table), "out of memory\n");
      EXPECT_EQ(hydroid_res_table_find(table, "@string/where", name), 0u) << name;
    };
    const auto add = [&](const std::string& res, const char* name, uint8_t id) {
      check(hydroid_res_table_add_package(table, res.c_str(), name, id), name);
    };
    check(hydroid_res_table_add_framework(table, framework.c_str()), "android");
    add(app, "com.example", 0x7f);
    hydroid_res_resources* resources = hydroid_res_resources_create(table);
    if (!resources) {
      failures++;
      hydroid_res_table_destroy(table);
      return;
    }
    failed(hydroid_res_resources_set_configuration(resources, &device, locales, 2),
           noConfigurationSet);
    const uint32_t where = hydroid_res_table_find(table, "com.example:string/where", nullptr);
    const uint32_t to = hydroid_res_table_find(table, "com.example:string/to", nullptr);
    const uint32_t list = hydroid_res_table_find(table, "com.example:array/list", nullptr);

    const auto change = [&](size_t n) {
      add(lib, libs[n].c_str(), static_cast<uint8_t>(0x70 + n));
    };
    change(0);
    hydroid_res_value value;
    value.kind = HYDROID_RES_VALUE_BOOL;
    uint32_t generation = 0xdead;
    if (hydroid_res_resources_value(resources, where, &value, &generation) == -1) {
      failures++;
      EXPECT_EQ(value.kind, HYDROID_RES_VALUE_BOOL);
      EXPECT_EQ(generation, 0xdeadu);
    }
    change(1);
    if (hydroid_res_resources_value_for_density(resources, where, 480, &value, nullptr) == -1) {
      failures++;
    }
    change(2);
    hydroid_res_config config;
    config.mcc = 0xdead;
    if (failed(hydroid_res_resources_configuration(resources, &config), noConfiguration)) {
      EXPECT_EQ(config.mcc, 0xdead);
    }
    change(3);
    generation = 0xdead;
    if (failed(hydroid_res_resources_generation(resources, &generation), noGeneration)) {
      EXPECT_EQ(generation, 0xdeadu);
    }
    change(4);
    // Both what `to` holds and what it leads to are kept as they are picked, which allocates.
    value.kind = HYDROID_RES_VALUE_BOOL;
    uint32_t resolved = 0xdead;
    generation = 0xdead;
    const int found =
        hydroid_res_resources_resolved_value(resources, to, 0, &value, &resolved, &generation);
    if (found == -1) {
      failures++;
      EXPECT_EQ(value.kind, HYDROID_RES_VALUE_BOOL);
      EXPECT_EQ(resolved, 0xdeadu);
      EXPECT_EQ(generation, 0xdeadu);
    } else if (to != 0) {
      EXPECT_EQ(found, 1);
      EXPECT_EQ(value.kind, HYDROID_RES_VALUE_STRING);
      // `where` is 0 if it was the call that looks for it that failed.
      if (where != 0) {
        EXPECT_EQ(resolved, where);
      }
    } else {
      EXPECT_EQ(found, 0);
      EXPECT_EQ(value.kind, HYDROID_RES_VALUE_NULL);
      EXPECT_EQ(resolved, 0u);
    }
    hydroid_res_theme* theme = hydroid_res_theme_create(resources);
    change(5);
    if (theme) {
      failed(hydroid_res_theme_clear(theme), noClear);
    } else {
      failures++;
    }
    hydroid_res_theme_destroy(theme);
    change(6);
    // `list` is 0 if the package, or the call that looks for it, failed.
    if (list != 0) {
      hydroid_res_typed_array* array = nullptr;
      generation = 0xdead;
      if (failed(hydroid_res_resources_obtain_typed_array(resources, list, &array, &generation),
                 noArray)) {
        EXPECT_EQ(array, nullptr);
        EXPECT_EQ(generation, 0xdeadu);
      }
      hydroid_res_typed_array_destroy(array);
    }
    hydroid_res_resources_destroy(resources);
    hydroid_res_table_destroy(table);
  };

  const long all = allocationsOf(run);
  REQUIRE_COUNTED(all);
  EXPECT_EQ(failures, 0) << "a call fails with no allocation failing";
  int failedRuns = 0;
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    EXPECT_NO_THROW(allocationsOf(run, failAt));
    failedRuns += failures > 0;
  }
  // Each call allocates, and one of them fails with each allocation that does.
  EXPECT_GT(failedRuns, 0);
  EXPECT_GT(noConfigurationSet, 0);
  EXPECT_GT(noConfiguration, 0);
  EXPECT_GT(noGeneration, 0);
  EXPECT_GT(noClear, 0);
  EXPECT_GT(noArray, 0);
#endif
}

// The LocaleConfig of an app through the C API (#466), for each allocation it makes, failing it: a
// read that fails says why and leaves the languages that were there, whole.
TEST(ResourcesAllocations, TheCApiKeepsALocaleConfigWithoutMemoryForAnother) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  // Tags longer than a std::string holds in itself, so that each allocates.
  const std::string open =
      "<locale-config xmlns:android=\"http://schemas.android.com/apk/res/android\" ";
  dir.write("res/xml/a.xml", open +
                                 "android:defaultLocale=\"@string/a\"><locale "
                                 "android:name=\"zzz-Latn-US-abcdefgh\"/></locale-config>");
  dir.write("res/xml/b.xml", open +
                                 "android:defaultLocale=\"yyy-Latn-US-abcdefgh\"><locale "
                                 "android:name=\"yyy-Latn-US-abcdefgh\"/></locale-config>");
  dir.write("res/values/v.xml",
            "<resources><string name=\"a\">zzz-Latn-US-abcdefgh</string></resources>");
  const std::string res = (dir.path() / "res").u8string();
  const std::string file = (dir.path() / "res" / "xml" / "b.xml").u8string();
  hydroid_res_table* table = hydroid_res_table_create();
  ASSERT_NE(table, nullptr);
  ASSERT_EQ(hydroid_res_table_add_package(table, res.c_str(), "com.example", 0x7f), 1)
      << hydroid_res_table_error(table);
  const uint32_t id = hydroid_res_table_find(table, "com.example:xml/a", nullptr);

  int failures = 0;  // in one run
  int notCreated = 0;
  int notRead = 0;
  int notSet = 0;
  const auto run = [&] {
    failures = 0;
    hydroid_res_resources* resources = hydroid_res_resources_create(table);
    hydroid_res_locale_config* config = hydroid_res_locale_config_create();
    if (resources && config) {
      const char* language = nullptr;  // of the last that was read
      const auto check = [&](int read, const char* next) {
        if (read == 1) {
          language = next;
          EXPECT_STREQ(hydroid_res_locale_config_error(config), "");
        } else {
          failures++;
          notRead++;
          EXPECT_EQ(read, 0);
          EXPECT_STREQ(hydroid_res_locale_config_error(config), "out of memory\n");
        }
        ASSERT_EQ(hydroid_res_locale_config_count(config), language ? 1u : 0u);
        EXPECT_STREQ(hydroid_res_locale_config_locale(config, 0), language);
        EXPECT_STREQ(hydroid_res_locale_config_default_locale(config), language);
      };
      check(hydroid_res_locale_config_read_resource(config, resources, id), "zzz-Latn-US-abcdefgh");
      check(hydroid_res_locale_config_read_file(config, file.c_str()), "yyy-Latn-US-abcdefgh");
      const int set = hydroid_res_resources_set_locale_config(resources, config);
      if (set != 1) {
        failures++;
        notSet++;
        EXPECT_EQ(set, -1);
      }
    } else {
      failures++;
      notCreated += config == nullptr;
    }
    hydroid_res_locale_config_destroy(config);
    hydroid_res_resources_destroy(resources);
  };
  const long all = allocationsOf(run);
  EXPECT_EQ(failures, 0) << "a call fails with no allocation failing";
  if (all == 0) hydroid_res_table_destroy(table);
  REQUIRE_COUNTED(all);
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    EXPECT_NO_THROW(allocationsOf(run, failAt));
  }
  EXPECT_GT(notCreated, 0);
  EXPECT_GT(notRead, 0);
  EXPECT_GT(notSet, 0);
  hydroid_res_table_destroy(table);
#endif
}

// hydroid_res_table_add_package of a folder with a string too large for an APK, for each allocation
// it makes, failing it (#394): it is 1 if the table holds the package, though there was no memory
// for the text that tells of the string, and 0 if not. That text is given whole or not at all.
TEST(ResourcesAllocations, TheCApiSaysItLoadedWithoutMemoryForWhatItTells) {
#if HYDROID_NOEXCEPT_ALLOCATES
  GTEST_SKIP() << "the checked iterators allocate where they cannot throw";
#else
  TempDir dir;
  dir.write("values/strings.xml",
            "<resources><string name=\"s\">" + std::string(32768, 'x') + "</string></resources>");
  const std::string res = dir.path().u8string();
  int added = 0;
  bool found = false;
  std::string error;
  const auto run = [&](long failAt) {
    hydroid_res_table* table = hydroid_res_table_create();
    const long n = allocationsOf(
        [&] { added = hydroid_res_table_add_package(table, res.c_str(), "com.example", 0x7f); },
        failAt);
    found = hydroid_res_table_find(table, "com.example:string/s", nullptr) != 0;
    error = hydroid_res_table_error(table);
    hydroid_res_table_destroy(table);
    return n;
  };

  const long all = run(-1);
  EXPECT_EQ(added, 1);
  EXPECT_TRUE(found);
  const std::string whole = error;
  EXPECT_NE(whole.find("STRING_TOO_LARGE"), std::string::npos) << whole;
  REQUIRE_COUNTED(all);
  int untold = 0;  // the runs that loaded it, but could not tell
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    run(failAt);
    EXPECT_EQ(added, found ? 1 : 0);
    if (added == 1 && error == whole) continue;
    EXPECT_EQ(error, "out of memory\n");
    untold += added;
  }
  EXPECT_GT(untold, 0);
#endif
}

// And hydroid_res_table_add_package, where pugixml has no memory (#274): 0, "out of memory", and
// the table holds what it held, the package loaded before and none of the one that failed. Fails
// none of operator new's allocations, so it runs in MSVC's Debug build too.
TEST(ResourcesAllocations, PugixmlWithoutMemoryFailsTheCApi) {
  TempDir dir;
  const std::string lib = writePackage(dir, {}, "com.example.lib").u8string();
  const std::string filler(40000, 'x');
  dir.write("res/layout/main.xml",
            "<LinearLayout xmlns:android=\"http://schemas.android.com/apk/res/android\" "
            "android:id=\"@+id/root\" android:tag=\"" +
                filler + "\">\n  <TextView android:id=\"@+id/text\"/>\n</LinearLayout>");
  const std::string res = (dir.path() / "res").u8string();
  long all = 0;
  {
    hydroid_res_table* table = hydroid_res_table_create();
    ASSERT_NE(table, nullptr);
    ASSERT_EQ(hydroid_res_table_add_package(table, lib.c_str(), "com.example.lib", 0x7e), 1);
    int added = 0;
    all = pugiAllocationsOf(
        [&] { added = hydroid_res_table_add_package(table, res.c_str(), "com.example", 0x7f); });
    EXPECT_EQ(added, 1);
    EXPECT_NE(hydroid_res_table_find(table, "com.example:id/text", nullptr), 0u);
    hydroid_res_table_destroy(table);
  }
  REQUIRE_COUNTED_BY(all, "pugixml");
  for (long failAt = 0; failAt < all; failAt++) {
    SCOPED_TRACE(failAt);
    hydroid_res_table* table = hydroid_res_table_create();
    ASSERT_NE(table, nullptr);
    ASSERT_EQ(hydroid_res_table_add_package(table, lib.c_str(), "com.example.lib", 0x7e), 1);
    const uint32_t where = hydroid_res_table_find(table, "com.example.lib:string/where", nullptr);
    ASSERT_NE(where, 0u);
    int added = 1;
    pugiAllocationsOf(
        [&] { added = hydroid_res_table_add_package(table, res.c_str(), "com.example", 0x7f); },
        failAt);
    EXPECT_EQ(added, 0);
    EXPECT_STREQ(hydroid_res_table_error(table), "out of memory\n");
    EXPECT_EQ(hydroid_res_table_find(table, "com.example:id/text", nullptr), 0u);
    EXPECT_EQ(hydroid_res_table_find(table, "com.example.lib:string/where", nullptr), where);
    hydroid_res_table_destroy(table);
  }
}

}  // namespace
}  // namespace hydroid::res
