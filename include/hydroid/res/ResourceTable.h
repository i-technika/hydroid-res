#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hydroid/res/Config.h"
#include "hydroid/res/Export.h"
#include "hydroid/res/Packed.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/Value.h"

// The resource table: what a res/ folder holds, as aapt2 compiles and links it (`aapt2 compile
// --dir res` then `aapt2 link`), with the same ids. A package holds types, a type entries, and an
// entry one value for each configuration it has. golden/aapt2/ holds what aapt2 makes of the
// res/ folders and values the tests load, and Aapt2TableTest checks these against it. A package
// can also be compiled before, to a .hrt file, and used from that without being read
// (ResourceTable::addHrt).
//
// Loading follows aapt2:
//   - Every folder of res/ is <type>[-<qualifiers>] (see parseResDir), and every file in it a
//     resource; hidden files and folders, those whose name starts with '.', and folders inside
//     those folders are skipped. In values*/, each .xml file holds resources; everywhere else
//     each file is one, named for the file up to its last '.' ("icon" of icon.png, "a.b" of
//     raw/a.b.txt), or up to .9.png. Its path is that name and what follows the first '.' of the
//     file name: aapt2 keeps raw/a.b.txt as res/raw/a.b.b.txt. Only a file kept as it is may
//     have a '.' in its name: a values file, and one compiled as XML or PNG (layout/a.b.xml,
//     drawable/a.b.png), fails the load, as aapt2 fails it. So do two files aapt2 compiles to
//     one name, as values-/a.xml and values/a.xml.
//   - What a PNG holds is not checked, so a .png that is no PNG loads, as aapt2 compile
//     --no-crunch takes it; without that option aapt2 refuses it. A .9.png loads too that aapt2
//     refuses with the option and without, as one that is no PNG or has no nine-patch border.
//   - Type ids go to the types there are, in the order of ResType from 1, styleable included,
//     although it holds nothing at runtime. Entry ids go to the entries of a type in the order of
//     their names, as bytes, from 0. An id a <public id=""> gives is kept, and left out of those
//     the others take, which are then the lowest left. It must be of the package, of the one type
//     id of its type, and of no other entry. A file can give an entry one id, and files that make
//     it public the same one, but once a file has made it public without one, a later file's id
//     is left out, as aapt2 link merges them. The last entry id, 0xffff, is one as any other: a
//     <public id=""> can give it, and the 65536th entry of a type takes it. aapt2 gives it too,
//     then stops on a check of its own as it writes the binary table, with no error (#190): it
//     builds a folder that has one only with --proto-format, and with the same ids.
//   - The <public>s of a <public-group> take the ids from its first-id="" on. One that so comes to
//     the type id 0, of the next package, is given an id as if it had none. So do those of a
//     <staging-public-group>, which are staged: of an API that is not final, of other type ids than
//     the rest of their type, so that a type can have more than one TypeTable. Those of a
//     <staging-public-group-final> take the ids they had while staged, which stay theirs beside
//     their own (Entry::stagedId), and which cannot be of the type id 0.
//   - In the framework, the package with the id 0x01, the attrs that are not <public> are of a type
//     of their own, ResType::AttrPrivate, if any is.
//   - <attr> and <declare-styleable> always go in the default configuration, as do the ids that
//     @+id/ makes, in values or in the attributes of an XML file, and those of the names of
//     <enum> and <flag>. The id a <public type="id"> defines goes in the configuration of its
//     folder. Of the values with a product="", the one with none or "default" stays. An <attr>
//     of product="default" stays, and a reference finds it, but a style item or an attribute of
//     an XML file that names it is told it is not an attribute, as aapt2 says.
//   - A style without parent="" is the child of its name up to its last '.', which must exist.
//     Its items are read against the format of their attribute, as Android does.
//   - Every reference must name a resource of the table. One of another package must be <public>
//     there, but for a private reference: @*, * before a style parent or an attribute's name, or
//     a prefix or attribute of an http://schemas.android.com/apk/prv/res/ namespace.
//   - The attributes of XML files are linked as aapt2 links them, but those of tools:, which it
//     leaves alone: one of a package's namespace (android:text, or app:x of res-auto) must name
//     an <attr> of the table, and its value be one that <attr> takes; any reference in one must
//     name a resource of the table. What one names in android is left alone while no package
//     android is loaded (ResourceTable::addFramework). The XML an <aapt:attr> holds is a file of
//     its own, a resource named for the file and the place of the <aapt:attr> in it, "$icon__0",
//     and the attribute it stands for names that (FileRef::inlined).
//   - aapt2 link takes an XML file with a '$' in its name, past its start, for one of the package
//     before that: what drawable/a$b.xml names with no package must be in a package named a, and
//     what it names of its own by the package's name must be <public>, or a <declare-styleable>.
//     What drawable/android$b.xml names with no package is left alone, as above, while no package
//     android is loaded.
//   - No XML file, less the XML its <aapt:attr>s hold, may have elements more than 50 deep, and
//     one 50 deep may have no text, whitespace too, and no xmlns: aapt2 link cannot read what
//     compile makes of it. Nor may a file be more than 2000 deep with its <aapt:attr>s and what
//     they hold, which is a limit of hydroid's own: aapt2 on Windows crashes before that.
//   - android:featureFlag="" on a resource of a values file, or an item of a style or an array,
//     keeps it only where the flag is on, or off for "!name" (LoadOptions::featureFlags). Of two
//     values of one configuration, that of a flag comes before one with none. An element of an XML
//     file, but for its root and an <aapt:attr>, is taken out with all in it where the flag is off,
//     or on for "!name", so that nothing it names need be there; the ids its @+id/ make, and the
//     files of the <aapt:attr>s in it, stay. Only on the root is it an attribute as any other too:
//     aapt2 takes it off the elements it keeps, so that there it need not name an <attr>. The
//     XML trees have neither what is taken out nor those attributes.
// It does not do what aapt2 link does by default beyond what the folder says, and what the golden
// files are made without: add versions of styles and XML files for the attributes they use,
// remove the values of a locale with no default, and remove values a more general configuration
// repeats (--no-auto-version, --no-version-vectors, --no-version-transitions,
// --no-resource-removal, --no-resource-deduping). Nor does it look at an app's minSdk, but for what
// LoadOptions::minSdk says, and so it takes
// an XML file whose root is an <adaptive-icon> in any folder, where aapt2 wants a minSdk of 26 or a
// folder of -v26 or later.
//
// A locale with a variant is a configuration of its own, as aapt2 keeps it (but for the two
// variants after a region of a b+ name of four subtags, which aapt2 and hydroid drop:
// values-b+de+DE+1901+1996/ is de-rDE, #225). The Android Gradle plugin (9.5.1) compiles values
// and most files with a compiler of its own, which writes the variant of a locale with no script
// as empty: an app it builds has values-b+de+DE+1901/ as values-de/, and raw-b+de+DE+1901/ as
// raw-de/, and it fails on values-b+de+1901/ (#198). hydroid does not do that, and so can pick
// another value from such a folder than that app does.
//
// What a <macro> holds takes the place of each @macro/ that names it, and the macro itself is not
// in the table, as in an APK.
//
// Not read yet, and so an error: <overlayable>, <add-resource> and <configVarying>, a <macro> of a
// product other than "default", and a type with a name of its own after a '.', which aapt2 has
// beside the type it is of, as string.x is beside string: <item type="string.x">, <string.x>,
// <public>, <java-symbol> and <public-group> of one, and @+id.x/name in the package being loaded,
// wherever it is, in a tools: attribute too. So is an id of an XML file that aapt2 link reads again
// as one of such a type, or of configVarying or macro: @+id/string.x/com.example:n is
// com.example:string.x/id/n. The table keeps no file but as its path, and what an XML file holds,
// as aapt2 compiles it (XmlTree).

