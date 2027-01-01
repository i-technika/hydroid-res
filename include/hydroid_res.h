/* Stable C API over hydroid-res, used by the Swift (UIKit) adapter.
 *
 * What it gives: a table loaded from res/ folders or .hrt files, the attributes of a
 * <declare-styleable>, the configuration of a device, the value of a resource for it, with its
 * references followed or as it is in the table, the languages the app says it has (LocaleConfig),
 * themes and the attributes of a view, the items of an array, the XML files as trees, and what
 * Android makes of some: the colors of a <selector>, the text of a <plurals>, the fonts of a
 * <font-family>; all as the C++ API has them (hydroid/res/ResourceTable.h, Resources.h, Theme.h,
 * XmlTree.h, ColorStateList.h, FontFamily.h). What an attribute may hold (AttrDecl) is not
 * reachable, nor are the items of a style but by a theme or a view.
 *
 * What 1.x keeps: a program compiled with this header need not be compiled again for a later 1.x.
 * With the DLL of one, on Windows, it runs as it is. On Linux and macOS it is linked again, as the
 * name it finds the shared library by, the soname, has the minor version in it. In 1.x nothing that
 * is here changes:
 *   - no function goes, or changes what it takes and gives. But the text of
 *     hydroid_res_table_error and hydroid_res_locale_config_error may change, and so may an answer
 *     where Android itself changed it: the answers are those of the Android release that
 *     hydroid-res follows, kEmulatedSdkVersion and kEmulatedMinorVersion (hydroid/res/Version.h),
 *     and a later 1.x may follow a later one: 1.0 followed 37.0, and 1.1 and 1.2 follow 37.2. A
 *     device that gives no version, an sdk_version and a minor_version of 0, is of that release
 *     too.
 *   - no struct changes its size or its fields, but hydroid_res_load_options, which says its own
 *     size and may have more of them. What needs more comes as a new function and a new struct.
 *   - an enum may have new values: a value that is none of those here is one of a later 1.x.
 *
 * What a function returns: an int that says whether there is something, or whether something was
 * done, is 1 if so, 0 if not, and -1 if there was no memory for it. To C -1 is as true as 1, so
 * compare it, `== 1`, where only 1 will do. Of the others:
 *   - The functions that change a table, as the hydroid_res_table_add_ ones, have no -1. They are 0
 *     where memory ran out too, and hydroid_res_table_error says that it did. Nor have the
 *     hydroid_res_locale_config_read_ ones, where hydroid_res_locale_config_error does.
 *   - Nor has hydroid_res_typed_array_float, which is 0 then.
 *   - hydroid_res_table_find gives an id, and 0 for none and where memory ran out.
 *   - One that gives a new object as its result gives NULL where there was no memory for it.
 *
 * Text is UTF-8 everywhere, paths too. No function throws or stops the program on what it is
 * given: one that fails says so by what it returns. Every pointer argument must be valid, and may
 * be NULL only where it is marked HYDROID_RES_NULLABLE; a hydroid_res_typed_array, a
 * hydroid_res_font_family and a hydroid_res_xml_node no longer are valid once the table has changed
 * or gone, as their comments say. */
#ifndef HYDROID_RES_H
#define HYDROID_RES_H

#include <stddef.h>
#include <stdint.h>

#include "hydroid/res/Export.h"
#include "hydroid/res/VersionNumber.h"

/* Whether a pointer may be NULL, which Clang tells Swift, and warns by. One with no mark may not,
 * and a pointer to a pointer has a mark for each. Every pointer of a struct is marked as one that
 * may, also where its comment says that it is a string always: Swift makes a hydroid_res_value() of
 * all 0 only of a struct with no pointer that may not. */
#if defined(__clang__)
#define HYDROID_RES_NULLABLE _Nullable
#define HYDROID_RES_NONNULL _Nonnull
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-extension"
#pragma clang assume_nonnull begin
#else
#define HYDROID_RES_NULLABLE
#define HYDROID_RES_NONNULL
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Version of the library that was built, "major.minor.patch". The string is static.
 * HYDROID_RES_VERSION is the version of these headers. */
HYDROID_RES_API const char* hydroid_res_version(void);

/* ---- The table ----
 *
 * As ResourceTable: the packages loaded from res/ folders, or from the .hrt files that hydroid-rc
 * makes of those, with the ids aapt2 gives them.
 *
 * A table changes as one of these is called on it, also where that fails: the
 * hydroid_res_table_add_ functions, hydroid_res_table_remove_package and the
 * hydroid_res_table_replace_ ones. It may not change while another thread uses it, or a
 * hydroid_res_resources or a hydroid_res_theme of it. hydroid_res_table_copy makes one that can be
 * changed while others read this one. */
typedef struct hydroid_res_table hydroid_res_table;

/* An empty table, or NULL if there is no memory for one. */
HYDROID_RES_API hydroid_res_table* HYDROID_RES_NULLABLE hydroid_res_table_create(void);
/* Frees `table`, which no hydroid_res_resources may still use. NULL does nothing. */
HYDROID_RES_API void hydroid_res_table_destroy(hydroid_res_table* HYDROID_RES_NULLABLE table);

/* Loads the res/ folder at `res` as the package `name` with the id `id` (0x7f for an app), after
 * those already loaded, as ResourceTable::addPackage does. 1 if it loaded; 0 if not, or if memory
 * ran out, and the table holds what it held. Only the 1 or 0 says which: hydroid_res_table_error
 * has the reasons it did not load, but what there is to tell of one that did too. Either way, the
 * strings and the XML nodes read from the table before are gone. */
HYDROID_RES_API int hydroid_res_table_add_package(hydroid_res_table* table, const char* res,
                                                  const char* name, uint8_t id);

/* As hydroid_res_table_add_package, which fails on a folder that names a feature flag
 * (android:featureFlag=""), with the flags it may name and whether each is on: `flags` is the text
 * aapt2 takes after --feature-flags, "a.b=true,c.d=false", as parseFeatureFlags
 * (hydroid/res/ResourceTable.h) reads it. NULL or "" gives none. Here too only the 1 or 0 says
 * whether it loaded, not hydroid_res_table_error. A text aapt2 refuses fails, with why in that, as
 * "a.b=yes" does, or a comma at the end. Three things are not as in aapt2:
 *   - "a.b=true" is as "a.b:ro=true". aapt2 leaves a flag without :ro to the app as it runs, and
 *     keeps what names it, but fails where an item of a style or an array names it.
 *   - A flag with no value, "a.b", is as one not given: an error where the folder names it.
 *   - "@flags.txt", the flags in a file, fails. */
HYDROID_RES_API int hydroid_res_table_add_package_with_flags(
    hydroid_res_table* table, const char* res, const char* name, uint8_t id,
    const char* HYDROID_RES_NULLABLE flags);

/* How a package is loaded, as LoadOptions, but for its `libraries`, which have no option here: for
 * an app with the res/ folders of Android libraries merged into its own, `hydroid-rc compile
 * --library` makes a .hrt file, which hydroid_res_table_add_hrt loads.
 *
 * Set all of it to 0, as memset does, then `size`, then what is wanted: an option that is 0 is as
 * hydroid_res_table_add_package has it. `size` says which options the program was compiled with, as
 * those of the library it runs with may be more or fewer, and nothing past it is read:
 *   - An option that is not all within `size` is as 0.
 *   - Within `size`, what is past the options the library knows must be 0. If a byte of it is not,
 *     the load fails, rather than leave out what was asked for.
 *   - A `size` that is less than its own, as the 0 of one that was not set, fails too. */
typedef struct hydroid_res_load_options {
  size_t size; /* sizeof(hydroid_res_load_options) */
  /* As hydroid_res_table_add_package_with_flags takes them, or NULL. */
  const char* HYDROID_RES_NULLABLE feature_flags;
  /* The minSdkVersion of the app, 0 for none: up to 29, a <gradient> with no android:angle has one
   * of 0 in its tree, as aapt2 gives it. */
  int32_t min_sdk;
} hydroid_res_load_options;

/* As hydroid_res_table_add_package, with `options`, which may be NULL for none. Here too only the 1
 * or 0 says whether it loaded, not hydroid_res_table_error. */
HYDROID_RES_API int hydroid_res_table_add_package_with_options(
    hydroid_res_table* table, const char* res, const char* name, uint8_t id,
    const hydroid_res_load_options* HYDROID_RES_NULLABLE options);

