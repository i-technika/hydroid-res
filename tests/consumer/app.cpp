// A program that uses hydroid-res, and so does a shared library of it (view.h): there is one
// hydroid-res in the program, and each reads the tables of the .hrt file given that the other made,
// and frees them, by the C++ API and by the C API.
#include <iostream>

#include "view.h"

namespace {

bool isHello(const char* what, const std::string& text) {
  if (text == "Hello") return true;
  std::cerr << what << ": '" << text << "'\n";
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: consumer-app <file.hrt>\n";
    return 2;
  }
  if (viewVersion() != hydroid_res_version()) {
    std::cerr << "there are two hydroid-res in the program\n";
    return 1;
  }

  hydroid::res::ResourceTable table;
  hydroid_res_table* cTable = hydroid_res_table_create();
  if (!table.addHrt(argv[1]) || cTable == nullptr || !hydroid_res_table_add_hrt(cTable, argv[1])) {
    std::cerr << "the program does not load " << argv[1] << '\n';
    return 1;
  }
  const std::unique_ptr<hydroid::res::ResourceTable> ofView = viewTable(argv[1]);
  hydroid_res_table* cOfView = viewCTable(argv[1]);
  if (!ofView || cOfView == nullptr) {
    std::cerr << "the library does not load " << argv[1] << '\n';
    return 1;
  }

  bool ok = isHello("the library, of the program's table", viewHello(table));
  ok = isHello("the library, of the program's table, in C", viewHello(cTable)) && ok;
  ok = isHello("the program, of the library's table", helloOf(*ofView)) && ok;
  ok = isHello("the program, of the library's table, in C", helloOf(cOfView)) && ok;
  hydroid_res_table_destroy(cTable);
  hydroid_res_table_destroy(cOfView);
  return ok ? 0 : 1;
}