namespace hydroid::res {

// The resource types, in aapt2's order, which the type ids follow. AttrPrivate, "^attr-private",
// holds the attrs of the framework that are not <public>. One that a later version adds goes last
// here, wherever aapt2 has it, as a .hrt file has these numbers; those of FileType, XmlTree::Kind
// and Quantity stay too, as do the fields of the structs from Span to Package, which may get more
// at the end of Package alone (README.md, "Compatibility").
// clang-format off
enum class ResType : uint8_t {
  Anim, Animator, Array, Attr, AttrPrivate, Bool, Color, Dimen, Drawable, Font, Fraction, Id,
  Integer, Interpolator, Layout, Menu, Mipmap, Navigation, Plurals, Raw, String, Style, Styleable,
  Transition, Xml
};
// clang-format on

HYDROID_RES_API const char* toString(ResType type);  // "anim", "string", ...
// The type of a folder or a reference ("drawable" of drawable-hdpi or @drawable/icon), or of an
// <item type="...">; case-sensitive.
HYDROID_RES_API std::optional<ResType> parseResType(std::string_view name);

// A tag in a string: <b>, or <font color="#f00">, whose name is then "font;color=#f00". It spans
// the UTF-16 units firstChar to lastChar of the text, both included. An empty tag ends one before
// it starts, as in aapt2, which makes <b></b> at the start end at 0xffffffff. One can end, or start
// too, past the end of a text that was too large for aapt2 (Diagnostic).
struct Span {
  Text name;
  uint32_t firstChar;
  uint32_t lastChar;
};

// The value of a StyledString.
struct StyledString {
  Text text;         // UTF-8, as Package::strings has it
  List<Span> spans;  // in the order their tags open
};

// What aapt2 makes of a file: it compiles XML and PNGs, and keeps the rest as they are.
enum class FileType : uint8_t {
  Other,  // raw/ files, images other than PNG, fonts
  Xml,    // any file in xml/, and .xml files elsewhere but in raw/
  Png,    // a .png or .9.png outside raw/
};

// The value of a File: where the file is in the APK, "res/drawable-hdpi-v4/icon.png", and where
// it is in the res/ folder addPackage read for the package that holds it, which the APK's path
// does not say: aapt2 writes the folder's qualifiers its own way (drawable-hdpi/ is
// drawable-hdpi-v4/) and gives the name what follows the file name's first '.' (raw/a.b.txt is
// res/raw/a.b.b.txt).
struct FileRef {
  Text path;
  // UTF-8, its folder and name in res/ with '/': "drawable-hdpi/icon.png". The file is at
  // res / std::filesystem::u8path(source.view()). Of a package loaded with LoadOptions::libraries,
  // res is the app's folder if it has the file there, or else the first of the libraries that does.
  Text source;
  // Where in `source` it is, for the XML an <aapt:attr> holds, the one element in it: empty for the
  // file itself, {1} for the second <aapt:attr> of it in document order, {1, 0} for the first in
  // that one. Those in another are counted in that one, not in the file. Of the xmlns that name a
  // package, the references in such a file see those on the elements under its root, and, in place
  // of its root's own, those on the root of the whole file.
  List<uint32_t> inlined;
  // For an Xml file, its place in Package::xmlTrees, of which there are no more than its files, and
  // for any other 0xffffffff.
  uint32_t xmlTree;
  FileType type;
};

// An XML file, or the XML an <aapt:attr> holds, as aapt2 compiles it: its elements and text in the
// order written, the values of the attributes read for their <attr>. XmlTree.h has what goes
// through one; what the text and attributes keep of the file is said there. A string is a position
// in Package::strings, "" for a namespace that is not there.
struct XmlTree {
  // xmlns:prefix="uri", or xmlns="uri" with the prefix "".
  struct Namespace {
    uint32_t prefix = 0;
    uint32_t uri = 0;
    int32_t line = 0;
  };
  struct Attribute {
    uint32_t ns = 0;
    uint32_t name = 0;
    ResId attr = 0;  // the <attr> it names, or 0
    // Null, Empty, Reference, AttrRef, Color, Int, Bool, Float, Dimension, Fraction or String.
    Value value;
  };
  enum class Kind : uint8_t { Element, Text };
  struct Node {
    Kind kind = Kind::Element;
    int32_t line = 0;     // of the start tag, or of where the text starts
    uint32_t ns = 0;      // of an element
    uint32_t name = 0;    // of an element, or the text
    uint32_t parent = 0;  // the element it is in, or 0, itself, for the root
    uint32_t end = 0;     // the first node after it that is not in it
    // Those of an element are the ones from its first to the first of the next node.
    uint32_t firstNamespace = 0;
    uint32_t firstAttribute = 0;
  };
  List<Node> nodes;  // the root first
  List<Namespace> namespaces;
  List<Attribute> attributes;
};

// The value of a Style. Its items are in the order of their attribute ids; aapt2 keeps an
// attribute given twice, in the order written.
struct Style {
  struct Item {
    ResId attr = 0;
    Value value;
  };
  ResId parent;  // 0: none
  List<Item> items;
};

// The value of an Array: <array>, <string-array> or <integer-array>.
struct Array {
  List<Value> items;
};

enum class Quantity : uint8_t { Zero, One, Two, Few, Many, Other };

// The value of Plurals, by Quantity.
struct Plurals {
  std::array<OptionalValue, 6> items;
};

// The value of an AttrDecl: what an <attr> accepts. `formats` has the FormatBits of its
// format="" (ValueParser.h), kFormatEnum or kFormatFlags for <enum> or <flag>, and is kFormatAny
// for none.
struct AttrDecl {
  struct Symbol {
    ResId id = 0;  // the id resource of its name
    uint32_t value = 0;
    IntFormat format = IntFormat::Dec;  // how value="" was written
  };
  uint32_t formats;
  int32_t min;           // the least int32_t for none
  int32_t max;           // the greatest for none
  List<Symbol> symbols;  // in the order of their names
};

// The value of a StyleableDecl: the attributes of a <declare-styleable>, in the order written, but
// of one made of more than one in the order LoadOptions::libraries gives.
struct StyleableDecl {
  List<ResId> attrs;
};

// One value of an entry, for one configuration.
struct Candidate {
  ConfigRef config;
  Value value;
};

struct Entry {
  Text name;
  // In the order of compareConfigs, one for each configuration.
  List<Candidate> candidates;
  // The id it had while staged, as a <staging-public-group-final> gives it, or 0. The table does
  // not find the entry by it.
  ResId stagedId;
  uint16_t id;    // its entry id
  bool isPublic;  // <public>, or a <declare-styleable>
  bool isStaged;  // in a <staging-public-group>
};

struct TypeTable {
  // In the order of their ids, which leave out those no entry has: those before an id a <public>
  // gives, or between two, and that of an entry whose every value is of a flag that is off, which
  // takes an id but is not here.
  List<Entry> entries;
  // The positions of them all in `entries`, in the order of their names, as bytes, and those of one
  // name in that of their ids: what ResourceTable::find looks a name up in.
  List<uint16_t> byName;
  ResType type;
  uint8_t id;
};

// One package of the table, which is one piece of memory with all it holds (Packed.h), and so is
// neither made nor copied but by a table. A pooled Value (Value::index) is a position in the pool
// of its kind in the package that holds it.
struct Package {
  Text name;
  // In the order of their ids, as the entries of one. A type with no entry left, as every value in
  // it is of a flag that is off, takes an id but is not here.
  List<TypeTable> types;

