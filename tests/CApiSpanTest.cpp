// What the C API keeps of the styled string it read last (#477): that the tags of a long text are
// read in the time of the text and the tags, not of the one times the other, and that what is kept
// is never taken for that of another text.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "HrtFile.h"
#include "TempDir.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid_res.h"

namespace hydroid::res {
namespace {

using test::TempDir;

constexpr const char* kPackage = "com.example";

struct Destroy {
  void operator()(hydroid_res_table* table) const { hydroid_res_table_destroy(table); }
  void operator()(hydroid_res_resources* of) const { hydroid_res_resources_destroy(of); }
};
using Table = std::unique_ptr<hydroid_res_table, Destroy>;

// Writes an app with `strings`, by their names, to `dir`.
void writeApp(const TempDir& dir, const std::vector<std::pair<std::string, std::string>>& strings) {
  std::string xml = "<resources>";
  for (const auto& [name, text] : strings) {
    xml.append("<string name='").append(name).append("'>").append(text).append("</string>");
  }
  dir.write("values/v.xml", xml + "</resources>");
}

Table tableOf(const TempDir& dir) {
  Table table(hydroid_res_table_create());
  EXPECT_EQ(
      hydroid_res_table_add_package(table.get(), dir.path().u8string().c_str(), kPackage, 0x7f), 1)
      << hydroid_res_table_error(table.get());
  return table;
}

// The string `name`, which is the table's, so it stays as long as that does.
hydroid_res_value stringOf(const Table& table, const std::string& name) {
  const std::unique_ptr<hydroid_res_resources, Destroy> resources(
      hydroid_res_resources_create(table.get()));
  const uint32_t id = hydroid_res_table_find(table.get(), ("@string/" + name).c_str(), kPackage);
  hydroid_res_value value{};
  EXPECT_EQ(hydroid_res_resources_value(resources.get(), id, &value, nullptr), 1) << name;
  EXPECT_EQ(value.kind, HYDROID_RES_VALUE_STYLED_STRING) << name;
  return value;
}

// Whether the tag at `index` of `value` is from and to these places, in units and in bytes.
bool isAt(const hydroid_res_value& value, size_t index, size_t utf16Start, size_t utf16End,
          size_t utf8Start, size_t utf8End) {
  hydroid_res_span span{};
  return hydroid_res_value_span(&value, index, &span) == 1 && span.utf16_start == utf16Start &&
         span.utf16_end == utf16End && span.utf8_start == utf8Start && span.utf8_end == utf8End;
}

std::string repeat(std::string_view of, size_t times) {
  std::string out;
  out.reserve(of.size() * times);
  for (size_t i = 0; i < times; i++) out += of;
  return out;
}

template <typename F>
double secondsOf(const char* what, F&& f) {
  const auto start = std::chrono::steady_clock::now();
  f();
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
  std::cout << what << ": " << took.count() << " s\n";
  return took.count();
}

// Of a text as long as aapt2 takes one, 32767 bytes, with 200,000 tags. To count through it for
// each is 2 * 10^11 / 30 steps, and to count from a place near by 10^8.
TEST(CApiSpan, ReadsManyTagsOfALongTextFast) {
  constexpr size_t kCharacters = 10000;
  constexpr size_t kTagsEach = 20;
  const TempDir dir;
  writeApp(dir, {{"s", repeat(repeat("<b/>", kTagsEach - 1) + "<i>\ud55c</i>", kCharacters)}});
  Table table;
  secondsOf("load", [&] { table = tableOf(dir); });
  const hydroid_res_value value = stringOf(table, "s");
  ASSERT_EQ(value.string_length, kCharacters * 3);
  const size_t count = hydroid_res_value_span_count(&value);
  ASSERT_EQ(count, kCharacters * kTagsEach);
  const auto wrong = [&](size_t i) {
    const size_t start = i / kTagsEach;
    const size_t end = start + (i % kTagsEach == kTagsEach - 1 ? 1 : 0);
    return !isAt(value, i, start, end, start * 3, end * 3);
  };
  size_t failures = 0;
  EXPECT_LT(secondsOf("in order",
                      [&] {
                        for (size_t i = 0; i < count; i++) failures += wrong(i) ? 1 : 0;
                      }),
            5);
  // And in any other.
  EXPECT_LT(secondsOf("from both ends",
                      [&] {
                        for (size_t i = 0; i < count; i++) {
                          failures += wrong(i % 2 == 0 ? i : count - i) ? 1 : 0;
                        }
                      }),
            5);
  EXPECT_EQ(failures, 0u);
}

// As many tags of a text that is no UTF-8, as a .hrt file may have: a character is a byte and all
// of 0x80 to 0xbf that follow, so one may be all of the text. The places are those counted from the
// start.
TEST(CApiSpan, ReadsManyTagsOfATextThatIsNoUtf8Fast) {
  constexpr size_t kBytes = 30000;
  constexpr size_t kTagsEach = 6;
  const TempDir dir;
  writeApp(dir, {{"s", repeat(repeat("<b/>", kTagsEach - 1) + "<i>a</i>", kBytes)}});
  ResourceTable table;
  ASSERT_TRUE(table.addPackage(dir.path(), kPackage, kAppPackageId));
  const std::string good(toHrt(table.packages().back()));
  const size_t at = good.find(std::string(kBytes, 'a'));
  ASSERT_NE(at, std::string::npos);

  const std::vector<std::string> pieces = {"a",
                                           "\u00e9",
                                           "\ud55c",
                                           "\U0001f600",
                                           std::string(300, '\x80'),
                                           "\xf0",
                                           "\xff\x80",
                                           "b" + std::string(1000, '\xbf'),
                                           std::string(100, 'x'),
                                           "\xf0" + std::string(256, '\x80'),
                                           repeat("\xf0", 200)};
  std::string mixed;
  for (size_t i = 0; mixed.size() < kBytes; i++) mixed += pieces[i * i % 31 % pieces.size()];
  mixed.resize(kBytes);
  const std::vector<std::pair<const char*, std::string>> texts = {
      {"one character", "a" + std::string(kBytes - 1, '\x80')},
      {"one of two units", "\xf0" + std::string(kBytes - 1, '\x80')},
      {"mixed", mixed}};
  for (const auto& [what, text] : texts) {
    SCOPED_TRACE(what);
    // The last place between two characters that is not after each unit, in both units.
    std::vector<std::pair<size_t, size_t>> places;
    for (size_t i = 0; i < kBytes;) {
      const std::pair<size_t, size_t> place(places.size(), i);
      places.push_back(place);
      if (static_cast<unsigned char>(text[i]) >= 0xf0) places.push_back(place);
      do i++;
      while (i < kBytes && (static_cast<unsigned char>(text[i]) & 0xc0) == 0x80);
    }
    places.emplace_back(places.size(), kBytes);
    const auto placeOf = [&](size_t units) { return places[std::min(units, places.size() - 1)]; };

    std::string bytes = good;
    bytes.replace(at, kBytes, text);
    test::rehash(bytes);
    const TempDir hrt;
    const std::filesystem::path file = hrt.path() / "app.hrt";
    ASSERT_NO_FATAL_FAILURE(test::writeBytes(file, bytes));
    const Table read(hydroid_res_table_create());
    ASSERT_EQ(hydroid_res_table_add_hrt(read.get(), file.u8string().c_str()), 1)
        << hydroid_res_table_error(read.get());
    const hydroid_res_value value = stringOf(read, "s");
    ASSERT_EQ(std::string_view(value.string, value.string_length), text);
    ASSERT_EQ(hydroid_res_value_span_count(&value), kBytes * kTagsEach);
    size_t failures = 0;
    EXPECT_LT(secondsOf(what,
                        [&] {
                          for (size_t i = 0; i < kBytes * kTagsEach; i++) {
                            const size_t unit = i / kTagsEach;
                            const auto [start16, start8] = placeOf(unit);
                            const auto [end16, end8] =
                                placeOf(i % kTagsEach == kTagsEach - 1 ? unit + 1 : unit);
                            if (!isAt(value, i, start16, end16, start8, end8)) failures++;
                          }
                        }),
              5);
    EXPECT_EQ(failures, 0u);
  }
}

// A tag as long as aapt2 takes one is nearly all attributes, where its value has ';' and '='.
TEST(CApiSpan, ReadsManyAttributesOfALongTagFast) {
  constexpr size_t kAttributes = 10000;
  constexpr size_t kTags = 20;
  const TempDir dir;
  writeApp(dir,
           {{"s", repeat("<font a='" + repeat(";b=", kAttributes - 1) + "'>x</font>", kTags)}});
  const Table table = tableOf(dir);
  const hydroid_res_value value = stringOf(table, "s");
  ASSERT_EQ(hydroid_res_value_span_count(&value), kTags);
  size_t failures = 0;
  const double took = secondsOf("attributes", [&] {
    for (size_t i = 0; i < kTags; i++) {
      hydroid_res_span_attribute a{};
      for (size_t j = 0; j < kAttributes; j++) {
        const bool found = hydroid_res_value_span_attribute(&value, i, j, &a) == 1;
        if (!found || std::string_view(a.name, a.name_length) != (j == 0 ? "a" : "b")) failures++;
      }
      if (hydroid_res_value_span_attribute(&value, i, kAttributes, &a) != 0) failures++;
    }
  });
  EXPECT_LT(took, 5);
  EXPECT_EQ(failures, 0u);
}

// The characters of each size, and the places kept within one: every unit of the text, by a tag
// with nothing in it before each character, and one in which it is.
TEST(CApiSpan, CountsEveryCharacterOfALongText) {
  const std::vector<std::string> characters = {"a", "\u00e9", "\ud55c", "\U0001f600"};
  // By how many one-unit characters come first, so that a character of two is across each place.
  for (size_t shift = 0; shift < 4; shift++) {
    SCOPED_TRACE(shift);
    std::string xml = std::string(shift, 'x');
    std::vector<std::pair<size_t, size_t>> places;
    size_t utf16 = shift;
    size_t utf8 = shift;
    for (size_t i = 0; i < 2000; i++) {
      const std::string& c = characters[i % 7 < 4 ? 3 : i % 4];
      xml.append("<b/><i>").append(c).append("</i>");
      places.emplace_back(utf16, utf8);
      utf16 += c.size() == 4 ? 2 : 1;
      utf8 += c.size();
    }
    places.emplace_back(utf16, utf8);
    const TempDir dir;
    writeApp(dir, {{"s", xml}});
    const Table table = tableOf(dir);
    const hydroid_res_value value = stringOf(table, "s");
    ASSERT_EQ(value.string_length, utf8);
    ASSERT_EQ(hydroid_res_value_span_count(&value), 4000u);
    size_t failures = 0;
    for (size_t i = 0; i < 2000; i++) {
      const auto [start16, start8] = places[i];
      const auto [end16, end8] = places[i + 1];
      if (!isAt(value, 2 * i, start16, start16, start8, start8)) failures++;
      if (!isAt(value, 2 * i + 1, start16, end16, start8, end8)) failures++;
    }
    EXPECT_EQ(failures, 0u);
  }
}

// A long text that ends at a NUL, whose tags are cut off there.
TEST(CApiSpan, CutsTheTagsOfALongTextOffAtItsNul) {
  const TempDir dir;
  writeApp(dir, {{"s", repeat("\ud55c", 600) + "<b>x\\u0000" + repeat("y", 600) + "</b><i>z</i>"}});
  const Table table = tableOf(dir);
  const hydroid_res_value value = stringOf(table, "s");
  ASSERT_EQ(hydroid_res_value_span_count(&value), 2u);
  EXPECT_TRUE(isAt(value, 0, 600, 601, 1800, 1801));
  EXPECT_TRUE(isAt(value, 1, 601, 601, 1801, 1801));
}

// Two texts, and the attributes of two tags, each read in turn, and on two threads at once.
TEST(CApiSpan, ReadsTextsInTurn) {
  const TempDir dir;
  writeApp(dir, {{"a", repeat("a", 900) + "<b k='1;l=2' m='3'>x</b><i k='4' m='5;n=6'/>"},
                 {"b", repeat("\ud55c", 900) + "<b k='1;l=2' m='3'>x</b><i k='4' m='5;n=6'/>"}});
  const Table table = tableOf(dir);
  const hydroid_res_value a = stringOf(table, "a");
  const hydroid_res_value b = stringOf(table, "b");
  const auto attribute = [](const hydroid_res_value& value, size_t span, size_t index) {
    hydroid_res_span_attribute of{};
    if (hydroid_res_value_span_attribute(&value, span, index, &of) != 1) return std::string("none");
    return std::string(of.name, of.name_length) + "=" + std::string(of.value, of.value_length);
  };
  const auto read = [&](size_t times) {
    size_t failures = 0;
    for (size_t i = 0; i < times; i++) {
      failures += isAt(a, 0, 900, 901, 900, 901) ? 0 : 1;
      failures += isAt(b, 0, 900, 901, 2700, 2701) ? 0 : 1;
      failures += isAt(a, 1, 901, 901, 901, 901) ? 0 : 1;
      failures += isAt(b, 1, 901, 901, 2701, 2701) ? 0 : 1;
      failures += attribute(a, 0, 2) == "m=3" ? 0 : 1;
      failures += attribute(a, 1, 2) == "n=6" ? 0 : 1;
      failures += attribute(a, 1, 0) == "k=4" ? 0 : 1;
      failures += attribute(a, 1, 1) == "m=5" ? 0 : 1;
      failures += attribute(a, 1, 1) == "m=5" ? 0 : 1;
      failures += attribute(a, 1, 3) == "none" ? 0 : 1;
      failures += attribute(a, 1, 3) == "none" ? 0 : 1;
      failures += attribute(b, 0, 1) == "l=2" ? 0 : 1;
    }
    return failures;
  };
  EXPECT_EQ(read(10), 0u);
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
  size_t other = 1;
  std::thread thread([&] { other = read(200); });
  EXPECT_EQ(read(200), 0u);
  thread.join();
  EXPECT_EQ(other, 0u);
#endif
}

// A table that takes the memory of one that went, so that another text is where one was.
TEST(CApiSpan, ForgetsATextOfATableThatWent) {
  // Each of 800 units before the <b>, and as many bytes, but not at the <i/> after the first 400.
  struct App {
    std::string before;
    std::string after;
    std::string tag;
  };
  const std::vector<App> apps = {
      {repeat("a", 400), repeat("a", 200) + repeat("\ud55c", 200), "<b k='1' l='2' m='3'>"},
      {repeat("\ud55c", 200) + repeat("a", 200), repeat("a", 400), "<b k='12345' l='2' m='3'>"},
      {repeat("\u00e9", 200) + repeat("a", 200), repeat("a", 200) + repeat("\u00e9", 200),
       "<b k='1' l='2' m='3'>"}};
  const TempDir hrt;
  std::vector<std::unique_ptr<TempDir>> dirs;
  const auto fileOf = [&](size_t i) { return hrt.path() / (std::to_string(i) + ".hrt"); };
  for (const App& app : apps) {
    const std::filesystem::path file = fileOf(dirs.size());
    dirs.push_back(std::make_unique<TempDir>());
    writeApp(*dirs.back(), {{"s", app.before + "<i/>" + app.after + app.tag + "x</b>"}});
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dirs.back()->path(), kPackage, kAppPackageId));
    ASSERT_NO_FATAL_FAILURE(test::writeBytes(file, toHrt(table.packages().back())));
  }
  uintptr_t last = 0;
  size_t again = 0;
  for (size_t round = 0; round < 60; round++) {
    SCOPED_TRACE(round);
    const size_t i = round % apps.size();
    Table table(hydroid_res_table_create());
    if (round < 30) {
      ASSERT_EQ(hydroid_res_table_add_hrt(table.get(), fileOf(i).u8string().c_str()), 1)
          << hydroid_res_table_error(table.get());
    } else {
      table = tableOf(*dirs[i]);
    }
    const hydroid_res_value value = stringOf(table, "s");
    const auto at = reinterpret_cast<uintptr_t>(value.string);
    if (at == last) again++;
    last = at;
    ASSERT_EQ(hydroid_res_value_span_count(&value), 2u);
    const size_t bytes = apps[i].before.size();
    ASSERT_TRUE(isAt(value, 0, 400, 400, bytes, bytes));
    ASSERT_TRUE(isAt(value, 1, 800, 801, 1200, 1201));
    hydroid_res_span_attribute a{};
    ASSERT_EQ(hydroid_res_value_span_attribute(&value, 1, 1, &a), 1);
    ASSERT_EQ(std::string_view(a.name, a.name_length), "l");
  }
  // Not checked, as it is up to the system.
  std::cout << again << " of 60 texts were where the one before was\n";
}

