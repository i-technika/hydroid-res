// Opens the .hrt files that a web app downloads as it runs, where JavaScript puts them in the
// memory of the program: fetched_test.js. They are in no file system, and nothing copies them.
#include <emscripten/emscripten.h>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"

namespace res = hydroid::res;

namespace {
res::ResourceTable table;
}

extern "C" {

// The `size` bytes at `data`, which malloc gave, and which are freed once no table uses them.
EMSCRIPTEN_KEEPALIVE int add_hrt(void* data, size_t size) {
  std::vector<res::Diagnostic> errors;
  if (table.addHrt(std::shared_ptr<const void>(data, std::free), size, &errors)) return 1;
  for (const res::Diagnostic& e : errors) std::cerr << e << '\n';
  return 0;
}

// The string/hello of the app, or "none".
EMSCRIPTEN_KEEPALIVE const char* hello() {
  static std::string text;
  text = "none";
  const std::optional<res::ResId> id = table.find("com.example:string/hello");
  if (!id) return text.c_str();
  const res::Resources resources(table);
  if (const res::Candidate* c = resources.candidate(*id)) {
    text = table.package("com.example")->strings.at(c->value.index()).view();
  }
  return text.c_str();
}

}  // extern "C"
