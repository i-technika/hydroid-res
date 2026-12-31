// Opens the .hrt files that a web app is linked with, which are in Emscripten's file system in
// memory, deletes them there, and then reads a string of the app and a color of the framework.
#include <cstdio>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"

namespace res = hydroid::res;

int main() {
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  for (const char* file : {"/framework.hrt", "/app.hrt"}) {
    if (!table.addHrt(file, &errors)) {
      for (const res::Diagnostic& e : errors) std::cerr << e << '\n';
      return 1;
    }
  }
  // The table has a copy, so the files are only in the way.
  for (const char* file : {"/framework.hrt", "/app.hrt"}) {
    if (std::remove(file) != 0 || std::fopen(file, "rb") != nullptr) {
      std::cerr << file << " is not deleted\n";
      return 1;
    }
  }

  const std::optional<res::ResId> hello = table.find("com.example:string/hello");
  const std::optional<res::ResId> style = table.find("com.example:style/Theme.App");
  const std::optional<res::ResId> background = table.find("android:attr/colorBackground");
  if (!hello || !style || !background) {
    std::cerr << "a name is not found\n";
    return 1;
  }
  const res::Resources resources(table);
  const res::Candidate* c = resources.candidate(*hello);
  std::string text = "none";
  if (c != nullptr) text = table.package("com.example")->strings.at(c->value.index()).view();
  res::Theme theme(resources);
  theme.applyStyle(*style, true);
  const std::optional<res::ResolvedValue> color = theme.attr(*background);
  if (text != "Hello" || !color || color->value.kind() != res::ValueKind::Color ||
      color->value.argb() != 0xFFFAFAFA) {
    std::cerr << "string/hello is '" << text << "', or colorBackground is not #FAFAFA\n";
    return 1;
  }
  std::cout << text << '\n';
  return 0;
}
