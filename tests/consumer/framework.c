/* The framework.zip of a release, unpacked: framework.hrt, loaded before the .hrt file of a res/
 * folder whose theme has its parent there, and a file of files/. */
#include <stdio.h>

#include "hydroid_res.h"

/* The value that Theme.App gives the attribute `name`. */
static int value_of(const hydroid_res_table* table, const hydroid_res_theme* theme,
                    const char* name, hydroid_res_value* out) {
  const uint32_t attr = hydroid_res_table_find(table, name, "com.example");
  if (hydroid_res_theme_value(theme, attr, 1, out, NULL, NULL) != 1) {
    fprintf(stderr, "Theme.App has no %s\n", name);
    return 0;
  }
  return 1;
}

static int check(const hydroid_res_table* table, hydroid_res_theme* theme, const char* folder) {
  const uint32_t style = hydroid_res_table_find(table, "@style/Theme.App", "com.example");
  hydroid_res_value value;
  char path[4096];
  FILE* file;

  if (hydroid_res_theme_apply_style(theme, style, 0) != 1) {
    fprintf(stderr, "No Theme.App\n");
    return 0;
  }
  if (!value_of(table, theme, "android:attr/colorBackground", &value)) return 0;
  if (value.kind != HYDROID_RES_VALUE_COLOR || value.data != 0xFFFAFAFAu) {
    fprintf(stderr, "colorBackground is not #FAFAFA\n");
    return 0;
  }
  if (!value_of(table, theme, "android:attr/alertDialogIcon", &value)) return 0;
  if (value.kind != HYDROID_RES_VALUE_FILE) {
    fprintf(stderr, "alertDialogIcon is not a file\n");
    return 0;
  }
  snprintf(path, sizeof path, "%s/files/%s", folder, value.string);
  file = fopen(path, "rb");
  if (!file) {
    fprintf(stderr, "There is no %s\n", path);
    return 0;
  }
  fclose(file);
  return 1;
}

int main(int argc, char** argv) {
  char path[4096];
  hydroid_res_table* table;
  hydroid_res_resources* resources = NULL;
  hydroid_res_theme* theme = NULL;
  int ok = 0;

  if (argc != 3) {
    fprintf(stderr, "usage: consumer-framework <folder of framework.zip> <file.hrt>\n");
    return 2;
  }
  table = hydroid_res_table_create();
  if (!table) return 1;
  snprintf(path, sizeof path, "%s/framework.hrt", argv[1]);
  if (!hydroid_res_table_add_hrt(table, path) || !hydroid_res_table_add_hrt(table, argv[2])) {
    fprintf(stderr, "%s", hydroid_res_table_error(table));
  } else {
    resources = hydroid_res_resources_create(table);
    if (resources) theme = hydroid_res_theme_create(resources);
    if (theme) ok = check(table, theme, argv[1]);
  }
  hydroid_res_theme_destroy(theme);
  hydroid_res_resources_destroy(resources);
  hydroid_res_table_destroy(table);
  return ok ? 0 : 1;
}
