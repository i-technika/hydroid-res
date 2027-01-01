// Resources: the configuration it makes of a device's and the user's languages, as Android's
// ResourcesImpl and LocaleList do, the values it picks from a table, and how long it keeps them.

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "TempDir.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Version.h"

namespace hydroid::res {
namespace {

using test::TempDir;

Config cfg(const std::string& qualifiers) {
  const std::optional<Config> c = parseConfig(qualifiers);
  EXPECT_TRUE(c) << qualifiers;
  return c.value_or(Config{});
}

// The state of a device of those qualifiers, without the version a folder of them would have.
Config dev(const std::string& qualifiers) {
  Config c = cfg(qualifiers);
  c.sdkVersion = 0;
  return c;
}

std::vector<Config> tags(const std::vector<const char*>& languageTags) {
  std::vector<Config> locales;
  for (const char* tag : languageTags) {
    const std::optional<Config> locale = parseLanguageTag(tag);
    EXPECT_TRUE(locale) << tag;
    locales.push_back(locale.value_or(Config{}));
  }
  return locales;
}

// Adds a package whose string "where" says which folder it was taken from, with a value in
// values/ and in each values-<qualifiers>/ of `folders`.
void addPackage(ResourceTable& table, const TempDir& dir, const std::vector<const char*>& folders,
                const std::string& name = "com.example", uint8_t id = kAppPackageId) {
  const std::filesystem::path res = dir.path() / name;
  const auto write = [&](const std::string& folder, const std::string& text) {
    std::filesystem::create_directories(res / folder);
    std::ofstream(res / folder / "strings.xml", std::ios::binary)
        << "<resources><string name=\"where\">" << text << "</string></resources>";
  };
  write("values", "default");
  for (const char* folder : folders) write(std::string("values-") + folder, folder);
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(res, name, id, &errors))
      << (errors.empty() ? "" : errors[0].message);
}

// The folder Resources takes "where" from.
std::string where(const Resources& resources, const ResourceTable& table,
                  const std::string& package = "com.example") {
  const std::optional<ResId> id = table.find(package, ResType::String, "where");
  if (!id) return "no resource";
  const Candidate* c = resources.candidate(*id);
  if (c == nullptr) return "none";
  return std::string(table.package(package)->strings.at(c->value.index()));
}

// Whether `candidate` is one of the values `table` holds now for `id`, and not one of a table that
// is gone, which may read as one of these when its memory has not been taken again.
bool isOfTheTable(const Candidate* candidate, const ResourceTable& table, ResId id) {
  const Entry* entry = table.entry(id);
  if (entry == nullptr) return false;
  for (const Candidate& c : entry->candidates) {
    if (&c == candidate) return true;
  }
  return false;
}

// The locale Resources chose, as a folder would name it.
std::string chosen(const Resources& resources) {
  Config c = resources.configuration();
  c.sdkVersion = c.minorVersion = 0;
  return toString(c);
}

TEST(Resources, DefaultConfigurationTakesTheDefaultValues) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "night", "v21", "v38"});
  const Resources resources(table);
  EXPECT_EQ(resources.configuration().sdkVersion, kEmulatedSdkVersion);
  EXPECT_EQ(resources.configuration().minorVersion, kEmulatedMinorVersion);
  // Of the default and v21, which both match, the higher version.
  EXPECT_EQ(where(resources, table), "v21");
}

// A density never keeps a value from matching (ResTable_config::match has no test of it), and the
// default configuration asks for none, which isBetterThan takes as medium.
TEST(Resources, DefaultConfigurationTakesValuesOfADensity) {
  const auto pick = [](const std::vector<const char*>& folders, bool withDefault) {
    TempDir dir;
    ResourceTable table;
    const std::filesystem::path res = dir.path() / "res";
    const auto write = [&](const std::string& folder, const std::string& text) {
      std::filesystem::create_directories(res / folder);
      std::ofstream(res / folder / "strings.xml", std::ios::binary)
          << "<resources><string name=\"where\">" << text << "</string></resources>";
    };
    if (withDefault) write("values", "default");
    for (const char* folder : folders) write(std::string("values-") + folder, folder);
    EXPECT_TRUE(table.addPackage(res, "com.example", kAppPackageId));
    const Resources resources(table);
    return where(resources, table);
  };
  // anydpi before all. mdpi is asked for, and no density is mdpi too: values-mdpi/ is as good as
  // values/ and comes after it in the table, so it is taken. And none before another density.
  EXPECT_EQ(pick({"anydpi", "mdpi", "hdpi"}, true), "anydpi");
  EXPECT_EQ(pick({"mdpi"}, true), "mdpi");
  EXPECT_EQ(pick({"mdpi", "hdpi"}, true), "mdpi");
  EXPECT_EQ(pick({"hdpi", "ldpi"}, true), "default");
  // And where there is no value without one, a value of a density all the same.
  for (const char* density : {"ldpi", "hdpi", "xxhdpi", "nodpi"}) {
    SCOPED_TRACE(density);
    EXPECT_EQ(pick({density}, false), density);
  }
  // Not so the qualifiers of the screen, which the default configuration has none of.
  EXPECT_EQ(pick({"sw1dp"}, false), "none");
  EXPECT_EQ(pick({"small"}, false), "none");
}

TEST(Resources, PicksForTheConfiguration) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "night", "land", "sw600dp"});
  Resources resources(table);

  resources.setConfiguration(dev("ko-rKR-port-night"));
  EXPECT_EQ(where(resources, table), "ko");
  resources.setConfiguration(dev("en-rUS-port-night"));
  EXPECT_EQ(where(resources, table), "night");
  resources.setConfiguration(dev("en-rUS-sw720dp-land-night"));
  EXPECT_EQ(where(resources, table), "sw600dp");
  resources.setConfiguration(dev("en-rUS-port"));
  EXPECT_EQ(where(resources, table), "default");
}

TEST(Resources, NoCandidateForAnUnknownId) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {});
  const Resources resources(table);
  EXPECT_EQ(resources.candidate(0), nullptr);
  EXPECT_EQ(resources.candidate(makeResId(0x7f, 0x7f, 0)), nullptr);
  EXPECT_EQ(resources.candidate(makeResId(0x01, 1, 0)), nullptr);
}

TEST(Resources, NoCandidateWhereNoValueMatches) {
  TempDir dir;
  ResourceTable table;
  const std::filesystem::path res = dir.path() / "res";
  std::filesystem::create_directories(res / "values-land");
  std::ofstream(res / "values-land" / "strings.xml")
      << "<resources><string name=\"where\">land</string></resources>";
  ASSERT_TRUE(table.addPackage(res, "com.example", kAppPackageId));
  Resources resources(table);
  resources.setConfiguration(dev("port"));
  EXPECT_EQ(where(resources, table), "none");
  resources.setConfiguration(dev("land"));
  EXPECT_EQ(where(resources, table), "land");
}

TEST(Resources, VersionOfTheDevice) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"v21", "v37", "v37.1", "v37.2", "v37.3", "v38"});
  Resources resources(table);

  // A device that gives none is of 37.2, kEmulatedSdkVersion and kEmulatedMinorVersion.
  resources.setConfiguration(dev("port"));
  EXPECT_EQ(resources.configuration().sdkVersion, kEmulatedSdkVersion);
  EXPECT_EQ(resources.configuration().minorVersion, kEmulatedMinorVersion);
  EXPECT_EQ(where(resources, table), "v37.2");
  // One that gives its own keeps it, the minor version of 0 too.
  resources.setConfiguration(cfg("port-v37"));
  EXPECT_EQ(resources.configuration().minorVersion, 0);
  EXPECT_EQ(where(resources, table), "v37");
  resources.setConfiguration(cfg("port-v37.1"));
  EXPECT_EQ(where(resources, table), "v37.1");
  resources.setConfiguration(cfg("port-v30"));
  EXPECT_EQ(resources.configuration().sdkVersion, 30);
  EXPECT_EQ(resources.configuration().minorVersion, 0);
  EXPECT_EQ(where(resources, table), "v21");
  resources.setConfiguration(cfg("v38"));
  EXPECT_EQ(where(resources, table), "v38");
  // A minor version alone is a version all the same, and kept.
  Config minorOnly = dev("port");
  minorOnly.minorVersion = 1;
  resources.setConfiguration(minorOnly);
  EXPECT_EQ(resources.configuration().sdkVersion, 0);
  EXPECT_EQ(resources.configuration().minorVersion, 1);
  EXPECT_EQ(where(resources, table), "default");
}

TEST(Resources, TheLongerSideOfTheScreenIsItsWidth) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"800x480", "2000x1000"});
  Resources resources(table);

  // A phone held upright: as it is, 1080 wide is less than 2000 and only 800x480 matches; as
  // 2400x1080, both do, and 2000x1000 is the closer.
  Config upright;
  upright.screenWidth = 1080;
  upright.screenHeight = 2400;
  resources.setConfiguration(upright);
  EXPECT_EQ(resources.configuration().screenWidth, 2400);
  EXPECT_EQ(resources.configuration().screenHeight, 1080);
  EXPECT_EQ(where(resources, table), "2000x1000");

  // Turned on its side it is the same configuration, and nothing changes.
  const uint32_t generation = resources.generation();
  Config onItsSide;
  onItsSide.screenWidth = 2400;
  onItsSide.screenHeight = 1080;
  resources.setConfiguration(onItsSide);
  EXPECT_EQ(resources.generation(), generation);
  EXPECT_EQ(where(resources, table), "2000x1000");
}

TEST(Resources, NavHiddenIsNotTheDevices) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"navexposed", "navhidden"});
  Resources resources(table);
  for (const NavHidden navHidden : {NavHidden::No, NavHidden::Yes}) {
    Config device;
    device.navHidden = navHidden;
    resources.setConfiguration(device);
    EXPECT_EQ(resources.configuration().navHidden, NavHidden::Any);
    EXPECT_EQ(where(resources, table), "default");
  }
}

TEST(Resources, GenerationChangesWithTheConfiguration) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  const uint32_t first = resources.generation();

  resources.setConfiguration(dev("night"));
  const uint32_t night = resources.generation();
  EXPECT_NE(night, first);
  EXPECT_EQ(where(resources, table), "night");

  // The same configuration again changes nothing, however it is given.
  resources.setConfiguration(dev("night"));
  EXPECT_EQ(resources.generation(), night);
  resources.setConfiguration(cfg("night-v37.2"));
  EXPECT_EQ(resources.generation(), night);
  // A device of 37.0 is another.
  resources.setConfiguration(cfg("night-v37"));
  EXPECT_NE(resources.generation(), night);

  resources.setConfiguration(dev("notnight"));
  EXPECT_NE(resources.generation(), night);
  EXPECT_EQ(where(resources, table), "default");
}