/* Loads the res/ folder of the Android framework at `res`, as ResourceTable::addFramework does: the
 * package android with the id 1, which the packages loaded after it may name. A folder with no
 * resources fails, as framework/ in place of framework/res. In all else it is as
 * hydroid_res_table_add_package: only the 1 or 0 says whether it loaded, not
 * hydroid_res_table_error. */
HYDROID_RES_API int hydroid_res_table_add_framework(hydroid_res_table* table, const char* res);

/* Loads the .hrt file at `file`, which `hydroid-rc compile` makes of a res/ folder, after those
 * already loaded, as ResourceTable::addHrt does: with the name and the id it was compiled with.
 * What it was compiled with, as the framework, must be loaded before it, and be the same: for
 * another there is hydroid_res_table_add_hrt_relinked. One compiled without the package android,
 * whose XML files name something in that, fails where the table has an android: it is to be
 * compiled again with it. The file is mapped, and nothing may write to it until the table is
 * destroyed: to replace it, a new one is renamed to it. It may be of any 1.x from 1.2 on, up to
 * this one. One of 1.0 or 1.1 fails, as does one that is damaged, and one of a later version that
 * has something this one must know. Of one that loads there is nothing to tell: its strings too
 * large for an APK are STRING_TOO_LARGE, but only hydroid-rc tells of them, as it compiles the
 * folder. In all else it is as hydroid_res_table_add_package. The `source` of a FILE is then of the
 * folder the file was compiled from, which hydroid-rc can copy the images, fonts and raw files of
 * to where `string` says (--files). If it was compiled with --library, that is the app's folder if
 * it has the file there, or else the first of the libraries, in the order they were given, that
 * does. */
HYDROID_RES_API int hydroid_res_table_add_hrt(hydroid_res_table* table, const char* file);

/* Loads the .hrt file at `file` as hydroid_res_table_add_hrt does, also where it was compiled with
 * other packages than those loaded, as one that an app downloads and that was compiled with another
 * version of the app: each resource of them that it names is then found by its name, as with
 * HrtOptions::relink (hydroid/res/ResourceTable.h). It fails where one is not there, where an
 * <attr> takes other formats, or has no more or with another value an <enum> or <flag> that the
 * file uses, and where a text that the file gives an <attr> is the name of an <enum> or <flag> of
 * it now. hydroid_res_table_error then has each of these, and the table stays as it was. It fails
 * too where hydroid_res_table_add_hrt does for another reason, as for a file that is damaged or a
 * name that is taken. `hydroid-rc needs` prints what a file names, and those texts. Where another
 * package has its id, it gets another one, so its resources are to be found by name
 * (hydroid_res_table_find), and not by the constants that hydroid-rc made with it. New in 1.2. */
HYDROID_RES_API int hydroid_res_table_add_hrt_relinked(hydroid_res_table* table, const char* file);

/* Loads a .hrt file that is in memory, the `size` bytes at `data`, as hydroid_res_table_add_hrt
 * loads one at a path, or if `relink` is not 0, as hydroid_res_table_add_hrt_relinked does: for an
 * app that loads the very bytes it downloaded and checked the signature of, and for WebAssembly,
 * which maps no file and would have one in memory twice. It fails where those do, and
 * hydroid_res_table_error says the same, without the name of a file. `data` may be NULL if `size`
 * is 0, which is no .hrt file.
 *
 * If `release` is NULL, the bytes are copied, and are the caller's again once this returns. If not,
 * they are used where they are, and nothing may write to them, nor free them, until `release` is
 * called with `context`. The library never writes to them. It calls `release` once for each call of
 * this, whatever this returns:
 *   - before this returns, if it fails, also where memory ran out, and if the library took a copy
 *     of its own: of bytes whose address is no multiple of 8, and of those of a package that is
 *     linked again as its packages are others.
 *   - else as soon as no table uses them: in the hydroid_res_table_destroy, the
 *     hydroid_res_table_remove_package or the hydroid_res_table_replace_ function by which the last
 *     table that has the package, this one or a hydroid_res_table_copy, goes or changes. That may
 *     replace another package too, as one that is linked again then is copied.
 * So `release` runs on the thread that calls one of these, whichever that is, and is not to call a
 * function with that table. New in 1.2. */
HYDROID_RES_API int hydroid_res_table_add_hrt_data(
    hydroid_res_table* table, const void* HYDROID_RES_NULLABLE data, size_t size, int relink,
    void (*HYDROID_RES_NULLABLE release)(void* HYDROID_RES_NULLABLE context),
    void* HYDROID_RES_NULLABLE context);

/* What the last function that changes a table to be called on it has to tell. If it failed, that is
 * why. If a folder loaded, it is each string of it too large for an APK, which is
 * STRING_TOO_LARGE in the table (Diagnostic in hydroid/res/ResourceTable.h); of a .hrt file that
 * loaded there is nothing to tell. So this does not say whether it loaded, which only the 1 or 0 of
 * that function does: "" is that there is nothing to tell, or that none was called.
 *
 * It is one problem after another, each ended with '\n', as "file:line: message", or
 * "file: message" or "message" where it has no line or no file. A message may run on to more lines,
 * as that of an unescaped apostrophe, which has the string on the next. Where memory ran out, it is
 * "out of memory\n" alone, and that can come with a 1 too: the package loaded, and there was no
 * memory for the text of what there is to tell. The string is the table's, and stays until the next
 * of these calls. */
HYDROID_RES_API const char* hydroid_res_table_error(const hydroid_res_table* table);

/* Takes out the package `name`, as ResourceTable::removePackage does. 1 if it did; 0 if not, or if
 * memory ran out, and the table holds what it held, with why in hydroid_res_table_error: there is
 * no such package, or others name resources of it, which are to be taken out first. New in 1.2. */
HYDROID_RES_API int hydroid_res_table_remove_package(hydroid_res_table* table, const char* name);

/* Puts the package of the .hrt file at `file` in the place of the one of the same name, as
 * ResourceTable::replaceHrt does, which has all there is to say of it. 1 if it did; 0 if not, or if
 * memory ran out, and the table holds what it held, with why in hydroid_res_table_error.
 *
 * The file is loaded as by hydroid_res_table_add_hrt, so what it was compiled with must be in the
 * table, and be the same. The packages that name resources of the one before are linked again with
 * the new one, by the names of those, and it fails where one is not there any more, or means
 * another thing. It fails too if the table has no package of that name.
 *
 * A resource may have another id after it: find it again by its name, and the styles of a
 * hydroid_res_theme too (hydroid_res_theme_clear, then hydroid_res_theme_apply_style). What keeps
 * ids gives wrong values with those of now, and no error, so make it again: a
 * hydroid_res_color_state_list, whose states are ids, though its memory stays, and a
 * hydroid_res_attribute_set, with its attributes, its `style` and its `source`. A
 * hydroid_res_resources that was given the languages of the app
 * (hydroid_res_resources_set_locale_config) is without them until its next
 * hydroid_res_resources_set_configuration, as after any change of the table. New in 1.2. */
HYDROID_RES_API int hydroid_res_table_replace_hrt(hydroid_res_table* table, const char* file);

/* As hydroid_res_table_replace_hrt, with the file loaded as by hydroid_res_table_add_hrt_relinked:
 * also where it was compiled with other packages than those of the table, each resource of them
 * that it names being found by its name. Where another package has its id, it gets another one. New
 * in 1.2. */
HYDROID_RES_API int hydroid_res_table_replace_hrt_relinked(hydroid_res_table* table,
                                                           const char* file);

/* As hydroid_res_table_replace_hrt, or if `relink` is not 0, as
 * hydroid_res_table_replace_hrt_relinked, of a .hrt file that is in memory, the `size` bytes at
 * `data`, which are taken, and released, as hydroid_res_table_add_hrt_data takes them. New in
 * 1.2. */
HYDROID_RES_API int hydroid_res_table_replace_hrt_data(
    hydroid_res_table* table, const void* HYDROID_RES_NULLABLE data, size_t size, int relink,
    void (*HYDROID_RES_NULLABLE release)(void* HYDROID_RES_NULLABLE context),
    void* HYDROID_RES_NULLABLE context);

