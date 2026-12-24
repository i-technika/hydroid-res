// A program that has a pugixml and an expat of its own, of other versions than those inside
// hydroid-res and in modes hydroid-res does not use: each must get its own (#434). It loads the
// res/ folder given, which hydroid-res reads with both of its own.
#include <expat.h>
#include <pugixml.hpp>

#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"

namespace res = hydroid::res;

namespace {

constexpr std::string_view kHelloInKorean =
    "\xEC\x95\x88\xEB\x85\x95\xED\x95\x98\xEC\x84\xB8\xEC\x9A\x94";

#define STRING(x) #x
#define VERSION(a, b, c) "expat_" STRING(a) "." STRING(b) "." STRING(c)

void XMLCALL startElement(void* data, const XML_Char* name, const XML_Char**) {
  static_assert(sizeof(XML_Char) == 2, "expat is not in its UTF-16 mode");
  std::u16string& names = *static_cast<std::u16string*>(data);
  for (; *name; ++name) names += static_cast<char16_t>(*name);
}

bool ownExpatReads() {
  const std::string_view version = XML_ExpatVersion();
  if (version != VERSION(XML_MAJOR_VERSION, XML_MINOR_VERSION, XML_MICRO_VERSION)) {
    std::cerr << "the expat of the program is " << version << '\n';
    return false;
  }
  const std::string_view text = "<a><b/></a>";
  std::u16string names;
  XML_Parser parser = XML_ParserCreate(nullptr);
  XML_SetUserData(parser, &names);
  XML_SetStartElementHandler(parser, startElement);
  const XML_Status status = XML_Parse(parser, text.data(), static_cast<int>(text.size()), 1);
  XML_ParserFree(parser);
  if (status != XML_STATUS_OK || names != u"ab") {
    std::cerr << "the expat of the program reads something else\n";
    return false;
  }
  return true;
}

bool ownPugixmlReads() {
  pugi::xml_document document;
  if (!document.load_string(L"<a b='1'/>") ||
      std::wstring_view(document.child(L"a").attribute(L"b").value()) != L"1") {
    std::cerr << "the pugixml of the program reads something else\n";
    return false;
  }
  return true;
}

bool hydroidResReads(const char* folder) {
  res::ResourceTable table;
  std::vector<res::Diagnostic> errors;
  if (!table.addPackage(folder, "com.example", 0x7f, &errors)) {
    for (const res::Diagnostic& e : errors) std::cerr << e << '\n';
    return false;
  }
  const std::optional<res::ResId> hello = table.find("com.example:string/hello");
  const std::optional<res::Config> korean = res::parseConfig("ko");
  if (!hello || !korean) {
    std::cerr << "no string/hello, or no ko\n";
    return false;
  }
  res::Resources resources(table);
  resources.setConfiguration(res::Config{}, {*korean});
  const res::Candidate* c = resources.candidate(*hello);
  if (c == nullptr ||
      table.package("com.example")->strings.at(c->value.index()) != kHelloInKorean) {
    std::cerr << "string/hello is something else in ko\n";
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: consumer-own-xml <res>\n";
    return 2;
  }
  const bool expat = ownExpatReads();
  const bool pugixml = ownPugixmlReads();
  return hydroidResReads(argv[1]) && expat && pugixml ? 0 : 1;
}