TEST(Resources, KeepsACandidateUntilTheConfigurationChanges) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  const ResId id = *table.find("com.example", ResType::String, "where");

  resources.setConfiguration(dev("night"));
  const Candidate* night = resources.candidate(id);
  ASSERT_NE(night, nullptr);
  EXPECT_EQ(resources.candidate(id), night);
  EXPECT_EQ(toString(night->config), "night-v8");

  resources.setConfiguration(dev("notnight"));
  const Candidate* day = resources.candidate(id);
  ASSERT_NE(day, nullptr);
  EXPECT_NE(day, night);
  // The candidate is the table's: the one picked before is what it was.
  EXPECT_EQ(toString(night->config), "night-v8");
  EXPECT_EQ(toString(day->config), "");
}

TEST(Resources, GivesTheGenerationOfACandidate) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  const ResId id = *table.find("com.example", ResType::String, "where");

  resources.setConfiguration(dev("night"));
  uint32_t generation = 0;
  const Candidate* night = resources.candidate(id, &generation);
  ASSERT_NE(night, nullptr);
  EXPECT_EQ(generation, resources.generation());

  resources.setConfiguration(dev("notnight"));
  uint32_t after = generation;
  EXPECT_NE(resources.candidate(id, &after), night);
  EXPECT_NE(after, generation);
  EXPECT_EQ(after, resources.generation());

  // Of a resource it has not, too: that there is no value is as much of the generation.
  uint32_t none = generation;
  EXPECT_EQ(resources.candidate(makeResId(0x7f, 0x7f, 0), &none), nullptr);
  EXPECT_EQ(none, after);

  // And of the table as it is: one that has added a package since gives a value of it with the
  // generation that came of that, and not the one before.
  addPackage(table, dir, {"ko"}, "com.example.lib", 0x7e);
  uint32_t ofTheTable = after;
  EXPECT_TRUE(isOfTheTable(resources.candidate(id, &ofTheTable), table, id));
  EXPECT_NE(ofTheTable, after);
  EXPECT_EQ(ofTheTable, resources.generation());
}

// The generation a candidate is given with is the one it was picked in (#207), as another thread
// sets the configuration: one asked for after it might be of the configuration set in between.
TEST(Resources, GivesTheGenerationOfACandidateAsTheConfigurationChanges) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  GTEST_SKIP() << "WebAssembly has no threads unless it is built with -pthread";
#endif
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  const ResId id = *table.find("com.example", ResType::String, "where");

  // Each setConfiguration changes the configuration, and no other Resources takes a generation in
  // between, so those of night are an odd number after the first, and those of the default
  // configuration and of notnight an even one.
  const uint32_t first = resources.generation();
  const Config night = dev("night");
  const Config notnight = dev("notnight");
  // The configuration is set, from when all the readers are up, until they have read a good many
  // times as it changes, however the threads are given their turns.
  constexpr int kReaders = 3;
  constexpr int kReads = 1000;
  std::atomic<int> started{0};
  std::atomic<int> reads{0};
  std::atomic<int> wrong{0};
  std::atomic<bool> done{false};
  uint32_t sets = 0;
  std::thread setter([&] {
    while (started < kReaders) std::this_thread::yield();
    for (; sets < 2000 || reads < kReads; sets++) {
      resources.setConfiguration(sets % 2 == 0 ? night : notnight);
    }
    done = true;
  });
  std::vector<std::thread> readers;
  for (int t = 0; t < kReaders; t++) {
    readers.emplace_back([&] {
      started++;
      while (!done) {
        uint32_t generation = 0;
        const Candidate* c = resources.candidate(id, &generation);
        const bool ofNight = c != nullptr && toString(c->config) == "night-v8";
        if (ofNight != ((generation - first) % 2 == 1)) wrong++;
        reads++;
      }
    });
  }
  setter.join();
  for (std::thread& reader : readers) reader.join();
  EXPECT_EQ(wrong.load(), 0);
  EXPECT_GE(reads.load(), kReads);
  EXPECT_EQ(resources.generation() - first, sets);
}

// No two have a generation that is the same, of one table or not, so what is kept by it is of the
// one it was read from: but one that is moved into another is that one.
TEST(Resources, HasGenerationsOfItsOwn) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources one(table);
  Resources two(table);
  const uint32_t ofOne = one.generation();
  const uint32_t ofTwo = two.generation();
  EXPECT_NE(ofOne, ofTwo);
  one.setConfiguration(dev("night"));
  two.setConfiguration(dev("night"));
  const uint32_t night = two.generation();
  const std::set<uint32_t> all = {ofOne, ofTwo, one.generation(), night};
  EXPECT_EQ(all.size(), 4u);
  one = std::move(two);
  EXPECT_EQ(one.generation(), night);
}

TEST(Resources, SeesAPackageTheTableAdds) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  resources.setConfiguration(dev("night"), tags({"fr-FR", "ko-KR"}));
  EXPECT_EQ(where(resources, table), "night");
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
  const uint32_t before = resources.generation();

  // The table moves its packages as it adds one: what was picked is picked again, and the
  // locale chosen again, now that the table has Korean.
  addPackage(table, dir, {"ko"}, "com.example.lib", 0x7e);
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(where(resources, table), "night");
  EXPECT_EQ(where(resources, table, "com.example.lib"), "ko");
  EXPECT_EQ(chosen(resources), "ko-rKR-night");
}

// A table assigned another, even of as many packages, is new to it (#205): nothing picked from the
// one it held is given, and the locale is chosen again.
TEST(Resources, SeesATableAssignedToIt) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  resources.setConfiguration(dev("night"), tags({"fr-FR", "ko-KR"}));
  EXPECT_EQ(where(resources, table), "night");
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
  uint32_t before = resources.generation();

  // The same package and resource, as res/ is read again: the one picked before was of the
  // table that is gone.
  {
    const TempDir otherDir;
    ResourceTable other;
    addPackage(other, otherDir, {"ko"});
    table = std::move(other);
  }
  const ResId id = *table.find("com.example", ResType::String, "where");
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(chosen(resources), "ko-rKR-night");
  EXPECT_TRUE(isOfTheTable(resources.candidate(id), table, id));
  EXPECT_EQ(where(resources, table), "ko");

  // Assigned a copy of what it holds, it may hold the values where they were, each assigned its
  // copy, but has changed all the same: only the generation tells it here.
  before = resources.generation();
  const ResourceTable copy = table;
  table = copy;
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(where(resources, table), "ko");
}

TEST(Resources, MovesWithWhatItHolds) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources first(table);
  first.setConfiguration(dev("night"));
  Resources second(std::move(first));
  EXPECT_EQ(where(second, table), "night");
  Resources third(table);
  third = std::move(second);
  EXPECT_EQ(where(third, table), "night");
  EXPECT_EQ(third.configuration().uiModeNight, UiModeNight::Yes);
}

TEST(Resources, AnswersFromSeveralThreads) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  GTEST_SKIP() << "WebAssembly has no threads unless it is built with -pthread";
#endif
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night", "land", "ko"});
  Resources resources(table);
  const ResId id = *table.find("com.example", ResType::String, "where");

  // gtest's assertions are not for several threads everywhere, so the threads only count.
  std::atomic<int> wrong{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; t++) {
    threads.emplace_back([&, t] {
      for (int i = 0; i < 200; i++) {
        if (t == 0) {
          resources.setConfiguration(dev(i % 2 == 0 ? "night" : "land"));
          continue;
        }
        const Candidate* c = resources.candidate(id);
        const std::string from = c != nullptr ? toString(c->config) : "none";
        if (from != "" && from != "night-v8" && from != "land") wrong++;
        const Config config = resources.configuration();
        if (config.sdkVersion != kEmulatedSdkVersion) wrong++;
        resources.generation();
      }
    });
  }
  for (std::thread& thread : threads) thread.join();
  EXPECT_EQ(wrong.load(), 0);
}

// ---- another density -------------------------------------------------------------------------

// The folder Resources takes "where" from for the density `density`.
std::string whereFor(const Resources& resources, const ResourceTable& table, uint16_t density) {
  const std::optional<ResId> id = table.find("com.example", ResType::String, "where");
  if (!id) return "no resource";
  const Candidate* c = resources.candidateForDensity(*id, density);
  if (c == nullptr) return "none";
  return std::string(table.package("com.example")->strings.at(c->value.index()));
}

// As getDrawableForDensity asks for one (#204): the configuration with only the density changed,
// which neither the generation nor what candidate gives know anything of.
TEST(ResourcesDensity, PicksForAnotherDensity) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"hdpi", "xhdpi", "xxhdpi"});
  Resources resources(table);
  resources.setConfiguration(dev("xhdpi"));
  const uint32_t generation = resources.generation();

  EXPECT_EQ(whereFor(resources, table, 0), "xhdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityXhdpi), "xhdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityHdpi), "hdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityXxhdpi), "xxhdpi");
  // Above all of them, the highest; below all, the lowest, which is values/, of mdpi.
  EXPECT_EQ(whereFor(resources, table, kDensityXxxhdpi), "xxhdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityLdpi), "default");

  EXPECT_EQ(resources.configuration().density, kDensityXhdpi);
  EXPECT_EQ(where(resources, table), "xhdpi");
  EXPECT_EQ(resources.generation(), generation);
  uint32_t of = generation + 1;
  resources.candidateForDensity(*table.find("com.example", ResType::String, "where"),
                                kDensityXxhdpi, &of);
  EXPECT_EQ(of, generation);
}

// What is picked for a density is kept apart from what is picked for the device's own, and both
// are thrown away as the configuration or the table change.
TEST(ResourcesDensity, KeepsTheAnswersOfEachDensityUntilTheConfigurationChanges) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"xhdpi", "xxhdpi", "land-xxhdpi"});
  Resources resources(table);
  const ResId id = *table.find("com.example", ResType::String, "where");

  resources.setConfiguration(dev("port-xhdpi"));
  // The device's own first, then another, and the other way round.
  EXPECT_EQ(where(resources, table), "xhdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityXxhdpi), "xxhdpi");
  EXPECT_EQ(whereFor(resources, table, kDensityHdpi), "xhdpi");
  EXPECT_EQ(where(resources, table), "xhdpi");
  const Candidate* xxhdpi = resources.candidateForDensity(id, kDensityXxhdpi);
  EXPECT_EQ(resources.candidateForDensity(id, kDensityXxhdpi), xxhdpi);

  resources.setConfiguration(dev("land-xhdpi"));
  EXPECT_EQ(whereFor(resources, table, kDensityXxhdpi), "land-xxhdpi");
  resources.setConfiguration(dev("port-xhdpi"));
  EXPECT_EQ(whereFor(resources, table, kDensityXxhdpi), "xxhdpi");

  // A table assigned another, of the same resource but other folders: what was picked for a
  // density was of the one that is gone.
  {
    const TempDir otherDir;
    ResourceTable other;
    addPackage(other, otherDir, {"hdpi", "xhdpi"});
    table = std::move(other);
  }
  EXPECT_TRUE(isOfTheTable(resources.candidateForDensity(id, kDensityXxhdpi), table, id));
  EXPECT_EQ(whereFor(resources, table, kDensityXxhdpi), "xhdpi");
}

