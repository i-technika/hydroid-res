/* The C API from C (#203): hydroid_res.h compiles as C, and a C program links the library and
 * reads a value with it. The argument is the golden table/res; CApiTest.cpp checks the rest. */

#include <stdio.h>
#include <string.h>

#include "hydroid_res.h"

static int failures = 0;

static void check(int ok, const char* what) {
  if (!ok) {
    fprintf(stderr, "failed: %s\n", what);
    failures++;
  }
}

static void count_release(void* count) { ++*(int*)count; }

int main(int argc, char** argv) {
  const char* package = "com.itechnika.hydroid.table";
  const char* locales[] = {"ko-KR"};
  hydroid_res_config device;
  hydroid_res_value value;
  hydroid_res_table* table;
  hydroid_res_table* copy;
  hydroid_res_resources* resources;
  hydroid_res_theme* theme;
  hydroid_res_typed_array* array;
  hydroid_res_attribute attribute;
  hydroid_res_attribute_set set;
  uint32_t id;
  uint32_t attrs[2];
  const uint32_t* styleable = NULL;
  const char* names[3] = {NULL, NULL, NULL};
  hydroid_res_display_metrics metrics = {1.5f, 3.0f, 240.0f};
  hydroid_res_scaled_metrics scaled = {1.5f, 2.0f, 240.0f};
  size_t count = 0;
  uint32_t color = 0;
  int32_t limited = 0;
  hydroid_res_load_options options;
  hydroid_res_xml_node root;
  hydroid_res_xml_node child;
  hydroid_res_xml_info info;
  hydroid_res_color_state_list* colors = NULL;
  hydroid_res_font_family* family = NULL;
  hydroid_res_font font;
  hydroid_res_locale_config* languages;
  hydroid_res_span span;
  hydroid_res_span_attribute of_tag;
  int released = 0;

  if (argc != 2) {
    fprintf(stderr, "usage: %s <table/res>\n", argv[0]);
    return 2;
  }
  check(strcmp(hydroid_res_version(), HYDROID_RES_VERSION) == 0, "the version");
  table = hydroid_res_table_create();
  if (!table) return 1;
  if (!hydroid_res_table_add_package(table, argv[1], package, 0x7f)) {
    fprintf(stderr, "%s", hydroid_res_table_error(table));
    hydroid_res_table_destroy(table);
    return 1;
  }
  resources = hydroid_res_resources_create(table);
  if (!resources) return 1;

  memset(&device, 0, sizeof device);
  device.orientation = 2; /* land */
  check(hydroid_res_resources_set_configuration(resources, &device, locales, 1) == 1,
        "set_configuration");
  id = hydroid_res_table_find(table, "@string/config_order", package);
  check(id != 0, "find");
  check(hydroid_res_resources_value(resources, id, &value, NULL) == 1, "value");
  check(value.kind == HYDROID_RES_VALUE_STRING, "kind");
  check(value.string != NULL && strcmp(value.string, "ko-rKR") == 0, "string");
  check(value.string_length == 6, "string_length");
  check(value.source == NULL && value.source_length == 0, "no source");

  /* The name of an id, in its parts. */
  check(hydroid_res_table_name(table, id, &names[0], &names[1], &names[2]) == 1, "table_name");
  check(names[0] != NULL && strcmp(names[0], package) == 0, "the package of a name");
  check(names[1] != NULL && strcmp(names[1], "string") == 0, "the type of a name");
  check(names[2] != NULL && strcmp(names[2], "config_order") == 0, "the entry of a name");
  check(hydroid_res_table_name(table, 0, &names[0], &names[1], &names[2]) == 0, "no name");
  check(!names[0] && !names[1] && !names[2], "no parts of a name");

  /* The tags of a text, of which the last is <font color="#ff0000" size="3">. */
  id = hydroid_res_table_find(table, "@string/styled", package);
  check(hydroid_res_value_span_count(&value) == 0, "no tags of a string");
  check(hydroid_res_resources_value(resources, id, &value, NULL) == 1, "value of a styled string");
  check(value.kind == HYDROID_RES_VALUE_STYLED_STRING, "kind of a styled string");
  check(hydroid_res_value_span_count(&value) == 4, "span_count");
  check(hydroid_res_value_span(&value, 3, &span) == 1, "span");
  check(span.name_length == 4 && strncmp(span.name, "font", 4) == 0, "the name of a tag");
  check(strcmp(span.tag, "font;color=#ff0000;size=3") == 0, "a tag");
  check(span.utf8_end - span.utf8_start == 3, "the length of a tag");
  check(strncmp(value.string + span.utf8_start, "red", 3) == 0, "the text of a tag");
  check(span.attribute_count == 2, "attribute_count");
  check(hydroid_res_value_span_attribute(&value, 3, 1, &of_tag) == 1, "span_attribute");
  check(of_tag.name_length == 4 && strncmp(of_tag.name, "size", 4) == 0, "the name of one");
  check(of_tag.value_length == 1 && of_tag.value[0] == '3', "the value of one");
  check(hydroid_res_value_span_attribute(&value, 3, 2, &of_tag) == 0 && !of_tag.name,
        "no attribute");
  check(hydroid_res_value_span(&value, 4, &span) == 0 && !span.tag, "no tag");

  /* 5dp and 50%, as `data` has them. */
  check(hydroid_res_complex_to_dimension(0x501, &metrics) == 7.5f, "complex_to_dimension");
  check(hydroid_res_complex_to_dimension_pixel_offset(0x501, &metrics) == 7, "pixel_offset");
  check(hydroid_res_complex_to_dimension_pixel_size(0x501, &metrics) == 8, "pixel_size");
  check(hydroid_res_complex_to_fraction(0x40000030, 200.0f, 1000.0f) == 100.0f,
        "complex_to_fraction");
  /* 30sp at a font scale of 2, which is 38dp, and 60dp by `scaled_density`. */
  check(hydroid_res_complex_to_dimension(0x1e02, &metrics) == 90.0f, "sp by scaled_density");
  check(hydroid_res_complex_to_dimension_scaled(0x1e02, &scaled) == 57.0f, "sp by font_scale");
  check(hydroid_res_complex_to_dimension_pixel_offset_scaled(0x501, &scaled) == 7,
        "pixel_offset_scaled");
  check(hydroid_res_complex_to_dimension_pixel_size_scaled(0x501, &scaled) == 8,
        "pixel_size_scaled");
  check(hydroid_res_apply_dimension_scaled(2, 30.0f, &scaled) == 57.0f, "apply_dimension_scaled");
  check(hydroid_res_derive_dimension_scaled(2, 57.0f, &scaled) == 30.0f, "derive_dimension_scaled");

  /* A file, and where it is in res/. */
  id = hydroid_res_table_find(table, "@raw/data", package);
  check(id != 0, "find a file");
  check(hydroid_res_resources_value(resources, id, &value, NULL) == 1, "value of a file");
  check(value.kind == HYDROID_RES_VALUE_FILE, "kind of a file");
  check(value.source != NULL && strcmp(value.source, "raw/data.bin") == 0, "source");
  check(value.source_length == 12, "source_length");
  check(value.inlined == NULL && value.inlined_count == 0, "a whole file");

  /* A reference, as it is and followed. */
  id = hydroid_res_table_find(table, "@color/alias", package);
  check(hydroid_res_resources_value(resources, id, &value, NULL) == 1, "value of a reference");
  check(value.kind == HYDROID_RES_VALUE_REFERENCE, "kind of a reference");
  check(hydroid_res_resources_resolved_value(resources, id, 0, &value, &id, NULL) == 1,
        "resolved_value");
  check(value.kind == HYDROID_RES_VALUE_COLOR, "kind of what a reference leads to");
  check(id == hydroid_res_table_find(table, "@color/rgb8", package), "resolved_id");

  /* A theme, and the attributes of a view in it. */
  theme = hydroid_res_theme_create(resources);
  if (!theme) return 1;
  id = hydroid_res_table_find(table, "@style/Base", package);
  check(hydroid_res_theme_apply_style(theme, id, 0) == 1, "apply_style");
  attrs[0] = hydroid_res_table_find(table, "@attr/colorAttr", package);
  attrs[1] = hydroid_res_table_find(table, "@attr/limited", package);
  check(hydroid_res_theme_value(theme, attrs[0], 1, &value, NULL, NULL) == 1, "theme_value");
  check(value.kind == HYDROID_RES_VALUE_COLOR, "kind of a theme's value");
  check(hydroid_res_theme_value(theme, attrs[0], 0, &value, NULL, NULL) == 1, "theme_value kept");
  array = hydroid_res_obtain_styled_attributes(theme, NULL, attrs, 2, 0, 0, NULL);
  if (!array) return 1;
  check(hydroid_res_typed_array_length(array) == 2, "typed_array_length");
  check(hydroid_res_typed_array_color(array, 0, &color) == 1, "typed_array_color");
  check(color == 0xff00ff00u, "color");
  check(hydroid_res_typed_array_int(array, 1, &limited) == 1, "typed_array_int");
  check(limited == 3, "int");
  check(hydroid_res_typed_array_int(array, 2, &limited) == 0 && limited == 3, "int past the end");
  check(hydroid_res_typed_array_index(array, 2) == 2, "typed_array_index past the end");
  hydroid_res_typed_array_destroy(array);

  /* An element, with only what its attribute needs set, and then with a kind that is none. */
  memset(&attribute, 0, sizeof attribute);
  attribute.attr = attrs[1];
  attribute.value.kind = HYDROID_RES_VALUE_INT;
  attribute.value.data = 5;
  memset(&set, 0, sizeof set);
  set.attributes = &attribute;
  set.count = 1;
  array = hydroid_res_obtain_styled_attributes(theme, &set, attrs, 2, 0, 0, NULL);
  if (!array) return 1;
  check(hydroid_res_typed_array_value(array, 1, &value, NULL, NULL) == 1, "typed_array_value");
  check(value.data == 5 && value.format == 16, "the format of an int with none");
  hydroid_res_typed_array_destroy(array);
  attribute.value.kind = (hydroid_res_value_kind)99;
  check(hydroid_res_obtain_styled_attributes(theme, &set, attrs, 2, 0, 0, NULL) == NULL,
        "a kind that is none");

  /* The items of an array, the last of which is a reference. */
  id = hydroid_res_table_find(table, "@array/integers", package);
  array = NULL;
  check(hydroid_res_resources_obtain_typed_array(resources, id, &array, NULL) == 1,
        "obtain_typed_array");
  if (!array) return 1;
  check(hydroid_res_typed_array_length(array) == 4, "the length of an array");
  check(hydroid_res_typed_array_int(array, 1, &limited) == 1 && limited == 16, "an item");
  check(hydroid_res_typed_array_value(array, 3, &value, &id, NULL) == 1, "the last item");
  check(id == hydroid_res_table_find(table, "@integer/dec", package) && id != 0,
        "the resource of an item");
  hydroid_res_typed_array_destroy(array);
  check(hydroid_res_resources_obtain_typed_array(resources, id, &array, NULL) == 0 && !array,
        "an integer is no array");

  /* The attributes of a <declare-styleable>, of which colorAttr is the first. */
  id = hydroid_res_table_find(table, "@styleable/TableView", package);
  check(hydroid_res_table_styleable(table, id, &styleable, &count) == 1, "table_styleable");
  check(count == 4 && styleable != NULL && styleable[0] == attrs[0], "the attributes");
  array = hydroid_res_obtain_styled_attributes(theme, NULL, styleable, count, 0, 0, NULL);
  if (!array) return 1;
  color = 0;
  check(hydroid_res_typed_array_color(array, 0, &color) == 1 && color == 0xff00ff00u,
        "the color of a styleable");
  hydroid_res_typed_array_destroy(array);
  check(hydroid_res_table_styleable(table, attrs[0], &styleable, &count) == 0, "no styleable");
  check(styleable == NULL && count == 0, "no attributes");

  /* A tree, a color, the text of a quantity and a font. */
  id = hydroid_res_table_find(table, "@layout/main", package);
  check(hydroid_res_resources_xml(resources, id, 0, &root, NULL, NULL) == 1, "resources_xml");
  hydroid_res_xml_node_info(root, &info);
  check(info.is_text == 0 && info.name_length == strlen(info.name) && info.name_length > 0,
        "the name of the root");
  check(hydroid_res_xml_node_parent(root, &child) == 0 && child.tree == NULL, "no parent");
  id = hydroid_res_table_find(table, "@attr/colorAttr", package);
  check(hydroid_res_theme_color_state_list(theme, id, &colors, NULL) == 0 && colors == NULL,
        "an attribute is no color");
  check(hydroid_res_resources_font_family(resources, id, &family, NULL) == 0 && family == NULL,
        "an attribute is no font");
  id = hydroid_res_table_find(table, "@font/font", package);
  check(hydroid_res_resources_font_family(resources, id, &family, NULL) == 1, "font_family");
  check(hydroid_res_font_family_font(family, 0, &font) == 1, "font_family_font");
  check(font.id == id && id != 0, "the id of a font");
  hydroid_res_font_family_destroy(family);
  id = hydroid_res_table_find(table, "@plurals/things", package);
  check(hydroid_res_resources_quantity_text(resources, id, 5, &value, NULL, NULL) == 1,
        "quantity_text");
  check(value.string != NULL, "the text of a quantity");

  /* The languages of an app, of which this one says nothing. */
  languages = hydroid_res_locale_config_create();
  if (!languages) return 1;
  check(hydroid_res_locale_config_read_resource(languages, resources, id) == 0,
        "a <plurals> is no LocaleConfig");
  check(strcmp(hydroid_res_locale_config_error(languages), "") != 0, "why it is none");
  check(hydroid_res_locale_config_count(languages) == 0, "no languages");
  check(hydroid_res_locale_config_locale(languages, 0) == NULL, "no language");
  check(hydroid_res_locale_config_default_locale(languages) == NULL, "no default language");
  check(hydroid_res_resources_set_locale_config(resources, languages) == 1, "set_locale_config");
  hydroid_res_locale_config_destroy(languages);
  hydroid_res_color_state_list_destroy(NULL);
  hydroid_res_font_family_destroy(NULL);
  hydroid_res_theme_destroy(theme);

  hydroid_res_resources_destroy(resources);
  hydroid_res_table_destroy(table);

  /* With feature flags, which the folder need not name. */
  table = hydroid_res_table_create();
  if (!table) return 1;
  check(!hydroid_res_table_add_package_with_flags(table, argv[1], package, 0x7f, "a.b=yes"),
        "flags that are none");
  check(strstr(hydroid_res_table_error(table), "'a.b=yes'") != NULL, "why the flags are none");
  check(hydroid_res_table_add_package_with_flags(table, argv[1], package, 0x7f,
                                                 "a.b=true,c.d=false") == 1,
        "add_package_with_flags");
  check(hydroid_res_table_find(table, "@string/config_order", package) != 0, "find with flags");
  /* No file is there, so this only shows that C can call it. CApiTest.cpp loads one. */
  check(hydroid_res_table_add_hrt_relinked(table, "no-such-file.hrt") == 0, "add_hrt_relinked");
  check(strstr(hydroid_res_table_error(table), "no-such-file.hrt: ") != NULL,
        "why the file is not loaded");
  /* Nor are these the bytes of one, which are released all the same. */
  check(hydroid_res_table_add_hrt_data(table, package, strlen(package), 0, count_release,
                                       &released) == 0,
        "add_hrt_data of no .hrt file");
  check(strcmp(hydroid_res_table_error(table), "not a .hrt file\n") == 0, "why the bytes are none");
  check(released == 1, "the release of add_hrt_data");
  check(hydroid_res_table_replace_hrt_data(table, package, strlen(package), 1, count_release,
                                           &released) == 0,
        "replace_hrt_data of no .hrt file");
  check(released == 2, "the release of replace_hrt_data");
  check(hydroid_res_table_add_hrt_data(table, NULL, 0, 0, NULL, NULL) == 0, "add_hrt_data of none");
  hydroid_res_table_destroy(table);

  table = hydroid_res_table_create();
  if (!table) return 1;
  memset(&options, 0, sizeof options);
  options.min_sdk = 24;
  check(hydroid_res_table_add_package_with_options(table, argv[1], package, 0x7f, &options) == 0,
        "options with no size");
  check(strstr(hydroid_res_table_error(table), "size") != NULL, "why the options are none");
  options.size = sizeof options;
  check(hydroid_res_table_add_package_with_options(table, argv[1], package, 0x7f, &options) == 1,
        "add_package_with_options");

  /* A copy, which a package is taken out of, and not replaced in by a file that is not there. */
  copy = hydroid_res_table_copy(table);
  if (!copy) return 1;
  check(hydroid_res_table_replace_hrt(copy, "missing.hrt") == 0, "replace_hrt with no file");
  check(strcmp(hydroid_res_table_error(copy), "") != 0, "why nothing is replaced");
  check(hydroid_res_table_replace_hrt_relinked(copy, "missing.hrt") == 0,
        "replace_hrt_relinked with no file");
  check(hydroid_res_table_remove_package(copy, package) == 1, "remove_package");
  check(hydroid_res_table_remove_package(copy, package) == 0, "remove_package of none");
  check(hydroid_res_table_find(copy, "@string/config_order", package) == 0, "find in the copy");
  check(hydroid_res_table_find(table, "@string/config_order", package) != 0, "find beside it");
  hydroid_res_table_destroy(copy);
  hydroid_res_table_destroy(table);
  return failures == 0 ? 0 : 1;
}