  // String, in UTF-8. Of one with a \u0000, all after the first NUL is NUL too, as in the APK aapt2
  // makes: as many as the bytes the rest would have there, 6 for a code point past U+FFFF, so
  // "x\u0000yz" is an x and 3 NULs (#396). Android's own String of one ends before the first NUL,
  // as a C string does: "x". The text of a styled string is alike, and its spans stay where they
  // were in the text as written: Android throws for one that ends past that first NUL, if it is of
  // a tag that Android makes a span of, as <b>.
  List<Text> strings;
  List<StyledString> styledStrings;
  List<FileRef> files;
  List<XmlTree> xmlTrees;
  List<Style> styles;
  List<Array> arrays;
  List<Plurals> plurals;
  List<AttrDecl> attrs;  // AttrDecl
  List<StyleableDecl> styleables;

  uint8_t id;

  // The first of type `t`, that with the lowest id, or nullptr: a type with staged resources has
  // more than one, each with an id of its own.
  const TypeTable* type(ResType t) const {
    for (const TypeTable& table : types) {
      if (table.type == t) return &table;
    }
    return nullptr;
  }
  // The type of the type id `typeId`, or nullptr.
  const TypeTable* typeWithId(uint8_t typeId) const {
    for (const TypeTable& table : types) {
      if (table.id == typeId) return &table;
    }
    return nullptr;
  }
  const Entry* entry(ResId resId) const {
    const TypeTable* table = packageId(resId) == id ? typeWithId(typeId(resId)) : nullptr;
    if (!table) return nullptr;
    const auto it = std::lower_bound(table->entries.begin(), table->entries.end(), entryId(resId),
                                     [](const Entry& e, uint16_t entry) { return e.id < entry; });
    return it != table->entries.end() && it->id == entryId(resId) ? &*it : nullptr;
  }
};

// A problem of a res/ folder, which keeps it from loading but for the two below. There are no
// warnings: where aapt2 only warns and goes on, as of an id @+android:id/ makes in an XML file or a
// <public> in a folder with qualifiers, hydroid goes on too and says nothing (#130), where it reads
// what is warned of at all: what it does not read yet, as <overlayable>, is an error in any folder.
//
// One error keeps no folder from loading by itself: that of the name of @+id/-a in a values file,
// which no id can have. As in aapt2, it is then the text @+id/-a, an error only where text cannot
// be. It is given in its place among the errors of a folder that another keeps from loading (#339).
//
// Another is given with a folder that loads too: that of a string of more than 32,767 bytes, in
// UTF-8 but that a code point past U+FFFF counts for 6. aapt2 prints an error for it and goes on,
// and what the APK has in its place, and so the table, is STRING_TOO_LARGE (#385). It can be
//   - in a values file, a string, also as an item of a style, an array or plurals, or a tag of a
//     styled string. The spans of one too large stay where they were in the text as written.
//   - in an XML file, text, the value or name of an attribute, the name of an element, or the
//     prefix or URI of a namespace.
//   - the name of a resource, but for that of a styleable, which no APK has. The resource is then
//     found by the name STRING_TOO_LARGE alone. Of more than one of a type, that name finds the
//     first, where aapt2, linking against such an APK, finds the last of the package.
// Each is given once for a file, where it is first, though aapt2 gives no file or line. With a
// folder that fails, only those of the XML files that link are, as aapt2 writes the table last.
//
// The line is not always the one aapt2 gives. For the android:featureFlag of a style item, and for
// text that is no string, as with an unescaped apostrophe, aapt2 gives the line of the end tag,
// hydroid that of the start tag. When the XML breaks inside such a style item, aapt2 gives the flag
// line 0. For text in an <aapt:attr>, aapt2 gives the line where the whitespace before it starts,
// hydroid that of the text itself. hydroid gives a line to some errors aapt2 gives none: those of
// the XML parser in a values file, of an XML file too deep for link to read, of ids that conflict,
// of a <java-symbol>, a <symbol> or a <public> of a type other than id with an invalid name, of a
// product="" with no default, of a parent style that is not found or is private, and of a reference
// or an id whose name link cannot read back from what compile wrote, as @**:string/s.
struct Diagnostic {
  std::filesystem::path file;  // empty for none
  int line = 0;                // 0 for none
  std::string message;
};

// "file:line: message", the file in UTF-8 on Windows and as its bytes elsewhere. A Windows path
// that is not Unicode text (a lone surrogate) has no UTF-8, and is written with U+FFFD for what it
// lacks rather than throwing.
HYDROID_RES_API std::ostream& operator<<(std::ostream& os, const Diagnostic& d);

// How addPackage reads a folder, as options of aapt2 do.
struct LoadOptions {
  // The feature flags the folder may name in android:featureFlag="", and whether each is on, as
  // aapt2's --feature-flags name:ro=true. As in aapt2, a flag that is not here is an error wherever
  // the attribute is looked at, and nowhere else:
  //   - In a values file, on each element right under <resources> but those passed over, as
  //     <skip>, and on the items of styles and arrays. One whose flag is off gives no value of its
  //     own, nor a <public type="id"> its id, but a <public>, <public-group> or <java-symbol> still
  //     declares what it names.
  //   - In an XML file, on each element but the root, an <aapt:attr>, and those in an element that
  //     another flag takes out.
  // In aapt2 a flag without :ro is one the app reads as it runs, which hydroid does not have
  // (parseFeatureFlags).
  std::map<std::string, bool> featureFlags;
  // The app's minSdkVersion, as aapt2 link's --min-sdk-version, or 0 for none given. It is only
  // read for the XML trees: up to 29, a <gradient> with no android:angle is given one of 0, as
  // aapt2 gives it, since from Android 10 on a gradient with none goes from top to bottom.
  int minSdk = 0;
  // The res/ folders of the Android libraries the app uses, as AppCompat and Material, unpacked
  // from their .aar files, of those they use in turn too. addPackage makes them one package with
  // the app's own res/, as the Android Gradle plugin (9.5.1) does, so that all of them find the
  // resources of all as their own. They are in the order the plugin has them, that of the app's
  // runtime classpath, which no rule gives: the printLibraries task of
  // golden/libraries/build.gradle.kts prints it.
  // Where two define one resource in one configuration:
  //   - The app's is taken over that of any library, and that of a library over that of one after
  //     it. A style is replaced as a whole, not merged. But a value in a values file of any library
  //     is taken over a file of any, as color/x.xml, which the plugin adds before.
  //   - A <declare-styleable> in values/ has the <attr>s of all of the name there, those of
  //     the last library first, each as it is first written there: a format="" given to it only
  //     after that is lost, and without another definition the attr is then one of any format, not
  //     an error. One in a folder with qualifiers, as values-land/, is replaced as a whole.
  //   - A styleable, as an <attr>, has no configuration. Of the <declare-styleable>s left in
  //     folders of different qualifiers, in one library or more, it has the <attr>s of all, in the
  //     order of their names, those of the package android last. Of such <attr>s with different
  //     formats, the one in values/ is taken, or else that of the folder whose qualifiers sort
  //     last.
  //   - The ids an XML file makes stay, also those of a file that another is taken over.
  //   - What a library makes <public> is not public.
  // Two values in one configuration of one folder conflict as they do without libraries, two
  // <declare-styleable>s too, where the plugin has errors of its own, but for two that another
  // folder's is taken over. So do two <attr>s with different formats and the same qualifiers, in
  // one folder or two, where one of them is in a <declare-styleable>, or both are. The errors of
  // reading the folders then come before all others, and name the file with the folder as it is
  // given here. A folder given twice, or that is the app's own too, is an error.
  // With an initializer, so that LoadOptions{flags} gives no warning of a field left out.
  std::vector<std::filesystem::path> libraries = {};
};

// Reads `text`, what aapt2 takes after --feature-flags, "a.b:ro=true,c.d=false", into `flags`, over
// those it holds. True if it did; false, with why in `error` if it is not null, and `flags` as they
// were, for what aapt2 37.0.0 refuses, whether the folder names the flag or not. As aapt2 does:
//   - The whitespace around a name with its suffix, and around a value, is dropped.
//   - A name may end in :ro, :READ_ONLY or :READ_WRITE, and in no other suffix, :rw too.
//   - A value is true, True, TRUE, false, False or FALSE.
//   - Of a flag given twice, in one text or two, the last counts. aapt2 prints a note of it.
//   - A flag with no name is an error, as after a comma at the end; a `text` of "" has no flags.
// And otherwise than aapt2:
//   - A flag without :ro or :READ_ONLY is on or off as one with it. aapt2 keeps what names it, for
//     the app to choose by the flag as it runs, and refuses it on the items of styles and arrays.
//   - A flag with no value, "a.b" or "a.b=", is taken out of `flags`, and so is an error where the
//     folder names it. It is one in aapt2 too, but for a flag without :ro on a resource of a values
//     file, which aapt2 keeps.
//   - "@flags.txt", which aapt2 reads the flags in that file for, is an error.
HYDROID_RES_API bool parseFeatureFlags(std::string_view text, std::map<std::string, bool>& flags,
                                       std::string* error = nullptr);

// How addHrt takes a file.
struct HrtOptions {
  // Whether a file that was compiled with other packages than those loaded, as one that an app
  // downloads and that was compiled with another version of the app, is linked again: each resource
  // of them that it names is found by its name, as if the file were compiled again with those
  // loaded. It then is what that would make of the same res/ folder, but where that folder would
  // not compile for what this does not look at, as the min and max of an <attr>.
  //   - A resource that is not there is an error, as is one of the same name and another type. So
  //     is an <attr> that takes other formats, and an <enum> or <flag> that a value is written by
  //     and that is no more, or has another value. Each is an error of its own in `errors`.
  //   - So is a text that is the name of an <enum> or <flag> now, of an <attr> that takes any text:
  //     compiled again, it would be the number of that. The file does not say how the text was
  //     written, so this is also of one in quotes, or with an escape, which would stay a text.
  //   - One that is not public any more is none: Android does not ask as an app runs, either.
  //   - Where another package has its package id, it takes the lowest that is left from 0x80 on, or
  //     else from 0x02 to 0x7e, so what it holds is to be found by name. The framework, 0x01, has
  //     none but its own.
  // `hydroid-rc needs` prints what a file names, and those texts, without the packages.
  // It costs nothing where the packages are those the file was compiled with, and else memory for
  // the pages of the file with an id that changes, or for all of it if it was given as bytes.
  bool relink = false;
};

// The packages of a table, in the order they were added. Of a const std::vector<Package> it has the
// functions below, and no others, and its iterators only go forward, one at a time.
class PackageList {
 public:
  class const_iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = Package;
    using difference_type = ptrdiff_t;
    using pointer = const Package*;
    using reference = const Package&;