// ---- what references lead to -----------------------------------------------------------------

// A table of a small framework and an app that names what is in it.
void addReferences(ResourceTable& table, const TempDir& dir) {
  dir.write("android/values/v.xml",
            "<resources><color name='white'>#ffffffff</color><public type='color' name='white'/>"
            "<color name='alias'>@color/white</color><public type='color' name='alias'/>"
            "<declare-styleable name='View'/></resources>");
  dir.write("app/values/v.xml",
            "<resources><attr name='attr' format='color'/>"
            "<string name='text'>text</string><string name='a'>@string/b</string>"
            "<string name='b'>@string/text</string>"
            "<color name='white'>@android:color/alias</color>"
            "<color name='theme'>?attr/attr</color><color name='to_theme'>@color/theme</color>"
            "<item type='string' name='null'>@null</item>"
            "<item type='string' name='empty'>@empty</item>"
            "<item type='string' name='to_null'>@string/null</item>"
            "<string name='self'>@string/self</string>"
            "<string name='ping'>@string/pong</string><string name='pong'>@string/ping</string>"
            "<string name='to_land'>@string/land</string>"
            "<declare-styleable name='View'><attr name='attr'/></declare-styleable>"
            "<item type='styleable' name='Alias'>@string/text</item>"
            "<styleable name='Element'>@string/text</styleable>"
            "<string name='to_View'>@styleable/View</string>"
            "<string name='to_Alias'>@styleable/Alias</string>"
            "<string name='to_Element'>@styleable/Element</string>"
            "<string name='to_to_View'>@string/to_View</string>"
            "<string name='to_to_Alias'>@string/to_Alias</string>"
            "<string name='to_to_Element'>@string/to_Element</string>"
            "<style name='S'><item name='attr'>@color/white</item></style>"
            "<item type='style' name='T'>@style/S</item>"
            "<item type='string' name='to_style'>@style/S</item>"
            "<item type='string' name='to_to_style'>@string/to_style</item></resources>");
  // s100, which is s101, and so on to s130, which is "end".
  std::string chain = "<resources>";
  for (int i = 100; i < 130; i++) {
    chain +=
        "<string name='s" + std::to_string(i) + "'>@string/s" + std::to_string(i + 1) + "</string>";
  }
  dir.write("app/values/chain.xml", chain + "<string name='s130'>end</string></resources>");
  dir.write("app/values-land/v.xml",
            "<resources><string name='text'>wide</string>"
            "<string name='land'>land</string></resources>");
  dir.write("app/values-hdpi/v.xml",
            "<resources><string name='text'>hdpi</string>"
            "<string name='b'>b of hdpi</string></resources>");
  std::vector<Diagnostic> errors;
  EXPECT_TRUE(table.addFramework(dir.path() / "android", &errors));
  EXPECT_TRUE(table.addPackage(dir.path() / "app", "com.example", kAppPackageId, &errors));
  for (const Diagnostic& d : errors) ADD_FAILURE() << d;
}

class ResourcesReferences : public testing::Test {
 protected:
  void SetUp() override { ASSERT_NO_FATAL_FAILURE(addReferences(table, dir)); }

  ResId id(const std::string& name) const {
    const std::optional<ResId> found = table.find(name, "com.example");
    EXPECT_TRUE(found) << name;
    return found.value_or(0);
  }
  // What the resource `name` leads to, as describe has it, and the name of what it is of.
  std::string value(const std::string& name, uint16_t density = 0) const {
    return said(resources.getValue(id(name), density));
  }
  // The value of the resource itself, a reference or not.
  std::optional<ResolvedValue> kept(ResId of) const {
    return resources.getValue(of, 0, nullptr, References::Keep);
  }
  std::string said(const std::optional<ResolvedValue>& v) const {
    if (!v) return "none";
    const std::string text = describe(*v->package, ResType::String, v->value);
    if (v->id == 0) return text;
    EXPECT_NE(v->candidate, nullptr);
    EXPECT_EQ(v->package, table.package(packageId(v->id)));
    return text + " of " + table.nameOf(v->id).value_or("nothing");
  }

  TempDir dir;
  ResourceTable table;
  Resources resources{table};
};

TEST_F(ResourcesReferences, AreFollowedToTheirEnd) {
  EXPECT_EQ(value("string/text"), "\"text\" of com.example:string/text");
  EXPECT_EQ(value("string/b"), "\"text\" of com.example:string/text");
  EXPECT_EQ(value("string/a"), "\"text\" of com.example:string/text");
  // Into another package, whose pools and ids are its own.
  EXPECT_EQ(value("color/white"), "#ffffffff of android:color/white");
  // Each is picked for the device.
  resources.setConfiguration(dev("land"));
  EXPECT_EQ(value("string/a"), "\"wide\" of com.example:string/text");
  EXPECT_EQ(toString(resources.getValue(id("string/a"))->candidate->config), "land");
}

TEST_F(ResourcesReferences, AreLeftAloneIfAskedTo) {
  const std::optional<ResolvedValue> a = kept(id("string/a"));
  ASSERT_TRUE(a);
  EXPECT_EQ(a->value.kind(), ValueKind::Reference);
  EXPECT_EQ(a->value.ref(), id("string/b"));
  EXPECT_EQ(a->id, id("string/a"));
  EXPECT_EQ(a->candidate, resources.candidate(id("string/a")));
}

// A theme attribute takes a theme, and @null and @empty are values.
TEST_F(ResourcesReferences, EndAtWhatIsNoReference) {
  for (const char* name : {"color/theme", "color/to_theme"}) {
    const std::optional<ResolvedValue> v = resources.getValue(id(name));
    ASSERT_TRUE(v) << name;
    EXPECT_EQ(v->value.kind(), ValueKind::AttrRef) << name;
    EXPECT_EQ(v->value.ref(), id("attr/attr")) << name;
    EXPECT_EQ(v->id, id("color/theme")) << name;
  }
  for (const char* name : {"string/null", "string/to_null"}) {
    const std::optional<ResolvedValue> v = resources.getValue(id(name));
    ASSERT_TRUE(v) << name;
    EXPECT_EQ(v->value.kind(), ValueKind::Null) << name;
    EXPECT_EQ(v->id, id("string/null")) << name;
  }
  EXPECT_EQ(resources.getValue(id("string/empty"))->value.kind(), ValueKind::Empty);
}

// Android ends at a resource that names itself, and after twenty steps in a longer circle.
TEST_F(ResourcesReferences, InACircleEndAtOne) {
  const std::optional<ResolvedValue> self = resources.getValue(id("string/self"));
  ASSERT_TRUE(self);
  EXPECT_EQ(self->value.ref(), id("string/self"));
  EXPECT_EQ(self->id, id("string/self"));
  const std::optional<ResolvedValue> ping = resources.getValue(id("string/ping"));
  ASSERT_TRUE(ping);
  EXPECT_EQ(ping->value.kind(), ValueKind::Reference);
  // The first step is to pong, and so is the last, twenty after it.
  EXPECT_EQ(ping->value.ref(), id("string/ping"));
  EXPECT_EQ(ping->id, id("string/pong"));
}

// AssetManager2::ResolveReference reads what a reference names and follows up to twenty more
// (kMaxIterations): a chain that ends by then gives its end, and a longer one the reference it
// stops at, of the resource that holds it (#305).
TEST_F(ResourcesReferences, AreFollowedTwentyTimesPastTheFirst) {
  const Package& app = *table.package("com.example");
  EXPECT_EQ(value("string/s109"), "\"end\" of com.example:string/s130");
  EXPECT_EQ(said(resources.resolve(app, Value::reference(id("string/s110")))),
            "\"end\" of com.example:string/s130");

  const auto expectStopped = [&](const std::optional<ResolvedValue>& v, const char* at,
                                 const char* next) {
    ASSERT_TRUE(v);
    EXPECT_EQ(v->id, id(at));
    EXPECT_EQ(v->candidate, resources.candidate(id(at)));
    ASSERT_EQ(v->value.kind(), ValueKind::Reference);
    EXPECT_EQ(v->value.ref(), id(next));
  };
  expectStopped(resources.getValue(id("string/s108")), "string/s129", "string/s130");
  expectStopped(resources.getValue(id("string/s100")), "string/s121", "string/s122");
  expectStopped(resources.resolve(app, Value::reference(id("string/s109"))), "string/s129",
                "string/s130");
}

// A bag has no value of its own, but a reference to one is a value: the reference.
TEST_F(ResourcesReferences, ToABagStayReferences) {
  EXPECT_FALSE(resources.getValue(id("style/S")));
  EXPECT_FALSE(kept(id("style/S")));
  EXPECT_FALSE(resources.getValue(id("attr/attr")));
  for (const char* name : {"style/T", "string/to_style", "string/to_to_style"}) {
    const std::optional<ResolvedValue> v = resources.getValue(id(name));
    ASSERT_TRUE(v) << name;
    EXPECT_EQ(v->value.kind(), ValueKind::Reference) << name;
    EXPECT_EQ(v->value.ref(), id("style/S")) << name;
    EXPECT_EQ(v->id, id("style/S")) << name;
    EXPECT_EQ(v->candidate, resources.candidate(id("style/S"))) << name;
  }
}

TEST_F(ResourcesReferences, ToNothingAreNoValue) {
  EXPECT_FALSE(resources.getValue(0));
  EXPECT_FALSE(resources.getValue(0x7f7f0000));
  // What it names has a value in values-land/ alone.
  EXPECT_FALSE(resources.getValue(id("string/to_land")));
  EXPECT_TRUE(kept(id("string/to_land")));
  resources.setConfiguration(dev("land"));
  EXPECT_EQ(value("string/to_land"), "\"land\" of com.example:string/land");
}