/* A table that holds what `table` does, to be freed by hydroid_res_table_destroy, or NULL if there
 * is no memory for it. The two share the packages, so it costs little; what changes one does not
 * change the other, and either may go first. Any thread may call it while others read `table`, but
 * not while it changes. So a package is replaced as other threads read: in a copy, of which a new
 * hydroid_res_resources is made, and of that each hydroid_res_theme, with its styles found by their
 * names in the copy; all are then given to those threads at once. The new resources are given the
 * configuration, and the languages of the app if it has them, as the ones before were
 * (hydroid_res_resources_set_locale_config). The ones of before, the themes too, go on with the old
 * values, and are destroyed after the last thread is done with what it read from them: the themes
 * first, then the resources, and then the table. What hydroid_res_table_replace_hrt says of ids is
 * so here too. New in 1.2. */
HYDROID_RES_API hydroid_res_table* HYDROID_RES_NULLABLE hydroid_res_table_copy(
    const hydroid_res_table* table);

/* The id of the resource `name`, "com.example:string/app_name", "@com.example:string/app_name",
 * or "@string/app_name" in `default_package`, which may be NULL for none; 0 for no resource, as
 * no resource has the id 0, and also if there was no memory to look. */
HYDROID_RES_API uint32_t hydroid_res_table_find(const hydroid_res_table* table, const char* name,
                                                const char* HYDROID_RES_NULLABLE default_package);

/* The name of the resource `id`, in its three parts, as ResourceTable::nameOf: "com.example" into
 * `package`, "string" into `type` and "app_name" into `entry`. An attribute of the framework that
 * is not <public> is of the type "^attr-private", as in Android. 1 if there is one; 0 if the table
 * has no such resource, and each is set to NULL. The strings are the table's, and stay until the
 * table changes or goes. */
HYDROID_RES_API int hydroid_res_table_name(
    const hydroid_res_table* table, uint32_t id,
    const char* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL package,
    const char* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL type,
    const char* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL entry);

/* The attributes of the <declare-styleable> `id`, "@styleable/X", in the order written, into
 * `attrs`, `*count` ids that hydroid_res_obtain_styled_attributes takes as they are: `index` there
 * is the place in this list. It is the same for every configuration. 1 if there is one; 0 if the
 * table has no such resource, or it is anything else, and `attrs` is set to NULL and `count` to 0.
 * One with no attributes is 1 and a `count` of 0, and `attrs` may be NULL for it too. The list is
 * the table's, and stays until the table changes or goes. */
HYDROID_RES_API int hydroid_res_table_styleable(
    const hydroid_res_table* table, uint32_t id,
    const uint32_t* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL attrs, size_t* count);

/* ---- The configuration of a device ----
 *
 * The fields of Config (hydroid/res/Config.h), with its numbers, which are those of Android's
 * AConfiguration (android/configuration.h): orientation 1 is ACONFIGURATION_ORIENTATION_PORT, and
 * so on. 0 is "any", so a hydroid_res_config of all 0 is the default configuration. The locale
 * fields are NUL-padded, and not NUL-terminated where they are full: "ko" and "KR", or "sr" and
 * "Latn", and a variant of 8 characters, "basiceng". */
typedef struct hydroid_res_config {
  uint16_t mcc;
  uint16_t mnc; /* 0 is any, as in all; the code 0, of mnc00, is 0xffff */
  char lang[4];
  char region[4];
  char script[4];
  char variant[8];
  uint8_t grammatical_gender;
  uint8_t layout_dir;
  uint16_t smallest_width_dp;
  uint16_t width_dp;
  uint16_t height_dp;
  uint8_t screen_size;
  uint8_t screen_long;
  uint8_t screen_round;
  uint8_t wide_color_gamut;
  uint8_t hdr;
  uint8_t orientation;
  uint8_t ui_mode_type;
  uint8_t ui_mode_night;
  uint16_t density; /* dpi; 0xfffe is anydpi, 0xffff nodpi */
  uint8_t touchscreen;
  uint8_t keys_hidden;
  uint8_t keyboard;
  uint8_t nav_hidden;
  uint8_t navigation;
  uint16_t screen_width; /* the screen in pixels */
  uint16_t screen_height;
  uint16_t sdk_version;
  uint16_t minor_version;
} hydroid_res_config;

/* ---- Values ---- */

/* The kinds of ValueKind (hydroid/res/Value.h), in its order. A later 1.x may have more. */
typedef enum hydroid_res_value_kind {
  HYDROID_RES_VALUE_NULL = 0,
  HYDROID_RES_VALUE_EMPTY,
  HYDROID_RES_VALUE_ID,
  HYDROID_RES_VALUE_REFERENCE,
  HYDROID_RES_VALUE_ATTR_REF,
  HYDROID_RES_VALUE_STRING,
  HYDROID_RES_VALUE_STYLED_STRING,
  HYDROID_RES_VALUE_COLOR,
  HYDROID_RES_VALUE_DIMENSION,
  HYDROID_RES_VALUE_FRACTION,
  HYDROID_RES_VALUE_FLOAT,
  HYDROID_RES_VALUE_INT,
  HYDROID_RES_VALUE_BOOL,
  HYDROID_RES_VALUE_FILE,
  HYDROID_RES_VALUE_STYLE,
  HYDROID_RES_VALUE_ARRAY,
  HYDROID_RES_VALUE_PLURALS,
  HYDROID_RES_VALUE_ATTR_DECL,
  HYDROID_RES_VALUE_STYLEABLE_DECL
} hydroid_res_value_kind;

/* One value of a resource. By its kind:
 *   - REFERENCE, ATTR_REF: `data` is the id it names.
 *   - COLOR: `data` is 0xAARRGGBB, `format` how it was written: 28 #AARRGGBB, 29 #RRGGBB, 30 #ARGB,
 *     31 #RGB, as Android's TypedValue.TYPE_INT_COLOR_*.
 *   - INT: `data` is the bits of the int32_t, `format` 16 if it was written in decimal, 17 in hex.
 *   - BOOL: `data` is 1 or 0.
 *   - FLOAT: `data` is the bits of the float.
 *   - DIMENSION, FRACTION: `data` is Android's complex data, with its unit (Complex.h), which the
 *     hydroid_res_complex_to_ functions read.
 *   - STRING, STYLED_STRING: `string` is the text, `string_length` bytes long, which can hold a
 *     NUL before the one that ends it. All after the first NUL is NUL then, as in the APK, and is
 *     in `string_length`; read as a C string it ends where Android's own String does. The tags of
 *     a styled string are given by hydroid_res_value_span, which needs the whole struct.
 *   - FILE: `string` is its path in the APK, "res/drawable-hdpi-v4/icon.png", `string_length` bytes
 *     long, which is not where it is in the res/ folder, and `format` what aapt2 makes of it: 0
 *     kept as it is, 1 compiled XML, 2 a PNG. `source` is its file in the res/ folder that a
 *     hydroid_res_table_add_ function, or hydroid-rc, read for the package of the resource: the
 *     folder and name in UTF-8 with '/' ("drawable-hdpi/icon.png"), `source_length` bytes long,
 *     which opens the file joined to that folder. Of a .hrt file that hydroid-rc compiled with
 *     --library, that is the app's folder if it has the file there, or else the first of the
 *     libraries that does. The package is the high byte of the id of the resource, the
 *     `resolved_id` of a function that gives one, and else the `id`. `inlined`,
 *     `inlined_count` numbers, says which part of that file the value is: NULL and 0 for all of it.
 *     Otherwise it is only the XML that an <aapt:attr> of the file holds, the one element in it:
 *     drawable/$icon__0 has the `source` drawable/icon.xml, and to open all of that for it gives
 *     drawable/icon, which names drawable/$icon__0 again. {1} is the second <aapt:attr> of the file
 *     in document order, and {1, 0} the first in that one: those in another are counted in that
 *     one, not in the file. FileRef::inlined (hydroid/res/ResourceTable.h) says which xmlns such
 *     XML sees.
 *
 * What is not named above for its kind means nothing, and is not to be counted on to be 0 or NULL:
 * a later 1.x may have something there. What `string`, `source` and `inlined` point to is the
 * table's, and stays until the table changes or goes; but some texts are of a
 * hydroid_res_typed_array, as hydroid_res_typed_array_value says. */
typedef struct hydroid_res_value {
  hydroid_res_value_kind kind;
  uint32_t data;
  uint8_t format;
  const char* HYDROID_RES_NULLABLE string;
  size_t string_length;
  const char* HYDROID_RES_NULLABLE source;
  size_t source_length;
  const uint32_t* HYDROID_RES_NULLABLE inlined;
  size_t inlined_count;
} hydroid_res_value;