    const_iterator() = default;

    const Package& operator*() const { return **at_; }
    const Package* operator->() const { return at_->get(); }
    const_iterator& operator++() {
      ++at_;
      return *this;
    }
    const_iterator operator++(int) { return const_iterator(at_++); }
    friend bool operator==(const_iterator a, const_iterator b) { return a.at_ == b.at_; }
    friend bool operator!=(const_iterator a, const_iterator b) { return a.at_ != b.at_; }

   private:
    friend class PackageList;
    explicit const_iterator(const std::shared_ptr<const Package>* at) : at_(at) {}

    const std::shared_ptr<const Package>* at_ = nullptr;
  };
  using iterator = const_iterator;
  using value_type = Package;

  const_iterator begin() const { return const_iterator(packages_.data()); }
  const_iterator end() const { return const_iterator(packages_.data() + packages_.size()); }
  size_t size() const { return packages_.size(); }
  bool empty() const { return packages_.empty(); }
  const Package& operator[](size_t index) const { return *packages_[index]; }
  // Throws std::out_of_range for an index past the end.
  const Package& at(size_t index) const { return *packages_.at(index); }
  const Package& front() const { return *packages_.front(); }
  const Package& back() const { return *packages_.back(); }

 private:
  friend class ResourceTable;

  std::vector<std::shared_ptr<const Package>> packages_;
};