// aapt2 links a reference to a styleable, but writes no styleable to the APK (#304): neither a
// <declare-styleable> nor one that is itself a reference, which would lead on to a value.
TEST_F(ResourcesReferences, ToAStyleableAreNoValue) {
  const Package& app = *table.package("com.example");
  for (const char* name : {"View", "Alias", "Element"}) {
    SCOPED_TRACE(name);
    const ResId styleable = id(std::string("styleable/") + name);
    // The table has it, for what reads its attributes, though no APK does.
    ASSERT_NE(resources.candidate(styleable), nullptr);
    EXPECT_FALSE(resources.getValue(styleable));
    EXPECT_FALSE(kept(styleable));
    EXPECT_FALSE(resources.getValue(id(std::string("string/to_") + name)));
    EXPECT_FALSE(resources.getValue(id(std::string("string/to_to_") + name)));
    EXPECT_FALSE(resources.resolve(app, Value::reference(styleable)));
    // The reference itself is there, as in the APK.
    const std::optional<ResolvedValue> v = kept(id(std::string("string/to_") + name));
    ASSERT_TRUE(v);
    EXPECT_EQ(v->value.kind(), ValueKind::Reference);
    EXPECT_EQ(v->value.ref(), styleable);
  }
  // One of the framework, and ids there is nothing by: of its type, and of no type or package.
  const std::optional<ResId> android = table.find("android:styleable/View");
  ASSERT_TRUE(android);
  for (const ResId none : {*android, *android + 1, id("styleable/View") | 0xffff, ResId{0x7f7f0000},
                           ResId{0x02010000}}) {
    SCOPED_TRACE(none);
    EXPECT_FALSE(resources.getValue(none));
    EXPECT_FALSE(kept(none));
    EXPECT_FALSE(resources.resolve(app, Value::reference(none)));
  }
}

// The density is of the resource asked for, and not of those it leads to.
TEST_F(ResourcesReferences, ArePickedForAnotherDensityAtTheFirstAlone) {
  EXPECT_EQ(value("string/b", kDensityHdpi), "\"b of hdpi\" of com.example:string/b");
  EXPECT_EQ(value("string/a", kDensityHdpi), "\"text\" of com.example:string/text");
  EXPECT_EQ(value("string/text", kDensityHdpi), "\"hdpi\" of com.example:string/text");
}

// Whether getValue takes arguments of these types.
template <typename Enabled, typename... Args>
struct GetValueTakes : std::false_type {};
template <typename... Args>
struct GetValueTakes<
    std::void_t<decltype(std::declval<const Resources&>().getValue(std::declval<Args>()...))>,
    Args...> : std::true_type {};
template <typename... Args>
constexpr bool kGetValueTakes = GetValueTakes<void, Args...>::value;

static_assert(kGetValueTakes<ResId>);
static_assert(kGetValueTakes<ResId, uint16_t>);
static_assert(kGetValueTakes<ResId, uint16_t, uint32_t*>);
static_assert(kGetValueTakes<ResId, uint16_t, std::nullptr_t, References>);
// What would be taken for another argument, and passed over in silence (#306).
static_assert(!kGetValueTakes<ResId, uint32_t*>);
static_assert(!kGetValueTakes<ResId, References>);
static_assert(!kGetValueTakes<ResId, bool>);
static_assert(!kGetValueTakes<ResId, const bool&>);
static_assert(!kGetValueTakes<ResId, bool, uint16_t>);
static_assert(!kGetValueTakes<ResId, bool, uint16_t, uint32_t*>);
static_assert(!kGetValueTakes<ResId, bool, uint32_t*>);
static_assert(!kGetValueTakes<ResId, bool, uint32_t*, References>);
static_assert(!kGetValueTakes<ResId, uint16_t, bool>);
static_assert(!kGetValueTakes<ResId, uint16_t, uint32_t*, bool>);

TEST_F(ResourcesReferences, AreReadWithADensityAndAGeneration) {
  resources.setConfiguration(dev("land"));
  const uint32_t now = resources.generation();
  uint32_t generation = now + 1;
  EXPECT_EQ(said(resources.getValue(id("string/b"), kDensityHdpi, &generation)),
            "\"b of hdpi\" of com.example:string/b");
  EXPECT_EQ(generation, now);

  // With its references kept, b is the text of values-hdpi/, or the reference of values/.
  generation = now + 1;
  EXPECT_EQ(said(resources.getValue(id("string/b"), kDensityHdpi, &generation, References::Keep)),
            "\"b of hdpi\" of com.example:string/b");
  EXPECT_EQ(generation, now);
  generation = now + 1;
  const std::optional<ResolvedValue> b =
      resources.getValue(id("string/b"), 0, &generation, References::Keep);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->value, Value::reference(id("string/text")));
  EXPECT_EQ(generation, now);

  // It is set where there is no value too.
  generation = now + 1;
  EXPECT_FALSE(resources.getValue(0, 0, &generation));
  EXPECT_EQ(generation, now);
}

// The items of a bag, which are of no resource of their own.
TEST_F(ResourcesReferences, OfAnItemAreFollowed) {
  const Package& app = *table.package("com.example");
  const Style& style = app.styles.at(resources.candidate(id("style/S"))->value.index());
  ASSERT_EQ(style.items.size(), 1u);
  uint32_t generation = resources.generation() + 1;
  EXPECT_EQ(said(resources.resolve(app, style.items[0].value, &generation)),
            "#ffffffff of android:color/white");
  EXPECT_EQ(generation, resources.generation());

  const std::optional<ResolvedValue> plain = resources.resolve(app, Value::boolean(true));
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->value, Value::boolean(true));
  EXPECT_EQ(plain->package, &app);
  EXPECT_EQ(plain->id, 0u);
  EXPECT_EQ(plain->candidate, nullptr);
  EXPECT_FALSE(resources.resolve(app, Value::reference(0x7f7f0000)));
}

// ---- the locale of the device ----------------------------------------------------------------

TEST(ResourcesLocale, TheDevicesOwnWithoutAList) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "en-rGB"});
  Resources resources(table);
  resources.setConfiguration(dev("ko-rKR"));
  EXPECT_EQ(chosen(resources), "ko-rKR");
  EXPECT_EQ(where(resources, table), "ko");
}

TEST(ResourcesLocale, ASingleLocaleIsTakenAsItIs) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko"});
  Resources resources(table);
  // It replaces the locale of the device, whether the table has it or not.
  resources.setConfiguration(dev("ko-rKR-night"), tags({"ja-JP"}));
  EXPECT_EQ(chosen(resources), "ja-rJP-night");
  EXPECT_EQ(where(resources, table), "default");
}