/* ---- The tags of a styled string ----
 *
 * All of this is new in 1.2.
 *
 * As StyledString::spans (hydroid/res/ResourceTable.h), of any hydroid_res_value that is a
 * STYLED_STRING, whichever function gave it: that of a resource, a quantity, a theme or a
 * hydroid_res_typed_array. They take the value as that function gave it, or a copy of it, for as
 * long as its `string` is good, and need nothing else: a STYLED_STRING is the table's always, so
 * that of a hydroid_res_typed_array too stays once the array is gone. They may be called from any
 * thread at any time, but not while the table changes.
 *
 * Where the tags are is in fields that mean nothing for a STYLED_STRING above. So copy the whole
 * struct, not the fields one by one, and give these functions no value that you filled in yourself:
 * they would find no tags, or read memory that is not the table's.
 *
 * To read all the tags of a text, in any order, and the attributes of each in theirs, takes as long
 * as the text and the tags are, not the one times the other. For that each thread keeps the places
 * of some characters of the long text it read last, one in each 256 bytes or so. To go back and
 * forth between two long texts counts through them again each time: read all the tags of one, and
 * then those of the other. To draw a text again and again, keep what was read. */

/* A tag in the text, <b> or <font color="#f00">, and what of the text is in it: from `_start` up to
 * and not with `_end`, in UTF-16 units, as NSString and Java's String count them, and in bytes of
 * `string`, as C does. As in Android:
 *   - A tag with nothing in it, <b></b>, is there too, and ends where it starts.
 *   - The places are of the text as `string` has it, not as it is written in the file, where there
 *     may be more whitespace, and escapes.
 * Two things are the library's own:
 *   - Neither place is past the end of the text, or past its first NUL if it has one. A text is
 *     shorter than what its tags were written for if it is STRING_TOO_LARGE, or has a \u0000: they
 *     are cut off there, and one that starts later is empty. Android throws for such a text if it
 *     knows the tag.
 *   - Neither is ever within a character, as between the two UTF-16 units of an emoji. aapt2 makes
 *     no tag that is.
 *
 * What a tag means is left to the caller. Android (StringBlock) knows b, i, u, tt, big, small, sup,
 * sub, strike, li, marquee, nobreak and nohyphen, each only if it has no attribute, and font, a,
 * annotation and lineBreakConfig by their attributes. Its spans are at the places given here but
 * for two kinds, which are left to the caller too:
 *   - A li, and the height of a font, are of whole paragraphs. A start that is not at the start or
 *     the end of the text, nor just after a '\n', goes back to the nearest place that is, and an
 *     end that is not goes on to the next. So one with nothing in it at such a place stays empty,
 *     and anywhere else is of all its paragraph, with the '\n' that ends it. The rest of a font,
 *     its color and size, is where the tag is.
 *   - Of more than one marquee in a text only the last is there: Android has one span for all. */
typedef struct hydroid_res_span {
  /* "font". No NUL follows it if the tag has attributes: it is the start of `tag`. */
  const char* HYDROID_RES_NULLABLE name;
  size_t name_length;
  /* All of it as the APK has it, "font;color=#f00;size=3", which ends with a NUL: Span::name. */
  const char* HYDROID_RES_NULLABLE tag;
  size_t tag_length;
  size_t attribute_count;
  size_t utf16_start;
  size_t utf16_end;
  size_t utf8_start;
  size_t utf8_end;
} hydroid_res_span;

/* An attribute of a tag. NO NUL FOLLOWS EITHER TEXT, which are parts of the `tag`: read `_length`
 * bytes of each. */
typedef struct hydroid_res_span_attribute {
  const char* HYDROID_RES_NULLABLE name; /* "color", with no namespace */
  size_t name_length;
  const char* HYDROID_RES_NULLABLE value; /* "#f00", as written */
  size_t value_length;
} hydroid_res_span_attribute;

/* How many tags the text of `value` has, 0 for one that is no STYLED_STRING. */
HYDROID_RES_API size_t hydroid_res_value_span_count(const hydroid_res_value* value);
/* The tag at `index`, from 0, into `out`. They are in the order they open, so that one in another
 * comes after it. 1 if there is one, and 0 if there are not so many, when `out` is all 0. */
HYDROID_RES_API int hydroid_res_value_span(const hydroid_res_value* value, size_t index,
                                           hydroid_res_span* out);
/* The attribute at `index`, from 0, of the tag at `span`, into `out`, in the order the `tag` has
 * them. 1 if there is one, and 0 if there are not so many, or no such tag, when `out` is all 0.
 *
 * An APK has the attributes only in the `tag`, and they are read out of it as Android does it, so
 * that a value ends at its first ';', and what follows may be taken for one more attribute: of
 * <a href="x?a=1;b=2"> the href is "x?a=1", and there is a b, "2". Of two with one name Android
 * takes the first, but of an <annotation> it takes each, as an Annotation of its own. */
HYDROID_RES_API int hydroid_res_value_span_attribute(const hydroid_res_value* value, size_t span,
                                                     size_t index, hydroid_res_span_attribute* out);

/* ---- Dimensions and fractions ---- */

/* The subset of android.util.DisplayMetrics that turns a dimension into pixels. */
typedef struct hydroid_res_display_metrics {
  float density; /* dp to px: dpi / 160 */
  /* sp to px, for every size alike. Android 14 and later scales sp by a curve instead, where the
   * fontScale is 1.03 or more, which hydroid_res_scaled_metrics has. */
  float scaled_density;
  float xdpi; /* pt, in and mm to px */
} hydroid_res_display_metrics;

/* That with the font scale of the user in place of `scaled_density`, for sp as Android has it: by
 * the curve of Android 14 and later from a scale of 1.03 on, which makes large text less larger (at
 * 2, 14sp is 26dp and 100sp is 100dp), and by the scale alone below it (FontScaleConverter.h). The
 * functions that take it, new in 1.2, are the ones to use where the user may change the size of the
 * text. */
typedef struct hydroid_res_scaled_metrics {
  float density;    /* dp to px: dpi * (1.0f / 160), to the bit as Android has it */
  float font_scale; /* Configuration.fontScale; 0 is as 1 */
  float xdpi;       /* pt, in and mm to px */
} hydroid_res_scaled_metrics;

/* The pixels of a DIMENSION, given its `data`, as complexToDimension and the like in Complex.h, and
 * as Android's Resources.getDimension, getDimensionPixelOffset and getDimensionPixelSize have it,
 * but for sp, as `scaled_density` says: _pixel_offset with the fraction cut off, and _pixel_size
 * rounded, to 1 or -1 at least if it is not 0. The `data` of any other kind is none to give here.
 */
HYDROID_RES_API float hydroid_res_complex_to_dimension(uint32_t data,
                                                       const hydroid_res_display_metrics* metrics);
HYDROID_RES_API int32_t hydroid_res_complex_to_dimension_pixel_offset(
    uint32_t data, const hydroid_res_display_metrics* metrics);
HYDROID_RES_API int32_t hydroid_res_complex_to_dimension_pixel_size(
    uint32_t data, const hydroid_res_display_metrics* metrics);
/* As those three, with sp by the font scale, as Android has it too. */
HYDROID_RES_API float hydroid_res_complex_to_dimension_scaled(
    uint32_t data, const hydroid_res_scaled_metrics* metrics);
HYDROID_RES_API int32_t hydroid_res_complex_to_dimension_pixel_offset_scaled(
    uint32_t data, const hydroid_res_scaled_metrics* metrics);
HYDROID_RES_API int32_t hydroid_res_complex_to_dimension_pixel_size_scaled(
    uint32_t data, const hydroid_res_scaled_metrics* metrics);
/* The pixels of `value` of a unit, and how many of the unit make `pixels`, as Android's
 * TypedValue.applyDimension and deriveDimension. `unit` is as in the low 4 bits of the `data` of a
 * DIMENSION: 0 is px, 1 dp, 2 sp, 3 pt, 4 in and 5 mm. 0 for any other. */
HYDROID_RES_API float hydroid_res_apply_dimension_scaled(uint32_t unit, float value,
                                                         const hydroid_res_scaled_metrics* metrics);
HYDROID_RES_API float hydroid_res_derive_dimension_scaled(
    uint32_t unit, float pixels, const hydroid_res_scaled_metrics* metrics);
/* That of a FRACTION, given its `data`: of `base`, or of `parent_base` for a "%p". */
HYDROID_RES_API float hydroid_res_complex_to_fraction(uint32_t data, float base, float parent_base);

