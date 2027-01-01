#include "view.h"

const char* viewVersion() { return hydroid_res_version(); }

std::unique_ptr<hydroid::res::ResourceTable> viewTable(const char* hrt) {
  auto table = std::make_unique<hydroid::res::ResourceTable>();
  if (!table->addHrt(hrt)) return nullptr;
  return table;
}

hydroid_res_table* viewCTable(const char* hrt) {
  hydroid_res_table* table = hydroid_res_table_create();
  if (table != nullptr && !hydroid_res_table_add_hrt(table, hrt)) {
    hydroid_res_table_destroy(table);
    return nullptr;
  }
  return table;
}

std::string viewHello(const hydroid::res::ResourceTable& table) { return helloOf(table); }

std::string viewHello(const hydroid_res_table* table) { return helloOf(table); }