TEST(ResourcesLocale, FirstOfTheListTheTableHas) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "b+zh+Hant", "es-rMX"});
  Resources resources(table);

  resources.setConfiguration(Config{}, tags({"ja-JP", "ko-KR", "fr-FR"}));
  EXPECT_EQ(chosen(resources), "ko-rKR");
  EXPECT_EQ(where(resources, table), "ko");

  // By language and script, not region: es-AR is the Spanish of values-es-rMX.
  resources.setConfiguration(Config{}, tags({"ja-JP", "es-AR", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "es-rAR");
  EXPECT_EQ(where(resources, table), "es-rMX");

  // zh-CN is Hans, which the table has not; zh-HK is Hant.
  resources.setConfiguration(Config{}, tags({"zh-CN", "zh-HK", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "zh-rHK");
  EXPECT_EQ(where(resources, table), "b+zh+Hant");

  // The first is one the table has: no need to look further.
  resources.setConfiguration(Config{}, tags({"ko-KR", "es-ES"}));
  EXPECT_EQ(chosen(resources), "ko-rKR");
}

TEST(ResourcesLocale, EnglishIsTakenToBeThere) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko"});
  Resources resources(table);

  // An app keeps its English without a language, so English counts though no value is of it:
  // it comes before Korean here, and the values are the default ones.
  resources.setConfiguration(Config{}, tags({"fr-FR", "en-GB", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "en-rGB");
  EXPECT_EQ(where(resources, table), "default");

  resources.setConfiguration(Config{}, tags({"en-US", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "en-rUS");

  // Not en-XA, which is no English.
  resources.setConfiguration(Config{}, tags({"fr-FR", "en-XA", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "ko-rKR");
}

TEST(ResourcesLocale, FirstOfTheListWhereTheTableHasNone) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko"});
  Resources resources(table);
  resources.setConfiguration(Config{}, tags({"fr-FR", "ja-JP"}));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(where(resources, table), "default");
}

TEST(ResourcesLocale, ATableWithoutLocalesChoosesNothing) {
  for (const char* pseudo : {"en-rXA", "ar-rXB"}) {
    SCOPED_TRACE(pseudo);
    TempDir dir;
    ResourceTable table;
    addPackage(table, dir, {"night", pseudo});
    Resources resources(table);
    // Not even English: with no locales but the pseudo-locales, Android does not look.
    resources.setConfiguration(Config{}, tags({"fr-FR", "en-US"}));
    EXPECT_EQ(chosen(resources), "fr-rFR");
  }

  // en-XA in a script or of a variant is no pseudo-locale but English, so the table has a locale
  // and English counts.
  for (const char* english : {"b+en+Latn+XA", "b+en+XA+posix"}) {
    SCOPED_TRACE(english);
    TempDir dir;
    ResourceTable table;
    addPackage(table, dir, {"night", english});
    Resources resources(table);
    resources.setConfiguration(Config{}, tags({"fr-FR", "en-US"}));
    EXPECT_EQ(chosen(resources), "en-rUS");
  }
}

TEST(ResourcesLocale, TheSystemsLocalesWhereTheAppHasNone) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "ja"}, "android", kFrameworkPackageId);
  addPackage(table, dir, {"night"});
  Resources resources(table);
  resources.setConfiguration(Config{}, tags({"fr-FR", "ja-JP", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "ja-rJP");
  EXPECT_EQ(where(resources, table, "android"), "ja");

  // Once the app has a locale of its own, only the app's count, and what was picked for the old
  // locale is picked again.
  addPackage(table, dir, {"ko"}, "com.example.lib", 0x7e);
  EXPECT_EQ(chosen(resources), "ko-rKR");
  EXPECT_EQ(where(resources, table, "android"), "ko");
}

// AssetManager.getLocales, which ResourcesImpl looks at where the app has no locales but the
// pseudo-locales, gives the app's with the system's. The golden emulator's system has en-XA and
// ar-XB too, so golden/nolocale cannot tell this apart (#252).
TEST(ResourcesLocale, TheAppsPseudoLocalesCountWithTheSystems) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ja"}, "android", kFrameworkPackageId);
  addPackage(table, dir, {"night", "en-rXA"});
  Resources resources(table);
  resources.setConfiguration(Config{}, tags({"cy-GB", "en-XA", "ja-JP"}));
  EXPECT_EQ(chosen(resources), "en-rXA");
  EXPECT_EQ(where(resources, table), "en-rXA");
}

// The locale is chosen once for the locales and the table, and kept while the rest of the device
// changes (#206); chosen again when the locales are others, or the table is. This sees that what
// is kept is right; that the table is not gone through again, ResourcesAllocTest.cpp.
TEST(ResourcesLocale, KeepsTheChoiceUntilTheLocalesOrTheTableChange) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"ko", "ko-night", "night"});
  Resources resources(table);
  const std::vector<Config> frKo = tags({"fr-FR", "ko-KR"});

  resources.setConfiguration(dev("night"), frKo);
  EXPECT_EQ(chosen(resources), "ko-rKR-night");
  EXPECT_EQ(where(resources, table), "ko-night");
  const uint32_t night = resources.generation();
  resources.setConfiguration(dev("night"), frKo);
  EXPECT_EQ(resources.generation(), night);

  // Only the device changes: the same locale, and the values of it.
  resources.setConfiguration(dev("land-notnight"), frKo);
  EXPECT_NE(resources.generation(), night);
  EXPECT_EQ(chosen(resources), "ko-rKR-land-notnight");
  EXPECT_EQ(where(resources, table), "ko");

  // Other locales, of the same table.
  resources.setConfiguration(dev("night"), tags({"fr-FR", "ja-JP"}));
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
  EXPECT_EQ(where(resources, table), "night");
  resources.setConfiguration(dev("ja-rJP-night"));
  EXPECT_EQ(chosen(resources), "ja-rJP-night");
  resources.setConfiguration(dev("night"), frKo);
  EXPECT_EQ(chosen(resources), "ko-rKR-night");

  // The same locales, of a table that has French now: setConfiguration sees it before anything
  // else asks.
  addPackage(table, dir, {"fr"}, "com.example.lib", 0x7e);
  resources.setConfiguration(dev("night"), frKo);
  EXPECT_EQ(chosen(resources), "fr-rFR-night");
  EXPECT_EQ(where(resources, table), "night");
  EXPECT_EQ(where(resources, table, "com.example.lib"), "fr");
}

TEST(ResourcesLocale, OldLanguageCodes) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"iw", "he", "in", "ko"});
  Resources resources(table);

  // Hebrew is iw to Android's resources, whichever code the device gives.
  resources.setConfiguration(dev("he-rIL"));
  EXPECT_EQ(chosen(resources), "iw-rIL");
  EXPECT_EQ(where(resources, table), "iw");
  resources.setConfiguration(dev("iw-rIL"));
  EXPECT_EQ(where(resources, table), "iw");
  resources.setConfiguration(Config{}, tags({"id-ID"}));
  EXPECT_EQ(chosen(resources), "in-rID");
  EXPECT_EQ(where(resources, table), "in");

  // In a list, values-iw and values-he both make Hebrew a language the table has.
  resources.setConfiguration(Config{}, tags({"fr-FR", "he-IL", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "iw-rIL");
  EXPECT_EQ(where(resources, table), "iw");
}

TEST(ResourcesLocale, OldLanguageCodesAloneInAList) {
  // As apps and the framework have them (golden/aosp/framework_res_dirs.txt): values-iw/ and no
  // values-he/, so a list finds Hebrew in the table only by reading iw as he.
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"iw", "in", "ji", "ko"});
  Resources resources(table);

  resources.setConfiguration(Config{}, tags({"fr-FR", "he-IL", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "iw-rIL");
  EXPECT_EQ(where(resources, table), "iw");
  resources.setConfiguration(Config{}, tags({"fr-FR", "id-ID", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "in-rID");
  EXPECT_EQ(where(resources, table), "in");
  resources.setConfiguration(Config{}, tags({"fr-FR", "yi", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "ji");
  EXPECT_EQ(where(resources, table), "ji");
  // And a list that gives the old code finds it too, by reading its own iw as he.
  resources.setConfiguration(Config{}, tags({"fr-FR", "iw-IL", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "iw-rIL");
  EXPECT_EQ(where(resources, table), "iw");
}

TEST(ResourcesLocale, TagalogIsFilipinoInAList) {
  for (const char* folder : {"tl", "tl-rPH"}) {
    SCOPED_TRACE(folder);
    TempDir dir;
    ResourceTable table;
    addPackage(table, dir, {folder, "ko"});
    Resources resources(table);
    // The table's Tagalog is Filipino to the list, which is how a device names it.
    resources.setConfiguration(Config{}, tags({"fr-FR", "fil-PH", "ko-KR"}));
    EXPECT_EQ(chosen(resources), "fil-rPH");
    EXPECT_EQ(where(resources, table), folder);
    // And tl in the list is then no language the table has, as on Android (golden/data,
    // locales_ja-JP+tl-PH+ko-KR), though alone it takes the values of values-tl/.
    resources.setConfiguration(Config{}, tags({"fr-FR", "tl-PH", "ko-KR"}));
    EXPECT_EQ(chosen(resources), "ko-rKR");
    resources.setConfiguration(Config{}, tags({"tl-PH"}));
    EXPECT_EQ(where(resources, table), folder);
  }
}

TEST(ResourcesLocale, ALanguageWithoutAKnownScriptGoesByRegion) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"qaa-rFR", "ko"});
  Resources resources(table);
  resources.setConfiguration(Config{}, tags({"ja-JP", "qaa-CA", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "ko-rKR");
  resources.setConfiguration(Config{}, tags({"ja-JP", "qaa-FR", "ko-KR"}));
  EXPECT_EQ(chosen(resources), "qaa-rFR");

  // A folder of the language without a region is of every region of it.
  TempDir otherDir;
  ResourceTable other;
  addPackage(other, otherDir, {"qaa", "ko"});
  Resources any(other);
  any.setConfiguration(Config{}, tags({"ja-JP", "qaa-CA", "ko-KR"}));
  EXPECT_EQ(chosen(any), "qaa-rCA");
  EXPECT_EQ(where(any, other), "qaa");
}

TEST(ResourcesLocale, KeepsTheScriptAndVariantOfTheChosen) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"sr", "b+sr+Latn"});
  Resources resources(table);
  resources.setConfiguration(dev("night"), tags({"ja-JP", "sr-Latn-RS"}));
  EXPECT_EQ(chosen(resources), "b+sr+Latn+RS-night");
  EXPECT_EQ(where(resources, table), "b+sr+Latn");
  resources.setConfiguration(dev("night"), tags({"ja-JP", "sr-RS"}));
  EXPECT_EQ(where(resources, table), "sr");
}

// ---- the app's default locale (LocaleConfig) -------------------------------------------------

// A package of strings, each with a value in each folder that names it, by the qualifiers of the
// folder ("" for values/): the value is those qualifiers, or "default".
using Folders = std::vector<std::pair<std::string, std::vector<std::string>>>;

void addStrings(ResourceTable& table, const TempDir& dir, const Folders& folders) {
  const std::filesystem::path res = dir.path() / "res";
  for (const auto& [qualifiers, names] : folders) {
    const std::string folder = qualifiers.empty() ? "values" : "values-" + qualifiers;
    std::filesystem::create_directories(res / folder);
    std::ofstream out(res / folder / "strings.xml", std::ios::binary);
    out << "<resources>";
    for (const std::string& name : names) {
      out << "<string name=\"" << name << "\">" << (qualifiers.empty() ? "default" : qualifiers)
          << "</string>";
    }
    out << "</resources>";
  }
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(table.addPackage(res, "com.example", kAppPackageId, &errors))
      << (errors.empty() ? "" : errors[0].message);
}

// The value Resources takes for the string `name`, as addStrings made it.
std::string from(const Resources& resources, const ResourceTable& table, const std::string& name,
                 uint16_t density = 0) {
  const std::optional<ResId> id = table.find("com.example", ResType::String, name);
  if (!id) return "no resource";
  const Candidate* c = resources.candidateForDensity(*id, density);
  if (c == nullptr) return "none";
  return std::string(table.package("com.example")->strings.at(c->value.index()));
}

LocaleConfig localeConfig(const std::vector<const char*>& supported, const char* defaultLocale) {
  LocaleConfig config;
  config.supported = tags(supported);
  if (defaultLocale != nullptr) config.defaultLocale = tags({defaultLocale})[0];
  return config;
}

TEST(ResourcesLocaleConfig, EachResourceTakesTheFirstLocaleItHas) {
  TempDir dir;
  ResourceTable table;
  addStrings(
      table, dir,
      {{"", {"all", "es", "none"}}, {"fr", {"all"}}, {"es", {"all", "es"}}, {"de", {"all"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US", "fr", "es"}, "en-US"));
  // de is not one the app supports, so fr and es are read in, fr first.
  resources.setConfiguration(Config{}, tags({"de-DE", "fr-FR", "es-ES"}));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "all"), "fr");
  EXPECT_EQ(from(resources, table, "es"), "es");
  EXPECT_EQ(from(resources, table, "none"), "default");

  // Without the default, one language for the whole table, the first it has, from the next update
  // on: the locales are not those the configuration was left with, fr and es.
  resources.setLocaleConfig(localeConfig({"en-US", "fr", "es"}, nullptr));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  resources.setConfiguration(Config{}, tags({"de-DE", "fr-FR", "es-ES"}));
  EXPECT_EQ(chosen(resources), "de-rDE");
  EXPECT_EQ(from(resources, table, "all"), "de");
  EXPECT_EQ(from(resources, table, "es"), "default");
}

TEST(ResourcesLocaleConfig, ValuesWithoutALanguageAreOfTheDefault) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"es"}}, {"es", {"es"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US", "fr", "es"}, "en-US"));
  // values/ is of en-US, which comes before es in the list.
  resources.setConfiguration(Config{}, tags({"fr-FR", "en-US", "es-ES"}));
  EXPECT_EQ(from(resources, table, "es"), "default");
  // Not so when English comes after.
  resources.setConfiguration(Config{}, tags({"fr-FR", "es-ES", "en-US"}));
  EXPECT_EQ(from(resources, table, "es"), "es");

  // A default under a new code is that of the locale read in under the old one: he is iw.
  TempDir hebrewDir;
  ResourceTable hebrew;
  addStrings(hebrew, hebrewDir, {{"", {"x"}}, {"fr", {"x"}}});
  Resources ofHebrew(hebrew);
  ofHebrew.setLocaleConfig(localeConfig({"he", "fr"}, "he"));
  ofHebrew.setConfiguration(Config{}, tags({"he-IL", "fr-FR"}));
  EXPECT_EQ(chosen(ofHebrew), "iw-rIL");
  EXPECT_EQ(from(ofHebrew, hebrew, "x"), "default");
}

TEST(ResourcesLocaleConfig, NoValueForOneLocaleIsNoValue) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"fr", {"fr"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "fr"));
  // AssetManager2::FindEntry gives up as soon as one locale finds nothing.
  resources.setConfiguration(Config{}, tags({"fr-FR", "es-ES"}));
  EXPECT_EQ(from(resources, table, "fr"), "none");
  // With fr alone the app supports, as a single locale is read, fr it is.
  resources.setConfiguration(Config{}, tags({"fr-FR", "de-DE"}));
  EXPECT_EQ(from(resources, table, "fr"), "fr");
}

TEST(ResourcesLocaleConfig, AnMccComesBeforeTheLocale) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"fr", {"x"}}, {"mcc310-es", {"x"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "fr"));
  Config device = dev("mcc310");
  resources.setConfiguration(device, tags({"fr-FR", "es-ES"}));
  EXPECT_EQ(from(resources, table, "x"), "mcc310-es");
  // A device of another mcc has values-fr/.
  device.mcc = 208;
  resources.setConfiguration(device, tags({"fr-FR", "es-ES"}));
  EXPECT_EQ(from(resources, table, "x"), "fr");
}