/* ---- A table for one device ----
 *
 * As Resources: the values of a table that the configuration of the device picks. Every function
 * may be called from any thread at any time, but not while the table changes. */
typedef struct hydroid_res_resources hydroid_res_resources;

/* For `table`, which must outlive it, and the default configuration; NULL if there is no memory
 * for it. */
HYDROID_RES_API hydroid_res_resources* HYDROID_RES_NULLABLE hydroid_res_resources_create(
    const hydroid_res_table* table);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_resources_destroy(
    hydroid_res_resources* HYDROID_RES_NULLABLE resources);

/* Sets the state of the device, as Resources::setConfiguration does: `device`, and the user's
 * languages, the most wanted first, as BCP 47 language tags ("ko-KR", "sr-Latn-RS"), of which the
 * one the table has resources for replaces the locale of `device`. `locales` may be NULL when
 * `locale_count` is 0. With a default language of the app (hydroid_res_resources_set_locale_config)
 * more than one of them may be read in. 1 if it did; 0 if a tag is not a language tag
 * (parseLanguageTag), and -1 if there was no memory for it, and nothing has changed. */
HYDROID_RES_API int hydroid_res_resources_set_configuration(
    hydroid_res_resources* resources, const hydroid_res_config* device,
    const char* HYDROID_RES_NONNULL const* HYDROID_RES_NULLABLE locales, size_t locale_count);

/* The configuration the values are picked for, into `out`: the device's as
 * hydroid_res_resources_set_configuration made it, with the locale it chose, and with a version
 * where that had none: to give it another, or none, set minor_version as well as sdk_version. 1 if
 * it did; -1 if there was no memory to take in what the table has changed, which the first call
 * after a change does, and `out` is left as it was. */
HYDROID_RES_API int hydroid_res_resources_configuration(const hydroid_res_resources* resources,
                                                        hydroid_res_config* out);

/* A number that changes whenever the values may (Resources::generation), into `out`. From 1.2 on no
 * other hydroid_res_resources of the program has or had the same. 1 if it did; -1 as for
 * hydroid_res_resources_configuration, and `out` is left as it was. */
HYDROID_RES_API int hydroid_res_resources_generation(const hydroid_res_resources* resources,
                                                     uint32_t* out);

/* The value of the resource `id` for the configuration, into `out`. 1 if it has one; 0 if the
 * table has no such resource or none of its values matches, and `out` is a NULL value; -1 if there
 * was no memory to look, and `out` is left as it was. `generation`, if not NULL, is set to the
 * generation the answer is of, but on -1. */
HYDROID_RES_API int hydroid_res_resources_value(const hydroid_res_resources* resources, uint32_t id,
                                                hydroid_res_value* out,
                                                uint32_t* HYDROID_RES_NULLABLE generation);

/* As hydroid_res_resources_value, for the configuration with the density `density` (dpi, 0 for the
 * device's own), as Resources::candidateForDensity. */
HYDROID_RES_API int hydroid_res_resources_value_for_density(
    const hydroid_res_resources* resources, uint32_t id, uint16_t density, hydroid_res_value* out,
    uint32_t* HYDROID_RES_NULLABLE generation);

/* The value of the resource `id` for the configuration, with every reference followed, into `out`,
 * as Resources::getValue: a string that is @string/b that is "text" is "text"; a reference to a
 * style, array or plurals stays one, to the last of them; and ?attr/x is left as it is. References
 * that lead back to one before them, or go on after the first and twenty more, give the reference
 * Android stops at, so that one is not always to a style, array or plurals. `density` is as
 * hydroid_res_resources_value_for_density has it, for the values of `id` alone.
 * `resolved_id`, if not NULL, is set to the resource the value is of, the last that a reference led
 * to. 1 if it has one; 0 if the table has no such resource, or one a reference leads to, none of
 * its values matches, or `id` or what it leads to is a styleable, which an APK has none of, or `id`
 * is itself a style, array, plurals or attribute, and `out` is a NULL value and `resolved_id` 0; -1
 * if there was no memory to look, and both are left as they were. `generation`, if not NULL, is set
 * to the generation the answer is of, but on -1. */
HYDROID_RES_API int hydroid_res_resources_resolved_value(const hydroid_res_resources* resources,
                                                         uint32_t id, uint16_t density,
                                                         hydroid_res_value* out,
                                                         uint32_t* HYDROID_RES_NULLABLE resolved_id,
                                                         uint32_t* HYDROID_RES_NULLABLE generation);

/* The text the <plurals> `id` has for `quantity` in the language of the configuration, with its
 * references followed, into `out`, as Resources::getQuantityText: a STRING or a STYLED_STRING, with
 * the %d in it left as it is, but where a reference leads to something else, and NULL for @null. 1
 * if it has one; 0 if not, or if `id` is no <plurals>, and `out` is a NULL value and `resolved_id`
 * 0; -1 if there was no memory to look, and both are left as they were. `resolved_id`, if not NULL,
 * is set to the resource the text is of, or to 0 if it is written in the <plurals>. `generation` is
 * as hydroid_res_resources_value has it. */
HYDROID_RES_API int hydroid_res_resources_quantity_text(const hydroid_res_resources* resources,
                                                        uint32_t id, int32_t quantity,
                                                        hydroid_res_value* out,
                                                        uint32_t* HYDROID_RES_NULLABLE resolved_id,
                                                        uint32_t* HYDROID_RES_NULLABLE generation);

/* ---- The languages of the app ----
 *
 * All of this is new in 1.2.
 *
 * As LocaleConfig (hydroid/res/Resources.h): the languages an app says it has, in the file its
 * manifest names by android:localeConfig, res/xml/locales_config.xml, and the one of them that its
 * values without a language are in, android:defaultLocale, if it says. An app shows them for the
 * user to choose one, and a hydroid_res_resources is given them, as Android gives those of the
 * manifest to the resources of an app.
 *
 * The functions that take a const one may be called from any thread at any time, but not while one
 * of the hydroid_res_locale_config_read_ functions is called on it. A string of it stays until the
 * next call of one of those, or until it is destroyed. */
typedef struct hydroid_res_locale_config hydroid_res_locale_config;

/* One with no languages, which is an app without a LocaleConfig, or NULL if there is no memory for
 * it. */
HYDROID_RES_API hydroid_res_locale_config* HYDROID_RES_NULLABLE hydroid_res_locale_config_create(
    void);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_locale_config_destroy(
    hydroid_res_locale_config* HYDROID_RES_NULLABLE config);

/* Reads the XML file at `file` into `config`, in place of what it has, as parseLocaleConfig does,
 * which takes no table and no flags: it follows no reference, and reads a <locale> that an
 * android:featureFlag leaves out of the app too. The file of an app that has either is to be read
 * by hydroid_res_locale_config_read_resource. 1 if it did; 0 if not, or if memory ran out, and
 * hydroid_res_locale_config_error says why, and `config` has the languages it had. */
HYDROID_RES_API int hydroid_res_locale_config_read_file(hydroid_res_locale_config* config,
                                                        const char* file);

/* As hydroid_res_locale_config_read_file, of the XML file that is the resource `id`,
 * "@xml/locales_config", as getLocaleConfig does: of the table of `resources`, so also of a .hrt
 * file, where there is no res/ folder, with the references in it followed, and without what the
 * feature flags the folder was loaded or compiled with leave out. `config` keeps nothing of the
 * table. */
HYDROID_RES_API int hydroid_res_locale_config_read_resource(hydroid_res_locale_config* config,
                                                            const hydroid_res_resources* resources,
                                                            uint32_t id);

/* Why the last of the hydroid_res_locale_config_read_ functions to be called failed, as
 * hydroid_res_table_error says it: "file:line: message\n", or "out of memory\n". "" if it did not
 * fail, or none was called. The file is as it was given, or, of a resource, where it is in the res/
 * folder it is from. */
HYDROID_RES_API const char* hydroid_res_locale_config_error(
    const hydroid_res_locale_config* config);

/* The languages, in the order written and each once, as BCP 47 language tags, "ko", "zh-Hant-TW",
 * which hydroid_res_resources_set_configuration takes. Each has what the resources are picked by,
 * as parseLanguageTag (hydroid/res/ConfigParser.h) reads the name, and so may not be the tag that
 * is written, which Android's LocaleConfig keeps more of:
 *   - An extended language is left out with all that follows it, and so are the extensions:
 *     "zh-yue-HK" is "zh", and "ar-EG-u-nu-latn" is "ar-EG".
 *   - Several variants are made one, as Android's resources do: "sl-rozaj-biske" is "sl-biske", and
 *     "ca-ES-valencia-1996" is "ca-ES-1996ncia".
 *   - A language with an old code has the one that is written, "iw" or "he", where Android's has
 *     "he" for both.
 * A name that does not start with a language, as "not a tag", is not among them, but "und" is, as
 * "und". NULL if there are not so many. */