// And a package that takes the memory of one that was replaced, or taken out, in the same table or
// in a copy that takes its place. Each is read after two changes: as a package is replaced the one
// before is still there, so that only the next can be where that was.
TEST(CApiSpan, ForgetsATextOfAPackageThatWasReplaced) {
  // Each of 900 units and 1200 bytes, with the tag at the 700th unit, and attributes of as many
  // bytes, of which the second starts at another.
  struct App {
    std::string text;
    size_t start;  // of the tag, in bytes
    size_t end;
    std::string face;
  };
  const App apps[] = {
      {repeat("\u00e9", 300) + repeat("a", 400) + "<font color='#ff0000' face='a'>" +
           repeat("a", 10) + "</font>" + repeat("a", 190),
       1000, 1010, "a"},
      {repeat("a", 600) + repeat("\u00e9", 100) + "<font color='#f00' face='abcd'>" +
           repeat("\u00e9", 10) + "</font>" + repeat("\u00e9", 190),
       800, 820, "abcd"}};
  const TempDir hrt;
  std::string files[2];
  for (size_t i = 0; i < 2; i++) {
    const TempDir dir;
    writeApp(dir, {{"s", apps[i].text}});
    ResourceTable table;
    ASSERT_TRUE(table.addPackage(dir.path(), kPackage, kAppPackageId));
    const std::filesystem::path file = hrt.path() / (std::to_string(i) + ".hrt");
    ASSERT_NO_FATAL_FAILURE(test::writeBytes(file, toHrt(table.packages().back())));
    files[i] = file.u8string();
  }

  const auto replace = [](Table& table, const char* file) {
    return hydroid_res_table_replace_hrt(table.get(), file);
  };
  const auto replaceInACopy = [](Table& table, const char* file) {
    Table copy(hydroid_res_table_copy(table.get()));
    const int replaced = hydroid_res_table_replace_hrt(copy.get(), file);
    table = std::move(copy);
    return replaced;
  };
  const auto removeAndAdd = [](Table& table, const char* file) {
    const int removed = hydroid_res_table_remove_package(table.get(), kPackage);
    return removed == 1 ? hydroid_res_table_add_hrt(table.get(), file) : removed;
  };
  using Change = int (*)(Table&, const char*);
  const std::pair<const char*, Change> changes[] = {
      {"replaced", replace}, {"replaced in a copy", replaceInACopy}, {"removed", removeAndAdd}};
  for (const auto& [how, change] : changes) {
    SCOPED_TRACE(how);
    Table table(hydroid_res_table_create());
    ASSERT_EQ(hydroid_res_table_add_hrt(table.get(), files[0].c_str()), 1);
    uintptr_t last = 0;
    size_t again = 0;
    for (size_t round = 0; round < 20; round++) {
      SCOPED_TRACE(round);
      const App& app = apps[round % 2];
      for (size_t i = 0; i < 2; i++) {
        ASSERT_EQ(change(table, files[round % 2].c_str()), 1)
            << hydroid_res_table_error(table.get());
      }
      const hydroid_res_value value = stringOf(table, "s");
      const auto at = reinterpret_cast<uintptr_t>(value.string);
      if (at == last) again++;
      last = at;
      ASSERT_EQ(hydroid_res_value_span_count(&value), 1u);
      ASSERT_TRUE(isAt(value, 0, 700, 710, app.start, app.end));
      hydroid_res_span_attribute a{};
      ASSERT_EQ(hydroid_res_value_span_attribute(&value, 0, 1, &a), 1);
      ASSERT_EQ(std::string_view(a.name, a.name_length), "face");
      ASSERT_EQ(std::string_view(a.value, a.value_length), app.face);
    }
    // Not checked, as it is up to the system.
    std::cout << how << ": " << again << " of 20 texts were where the one before was\n";
  }
}

}  // namespace
}  // namespace hydroid::res