TEST(ResourcesLocaleConfig, AsWithoutADefaultWhereNoneTheAppSupportsIsThere) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"es", {"x"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US"}, "en-US"));
  // The app supports none of these, so one is chosen for the whole table: the first it has.
  resources.setConfiguration(Config{}, tags({"fr-FR", "es-ES"}));
  EXPECT_EQ(chosen(resources), "es-rES");
  EXPECT_EQ(from(resources, table, "x"), "es");
  // Or the first if it has none.
  resources.setConfiguration(Config{}, tags({"fr-FR", "ja-JP"}));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");
  // And a single locale is taken as it is.
  resources.setConfiguration(Config{}, tags({"ja-JP"}));
  EXPECT_EQ(chosen(resources), "ja-rJP");
}

TEST(ResourcesLocaleConfig, GenerationChangesWithWhatIsPicked) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"es", {"x"}}});
  Resources resources(table);
  const std::vector<Config> frEs = tags({"fr-FR", "es-ES"});
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(from(resources, table, "x"), "es");
  uint32_t before = resources.generation();

  // A LocaleConfig changes nothing until the next update, as on Android.
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "fr"));
  EXPECT_EQ(resources.generation(), before);
  EXPECT_EQ(from(resources, table, "x"), "es");
  // Which reads in fr and es: the configuration is fr's, and values/ is fr's too.
  resources.setConfiguration(Config{}, frEs);
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");

  // Another default, with the same locales read in, picks otherwise.
  before = resources.generation();
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "es"));
  resources.setConfiguration(Config{}, frEs);
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(from(resources, table, "x"), "es");

  // The same again changes nothing.
  before = resources.generation();
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "es"));
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(resources.generation(), before);

  // Nor does another default with one locale read in.
  resources.setConfiguration(Config{}, tags({"es-ES"}));
  before = resources.generation();
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "fr"));
  resources.setConfiguration(Config{}, tags({"es-ES"}));
  EXPECT_EQ(resources.generation(), before);
}

// ResourcesImpl.updateConfiguration, which, having chosen one locale for the whole table though
// the app has a default, puts it first in the configuration's locales, and reads in all of them
// at an update that leaves them as they are (ResourcesImpl.java 564-598, Configuration.updateFrom).
TEST(ResourcesLocaleConfig, OneLocaleChosenFirstWithADefaultIsWidenedByTheNextCall) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x", "y"}}, {"es", {"x"}}, {"fr", {"y"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US"}, "en-US"));
  const std::vector<Config> list = tags({"fr-FR", "de-DE", "es-ES"});
  // The app supports none of these, and the first the table has is fr, the first of them.
  resources.setConfiguration(Config{}, list);
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");
  const uint32_t before = resources.generation();

  // A call of the same locales, the device's rotated, reads in fr, de, es.
  resources.setConfiguration(dev("land"), list);
  EXPECT_NE(resources.generation(), before);
  EXPECT_EQ(chosen(resources), "fr-rFR-land");
  EXPECT_EQ(from(resources, table, "x"), "es");
  EXPECT_EQ(from(resources, table, "y"), "fr");
  // And so on after it.
  resources.setConfiguration(dev("port"), list);
  EXPECT_EQ(from(resources, table, "x"), "es");

  // Other locales are chosen afresh.
  resources.setConfiguration(Config{}, tags({"de-DE", "es-ES"}));
  EXPECT_EQ(chosen(resources), "es-rES");
  EXPECT_EQ(from(resources, table, "y"), "default");
}

TEST(ResourcesLocaleConfig, OneLocaleChosenLaterWithADefaultIsWidenedByTheLocalesItLeft) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x", "y"}}, {"es", {"x"}}, {"fr", {"y"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US"}, "en-US"));
  // fr is chosen, not the first: Android makes the configuration's locales fr, de, es.
  const std::vector<Config> list = tags({"de-DE", "fr-FR", "es-ES"});
  resources.setConfiguration(Config{}, list);
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");
  // So the same locales again are a change to it, and fr is chosen again, alone.
  resources.setConfiguration(dev("land"), list);
  EXPECT_EQ(chosen(resources), "fr-rFR-land");
  EXPECT_EQ(from(resources, table, "x"), "default");
  resources.setConfiguration(dev("port"), list);
  EXPECT_EQ(from(resources, table, "x"), "default");
  // And those it made are none, and all of them are read in.
  resources.setConfiguration(dev("port"), tags({"fr-FR", "de-DE", "es-ES"}));
  EXPECT_EQ(chosen(resources), "fr-rFR-port");
  EXPECT_EQ(from(resources, table, "x"), "es");
  EXPECT_EQ(from(resources, table, "y"), "fr");
}

// The locales a choice left are those of that choice: once the table has changed and they are
// chosen afresh, the ones it left before are a change like any other.
TEST(ResourcesLocaleConfig, AChangedTableForgetsTheLocalesItLeft) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x", "y"}}, {"es", {"x"}}, {"fr", {"y"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"en-US"}, "en-US"));
  // fr, not the first, is chosen: Android would leave fr, de, es.
  resources.setConfiguration(Config{}, tags({"de-DE", "fr-FR", "es-ES"}));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  // Now the table has de, so de, the first, is chosen afresh, and leaves them as they are.
  addPackage(table, dir, {"de"}, "com.example.lib", 0x7e);
  EXPECT_EQ(chosen(resources), "de-rDE");
  // fr, de, es are then a change, of which fr, the first, is chosen alone: x is not es's.
  resources.setConfiguration(Config{}, tags({"fr-FR", "de-DE", "es-ES"}));
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");
}

// Whether a call that reads comes between, the next call after the table has changed is the
// same: the table is taken in first.
TEST(ResourcesLocaleConfig, AChangedTableIsTakenInBeforeTheCall) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"es", {"x"}}});
  Resources read(table);
  Resources unread(table);
  const std::vector<Config> list = tags({"fr-FR", "es-ES"});
  for (Resources* resources : {&read, &unread}) {
    resources->setLocaleConfig(localeConfig({"en-US"}, "en-US"));
    resources->setConfiguration(Config{}, list);
    EXPECT_EQ(chosen(*resources), "es-rES");
  }
  // Now the table has fr, the first of the locales, which is chosen anew, alone.
  addPackage(table, dir, {"fr"}, "com.example.lib", 0x7e);
  EXPECT_EQ(chosen(read), "fr-rFR");
  for (Resources* resources : {&read, &unread}) {
    resources->setConfiguration(Config{}, list);
    EXPECT_EQ(chosen(*resources), "fr-rFR");
    EXPECT_EQ(from(*resources, table, "x"), "es");
  }
}

// A LocaleConfig given waits for setConfiguration, even where the table changes before it: the
// locales are chosen again without one, as by a new ResourcesImpl.
TEST(ResourcesLocaleConfig, AChangedTableTakesNotALocaleConfigGivenSince) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"es", {"x"}}});
  Resources resources(table);
  const std::vector<Config> frEs = tags({"fr-FR", "es-ES"});
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(chosen(resources), "es-rES");
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "es"));

  // The table has fr now: fr is chosen of the two, alone, as without a LocaleConfig.
  addPackage(table, dir, {"fr"}, "com.example.lib", 0x7e);
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(from(resources, table, "x"), "default");
  // The next call takes it in: the same locales, now the configuration's, are all read in.
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(from(resources, table, "x"), "es");
}

// A table that changes has one locale chosen, as Android's new ResourcesImpl does, and the app's
// default taken in again at the next call.
TEST(ResourcesLocaleConfig, ChosenAgainForAChangedTable) {
  TempDir dir;
  ResourceTable table;
  addPackage(table, dir, {"night"});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "fr"));
  const std::vector<Config> frEs = tags({"fr-FR", "es-ES"});
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(chosen(resources), "fr-rFR");

  // A new ResourcesImpl, of the new assets, chooses before it has the LocaleConfig: es, the one
  // the table has, alone (ResourcesManager, Resources.setImpl).
  addPackage(table, dir, {"es"}, "com.example.lib", 0x7e);
  EXPECT_EQ(chosen(resources), "es-rES");
  EXPECT_EQ(where(resources, table, "com.example.lib"), "es");
  // The next call takes the LocaleConfig in: fr, es are not es, fr, so the supported of them.
  resources.setConfiguration(Config{}, frEs);
  EXPECT_EQ(chosen(resources), "fr-rFR");
  EXPECT_EQ(where(resources, table, "com.example.lib"), "default");
}

TEST(ResourcesLocaleConfig, ADensityForEachLocale) {
  TempDir dir;
  ResourceTable table;
  addStrings(table, dir, {{"", {"x"}}, {"es", {"x"}}, {"es-hdpi", {"x"}}});
  Resources resources(table);
  resources.setLocaleConfig(localeConfig({"fr", "es"}, "es"));
  resources.setConfiguration(dev("mdpi"), tags({"fr-FR", "es-ES"}));
  EXPECT_EQ(from(resources, table, "x"), "es");
  EXPECT_EQ(from(resources, table, "x", 240), "es-hdpi");
}

// ---- parseLocaleConfig -----------------------------------------------------------------------