HYDROID_RES_API size_t hydroid_res_locale_config_count(const hydroid_res_locale_config* config);
HYDROID_RES_API const char* HYDROID_RES_NULLABLE hydroid_res_locale_config_locale(
    const hydroid_res_locale_config* config, size_t index);
/* The android:defaultLocale, as those are, and "und" too if it does not start with a language; NULL
 * if there is none. */
HYDROID_RES_API const char* HYDROID_RES_NULLABLE hydroid_res_locale_config_default_locale(
    const hydroid_res_locale_config* config);

/* Gives `resources` the languages of the app, as Resources::setLocaleConfig does. Only a default
 * language changes anything: with one, the values may be read in more than one of the user's
 * languages, and a resource with no value in the first takes that of the next. As on Android it is
 * the next hydroid_res_resources_set_configuration that takes it in, so to have what an app has
 * there, call that, then this, then that again whenever the device changes. One with no languages
 * takes them away. `config` is copied, and need not stay. 1 if it did; -1 if there was no memory
 * for it, and nothing has changed. */
HYDROID_RES_API int hydroid_res_resources_set_locale_config(
    hydroid_res_resources* resources, const hydroid_res_locale_config* config);

/* ---- Themes ----
 *
 * As Theme (hydroid/res/Theme.h): the styles applied to a theme, and the value they give each
 * attribute. When the generation of its hydroid_res_resources changes, the next call makes the
 * theme again of the same styles. The functions that take a const one may be called from any thread
 * at any time, but not while the theme or the table changes. */
typedef struct hydroid_res_theme hydroid_res_theme;

/* A theme of `resources`, which must outlive it, with no style; or NULL if there is no memory for
 * it. */
HYDROID_RES_API hydroid_res_theme* HYDROID_RES_NULLABLE hydroid_res_theme_create(
    const hydroid_res_resources* resources);
/* A theme with the styles of `theme`, of the same hydroid_res_resources; NULL as above. */
HYDROID_RES_API hydroid_res_theme* HYDROID_RES_NULLABLE hydroid_res_theme_copy(
    const hydroid_res_theme* theme);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_theme_destroy(hydroid_res_theme* HYDROID_RES_NULLABLE theme);

/* Adds what the style `style` gives, as Theme::applyStyle: an attribute the theme already has keeps
 * its value, or takes that of the style if `force` is not 0. 1 if it did; 0 if the table has no
 * such style for the configuration, or not one of its parents, and the theme only keeps `style` for
 * a configuration that has it; -1 if there was no memory for it, when the theme may or may not have
 * the style. */
HYDROID_RES_API int hydroid_res_theme_apply_style(hydroid_res_theme* theme, uint32_t style,
                                                  int force);
/* Takes all the styles out of the theme. 1 if it did; -1 if there was no memory to take in what the
 * table has changed, and nothing has changed. */
HYDROID_RES_API int hydroid_res_theme_clear(hydroid_res_theme* theme);

/* The value the theme gives the attribute `attr`, the id of @attr/x, into `out`, as Theme::attr:
 * one that is ?attr/x is what the theme gives x, and then every reference is followed if `follow`
 * is not 0, or a reference is left as it is if it is 0, as Android's Theme.resolveAttribute with a
 * resolveRefs of true or false. `resolved_id`, if not NULL, is set to the resource the value is of,
 * or to 0 if no reference was followed. 1 if it has one; 0 if not, or if the references followed
 * lead to nothing, and `out` is a NULL value and `resolved_id` 0; -1 if there was no memory to
 * look, and both are left as they were. A NULL value with 1 is an attribute that is @null.
 * `generation` is as hydroid_res_resources_value has it. */
HYDROID_RES_API int hydroid_res_theme_value(const hydroid_res_theme* theme, uint32_t attr,
                                            int follow, hydroid_res_value* out,
                                            uint32_t* HYDROID_RES_NULLABLE resolved_id,
                                            uint32_t* HYDROID_RES_NULLABLE generation);

/* ---- The attributes of a view ---- */

/* An attribute of an element of a layout XML: its id, and what is written, with the `kind`, `data`,
 * `format`, `string` and `string_length` that a hydroid_res_value of it has. The rest of `value` is
 * not read. Only the kinds from NULL to BOOL but STYLED_STRING can be written. A `format` that is
 * none of the kind's, as the 0 of a value with only `kind` and `data` set, is 28 for a COLOR and 16
 * for an INT. */
typedef struct hydroid_res_attribute {
  uint32_t attr;
  hydroid_res_value value;
} hydroid_res_attribute;

/* An element of a layout XML, as AttributeSet. All 0 is an element without attributes. */
typedef struct hydroid_res_attribute_set {
  const hydroid_res_attribute* HYDROID_RES_NULLABLE attributes; /* may be NULL when `count` is 0 */
  size_t count;
  /* What style="" is: a REFERENCE to a style, or an ATTR_REF. For none, a NULL, or any other value
   * that can be written. */
  hydroid_res_value style;
  uint32_t source; /* the resource of the file, @layout/x, or 0 */
} hydroid_res_attribute_set;

/* An element of an XML file, or the text in one, as XmlNode (hydroid/res/XmlTree.h). It is only
 * what the functions below give and take: its fields are the library's own, not to be read or set.
 * It points into the table, and is good until the table changes or goes, and so is every string
 * they give of it, those of an attribute and an xmlns too. The functions that take one may be
 * called from any thread at any time, but not while the table changes. */
typedef struct hydroid_res_xml_node {
  const void* HYDROID_RES_NULLABLE package;
  const void* HYDROID_RES_NULLABLE tree;
  uint32_t index;
} hydroid_res_xml_node;

/* What there is of it. The strings are the table's, "" for none, and `_length` bytes long. */
typedef struct hydroid_res_xml_info {
  int is_text; /* 1 for text, which has `text` and `line` alone, 0 for an element */
  int line;    /* in the file, from 1 */
  const char* HYDROID_RES_NULLABLE ns; /* the URI of its namespace */
  size_t ns_length;
  const char* HYDROID_RES_NULLABLE name;
  size_t name_length;
  const char* HYDROID_RES_NULLABLE text;
  size_t text_length;
  size_t attribute_count;
  size_t namespace_count;
} hydroid_res_xml_info;

typedef struct hydroid_res_xml_attribute {
  const char* HYDROID_RES_NULLABLE ns; /* the URI, "" for none */
  size_t ns_length;
  const char* HYDROID_RES_NULLABLE name;
  size_t name_length;
  uint32_t attr; /* its id, or 0 */
  hydroid_res_value value;
} hydroid_res_xml_attribute;

/* xmlns:prefix="uri", or xmlns="uri" with a `prefix` of "". */
typedef struct hydroid_res_xml_namespace {
  const char* HYDROID_RES_NULLABLE prefix;
  size_t prefix_length;
  const char* HYDROID_RES_NULLABLE uri;
  size_t uri_length;
  int line;
} hydroid_res_xml_namespace;

/* The root of the XML file that the resource `id`, a layout, a drawable, a menu, is for the
 * configuration, its references followed, into `out`. `density` is as
 * hydroid_res_resources_resolved_value has it, and so is `resolved_id`, the resource the file is
 * of. 1 if there is one; 0 if it leads to no XML file, and `out` is all 0 and `resolved_id` 0; -1
 * if there was no memory to look, and both are left as they were. `generation` is as
 * hydroid_res_resources_value has it. */
HYDROID_RES_API int hydroid_res_resources_xml(const hydroid_res_resources* resources, uint32_t id,
                                              uint16_t density, hydroid_res_xml_node* out,
                                              uint32_t* HYDROID_RES_NULLABLE resolved_id,
                                              uint32_t* HYDROID_RES_NULLABLE generation);

/* The functions that follow take a node that one of these gave with 1. */
HYDROID_RES_API void hydroid_res_xml_node_info(hydroid_res_xml_node node,
                                               hydroid_res_xml_info* out);
/* 1 if there is one, and 0 if not, when `out` is all 0. The first child and the next sibling may be
 * text. */
