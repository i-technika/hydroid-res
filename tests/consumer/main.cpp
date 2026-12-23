// The C++ API of an installed hydroid-res: a string of the .hrt file given, in two languages.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Version.h"

namespace res = hydroid::res;

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: consumer-cpp <file.hrt>\n";
    return 2;
  }
  if (std::string_view(res::version()) != HYDROID_RES_VERSION) {
    std::cerr << "the library is " << res::version() << ", the headers " HYDROID_RES_VERSION "\n";
    return 1;
  }

  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  if (!table.addHrt(argv[1], &errors)) {
    for (const res::Diagnostic& e : errors) std::cerr << e << '\n';
    return 1;
  }
  const std::optional<res::ResId> hello = table.find("com.example:string/hello");
  const std::optional<res::Config> korean = res::parseConfig("ko");
  if (!hello || !korean) {
    std::cerr << "no string/hello, or no ko\n";
    return 1;
  }

  res::Resources resources(table);
  const auto text = [&]() -> std::string {
    const res::Candidate* c = resources.candidate(*hello);
    if (c == nullptr) return "none";
    return std::string(table.package("com.example")->strings.at(c->value.index()));
  };
  const std::string english = text();
  resources.setConfiguration(res::Config{}, {*korean});
  const std::string translated = text();
  if (english != "Hello" ||
      translated != "\xEC\x95\x88\xEB\x85\x95\xED\x95\x98\xEC\x84\xB8\xEC\x9A\x94") {
    std::cerr << "string/hello is '" << english << "' and '" << translated << "'\n";
    return 1;
  }
  return 0;
}