// A copy of a table shares its packages, which nothing changes, with it, and the files they are
// mapped from or the bytes they are in, so it costs next to nothing. What is added to one of the
// two, taken out or replaced does not change the other.
//
// A pointer into a package, and what has one, as a Candidate, a ResolvedValue, an XmlNode, a
// TypedArray or a FontFamily, is good for as long as a table has the package, that it was got from
// or a copy, whatever is added to it. removePackage takes out one package, and replaceHrt that and
// the packages that name resources of it, so after them nothing that was read from the table before
// is to be used, unless a copy made before them still has it. What points to nothing stays: a
// Config that was copied, a color, a std::string. So does the memory of a ColorStateList and of an
// AttributeSet, but the ids in them, those of the states of each color and of the attributes, the
// style and the source of an element, are of before replaceHrt, and may be those of other resources
// now: they give a wrong value then, and no error, and are to be read again.
//
// A const function may be called from any thread at any time, and so may a copy be made, but not
// while the table changes: while it is assigned to, or by one of the functions that are not const.
// Nor may a Resources of it, or a Theme of that, be used then. An app that replaces a package as
// other threads read makes a copy, replaces it in that, makes a Resources of the copy, and each
// Theme again of that, with its styles found by their names in the copy, and has them read those
// from then on. A Theme of the Resources before is of the table before, and goes before the two,
// which go once none of the threads reads them.
class ResourceTable {
 public:
  // Loads the res/ folder at `res` as the package `name` with the id `id`, after those already
  // here, which its references may name by their package name, as aapt2 link takes them with -I:
  // what such a package makes <public>, and anything else only by a private reference.
  // On failure the table is left as it was, as it is by a std::bad_alloc, and the problems are
  // added to `errors` if it is not null. A name in the folder that is not Unicode text (on Windows)
  // is read as aapt2 reads it: a folder of res/ so named has nothing in it, and a file or folder so
  // named in a type folder is an error, "file not found". Nothing about the folder throws: a folder
  // that cannot be opened or read, a file that cannot be read, is an error in `errors` too, where
  // aapt2 on Windows leaves a folder it cannot open out. A folder that loads can add to `errors`
  // too, for its strings too large for an APK (Diagnostic), so only what this returns says whether
  // it did.
  HYDROID_RES_API bool addPackage(const std::filesystem::path& res, std::string_view name,
                                  uint8_t id, std::vector<Diagnostic>* errors = nullptr);
  HYDROID_RES_API bool addPackage(const std::filesystem::path& res, std::string_view name,
                                  uint8_t id, const LoadOptions& options,
                                  std::vector<Diagnostic>* errors = nullptr);
  // Loads the res/ folder of the Android framework at `res`, the framework/res of this repository,
  // as the package android with the id 0x01, with the feature flags it names as they are in its
  // release, for the packages loaded after it to name in @android: and ?android:. It has the ids
  // android.jar has. Four resources that are not public are in one of the two alone: the strings
  // hardware, show_ime and user_switched here, raw/remote_views_color_resources in android.jar. A
  // folder with no resources, as framework/ in place of framework/res, is an error, where
  // addPackage loads it as a package with nothing in it, as aapt2 does.
  HYDROID_RES_API bool addFramework(const std::filesystem::path& res,
                                    std::vector<Diagnostic>* errors = nullptr);