std::filesystem::path writeFile(const TempDir& dir, const std::string& text) {
  const std::filesystem::path file = dir.path() / "locales_config.xml";
  std::ofstream(file, std::ios::binary) << text;
  return file;
}

constexpr const char* kAndroid = "xmlns:android=\"http://schemas.android.com/apk/res/android\"";

TEST(ParseLocaleConfig, ReadsTheLocalesAndTheDefault) {
  TempDir dir;
  const std::string text = std::string("<locale-config ") + kAndroid +
                           " android:defaultLocale=\"en-US\">"
                           "<locale android:name=\"en-US\"/><locale android:name=\"fr\"/>"
                           "<other><locale android:name=\"de\"/></other>"
                           "<locale android:name=\"fr\"/><locale android:name=\"zh-Hant-TW\"/>"
                           "</locale-config>";
  std::vector<Diagnostic> errors;
  const std::optional<LocaleConfig> config = parseLocaleConfig(writeFile(dir, text), &errors);
  ASSERT_TRUE(config) << (errors.empty() ? "" : errors[0].message);
  // Of the root's own <locale>s, each once.
  ASSERT_EQ(config->supported.size(), 3u);
  EXPECT_EQ(toString(config->supported[0]), "en-rUS");
  EXPECT_EQ(toString(config->supported[1]), "fr");
  EXPECT_EQ(toString(config->supported[2]), "b+zh+Hant+TW");
  ASSERT_TRUE(config->defaultLocale);
  EXPECT_EQ(toString(*config->defaultLocale), "en-rUS");

  const std::optional<LocaleConfig> none =
      parseLocaleConfig(writeFile(dir, std::string("<locale-config ") + kAndroid +
                                           "><locale android:name=\"fr\"/></locale-config>"));
  ASSERT_TRUE(none);
  EXPECT_FALSE(none->defaultLocale);
}

TEST(ParseLocaleConfig, ReadsANameAsLocaleForLanguageTagDoes) {
  TempDir dir;
  // Up to the first subtag that is not well-formed; nothing of a name with no language, or of no
  // name, which LocaleConfig keeps its default with all the same.
  const std::string text = std::string("<locale-config ") + kAndroid +
                           " android:defaultLocale=\"fr-FR-ab\"><locale/>"
                           "<locale android:name=\"not a tag\"/><locale android:name=\"fr-FR-ab\"/>"
                           "<locale android:name=\"de-DE-1996-x\"/></locale-config>";
  std::vector<Diagnostic> errors;
  const std::optional<LocaleConfig> config = parseLocaleConfig(writeFile(dir, text), &errors);
  ASSERT_TRUE(config) << (errors.empty() ? "" : errors[0].message);
  EXPECT_TRUE(errors.empty());
  ASSERT_EQ(config->supported.size(), 2u);
  EXPECT_EQ(toString(config->supported[0]), "fr-rFR");
  EXPECT_EQ(toString(config->supported[1]), "b+de+DE+1996");
  ASSERT_TRUE(config->defaultLocale);
  EXPECT_EQ(toString(*config->defaultLocale), "fr-rFR");

  // A default of no language is und, as ResourcesImpl gives it.
  const std::optional<LocaleConfig> und = parseLocaleConfig(
      writeFile(dir, std::string("<locale-config ") + kAndroid +
                         " android:defaultLocale=\"not a tag\"><locale android:name=\"not a tag\"/>"
                         "<locale android:name=\"fr\"/></locale-config>"));
  ASSERT_TRUE(und);
  ASSERT_TRUE(und->defaultLocale);
  EXPECT_EQ(toString(*und->defaultLocale), "und");

  // A name of several, as LocaleConfig joins the names with ',' and LocaleList splits them, each
  // locale once; the default is still the name as written.
  std::vector<Diagnostic> commaErrors;
  const std::optional<LocaleConfig> several = parseLocaleConfig(
      writeFile(dir, std::string("<locale-config ") + kAndroid +
                         " android:defaultLocale=\"fr\"><locale android:name=\"fr,de-DE\"/>"
                         "<locale android:name=\"de-DE\"/><locale android:name=\"fr\"/>"
                         "</locale-config>"),
      &commaErrors);
  ASSERT_TRUE(several) << (commaErrors.empty() ? "" : commaErrors[0].message);
  ASSERT_EQ(several->supported.size(), 2u);
  EXPECT_EQ(toString(several->supported[0]), "fr");
  EXPECT_EQ(toString(several->supported[1]), "de-rDE");
  EXPECT_FALSE(parseLocaleConfig(writeFile(
      dir, std::string("<locale-config ") + kAndroid +
               " android:defaultLocale=\"fr\"><locale android:name=\"fr,de\"/></locale-config>")));
}

// The two attributes as aapt2 37.0.0 compiles them (dump xmltree), and TypedArray.getString reads
// what it makes.
TEST(ParseLocaleConfig, ReadsItsAttributesAsAapt2CompilesThem) {
  TempDir dir;
  const auto parse = [&](const std::string& defaultLocale, const std::string& name) {
    return parseLocaleConfig(
        writeFile(dir, std::string("<locale-config ") + kAndroid + " android:defaultLocale=\"" +
                           defaultLocale + "\"><locale android:name=\"" + name +
                           "\"/><locale android:name=\"fr\"/></locale-config>"));
  };
  // What is written, and the same as Android has it: the locale of both, and the default, which is
  // one of the names only if the escapes of both are read.
  const std::vector<std::pair<std::string, std::string>> cases = {
      {R"(en\-US)", "en-US"},      {R"(\u0065n)", "en"},
      {R"(en\u002dUS)", "en-US"},  {R"(en\)", "en"},
      {R"(en\u00zz-US)", "en"},     // ends at a bad \u, with no error
      {R"(en\u0000-US)", "en"},     // and at a NUL
      {R"(en\u)", "en"},            // which this is too
      {R"(en\ud800-US)", "en-US"},  // a surrogate is nothing
  };
  for (const auto& [written, read] : cases) {
    for (const auto& [defaultLocale, name] :
         {std::pair(written, written), std::pair(written, read), std::pair(read, written)}) {
      SCOPED_TRACE(defaultLocale + " of " + name);
      const std::optional<LocaleConfig> config = parse(defaultLocale, name);
      ASSERT_TRUE(config);
      ASSERT_EQ(config->supported.size(), 2u);
      EXPECT_EQ(config->supported[0], parseLanguageTag(read));
      EXPECT_EQ(config->defaultLocale, parseLanguageTag(read));
    }
  }

  // An escaped comma or one of \u is one LocaleList splits at.
  const std::optional<LocaleConfig> several = parse("fr", R"(en\,d\u0065\u002cja)");
  ASSERT_TRUE(several);
  ASSERT_EQ(several->supported.size(), 4u);

  // null to Android: no default, and a <locale> without a name.
  for (const char* null : {"@null", " @null ", "@empty"}) {
    SCOPED_TRACE(null);
    const std::optional<LocaleConfig> config = parse(null, null);
    ASSERT_TRUE(config);
    EXPECT_EQ(config->supported.size(), 1u);
    EXPECT_FALSE(config->defaultLocale);
  }

  // Text of no language: no tag, whitespace and quotes, which are kept, and \@null, which is text.
  // So is a reference, which only a table resolves.
  for (const char* text : {"12", " en", "&quot;en&quot;", R"(e\'n)", R"(e\\n)", R"(e\nn)",
                           R"(\@null)", "@string/x", "?attr/x"}) {
    SCOPED_TRACE(text);
    const std::optional<LocaleConfig> config = parse(text, text);
    ASSERT_TRUE(config);
    EXPECT_EQ(config->supported.size(), 1u);
    ASSERT_TRUE(config->defaultLocale);
    EXPECT_EQ(toString(*config->defaultLocale), "und");
    EXPECT_FALSE(parse(text, "en"));
  }

  // One of more bytes than a string of an APK can have is STRING_TOO_LARGE, which is no language,
  // and so the same as any other such. One of as many is read (#403).
  const std::string fits = "en-" + std::string(0x7fff - 3, 'x');
  const std::optional<LocaleConfig> longest = parse(fits, fits);
  ASSERT_TRUE(longest);
  EXPECT_EQ(longest->supported.size(), 2u);
  EXPECT_EQ(longest->defaultLocale, parseLanguageTag("en"));
  const std::optional<LocaleConfig> tooLarge = parse(fits + "x", fits + "y");
  ASSERT_TRUE(tooLarge);
  EXPECT_EQ(tooLarge->supported.size(), 1u);
  ASSERT_TRUE(tooLarge->defaultLocale);
  EXPECT_EQ(toString(*tooLarge->defaultLocale), "und");
}

TEST(ParseLocaleConfig, FailsAsLocaleConfigDoes) {
  TempDir dir;
  const std::string open = std::string("<locale-config ") + kAndroid;
  for (const std::string& text : {
           // A default that is not, letter for letter, one of the names.
           open +
               " android:defaultLocale=\"en-us\"><locale android:name=\"en-US\"/></locale-config>",
           open + " android:defaultLocale=\"de\"><locale android:name=\"fr\"/></locale-config>",
           // Another root.
           std::string("<locales ") + kAndroid + "><locale android:name=\"fr\"/></locales>",
           // No XML.
           std::string("<locale-config"),
       }) {
    SCOPED_TRACE(text);
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(parseLocaleConfig(writeFile(dir, text), &errors));
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_FALSE(errors[0].message.empty());
  }
  std::vector<Diagnostic> errors;
  EXPECT_FALSE(parseLocaleConfig(dir.path() / "missing.xml", &errors));
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors[0].message, "failed to open file");
}

// ---- getLocaleConfig -------------------------------------------------------------------------

// `table` with the res/ folder at `res` as com.example, or with the .hrt file made of that.
ResourceTable withApp(const ResourceTable& table, const TempDir& dir, bool hrt) {
  std::vector<Diagnostic> errors;
  ResourceTable folder = table;
  EXPECT_TRUE(folder.addPackage(dir.path() / "res", "com.example", kAppPackageId, &errors))
      << (errors.empty() ? "" : errors[0].message);
  if (!hrt || !errors.empty()) return folder;
  dir.write("app.hrt", toHrt(*folder.package("com.example")));
  ResourceTable out = table;
  EXPECT_TRUE(out.addHrt(dir.path() / "app.hrt", &errors))
      << (errors.empty() ? "" : errors[0].message);
  return out;
}

