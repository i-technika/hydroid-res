// The constants that hydroid-rc makes of res/ and files/, in a C++ program that uses them, as
// main.swift and Program.cs do in theirs: each is the id that the library finds for the name, and
// the array of a styleable goes into obtainStyledAttributes of C++ and of C as it is. The arguments
// are the .hrt files of framework/, of res/ and of files/.

#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid_res.h"

// Its macros come before the constants, as they may in any program, max and min among them.
#ifdef _WIN32
#include <windows.h>
#endif
// As X11's Xlib.h has them, which is not there on every machine.
#define Always 2
#define Bool int
#define False 0
#define None 0L
#define Status int
#define Success 0
#define True 1

#include "R.h"
#include "android_R.h"
#include "files_R.h"

namespace {

namespace files = app::std::Int::UInt32::R;

constexpr int kFiles = 3;

int failures = 0;

void check(bool ok, const std::string& what) {
  if (ok) return;
  std::fprintf(stderr, "failed: %s\n", what.c_str());
  failures++;
}

struct Named {
  std::uint32_t id;
  const char* name;
};

const Named kNames[] = {
    {R::attr::Styleable, "attr/Styleable"},
    {R::attr::a_dotted, "attr/a.dotted"},
    {R::attr::own, "attr/own"},
    {R::bool_::on, "bool/on"},
    {R::drawable::shape, "drawable/shape"},
    {R::layout::main, "layout/main"},
    {R::raw::_1st, "raw/1st"},
    {R::string::title, "string/title"},
    {R::string::with_dot, "string/with.dot"},
    {R::string::with_dash, "string/with-dash"},
    {R::string::_, "string/_"},
    {R::string::한글, "string/한글"},
    {R::string::col_leccio, "string/col·leccio"},
    {R::string::a_, "string/a፩"},
    {R::string::_a, "string/℘a"},
    {R::string::func, "string/func"},
    {R::string::nil_, "string/nil"},
    {R::string::Any, "string/Any"},
    {R::string::template_, "string/template"},
    {R::string::delete_, "string/delete"},
    {R::string::and_, "string/and"},
    {R::string::uint, "string/uint"},
    {R::string::string, "string/string"},
    {R::string::object, "string/object"},
    {R::string::self, "string/self"},
    {R::string::Self, "string/Self"},
    {R::string::Type, "string/Type"},
    {R::string::Protocol, "string/Protocol"},
    {R::string::init, "string/init"},
    {R::string::R, "string/R"},
    {R::string::std, "string/std"},
    {R::string::uint32_t, "string/uint32_t"},
    {R::string::Swift, "string/Swift"},
    {R::string::Int, "string/Int"},
    {R::string::UInt32, "string/UInt32"},
    {R::string::String, "string/String"},
    {R::string::Equals, "string/Equals"},
    {R::string::ERROR_, "string/ERROR"},
    {R::string::TRUE_, "string/TRUE"},
    {R::string::NULL_, "string/NULL"},
    {R::string::small_, "string/small"},
    {R::string::errno_, "string/errno"},
    {R::string::THIS__, "string/THIS"},
    {R::string::None_, "string/None"},
    {R::string::Bool_, "string/Bool"},
    {R::string::Status_, "string/Status"},
    {R::string::True_, "string/True"},
    {R::string::False_, "string/False"},
    {R::string::Success_, "string/Success"},
    {R::string::Always_, "string/Always"},
    {R::string::max, "string/max"},
    {R::style::Theme_App, "style/Theme.App"},
    {android::R::attr::text, "android:attr/text"},
    {android::R::attr::textColor, "android:attr/textColor"},
    {files::attr::own, "com.example.files:attr/own"},
    {files::drawable::a_b, "com.example.files:drawable/a–b"},
    {files::raw::a_b, "com.example.files:raw/a–b"},
    {files::raw::안내_1_, "com.example.files:raw/안내（1）"},
    {files::raw::_١, "com.example.files:raw/١"},
    {files::raw::_, "com.example.files:raw/😀"},
};

// Known as it is compiled, in the order of the ids and not in that written.
static_assert(R::styleable::MyView.size() == 5);
static_assert(R::styleable::MyView.ids[R::styleable::MyView_android_textColor] ==
              android::R::attr::textColor);
static_assert(R::styleable::MyView.ids[R::styleable::MyView_android_text] ==
              android::R::attr::text);
static_assert(R::styleable::MyView_android_lockPatternStyle == 2);
static_assert(R::styleable::MyView.ids[R::styleable::MyView_a_dotted] == R::attr::a_dotted);
static_assert(R::styleable::MyView.ids[R::styleable::MyView_own] == R::attr::own);
static_assert(R::styleable::My_Dotted.ids[R::styleable::My_Dotted_own] == R::attr::own);
static_assert(R::styleable::Styleable.ids[R::styleable::Styleable_Styleable] == R::attr::Styleable);
static_assert(R::styleable::std.ids[R::styleable::std_own] == R::attr::own);
static_assert(R::styleable::R.size() == 0);
static_assert(files::styleable::Files.ids[files::styleable::Files_own] == files::attr::own);
// With that which is private, of whose place there is no constant.
static_assert(android::R::styleable::TextView.size() == 3);
static_assert(android::R::styleable::TextView.ids[android::R::styleable::TextView_text] ==
              android::R::attr::text);

void checkCpp(char* const* paths) {
  namespace res = hydroid::res;
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  bool loaded = true;
  for (int i = 0; i < kFiles; i++) loaded = loaded && table.addHrt(paths[i], &errors);
  check(loaded, "the .hrt files load");
  if (!loaded) return;
  for (const Named& named : kNames) {
    check(table.find(named.name, "com.example") == named.id, named.name);
  }
  const res::Resources resources(table);
  res::Theme theme(resources);
  check(theme.applyStyle(R::style::Theme_App, false), "applyStyle");
  const res::TypedArray values = res::obtainStyledAttributes(theme, nullptr, R::styleable::MyView);
  check(values.size() == R::styleable::MyView.size(), "size");
  check(values.getString(R::styleable::MyView_own) == std::string_view("one"), "MyView_own");
  check(values.getString(R::styleable::MyView_android_text) == std::string_view("of the theme"),
        "MyView_android_text");
  check(!values.hasValue(R::styleable::MyView_android_textColor), "MyView_android_textColor");
  check(res::obtainStyledAttributes(theme, nullptr, R::styleable::R).size() == 0, "R");
}

void checkC(char* const* paths) {
  hydroid_res_table* const table = hydroid_res_table_create();
  bool loaded = table != nullptr;
  for (int i = 0; i < kFiles; i++) {
    loaded = loaded && hydroid_res_table_add_hrt(table, paths[i]) != 0;
  }
  check(loaded, "the .hrt files load with the C API");
  if (loaded) {
    for (const Named& named : kNames) {
      check(hydroid_res_table_find(table, named.name, "com.example") == named.id,
            std::string(named.name) + " of the C API");
    }
    hydroid_res_resources* const resources = hydroid_res_resources_create(table);
    hydroid_res_theme* const theme = hydroid_res_theme_create(resources);
    hydroid_res_theme_apply_style(theme, R::style::Theme_App, 0);
    hydroid_res_typed_array* const values = hydroid_res_obtain_styled_attributes(
        theme, nullptr, R::styleable::MyView.data(), R::styleable::MyView.size(), 0, 0, nullptr);
    hydroid_res_value value = {};
    check(hydroid_res_typed_array_value(values, R::styleable::MyView_own, &value, nullptr,
                                        nullptr) == 1 &&
              value.string != nullptr && std::string_view(value.string) == "one",
          "MyView_own of the C API");
    hydroid_res_typed_array_destroy(values);
    hydroid_res_theme_destroy(theme);
    hydroid_res_resources_destroy(resources);
  }
  hydroid_res_table_destroy(table);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 1 + kFiles) {
    std::fprintf(stderr,
                 "usage: hydroid-res-constants-test <framework.hrt> <constants.hrt> <files.hrt>\n");
    return 2;
  }
  checkCpp(argv + 1);
  checkC(argv + 1);
  return failures == 0 ? 0 : 1;
}
