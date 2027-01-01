// The ABI of hydroid_res.h, as 1.0 has it and every 1.x keeps it ("What 1.x keeps" there): what
// each function takes and gives, the size of each struct, the place and the type of each of its
// fields, and the number of each enum value. This file does not compile with a header that changed
// one.
//
// NO LINE HERE CHANGES OR GOES IN 1.x: LINES ARE ONLY ADDED. One that no longer compiles says that
// programs compiled with an older 1.x break, so the header is what is wrong. What a later 1.x adds
// to the header, a function, a struct with a function of its own, an enum value or an option of
// hydroid_res_load_options, breaks none of the lines, and gets its own, which CAbi.HasALineForAll
// asks for: it is kept from then on too.
//
// Whether a pointer may be NULL (HYDROID_RES_NULLABLE) is no part of the ABI, and no line here sees
// it change. It does not change in 1.x either, as Swift code written against 1.0 may not compile
// then.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <type_traits>
#include <vector>

#include "hydroid_res.h"

namespace {

// Where a field is and the size of a type are those of 64-bit targets, which all lay them out the
// same. On a 32-bit one they are checked of the types that have no pointer and no size_t.
constexpr bool k64Bit = sizeof(void*) == 8;
template <typename T>
constexpr bool kLaidOut =
    k64Bit || std::is_same_v<T, hydroid_res_config> || std::is_same_v<T, hydroid_res_value_kind> ||
    std::is_same_v<T, hydroid_res_display_metrics> || std::is_same_v<T, hydroid_res_scaled_metrics>;

#define ABI_FUNCTION(name, type) \
  static_assert(std::is_same_v<decltype(name), type>, #name " takes or gives something else")
#define ABI_STRUCT(name, size) \
  static_assert(!kLaidOut<name> || sizeof(name) == (size), #name " has another size")
#define ABI_FIELD(name, field, type, offset)                          \
  static_assert(std::is_same_v<decltype(name::field), type>,          \
                #name "::" #field " has another type");               \
  static_assert(!kLaidOut<name> || offsetof(name, field) == (offset), \
                #name "::" #field " has moved")
#define ABI_VALUE(name, number) static_assert(name == (number), #name " has another number")

// The one struct that may grow. In 1.0 it is 24 bytes, and 12 on a 32-bit target. A program
// compiled with that gives those as its size, and 20 to 23 of the 24 are padding with anything in
// them, so an option that comes later starts at 24 or after: its line is an ABI_OPTION. One that
// comes after others starts where the struct ended before it (readOptions in
// src/capi/hydroid_res.cpp). The first to come is thus of a type as large as a pointer, as size_t
// or intptr_t: one of 4 bytes would be at 20, no field is put there to fill that, and before one of
// 8 bytes, as int64_t, some 32-bit targets have padding.
static_assert(sizeof(hydroid_res_load_options) >= (k64Bit ? 24 : 12),
              "hydroid_res_load_options is smaller than that of 1.0");
#define ABI_OPTION(field, type, offset)                     \
  ABI_FIELD(hydroid_res_load_options, field, type, offset); \
  static_assert((offset) >= 24, #field " starts within the 24 bytes of 1.0")
ABI_FIELD(hydroid_res_load_options, size, size_t, 0);
ABI_FIELD(hydroid_res_load_options, feature_flags, const char*, 8);
ABI_FIELD(hydroid_res_load_options, min_sdk, int32_t, 16);

ABI_STRUCT(hydroid_res_config, 56);
ABI_FIELD(hydroid_res_config, mcc, uint16_t, 0);
ABI_FIELD(hydroid_res_config, mnc, uint16_t, 2);
ABI_FIELD(hydroid_res_config, lang, char[4], 4);
ABI_FIELD(hydroid_res_config, region, char[4], 8);
ABI_FIELD(hydroid_res_config, script, char[4], 12);
ABI_FIELD(hydroid_res_config, variant, char[8], 16);
ABI_FIELD(hydroid_res_config, grammatical_gender, uint8_t, 24);
ABI_FIELD(hydroid_res_config, layout_dir, uint8_t, 25);
ABI_FIELD(hydroid_res_config, smallest_width_dp, uint16_t, 26);
ABI_FIELD(hydroid_res_config, width_dp, uint16_t, 28);
ABI_FIELD(hydroid_res_config, height_dp, uint16_t, 30);
ABI_FIELD(hydroid_res_config, screen_size, uint8_t, 32);
ABI_FIELD(hydroid_res_config, screen_long, uint8_t, 33);
ABI_FIELD(hydroid_res_config, screen_round, uint8_t, 34);
ABI_FIELD(hydroid_res_config, wide_color_gamut, uint8_t, 35);
ABI_FIELD(hydroid_res_config, hdr, uint8_t, 36);
ABI_FIELD(hydroid_res_config, orientation, uint8_t, 37);
ABI_FIELD(hydroid_res_config, ui_mode_type, uint8_t, 38);
ABI_FIELD(hydroid_res_config, ui_mode_night, uint8_t, 39);
ABI_FIELD(hydroid_res_config, density, uint16_t, 40);
ABI_FIELD(hydroid_res_config, touchscreen, uint8_t, 42);
ABI_FIELD(hydroid_res_config, keys_hidden, uint8_t, 43);
ABI_FIELD(hydroid_res_config, keyboard, uint8_t, 44);
ABI_FIELD(hydroid_res_config, nav_hidden, uint8_t, 45);
ABI_FIELD(hydroid_res_config, navigation, uint8_t, 46);
ABI_FIELD(hydroid_res_config, screen_width, uint16_t, 48);
ABI_FIELD(hydroid_res_config, screen_height, uint16_t, 50);
ABI_FIELD(hydroid_res_config, sdk_version, uint16_t, 52);
ABI_FIELD(hydroid_res_config, minor_version, uint16_t, 54);

ABI_STRUCT(hydroid_res_value_kind, 4);
ABI_VALUE(HYDROID_RES_VALUE_NULL, 0);
ABI_VALUE(HYDROID_RES_VALUE_EMPTY, 1);
ABI_VALUE(HYDROID_RES_VALUE_ID, 2);
ABI_VALUE(HYDROID_RES_VALUE_REFERENCE, 3);
ABI_VALUE(HYDROID_RES_VALUE_ATTR_REF, 4);
ABI_VALUE(HYDROID_RES_VALUE_STRING, 5);
ABI_VALUE(HYDROID_RES_VALUE_STYLED_STRING, 6);
ABI_VALUE(HYDROID_RES_VALUE_COLOR, 7);
ABI_VALUE(HYDROID_RES_VALUE_DIMENSION, 8);
ABI_VALUE(HYDROID_RES_VALUE_FRACTION, 9);
ABI_VALUE(HYDROID_RES_VALUE_FLOAT, 10);
ABI_VALUE(HYDROID_RES_VALUE_INT, 11);
ABI_VALUE(HYDROID_RES_VALUE_BOOL, 12);
ABI_VALUE(HYDROID_RES_VALUE_FILE, 13);
ABI_VALUE(HYDROID_RES_VALUE_STYLE, 14);
ABI_VALUE(HYDROID_RES_VALUE_ARRAY, 15);
ABI_VALUE(HYDROID_RES_VALUE_PLURALS, 16);
ABI_VALUE(HYDROID_RES_VALUE_ATTR_DECL, 17);
ABI_VALUE(HYDROID_RES_VALUE_STYLEABLE_DECL, 18);

ABI_STRUCT(hydroid_res_value, 64);
ABI_FIELD(hydroid_res_value, kind, hydroid_res_value_kind, 0);
ABI_FIELD(hydroid_res_value, data, uint32_t, 4);
ABI_FIELD(hydroid_res_value, format, uint8_t, 8);
ABI_FIELD(hydroid_res_value, string, const char*, 16);
ABI_FIELD(hydroid_res_value, string_length, size_t, 24);
ABI_FIELD(hydroid_res_value, source, const char*, 32);
ABI_FIELD(hydroid_res_value, source_length, size_t, 40);
ABI_FIELD(hydroid_res_value, inlined, const uint32_t*, 48);
ABI_FIELD(hydroid_res_value, inlined_count, size_t, 56);

ABI_STRUCT(hydroid_res_span, 72);
ABI_FIELD(hydroid_res_span, name, const char*, 0);
ABI_FIELD(hydroid_res_span, name_length, size_t, 8);
ABI_FIELD(hydroid_res_span, tag, const char*, 16);
ABI_FIELD(hydroid_res_span, tag_length, size_t, 24);
ABI_FIELD(hydroid_res_span, attribute_count, size_t, 32);
ABI_FIELD(hydroid_res_span, utf16_start, size_t, 40);
ABI_FIELD(hydroid_res_span, utf16_end, size_t, 48);
ABI_FIELD(hydroid_res_span, utf8_start, size_t, 56);
ABI_FIELD(hydroid_res_span, utf8_end, size_t, 64);

ABI_STRUCT(hydroid_res_span_attribute, 32);
ABI_FIELD(hydroid_res_span_attribute, name, const char*, 0);
ABI_FIELD(hydroid_res_span_attribute, name_length, size_t, 8);
ABI_FIELD(hydroid_res_span_attribute, value, const char*, 16);
ABI_FIELD(hydroid_res_span_attribute, value_length, size_t, 24);

ABI_STRUCT(hydroid_res_display_metrics, 12);
ABI_FIELD(hydroid_res_display_metrics, density, float, 0);
ABI_FIELD(hydroid_res_display_metrics, scaled_density, float, 4);
ABI_FIELD(hydroid_res_display_metrics, xdpi, float, 8);

ABI_STRUCT(hydroid_res_scaled_metrics, 12);
ABI_FIELD(hydroid_res_scaled_metrics, density, float, 0);
ABI_FIELD(hydroid_res_scaled_metrics, font_scale, float, 4);
ABI_FIELD(hydroid_res_scaled_metrics, xdpi, float, 8);

ABI_STRUCT(hydroid_res_attribute, 72);
ABI_FIELD(hydroid_res_attribute, attr, uint32_t, 0);
ABI_FIELD(hydroid_res_attribute, value, hydroid_res_value, 8);

ABI_STRUCT(hydroid_res_attribute_set, 88);
ABI_FIELD(hydroid_res_attribute_set, attributes, const hydroid_res_attribute*, 0);
ABI_FIELD(hydroid_res_attribute_set, count, size_t, 8);
ABI_FIELD(hydroid_res_attribute_set, style, hydroid_res_value, 16);
ABI_FIELD(hydroid_res_attribute_set, source, uint32_t, 80);

ABI_STRUCT(hydroid_res_xml_node, 24);
ABI_FIELD(hydroid_res_xml_node, package, const void*, 0);
ABI_FIELD(hydroid_res_xml_node, tree, const void*, 8);
ABI_FIELD(hydroid_res_xml_node, index, uint32_t, 16);

ABI_STRUCT(hydroid_res_xml_info, 72);
ABI_FIELD(hydroid_res_xml_info, is_text, int, 0);
ABI_FIELD(hydroid_res_xml_info, line, int, 4);
ABI_FIELD(hydroid_res_xml_info, ns, const char*, 8);
ABI_FIELD(hydroid_res_xml_info, ns_length, size_t, 16);
ABI_FIELD(hydroid_res_xml_info, name, const char*, 24);
ABI_FIELD(hydroid_res_xml_info, name_length, size_t, 32);
ABI_FIELD(hydroid_res_xml_info, text, const char*, 40);
ABI_FIELD(hydroid_res_xml_info, text_length, size_t, 48);
ABI_FIELD(hydroid_res_xml_info, attribute_count, size_t, 56);
ABI_FIELD(hydroid_res_xml_info, namespace_count, size_t, 64);

ABI_STRUCT(hydroid_res_xml_attribute, 104);
ABI_FIELD(hydroid_res_xml_attribute, ns, const char*, 0);
ABI_FIELD(hydroid_res_xml_attribute, ns_length, size_t, 8);
ABI_FIELD(hydroid_res_xml_attribute, name, const char*, 16);
ABI_FIELD(hydroid_res_xml_attribute, name_length, size_t, 24);
ABI_FIELD(hydroid_res_xml_attribute, attr, uint32_t, 32);
ABI_FIELD(hydroid_res_xml_attribute, value, hydroid_res_value, 40);

ABI_STRUCT(hydroid_res_xml_namespace, 40);
ABI_FIELD(hydroid_res_xml_namespace, prefix, const char*, 0);
ABI_FIELD(hydroid_res_xml_namespace, prefix_length, size_t, 8);
ABI_FIELD(hydroid_res_xml_namespace, uri, const char*, 16);
ABI_FIELD(hydroid_res_xml_namespace, uri_length, size_t, 24);
ABI_FIELD(hydroid_res_xml_namespace, line, int, 32);

ABI_STRUCT(hydroid_res_font, 64);
ABI_FIELD(hydroid_res_font, path, const char*, 0);
ABI_FIELD(hydroid_res_font, path_length, size_t, 8);
ABI_FIELD(hydroid_res_font, source, const char*, 16);
ABI_FIELD(hydroid_res_font, source_length, size_t, 24);
ABI_FIELD(hydroid_res_font, id, uint32_t, 32);
ABI_FIELD(hydroid_res_font, weight, int32_t, 36);
ABI_FIELD(hydroid_res_font, italic, int32_t, 40);
ABI_FIELD(hydroid_res_font, ttc_index, int32_t, 44);
ABI_FIELD(hydroid_res_font, variation_settings, const char*, 48);
ABI_FIELD(hydroid_res_font, variation_settings_length, size_t, 56);

ABI_STRUCT(hydroid_res_font_provider, 72);
ABI_FIELD(hydroid_res_font_provider, authority, const char*, 0);
ABI_FIELD(hydroid_res_font_provider, authority_length, size_t, 8);
ABI_FIELD(hydroid_res_font_provider, package, const char*, 16);
ABI_FIELD(hydroid_res_font_provider, package_length, size_t, 24);
ABI_FIELD(hydroid_res_font_provider, query, const char*, 32);
ABI_FIELD(hydroid_res_font_provider, query_length, size_t, 40);
ABI_FIELD(hydroid_res_font_provider, system_font_family, const char*, 48);
ABI_FIELD(hydroid_res_font_provider, system_font_family_length, size_t, 56);
ABI_FIELD(hydroid_res_font_provider, certs, uint32_t, 64);

ABI_FUNCTION(hydroid_res_version, const char*());
ABI_FUNCTION(hydroid_res_table_create, hydroid_res_table*());
ABI_FUNCTION(hydroid_res_table_destroy, void(hydroid_res_table*));
ABI_FUNCTION(hydroid_res_table_add_package,
             int(hydroid_res_table*, const char*, const char*, uint8_t));
ABI_FUNCTION(hydroid_res_table_add_package_with_flags,
             int(hydroid_res_table*, const char*, const char*, uint8_t, const char*));
ABI_FUNCTION(hydroid_res_table_add_package_with_options,
             int(hydroid_res_table*, const char*, const char*, uint8_t,
                 const hydroid_res_load_options*));
ABI_FUNCTION(hydroid_res_table_add_framework, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_add_hrt, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_add_hrt_relinked, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_add_hrt_data,
             int(hydroid_res_table*, const void*, size_t, int, void (*)(void*), void*));
ABI_FUNCTION(hydroid_res_table_error, const char*(const hydroid_res_table*));
ABI_FUNCTION(hydroid_res_table_remove_package, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_replace_hrt, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_replace_hrt_relinked, int(hydroid_res_table*, const char*));
ABI_FUNCTION(hydroid_res_table_replace_hrt_data,
             int(hydroid_res_table*, const void*, size_t, int, void (*)(void*), void*));
ABI_FUNCTION(hydroid_res_table_copy, hydroid_res_table*(const hydroid_res_table*));
ABI_FUNCTION(hydroid_res_table_find, uint32_t(const hydroid_res_table*, const char*, const char*));
ABI_FUNCTION(hydroid_res_table_name,
             int(const hydroid_res_table*, uint32_t, const char**, const char**, const char**));
ABI_FUNCTION(hydroid_res_table_styleable,
             int(const hydroid_res_table*, uint32_t, const uint32_t**, size_t*));
ABI_FUNCTION(hydroid_res_value_span_count, size_t(const hydroid_res_value*));
ABI_FUNCTION(hydroid_res_value_span, int(const hydroid_res_value*, size_t, hydroid_res_span*));
ABI_FUNCTION(hydroid_res_value_span_attribute,
             int(const hydroid_res_value*, size_t, size_t, hydroid_res_span_attribute*));
ABI_FUNCTION(hydroid_res_complex_to_dimension, float(uint32_t, const hydroid_res_display_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_dimension_pixel_offset,
             int32_t(uint32_t, const hydroid_res_display_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_dimension_pixel_size,
             int32_t(uint32_t, const hydroid_res_display_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_dimension_scaled,
             float(uint32_t, const hydroid_res_scaled_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_dimension_pixel_offset_scaled,
             int32_t(uint32_t, const hydroid_res_scaled_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_dimension_pixel_size_scaled,
             int32_t(uint32_t, const hydroid_res_scaled_metrics*));
ABI_FUNCTION(hydroid_res_apply_dimension_scaled,
             float(uint32_t, float, const hydroid_res_scaled_metrics*));
ABI_FUNCTION(hydroid_res_derive_dimension_scaled,
             float(uint32_t, float, const hydroid_res_scaled_metrics*));
ABI_FUNCTION(hydroid_res_complex_to_fraction, float(uint32_t, float, float));
ABI_FUNCTION(hydroid_res_resources_create, hydroid_res_resources*(const hydroid_res_table*));
ABI_FUNCTION(hydroid_res_resources_destroy, void(hydroid_res_resources*));
ABI_FUNCTION(hydroid_res_resources_set_configuration,
             int(hydroid_res_resources*, const hydroid_res_config*, const char* const*, size_t));
ABI_FUNCTION(hydroid_res_resources_configuration,
             int(const hydroid_res_resources*, hydroid_res_config*));
ABI_FUNCTION(hydroid_res_resources_generation, int(const hydroid_res_resources*, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_value,
             int(const hydroid_res_resources*, uint32_t, hydroid_res_value*, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_value_for_density,
             int(const hydroid_res_resources*, uint32_t, uint16_t, hydroid_res_value*, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_resolved_value,
             int(const hydroid_res_resources*, uint32_t, uint16_t, hydroid_res_value*, uint32_t*,
                 uint32_t*));
ABI_FUNCTION(hydroid_res_resources_quantity_text,
             int(const hydroid_res_resources*, uint32_t, int32_t, hydroid_res_value*, uint32_t*,
                 uint32_t*));
ABI_FUNCTION(hydroid_res_locale_config_create, hydroid_res_locale_config*());
ABI_FUNCTION(hydroid_res_locale_config_destroy, void(hydroid_res_locale_config*));
ABI_FUNCTION(hydroid_res_locale_config_read_file, int(hydroid_res_locale_config*, const char*));
ABI_FUNCTION(hydroid_res_locale_config_read_resource,
             int(hydroid_res_locale_config*, const hydroid_res_resources*, uint32_t));
ABI_FUNCTION(hydroid_res_locale_config_error, const char*(const hydroid_res_locale_config*));
ABI_FUNCTION(hydroid_res_locale_config_count, size_t(const hydroid_res_locale_config*));
ABI_FUNCTION(hydroid_res_locale_config_locale,
             const char*(const hydroid_res_locale_config*, size_t));
ABI_FUNCTION(hydroid_res_locale_config_default_locale,
             const char*(const hydroid_res_locale_config*));
ABI_FUNCTION(hydroid_res_resources_set_locale_config,
             int(hydroid_res_resources*, const hydroid_res_locale_config*));
ABI_FUNCTION(hydroid_res_theme_create, hydroid_res_theme*(const hydroid_res_resources*));
ABI_FUNCTION(hydroid_res_theme_copy, hydroid_res_theme*(const hydroid_res_theme*));
ABI_FUNCTION(hydroid_res_theme_destroy, void(hydroid_res_theme*));
ABI_FUNCTION(hydroid_res_theme_apply_style, int(hydroid_res_theme*, uint32_t, int));
ABI_FUNCTION(hydroid_res_theme_clear, int(hydroid_res_theme*));
ABI_FUNCTION(hydroid_res_theme_value, int(const hydroid_res_theme*, uint32_t, int,
                                          hydroid_res_value*, uint32_t*, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_xml, int(const hydroid_res_resources*, uint32_t, uint16_t,
                                            hydroid_res_xml_node*, uint32_t*, uint32_t*));
ABI_FUNCTION(hydroid_res_xml_node_info, void(hydroid_res_xml_node, hydroid_res_xml_info*));
ABI_FUNCTION(hydroid_res_xml_node_parent, int(hydroid_res_xml_node, hydroid_res_xml_node*));
ABI_FUNCTION(hydroid_res_xml_node_first_child, int(hydroid_res_xml_node, hydroid_res_xml_node*));
ABI_FUNCTION(hydroid_res_xml_node_next_sibling, int(hydroid_res_xml_node, hydroid_res_xml_node*));
ABI_FUNCTION(hydroid_res_xml_node_attribute,
             int(hydroid_res_xml_node, size_t, hydroid_res_xml_attribute*));
ABI_FUNCTION(hydroid_res_xml_node_namespace,
             int(hydroid_res_xml_node, size_t, hydroid_res_xml_namespace*));
ABI_FUNCTION(hydroid_res_obtain_styled_attributes,
             hydroid_res_typed_array*(const hydroid_res_theme*, const hydroid_res_attribute_set*,
                                      const uint32_t*, size_t, uint32_t, uint32_t, uint32_t*));
ABI_FUNCTION(hydroid_res_obtain_styled_attributes_of_xml,
             hydroid_res_typed_array*(const hydroid_res_theme*, hydroid_res_xml_node, uint32_t,
                                      const uint32_t*, size_t, uint32_t, uint32_t, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_obtain_typed_array,
             int(const hydroid_res_resources*, uint32_t, hydroid_res_typed_array**, uint32_t*));
ABI_FUNCTION(hydroid_res_typed_array_destroy, void(hydroid_res_typed_array*));
ABI_FUNCTION(hydroid_res_typed_array_length, size_t(const hydroid_res_typed_array*));
ABI_FUNCTION(hydroid_res_typed_array_index_count, size_t(const hydroid_res_typed_array*));
ABI_FUNCTION(hydroid_res_typed_array_index, size_t(const hydroid_res_typed_array*, size_t));
ABI_FUNCTION(hydroid_res_typed_array_value,
             int(const hydroid_res_typed_array*, size_t, hydroid_res_value*, uint32_t*, uint32_t*));
ABI_FUNCTION(hydroid_res_typed_array_int, int(const hydroid_res_typed_array*, size_t, int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_integer,
             int(const hydroid_res_typed_array*, size_t, int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_bool, int(const hydroid_res_typed_array*, size_t, int*));
ABI_FUNCTION(hydroid_res_typed_array_float, int(const hydroid_res_typed_array*, size_t, float*));
ABI_FUNCTION(hydroid_res_typed_array_color, int(const hydroid_res_typed_array*, size_t, uint32_t*));
ABI_FUNCTION(hydroid_res_typed_array_dimension, int(const hydroid_res_typed_array*, size_t,
                                                    const hydroid_res_display_metrics*, float*));
ABI_FUNCTION(hydroid_res_typed_array_dimension_pixel_offset,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_display_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_dimension_pixel_size,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_display_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_layout_dimension,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_display_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_dimension_scaled,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_scaled_metrics*,
                 float*));
ABI_FUNCTION(hydroid_res_typed_array_dimension_pixel_offset_scaled,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_scaled_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_dimension_pixel_size_scaled,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_scaled_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_layout_dimension_scaled,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_scaled_metrics*,
                 int32_t*));
ABI_FUNCTION(hydroid_res_typed_array_fraction,
             int(const hydroid_res_typed_array*, size_t, float, float, float*));
ABI_FUNCTION(hydroid_res_theme_color,
             int(const hydroid_res_theme*, uint32_t, uint32_t*, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_color,
             int(const hydroid_res_resources*, uint32_t, uint32_t*, uint32_t*));
ABI_FUNCTION(hydroid_res_typed_array_theme_color,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_theme*, uint32_t*));
ABI_FUNCTION(hydroid_res_theme_color_state_list,
             int(const hydroid_res_theme*, uint32_t, hydroid_res_color_state_list**, uint32_t*));
ABI_FUNCTION(hydroid_res_resources_color_state_list,
             int(const hydroid_res_resources*, uint32_t, hydroid_res_color_state_list**,
                 uint32_t*));
ABI_FUNCTION(hydroid_res_typed_array_color_state_list,
             int(const hydroid_res_typed_array*, size_t, const hydroid_res_theme*,
                 hydroid_res_color_state_list**));
ABI_FUNCTION(hydroid_res_xml_color_state_list, int(const hydroid_res_theme*, hydroid_res_xml_node,
                                                   hydroid_res_color_state_list**, uint32_t*));
ABI_FUNCTION(hydroid_res_color_state_list_destroy, void(hydroid_res_color_state_list*));
ABI_FUNCTION(hydroid_res_color_state_list_default_color,
             uint32_t(const hydroid_res_color_state_list*));
ABI_FUNCTION(hydroid_res_color_state_list_color_for_state,
             int(const hydroid_res_color_state_list*, const uint32_t*, size_t, uint32_t*));
ABI_FUNCTION(hydroid_res_color_state_list_count, size_t(const hydroid_res_color_state_list*));
ABI_FUNCTION(hydroid_res_color_state_list_item,
             int(const hydroid_res_color_state_list*, size_t, uint32_t*, const int32_t**, size_t*));
ABI_FUNCTION(hydroid_res_resources_font_family,
             int(const hydroid_res_resources*, uint32_t, hydroid_res_font_family**, uint32_t*));
ABI_FUNCTION(hydroid_res_font_family_destroy, void(hydroid_res_font_family*));
ABI_FUNCTION(hydroid_res_font_family_count, size_t(const hydroid_res_font_family*));
ABI_FUNCTION(hydroid_res_font_family_font,
             int(const hydroid_res_font_family*, size_t, hydroid_res_font*));
ABI_FUNCTION(hydroid_res_font_family_provider,
             int(const hydroid_res_font_family*, hydroid_res_font_provider*));

std::string read(const char* file) {
  std::ifstream in(std::string(HYDROID_SOURCE_DIR) + "/" + file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

// Everything in the header has a line above.
TEST(CAbi, HasALineForAll) {
  // Without the spaces, as clang-format breaks a line that is too long.
  const std::string lines =
      std::regex_replace(read("tests/CAbiTest.cpp"), std::regex("\\s+"), std::string());
  const auto expectLine = [&](const std::string& start) {
    EXPECT_NE(lines.find(start), std::string::npos)
        << "Add " << start << " ...) to tests/CAbiTest.cpp, and change no other line of it";
  };

  std::string header = read("include/hydroid_res.h");
  for (size_t at = 0; (at = header.find("/*", at)) != std::string::npos;) {
    header.erase(at, header.find("*/", at + 2) + 2 - at);
  }
  const std::sregex_iterator end;
  const auto matches = [&end](const std::string& text, const std::regex& what) {
    return std::vector<std::smatch>(std::sregex_iterator(text.begin(), text.end(), what), end);
  };

  // By its name, so that one without HYDROID_RES_API is found too.
  const std::vector<std::smatch> functions =
      matches(header, std::regex("(hydroid_res_\\w+)\\s*\\("));
  EXPECT_GE(functions.size(), 73u);
  for (const std::smatch& function : functions) {
    expectLine("ABI_FUNCTION(" + function.str(1) + ",");
  }

  const std::vector<std::smatch> types =
      matches(header, std::regex("\\b(struct|union|enum)\\s*(\\w*)\\s*\\{"));
  EXPECT_GE(types.size(), 13u);
  for (const std::smatch& type : types) {
    const std::string name = type.str(2);
    const size_t start = static_cast<size_t>(type.position() + type.length());
    const std::string body = header.substr(start, header.find('}', start) - start);
    ASSERT_NE(name, "") << "A type has no name before its {" << body;
    const bool grows = name == "hydroid_res_load_options";
    if (!grows) expectLine("ABI_STRUCT(" + name + ",");
    if (type.str(1) == "enum") {
      const std::vector<std::smatch> values = matches(body, std::regex("HYDROID_RES_\\w+"));
      EXPECT_FALSE(values.empty()) << name;
      for (const std::smatch& value : values) expectLine("ABI_VALUE(" + value.str() + ",");
      continue;
    }
    ASSERT_EQ(body.find('('), std::string::npos)
        << name << " has a function pointer: give its type a name, with a typedef";
    const std::vector<std::smatch> fields = matches(body, std::regex("(\\w+)(\\[\\w+\\])?[,;]"));
    EXPECT_FALSE(fields.empty()) << name;
    // One ends at each comma and semicolon, so none was passed over.
    EXPECT_EQ(fields.size(), matches(body, std::regex("[,;]")).size())
        << name << " has a field whose name this test does not find";
    for (size_t i = 0; i < fields.size(); i++) {
      // The three options of 1.0, and those that came later.
      const std::string line = grows && i >= 3 ? "ABI_OPTION(" : "ABI_FIELD(" + name + ",";
      expectLine(line + fields[i].str(1) + ",");
    }
  }
}

}  // namespace