// The package android with the two attributes, as the framework has them.
ResourceTable androidTable(const TempDir& dir) {
  dir.write("android/values/v.xml",
            "<resources><attr name='name' format='string'/><public type='attr' name='name'/>"
            "<attr name='defaultLocale' format='string'/>"
            "<public type='attr' name='defaultLocale'/></resources>");
  ResourceTable table;
  EXPECT_TRUE(table.addPackage(dir.path() / "android", "android", kFrameworkPackageId));
  return table;
}

// Of a table, from the folder or a .hrt file, with the package android or without, it is what
// parseLocaleConfig gives of the file, or fails as that does.
TEST(GetLocaleConfig, IsThatOfTheFile) {
  const std::string open = std::string("<locale-config ") + kAndroid;
  const std::string fr = "<locale android:name=\"fr\"/>";
  size_t failed = 0;
  for (const std::string& text : {
           open + " android:defaultLocale=\"en-US\"><locale android:name=\"en-US\"/>" + fr +
               "<other><locale android:name=\"de\"/></other>" + fr +
               "text<locale android:name=\"zh-Hant-TW\"/></locale-config>",
           open + ">" + fr + "</locale-config>",
           open + "/>",
           open + " android:defaultLocale=\"fr-FR-ab\"><locale/><locale android:name=\"no tag\"/>"
                  "<locale android:name=\"fr-FR-ab\"/><locale name=\"de\"/></locale-config>",
           open + " android:defaultLocale=\"no tag\"><locale android:name=\"no tag\"/>" + fr +
               "</locale-config>",
           open +
               " android:defaultLocale=\"fr\"><locale android:name=\"fr,de-DE\"/>"
               "<locale android:name=\"de-DE\"/>" +
               fr + "</locale-config>",
           open + R"( android:defaultLocale="en\u0000-US"><locale android:name="\u0065n"/>)" + fr +
               "</locale-config>",
           open + " android:defaultLocale=\"@null\"><locale android:name=\"@empty\"/>" + fr +
               "</locale-config>",
           open + " android:defaultLocale=\" en\"><locale android:name=\" en\"/>" + fr +
               "</locale-config>",
           open + " android:defaultLocale=\"12\"><locale android:name=\"12\"/>" + fr +
               "</locale-config>",
           // These fail.
           open + "\n  android:defaultLocale=\"en-us\"><locale android:name=\"en-US\"/>" +
               "</locale-config>",
           open + " android:defaultLocale=\"13\"><locale android:name=\"12\"/></locale-config>",
           open + " android:defaultLocale=\"de\"/>",
           "<!-- a comment -->\n<locales " + std::string(kAndroid) + ">" + fr + "</locales>",
       }) {
    SCOPED_TRACE(text);
    TempDir dir;
    dir.write("res/xml/locales_config.xml", text);
    std::vector<Diagnostic> fileErrors;
    const std::optional<LocaleConfig> want =
        parseLocaleConfig(dir.path() / "res/xml/locales_config.xml", &fileErrors);
    failed += !want;
    for (const bool android : {false, true}) {
      for (const bool hrt : {false, true}) {
        SCOPED_TRACE(std::string(android ? "with" : "without") + " android" +
                     (hrt ? ", .hrt" : ""));
        const ResourceTable table =
            withApp(android ? androidTable(dir) : ResourceTable(), dir, hrt);
        const Resources resources(table);
        const std::optional<ResId> id = table.find("com.example:xml/locales_config");
        ASSERT_TRUE(id);
        std::vector<Diagnostic> errors;
        const std::optional<LocaleConfig> got = getLocaleConfig(resources, *id, &errors);
        ASSERT_EQ(got.has_value(), want.has_value());
        ASSERT_EQ(errors.size(), want ? 0u : 1u);
        if (got) {
          EXPECT_EQ(got->supported, want->supported);
          EXPECT_EQ(got->defaultLocale, want->defaultLocale);
        } else {
          EXPECT_EQ(errors[0].message, fileErrors.at(0).message);
          EXPECT_EQ(errors[0].line, fileErrors.at(0).line);
          EXPECT_EQ(errors[0].file, std::filesystem::path("xml/locales_config.xml"));
          EXPECT_FALSE(getLocaleConfig(resources, *id));
        }
      }
    }
  }
  EXPECT_EQ(failed, 4u);
}

// A reference is what it leads to for the configuration, as TypedArray.getString has it.
TEST(GetLocaleConfig, FollowsReferences) {
  TempDir dir;
  dir.write("res/values/v.xml",
            "<resources><string name=\"fr\">fr-FR</string><string name=\"to\">@string/fr</string>"
            "<string name=\"none\">@null</string><string name=\"styled\"><b>ja</b></string>"
            "<string name=\"cut\">de\\u0000x</string><integer name=\"n\">5</integer>"
            "<string name=\"own\">en</string><attr name=\"a\"/></resources>");
  dir.write("res/values-ko/v.xml", "<resources><string name=\"own\">ko</string></resources>");
  const auto config = [&](const std::string& defaultLocale, const std::vector<const char*>& names) {
    std::string text = std::string("<locale-config ") + kAndroid;
    if (!defaultLocale.empty()) text += " android:defaultLocale=\"" + defaultLocale + "\"";
    text += ">";
    for (const char* name : names) text += std::string("<locale android:name=\"") + name + "\"/>";
    return text + "</locale-config>";
  };
  dir.write("res/xml/all.xml",
            config("@string/to", {"@string/fr", "@string/none", "@string/styled", "@string/cut",
                                  "@integer/n", "?attr/a", "@xml/all"}));
  dir.write("res/xml/written.xml", config("@string/to", {"fr-FR"}));
  dir.write("res/xml/own.xml", config("", {"@string/own"}));
  dir.write("res/xml/number.xml", config("5", {"@integer/n"}));
  dir.write("res/xml/null.xml", config("@string/none", {"fr"}));
  dir.write("res/xml/not.xml", config("@string/own", {"@string/fr"}));

  for (const bool android : {false, true}) {
    for (const bool hrt : {false, true}) {
      SCOPED_TRACE(std::string(android ? "with" : "without") + " android" + (hrt ? ", .hrt" : ""));
      const ResourceTable table = withApp(android ? androidTable(dir) : ResourceTable(), dir, hrt);
      Resources resources(table);
      const auto read = [&](const std::string& name) {
        return getLocaleConfig(resources, table.find("com.example:xml/" + name).value_or(0));
      };
      const std::optional<LocaleConfig> all = read("all");
      ASSERT_TRUE(all);
      EXPECT_EQ(all->supported, tags({"fr-FR", "ja", "de"}));
      EXPECT_EQ(all->defaultLocale, parseLanguageTag("fr-FR"));
      const std::optional<LocaleConfig> written = read("written");
      ASSERT_TRUE(written);
      EXPECT_EQ(written->defaultLocale, parseLanguageTag("fr-FR"));
      // The file alone has only the text of the reference, which is not the name.
      EXPECT_FALSE(parseLocaleConfig(dir.path() / "res/xml/written.xml"));
      // The text of a number is that of the string "5".
      EXPECT_TRUE(read("number"));
      const std::optional<LocaleConfig> null = read("null");
      ASSERT_TRUE(null);
      EXPECT_FALSE(null->defaultLocale);
      EXPECT_FALSE(read("not"));

      const std::optional<LocaleConfig> own = read("own");
      ASSERT_TRUE(own);
      EXPECT_EQ(own->supported, tags({"en"}));
      resources.setConfiguration(Config{}, tags({"ko-KR"}));
      const std::optional<LocaleConfig> korean = read("own");
      ASSERT_TRUE(korean);
      EXPECT_EQ(korean->supported, tags({"ko"}));
    }
  }
}

// A <locale> that a feature flag leaves out is not in the table, as it is not in an app that aapt2
// makes, but is in the file, which parseLocaleConfig reads without the flags.
TEST(GetLocaleConfig, IsWithoutWhatAFlagLeavesOut) {
  TempDir dir;
  const std::string locales =
      "<locale android:name=\"ko\"/><locale android:name=\"de\" android:featureFlag=\"a.b\"/>"
      "<locale android:name=\"fr\" android:featureFlag=\"!a.b\"/></locale-config>";
  dir.write("res/xml/a.xml", std::string("<locale-config ") + kAndroid + ">" + locales);
  dir.write("res/xml/b.xml",
            std::string("<locale-config ") + kAndroid + " android:defaultLocale=\"de\">" + locales);
  LoadOptions off;
  off.featureFlags["a.b"] = false;
  ResourceTable folder;
  std::vector<Diagnostic> errors;
  ASSERT_TRUE(folder.addPackage(dir.path() / "res", "com.example", kAppPackageId, off, &errors))
      << (errors.empty() ? "" : errors[0].message);
  dir.write("app.hrt", toHrt(*folder.package("com.example")));
  ResourceTable hrt;
  ASSERT_TRUE(hrt.addHrt(dir.path() / "app.hrt"));
  for (const ResourceTable* table : {&folder, &hrt}) {
    SCOPED_TRACE(table == &hrt ? ".hrt" : "res/");
    const Resources resources(*table);
    const std::optional<LocaleConfig> a =
        getLocaleConfig(resources, table->find("com.example:xml/a").value_or(0));
    ASSERT_TRUE(a);
    EXPECT_EQ(a->supported, tags({"ko", "fr"}));
    // Its default is none of the names that are left.
    EXPECT_FALSE(getLocaleConfig(resources, table->find("com.example:xml/b").value_or(0)));
  }
  for (const char* file : {"res/xml/a.xml", "res/xml/b.xml"}) {
    const std::optional<LocaleConfig> all = parseLocaleConfig(dir.path() / file);
    ASSERT_TRUE(all) << file;
    EXPECT_EQ(all->supported, tags({"ko", "de", "fr"})) << file;
  }
}

TEST(GetLocaleConfig, FailsForWhatIsNoXmlFile) {
  TempDir dir;
  dir.write("res/values/v.xml", "<resources><string name=\"s\">fr</string></resources>");
  dir.write("res/raw/r.xml", std::string("<locale-config ") + kAndroid +
                                 "><locale android:name=\"fr\"/>" + "</locale-config>");
  const ResourceTable table = withApp(ResourceTable(), dir, false);
  const Resources resources(table);
  for (const char* name : {"string/s", "raw/r", "xml/none"}) {
    SCOPED_TRACE(name);
    std::vector<Diagnostic> errors;
    EXPECT_FALSE(getLocaleConfig(
        resources, table.find(std::string("com.example:") + name).value_or(0), &errors));
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].message,
              "the resource of the LocaleConfig is not there, or is no XML file");
    EXPECT_TRUE(errors[0].file.empty());
    EXPECT_EQ(errors[0].line, 0);
  }
}

}  // namespace
}  // namespace hydroid::res