  // Loads the .hrt file at `file`, which `hydroid-rc compile` and toHrt make of a package, after
  // those already here: the package is as addPackage made it, with its name and id, with nothing
  // of its res/ folder read, nor there any more. The file has where the files of the folder are
  // (FileRef), and what the XML files hold, but not the images, fonts and raw files themselves.
  // The file is mapped into memory, and used from there for as long as a table has the package:
  // until then nothing may write to it, which on Linux and macOS ends the program that reads what
  // is no longer there. To replace one that is in use, a new one is put in its place by a rename,
  // as hydroid-rc does, which Windows may refuse while it is mapped.
  // The packages it was compiled with, whose resources it names, must be loaded before it, and be
  // the same: compiled from the same folder, with the same options, by a hydroid-res that makes the
  // same of it, whether from a .hrt file or not. HrtOptions::relink takes others of their names.
  // One compiled without the package android, whose XML files name something in that, which was
  // left alone, does not load into a table that has an android, with relink either: it is to be
  // compiled again with it. The file may be of any hydroid-res 1.x from 1.2 on, up to this one. One
  // of 1.0 or 1.1 is to be compiled again, and one of a later version is read if it has nothing
  // that this one must know. On failure the table is left as it was, as it is by a std::bad_alloc,
  // and why is added to `errors` if it is not null: also of a file that is damaged, which is looked
  // for in all of it first. A file that loads adds nothing: the strings too large for an APK are
  // STRING_TOO_LARGE in it, and are told of only as the folder is loaded to be compiled
  // (Diagnostic).
  HYDROID_RES_API bool addHrt(const std::filesystem::path& file,
                              std::vector<Diagnostic>* errors = nullptr);
  HYDROID_RES_API bool addHrt(const std::filesystem::path& file, const HrtOptions& options,
                              std::vector<Diagnostic>* errors = nullptr);
  // The same of a .hrt file that is in memory, the `size` bytes at `data`: for an app that loads
  // the very bytes it downloaded and checked the signature of, and for WebAssembly, which maps no
  // file and would have one in memory twice. What is said above of the file is so of the bytes, and
  // they are looked through alike, with the same errors, whose Diagnostic::file is empty. No bytes,
  // for which `data` may be null, are no .hrt file.
  // `data` points to the first byte, not to a std::vector that has them:
  //   auto bytes = std::make_shared<const std::vector<char>>(download());
  //   table.addHrt(std::shared_ptr<const void>(bytes, bytes->data()), bytes->size(), &errors);
  // The bytes are used where they are, and nothing is written to them. Nor may the app write to
  // them while the table, or a copy of it, has the package. The table holds `data` for as long as
  // it uses them, and lets it go before this returns where it does not:
  //   - if this fails.
  //   - if the library took a copy of its own, of bytes whose address is no multiple of 8, and of
  //     those of a package that is linked again (HrtOptions::relink) as its packages are others.
  // Else it goes as the last table that has the package does, or changes: as that is destroyed or
  // assigned to, or in its removePackage or replaceHrt, also of another package, as one that is
  // linked again then is copied too. So what `data` calls as it goes may run on the thread that
  // does one of these, and is not to use that table.
  HYDROID_RES_API bool addHrt(std::shared_ptr<const void> data, size_t size,
                              std::vector<Diagnostic>* errors = nullptr);
  HYDROID_RES_API bool addHrt(std::shared_ptr<const void> data, size_t size,
                              const HrtOptions& options, std::vector<Diagnostic>* errors = nullptr);