HYDROID_RES_API int hydroid_res_xml_node_parent(hydroid_res_xml_node node,
                                                hydroid_res_xml_node* out);
HYDROID_RES_API int hydroid_res_xml_node_first_child(hydroid_res_xml_node node,
                                                     hydroid_res_xml_node* out);
HYDROID_RES_API int hydroid_res_xml_node_next_sibling(hydroid_res_xml_node node,
                                                      hydroid_res_xml_node* out);
/* The attribute or the xmlns at `index`, from 0. 1 if there is one, and 0 if there are not so many,
 * when `out` is all 0. The attributes are in the order of their ids, then those with none. */
HYDROID_RES_API int hydroid_res_xml_node_attribute(hydroid_res_xml_node node, size_t index,
                                                   hydroid_res_xml_attribute* out);
HYDROID_RES_API int hydroid_res_xml_node_namespace(hydroid_res_xml_node node, size_t index,
                                                   hydroid_res_xml_namespace* out);

/* The values of a list of attributes, or the items of an array, by their place in it, as
 * TypedArray. They do not change, and the functions that take a const one may be called from any
 * thread at any time, but not while the table changes. What the values point to is the table's, but
 * for the texts written in the element itself (hydroid_res_typed_array_value): once the table has
 * changed, whether that failed or not, or is gone, only hydroid_res_typed_array_destroy may be
 * called on the array. */
typedef struct hydroid_res_typed_array hydroid_res_typed_array;

/* The values of the `attr_count` attributes `attrs`, in any order, as those that
 * hydroid_res_table_styleable gives; `attrs` may be NULL when `attr_count` is 0. As
 * hydroid::res::obtainStyledAttributes: of each the first there is of that in `set`, which may be
 * NULL; the style of `set`; the style, or another resource with items, as an array, that the
 * theme gives the attribute `def_style_attr`, or, if it gives none or the table has not that one
 * for the configuration, or not one of its parents, the style `def_style_res`, both 0 for none; and
 * the theme's. NULL if there was no memory for it, or if `set` has an attribute or a style of a
 * kind that cannot be written, or a REFERENCE or ATTR_REF to 0. `set` is not needed once it
 * returns: the array has copies of its texts. `generation` is as hydroid_res_resources_value has
 * it, and is left as it was if NULL is returned. */
HYDROID_RES_API hydroid_res_typed_array* HYDROID_RES_NULLABLE hydroid_res_obtain_styled_attributes(
    const hydroid_res_theme* theme, const hydroid_res_attribute_set* HYDROID_RES_NULLABLE set,
    const uint32_t* HYDROID_RES_NULLABLE attrs, size_t attr_count, uint32_t def_style_attr,
    uint32_t def_style_res, uint32_t* HYDROID_RES_NULLABLE generation);
/* The same of an element of an XML file of the table, with its attributes and its style="". The
 * array has copies of its texts too. `source` is the resource of the file, or 0. NULL if there was
 * no memory for it. */
HYDROID_RES_API hydroid_res_typed_array* HYDROID_RES_NULLABLE
hydroid_res_obtain_styled_attributes_of_xml(const hydroid_res_theme* theme,
                                            hydroid_res_xml_node element, uint32_t source,
                                            const uint32_t* HYDROID_RES_NULLABLE attrs,
                                            size_t attr_count, uint32_t def_style_attr,
                                            uint32_t def_style_res,
                                            uint32_t* HYDROID_RES_NULLABLE generation);
/* The items of the <array>, <string-array> or <integer-array> `id` for the configuration, in their
 * order, into `out`, as hydroid::res::obtainTypedArray and Android's Resources.obtainTypedArray:
 * `index` in what follows is the place in the array. References are followed, and an item that is
 * ?attr/x is left as it is, as no theme is given. 1 if there is one; 0 if the table has no such
 * array for the configuration, `id` is of anything else, or an item is a reference that leads to
 * nothing; -1 if there was no memory for it; and `out` is NULL but on 1. `generation` is as
 * hydroid_res_resources_value has it.
 *
 * Two of these 0 are not as in Android:
 *   - Where an item leads to nothing, Android throws nothing. It gives an array with a length of
 *     -1, of which the items before that one can still be read by their place. Here that is told
 *     from no array, for which Android throws, by hydroid_res_resources_value: it is 1, with the
 *     kind ARRAY, only if the array is there.
 *   - Of a style, plurals or an attribute, Android gives the entries as those of an array. */
HYDROID_RES_API int hydroid_res_resources_obtain_typed_array(
    const hydroid_res_resources* resources, uint32_t id,
    hydroid_res_typed_array* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out,
    uint32_t* HYDROID_RES_NULLABLE generation);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_typed_array_destroy(
    hydroid_res_typed_array* HYDROID_RES_NULLABLE array);

/* How many attributes, or items, there are. An `index` below that is not less than that has no
 * value. */
HYDROID_RES_API size_t hydroid_res_typed_array_length(const hydroid_res_typed_array* array);
/* How many of them have a value, EMPTY being one and NULL none, and the index of the `at`th of
 * those, from 0, or the length of the array if there are not so many. Of the items of an array none
 * is counted, as in Android: they are read by each `index` below the length. */
HYDROID_RES_API size_t hydroid_res_typed_array_index_count(const hydroid_res_typed_array* array);
HYDROID_RES_API size_t hydroid_res_typed_array_index(const hydroid_res_typed_array* array,
                                                     size_t at);

/* The value at `index`, into `out`, as TypedArray::Item has it: NULL if there is none, or it is
 * @null. `resolved_id`, if not NULL, is set to the resource the value is of, or 0, and `source`, if
 * not NULL, to the style or the file it is written in, or 0. 1 if the value is not NULL, else 0. A
 * text that is written in the element itself, the hydroid_res_attribute_set or that of an XML file,
 * is of the array, and goes with it; all else is the table's, as that of any value: a text that a
 * reference in the element leads to, or that a style has. */
HYDROID_RES_API int hydroid_res_typed_array_value(const hydroid_res_typed_array* array,
                                                  size_t index, hydroid_res_value* out,
                                                  uint32_t* HYDROID_RES_NULLABLE resolved_id,
                                                  uint32_t* HYDROID_RES_NULLABLE source);

/* The value at `index` as one type, into `out`, as Android's TypedArray and TypedArray of
 * hydroid/res/Theme.h convert it. 1 if it is one; 0 if there is none, or it is none of that type,
 * or, of _float alone, there was no memory to read a text, and `out` is left as it was, so that
 * what it held is the default:
 *   - int: a whole number, a bool (-1 for true), a color, or a text that is a whole number.
 *   - integer: as int, but no text.
 *   - bool: 1 or 0, of any value but EMPTY and a text that is empty, which are none.
 *   - float: a number, or a text that is one.
 *   - color: 0xAARRGGBB. One that is a file, a <selector>, is none here:
 *     hydroid_res_typed_array_theme_color reads it.
 *   - dimension: in pixels, _pixel_offset with the fraction cut off, and _pixel_size rounded, to 1
 *     or -1 at least if it is not 0. layout_dimension is a pixel size, or a whole number, as
 *     match_parent, -1. Those that end in _scaled have sp by the font scale of the user, as Android
 *     has it, and the others by `scaled_density`.
 *   - fraction: that of `base`, or of `parent_base` for a "%p". */
