/* The C API of an installed hydroid-res: a string of the .hrt file given, in two languages. With a
 * version after it, the library is of that one, and not of that of the headers. */
#include <stdio.h>
#include <string.h>

#include "hydroid_res.h"

static int is(const hydroid_res_resources* resources, uint32_t id, const char* expected) {
  hydroid_res_value value;
  if (hydroid_res_resources_value(resources, id, &value, NULL) != 1 ||
      value.kind != HYDROID_RES_VALUE_STRING || strcmp(value.string, expected) != 0) {
    fprintf(stderr, "string/hello is not '%s'\n", expected);
    return 0;
  }
  return 1;
}

int main(int argc, char** argv) {
  const char* locales[] = {"ko-KR"};
  const char* version = argc == 3 ? argv[2] : HYDROID_RES_VERSION;
  hydroid_res_config device;
  hydroid_res_table* table;
  hydroid_res_resources* resources;
  uint32_t hello;
  int ok;

  if (argc != 2 && argc != 3) {
    fprintf(stderr, "usage: consumer-c <file.hrt> [version]\n");
    return 2;
  }
  if (strcmp(hydroid_res_version(), version) != 0) {
    fprintf(stderr, "the library is %s, not %s\n", hydroid_res_version(), version);
    return 1;
  }
  table = hydroid_res_table_create();
  if (!table) return 1;
  if (!hydroid_res_table_add_hrt(table, argv[1])) {
    fprintf(stderr, "%s", hydroid_res_table_error(table));
    hydroid_res_table_destroy(table);
    return 1;
  }
  hello = hydroid_res_table_find(table, "@string/hello", "com.example");
  resources = hydroid_res_resources_create(table);
  if (!resources) return 1;
  ok = is(resources, hello, "Hello");
  memset(&device, 0, sizeof device);
  ok = hydroid_res_resources_set_configuration(resources, &device, locales, 1) == 1 && ok;
  ok = is(resources, hello, "\xEC\x95\x88\xEB\x85\x95\xED\x95\x98\xEC\x84\xB8\xEC\x9A\x94") && ok;
  hydroid_res_resources_destroy(resources);
  hydroid_res_table_destroy(table);
  return ok ? 0 : 1;
}