  // Takes out the package `name`, so that the table holds what it would if that had never been
  // added. On failure the table is left as it was, as it is by a std::bad_alloc, and why is added
  // to `errors` if it is not null: there is no such package, or others name resources of it, each
  // of which is an error, and is to be taken out first.
  HYDROID_RES_API bool removePackage(std::string_view name,
                                     std::vector<Diagnostic>* errors = nullptr);

  // Puts the package of the .hrt file at `file`, as addHrt loads it, in the place of the one of the
  // same name, whether that came from a .hrt file or from a res/ folder. The table then holds, to
  // the byte, what it would if it had been made with the new one from nothing:
  //   - `options` are for the new package alone, and what addHrt says of them, and of the packages
  //     it was compiled with, is so here: without HrtOptions::relink those of the table must be the
  //     same. It has the id of its own file, whatever the one before had, and without `relink` that
  //     must be free.
  //   - Each package that names resources of the one before, or of one that does, is linked again,
  //     as HrtOptions::relink has it and whatever `options` say: each of those is found by its name
  //     in the new one. So this fails where one is not there any more, or means another thing, and
  //     says which package names it. A package keeps its id.
  //   - The packages stay in their order, but that one after the new one that it names resources
  //     of goes before it. Two that name resources of each other are an error.
  // On failure the table is left as it was, as it is by a std::bad_alloc, and why is added to
  // `errors` if it is not null. So it is where there is no package of that name: addHrt adds one.
  //
  // A resource may have another id after it, in the packages that are linked again too if the new
  // one has another package id. So ids are found again by their names, the styles of a Theme too,
  // which keeps their ids: Theme::clear(), and then applyStyle with those of now. An id that is
  // kept may be one of another resource, in a ColorStateList or an AttributeSet too.
  //
  // A Resources with a LocaleConfig is without it from then on until its next setConfiguration, as
  // after any change of the table (setConfiguration).
  //
  // Once no table has the package of before, its file is not mapped any more, and may be deleted.
  // Until then the new one is best a file of another name, as Windows may refuse to put one in the
  // place of a file that is mapped.
  HYDROID_RES_API bool replaceHrt(const std::filesystem::path& file,
                                  std::vector<Diagnostic>* errors = nullptr);
  HYDROID_RES_API bool replaceHrt(const std::filesystem::path& file, const HrtOptions& options,
                                  std::vector<Diagnostic>* errors = nullptr);
  // The same of a .hrt file that is in memory, the `size` bytes at `data`, which are taken as
  // addHrt takes them.
  HYDROID_RES_API bool replaceHrt(std::shared_ptr<const void> data, size_t size,
                                  std::vector<Diagnostic>* errors = nullptr);
  HYDROID_RES_API bool replaceHrt(std::shared_ptr<const void> data, size_t size,
                                  const HrtOptions& options,
                                  std::vector<Diagnostic>* errors = nullptr);