HYDROID_RES_API int hydroid_res_typed_array_int(const hydroid_res_typed_array* array, size_t index,
                                                int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_integer(const hydroid_res_typed_array* array,
                                                    size_t index, int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_bool(const hydroid_res_typed_array* array, size_t index,
                                                 int* out);
HYDROID_RES_API int hydroid_res_typed_array_float(const hydroid_res_typed_array* array,
                                                  size_t index, float* out);
HYDROID_RES_API int hydroid_res_typed_array_color(const hydroid_res_typed_array* array,
                                                  size_t index, uint32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension(const hydroid_res_typed_array* array,
                                                      size_t index,
                                                      const hydroid_res_display_metrics* metrics,
                                                      float* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension_pixel_offset(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_display_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension_pixel_size(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_display_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_layout_dimension(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_display_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension_scaled(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_scaled_metrics* metrics,
    float* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension_pixel_offset_scaled(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_scaled_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_dimension_pixel_size_scaled(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_scaled_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_layout_dimension_scaled(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_scaled_metrics* metrics,
    int32_t* out);
HYDROID_RES_API int hydroid_res_typed_array_fraction(const hydroid_res_typed_array* array,
                                                     size_t index, float base, float parent_base,
                                                     float* out);

/* ---- Colors ----
 *
 * As ColorStateList (hydroid/res/ColorStateList.h): the <selector> of a color resource, which has a
 * color for the states of a view, or one color for all of them. A theme gives what the file names
 * with ?attr/x; of a hydroid_res_resources alone, or where the theme has none, that is magenta, as
 * in Android. The table must have the framework for the attributes of the file to be known. */

/* The color of the resource `id`, @color/x and not the @attr/x that hydroid_res_theme_value takes,
 * 0xAARRGGBB, or the default one of a <selector>, into `out`. 1 if it has one; 0 if it is none, or
 * none that can be read; -1 if there was no memory for it. `out` is left as it was but on 1.
 * `generation` is as hydroid_res_resources_value has it. */
HYDROID_RES_API int hydroid_res_theme_color(const hydroid_res_theme* theme, uint32_t id,
                                            uint32_t* out,
                                            uint32_t* HYDROID_RES_NULLABLE generation);
HYDROID_RES_API int hydroid_res_resources_color(const hydroid_res_resources* resources, uint32_t id,
                                                uint32_t* out,
                                                uint32_t* HYDROID_RES_NULLABLE generation);
/* The same of the value at `index` of `array`, which is of `theme`. The items of an array are of
 * no theme, and one with no style is not the same: with it, the style="" of an <item> of a
 * <selector> counts. What Android gives of such an item is hydroid_res_resources_color, or
 * hydroid_res_resources_color_state_list, of the `resolved_id` that hydroid_res_typed_array_value
 * has for it, and of a color written in the array itself hydroid_res_typed_array_color. */
HYDROID_RES_API int hydroid_res_typed_array_theme_color(const hydroid_res_typed_array* array,
                                                        size_t index,
                                                        const hydroid_res_theme* theme,
                                                        uint32_t* out);

/* The colors themselves, which are no part of the table, and stay until they are destroyed,
 * whatever becomes of the table. But the states are ids, which others may have once a package is
 * replaced (hydroid_res_table_replace_hrt): read the list again then. They do not change, and the
 * functions that take a const one may be called from any thread at any time. */
typedef struct hydroid_res_color_state_list hydroid_res_color_state_list;

/* Those of the resource `id`, of the value at `index` of `array`, and of the element `selector` of
 * an XML file, into `out`. A color that is no <selector> is one item for every state. 1, 0 and -1
 * as above, and `out` is NULL but on 1. */
HYDROID_RES_API int hydroid_res_theme_color_state_list(
    const hydroid_res_theme* theme, uint32_t id,
    hydroid_res_color_state_list* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out,
    uint32_t* HYDROID_RES_NULLABLE generation);
HYDROID_RES_API int hydroid_res_resources_color_state_list(
    const hydroid_res_resources* resources, uint32_t id,
    hydroid_res_color_state_list* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out,
    uint32_t* HYDROID_RES_NULLABLE generation);
HYDROID_RES_API int hydroid_res_typed_array_color_state_list(
    const hydroid_res_typed_array* array, size_t index, const hydroid_res_theme* theme,
    hydroid_res_color_state_list* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out);
HYDROID_RES_API int hydroid_res_xml_color_state_list(
    const hydroid_res_theme* theme, hydroid_res_xml_node selector,
    hydroid_res_color_state_list* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out,
    uint32_t* HYDROID_RES_NULLABLE generation);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_color_state_list_destroy(
    hydroid_res_color_state_list* HYDROID_RES_NULLABLE list);

HYDROID_RES_API uint32_t
hydroid_res_color_state_list_default_color(const hydroid_res_color_state_list* list);
/* The color of a view in the `count` states `states`, the ids of their attributes
 * (android:attr/state_pressed), into `out`. `states` may be NULL when `count` is 0. 1 if there is
 * one; 0 if no item is for it, and -1 if there was no memory to look, and `out` is left as it was,
 * so that what it held is the default. */
HYDROID_RES_API int hydroid_res_color_state_list_color_for_state(
    const hydroid_res_color_state_list* list, const uint32_t* HYDROID_RES_NULLABLE states,
    size_t count, uint32_t* out);
/* The items, in the order written: the color of each, and its `*state_count` states, a negative id
 * being of one the view must not be in, and none for every state. `states` is of the list, and goes
 * with it, and may be NULL when there are none. 1 if there is an item at `index`; 0 if there are
 * not so many, and nothing is set. */
HYDROID_RES_API size_t hydroid_res_color_state_list_count(const hydroid_res_color_state_list* list);
HYDROID_RES_API int hydroid_res_color_state_list_item(
    const hydroid_res_color_state_list* list, size_t index, uint32_t* color,
    const int32_t* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL states, size_t* state_count);

/* ---- Fonts ----
 *
 * As FontFamily (hydroid/res/FontFamily.h): what res/font/x.xml or res/font/x.ttf names. It does
 * not change, and the functions that take a const one may be called from any thread at any time,
 * but not while the table changes. The `source` of a font is the table's, and is read there each
 * time: once the table has changed, whether that failed or not, or is gone, only
 * hydroid_res_font_family_destroy may be called on the family. Every other string is of the family,
 * and one that was read before stays until the family is destroyed. */
typedef struct hydroid_res_font_family hydroid_res_font_family;

typedef struct hydroid_res_font {
  const char* HYDROID_RES_NULLABLE path; /* in the APK */
  size_t path_length;
  /* As of a hydroid_res_value that is a FILE; NULL for a path that is a text. */
  const char* HYDROID_RES_NULLABLE source;
  size_t source_length;
  /* The resource the file is of, the last that a reference led to, or 0 for a path that is a text.
   * Its high byte is the package whose res/ folder has `source`, or one of whose folders has, as a
   * hydroid_res_value that is a FILE says, if it was compiled with --library. And, until the
   * generation changes, hydroid_res_resources_value gives the FILE it is, with the `inlined` of
   * what an <aapt:attr> holds. */
  uint32_t id;
  int32_t weight; /* 400, 700, ..., or -1 for what the file says */
  int32_t italic; /* 0 or 1, or -1 for what the file says */
  int32_t ttc_index;
  const char* HYDROID_RES_NULLABLE variation_settings; /* or NULL */
  size_t variation_settings_length;
} hydroid_res_font;

typedef struct hydroid_res_font_provider {
  const char* HYDROID_RES_NULLABLE authority;
  size_t authority_length;
  const char* HYDROID_RES_NULLABLE package;
  size_t package_length;
  const char* HYDROID_RES_NULLABLE query;
  size_t query_length;
  const char* HYDROID_RES_NULLABLE system_font_family; /* or NULL */
  size_t system_font_family_length;
  uint32_t certs; /* the array of the certificates, or 0 */
} hydroid_res_font_provider;

/* Those of the resource `id`, into `out`. 1 if it has any; 0 if not, and -1 if there was no memory
 * for them, and `out` is NULL. `generation` is as hydroid_res_resources_value has it. */
HYDROID_RES_API int hydroid_res_resources_font_family(
    const hydroid_res_resources* resources, uint32_t id,
    hydroid_res_font_family* HYDROID_RES_NULLABLE* HYDROID_RES_NONNULL out,
    uint32_t* HYDROID_RES_NULLABLE generation);
/* NULL does nothing. */
HYDROID_RES_API void hydroid_res_font_family_destroy(
    hydroid_res_font_family* HYDROID_RES_NULLABLE family);
/* The fonts, in the order written, none if it is of a provider. 1 if there is one at `index`; 0 if
 * there are not so many, and `out` is all 0. */
HYDROID_RES_API size_t hydroid_res_font_family_count(const hydroid_res_font_family* family);
HYDROID_RES_API int hydroid_res_font_family_font(const hydroid_res_font_family* family,
                                                 size_t index, hydroid_res_font* out);
/* 1 if it is of a provider; 0 if not, and `out` is all 0. */
HYDROID_RES_API int hydroid_res_font_family_provider(const hydroid_res_font_family* family,
                                                     hydroid_res_font_provider* out);

#ifdef __cplusplus
}
#endif

#if defined(__clang__)
#pragma clang assume_nonnull end
#pragma clang diagnostic pop
#endif
#undef HYDROID_RES_NULLABLE
#undef HYDROID_RES_NONNULL

#endif /* HYDROID_RES_H */