  const PackageList& packages() const { return packages_; }
  HYDROID_RES_API const Package* package(uint8_t id) const;
  HYDROID_RES_API const Package* package(std::string_view name) const;

  // The id of the resource `type`/`name` of `package` ("com.example", ResType::String,
  // "app_name"), or nullopt. An attr that is not found is looked for among those that are not
  // public (ResType::AttrPrivate), as Android looks for it. A styleable has an id here, though a
  // reference finds only one of its own package: an APK, which aapt2 reads another package from,
  // has none.
  HYDROID_RES_API std::optional<ResId> find(std::string_view package, ResType type,
                                            std::string_view name) const;
  // The id of "package:type/name", "@package:type/name" or "@type/name" in `defaultPackage`.
  HYDROID_RES_API std::optional<ResId> find(std::string_view name,
                                            std::string_view defaultPackage = {}) const;
  HYDROID_RES_API const Entry* entry(ResId id) const;
  // "com.example:string/app_name", or nullopt for an id of no resource.
  HYDROID_RES_API std::optional<std::string> nameOf(ResId id) const;

  // A number that changes whenever what the table holds may: when a package is added, taken out or
  // replaced, and when the table is assigned or moved from. Two tables of a program have the same
  // only if one is a copy of the other and neither has changed since, or if neither was ever given
  // anything. So what is kept of a table can be kept by it, as Resources keeps what it picked, and
  // as an app may that goes on from a table to a changed copy of it.
  uint64_t revision() const { return revision_.value; }

 private:
  // What addPackage and addFramework do. Without `mayBeEmpty` a folder with no resources fails.
  bool load(const std::filesystem::path& res, std::string_view name, uint8_t id,
            const LoadOptions& options, bool mayBeEmpty, std::vector<Diagnostic>* errors);
  // Puts in `package`, and `notices` in `errors`, or neither where that throws.
  void add(std::shared_ptr<const Package> package, const std::vector<Diagnostic>& notices,
           std::vector<Diagnostic>* errors);
  // A .hrt file as it was opened, from its path or from bytes.
  struct Opened;
  // What addHrt and replaceHrt do with it.
  bool addOpened(const Opened& opened, const HrtOptions& options, std::vector<Diagnostic>* errors);
  bool replaceOpened(const Opened& opened, const HrtOptions& options,
                     std::vector<Diagnostic>* errors);
  // The table that replaceHrt makes of this one, or why it cannot in `why`.
  ResourceTable replaced(const Opened& opened, const HrtOptions& options,
                         std::vector<std::string>* why) const;

  // Holds the revision through the table's implicit copies and moves: a table copied or moved
  // into takes the revision of the one it is made from, and one assigned to, or moved from, gets a
  // new one.
  struct Revision {
    uint64_t value = 0;

    Revision() = default;
    Revision(const Revision&) = default;
    Revision(Revision&& other) noexcept : value(other.value) { other.value = next(); }
    Revision& operator=(const Revision&) noexcept {
      value = next();
      return *this;
    }
    Revision& operator=(Revision&& other) noexcept {
      value = next();
      if (&other != this) other.value = next();
      return *this;
    }

    // One that no table of the program has had. Never 0, which is that of an empty one.
    HYDROID_RES_API static uint64_t next() noexcept;
  };

  // First, so that the implicit assignments change it before what it holds: one that throws
  // part of the way has changed it all the same.
  Revision revision_;
  PackageList packages_;
};

// The table as `aapt2 dump resources` prints an APK, from its "Package name=" line on: what aapt2
// knows of an APK's own resources, by name, and of others only their ids, so a reference into
// another package of the table prints as its id. Styleables hold nothing at runtime, and are left
// out, as from an APK, so a reference to one prints as its id too. Numbers print the same in any
// locale. Where a type has more than one id, as staged resources have, each after the first goes in
// a "Package name=" of its own, as aapt2 has it, and an entry with a stagedId is there by that id
// too if it has more than one value, without the first, which is what aapt2 makes of the APK. The
// DynamicRefTable lines aapt2 prints before each "Package name=" of a package with an id other than
// 0x01 and 0x7f are left out.
HYDROID_RES_API void dump(std::ostream& os, const ResourceTable& table);
// One package of a table alone.
HYDROID_RES_API void dump(std::ostream& os, const Package& package);

// A value of `package` in an entry of `type`, as `dump` prints it after the configuration:
// "#ff6200ee", "@string/app_name", "\"Hello\"", "(style) size=2 parent=style/Base (0x7f0e0000)",
// with the lines that follow a style, array, plurals or enum or flags attribute, without their
// indent. The type matters to a string that starts with res/, which aapt2 reads back from an APK
// as a file anywhere but in a string resource.
HYDROID_RES_API std::string describe(const Package& package, ResType type, const Value& value);

// The .hrt file of a package of a table, whole, to be written as it is: what
// ResourceTable::addHrt reads. The same folder, options and packages before it make the same bytes
// on every platform, by one version of hydroid-res. They are good for as long as `package` is.
HYDROID_RES_API std::string_view toHrt(const Package& package);

}  // namespace hydroid::res
