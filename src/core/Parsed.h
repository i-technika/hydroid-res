// What the scanner and the values parser hand the table builder: resources as aapt2 compile leaves
// them, which name the resources they refer to where the table will have ids.

#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/PackageData.h"
#include "hydroid/res/Config.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Value.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res::detail {

// The path of a file, which its copies share, as all that is read of a values file does: a load
// keeps two for each value, of which the framework has 240,000, and each copy of a
// std::filesystem::path takes memory of its own (#310).
class SourceFile {
 public:
  SourceFile() = default;
  SourceFile(std::filesystem::path path)
      : path_(std::make_shared<const std::filesystem::path>(std::move(path))) {}

  // An empty path for none.
  operator const std::filesystem::path&() const {
    static const std::filesystem::path kNone;
    return path_ ? *path_ : kNone;
  }

  friend bool operator==(const SourceFile& a, const SourceFile& b) {
    return a.path_ == b.path_ || (a.path_ && b.path_ && *a.path_ == *b.path_);
  }
  friend bool operator!=(const SourceFile& a, const SourceFile& b) { return !(a == b); }

 private:
  std::shared_ptr<const std::filesystem::path> path_;
};

// Where something was read, for errors.
struct Source {
  SourceFile file;
  int line = 0;
};

struct ParsedFolder;

// Collects the problems of a load.
class Diagnostics {
 public:
  // Where an error of reading a res/ folder falls among what was read of it: after so many of its
  // resources and symbols.
  struct Position {
    size_t resources = 0;
    size_t symbols = 0;
  };

  void error(const Source& where, std::string message);
  // An error aapt2 prints and goes on from. It does not fail the load, and is only given with one
  // that does (#339).
  void harmlessError(const Source& where, std::string message);
  // As harmlessError(), but of something the table then has otherwise than written, which is given
  // with a load that does not fail too (#385).
  void notice(const Source& where, std::string message);
  bool failed() const { return failed_; }
  // All of them, the notices too, in the order given.
  const std::vector<Diagnostic>& errors() const { return errors_; }
  const std::vector<Diagnostic>& notices() const { return notices_; }
  // The Position of each error in the folder being read when it was given, or {} with none.
  const std::vector<Position>& positions() const { return positions_; }
  // Gives each error from now on the Position of what `folder` holds then, or none with nullptr,
  // for compile to give the errors of reading among those of each file's table (#156).
  void track(const ParsedFolder* folder) { folder_ = folder; }

 private:
  std::vector<Diagnostic> errors_;
  std::vector<Diagnostic> notices_;
  std::vector<Position> positions_;
  bool failed_ = false;
  const ParsedFolder* folder_ = nullptr;
};

// A resource by name, @[package:]type/entry. An empty package is the one being loaded.
struct ResName {
  ResName() = default;
  ResName(std::string inPackage, ResType inType, std::string inEntry, std::string inOtherType = {})
      : package(std::move(inPackage)),
        type(inType),
        entry(std::move(inEntry)),
        otherType(std::move(inOtherType)) {}

  std::string package;
  ResType type = ResType::Anim;
  std::string entry;
  // In a reference, a type aapt2 reads that no ResType stands for, in place of `type`: no package
  // hydroid loads has a resource of it, so that the reference is not found. That is configVarying
  // (#142), or the name of a type of its own that has more after a '.', as string.x, of which
  // `type` is then what comes before it (#293). Or it is macro, whose contents take the place of
  // the reference (ParsedMacro).
  std::string otherType;
  // In a reference, aapt2's private_reference: @* or * before the name, or a package of an
  // http://schemas.android.com/apk/prv/res/ namespace. Such a reference may name a resource
  // another package does not make <public>, which any other fails to (#141).
  bool privateReference = false;

  std::string typeName() const { return otherType.empty() ? toString(type) : otherType; }
};

// android:featureFlag="name" or "!name" of a resource or an item in a values file, and what it
// makes of it: a value of a Disabled one is linked, and then left out of the table. aapt2 also has
// read-write flags, whose values it keeps with the flag in the table, which hydroid does not read
// (LoadOptions::featureFlags).
enum class FlagStatus : uint8_t { NoFlag, Enabled, Disabled };
struct Flag {
  FlagStatus status = FlagStatus::NoFlag;
  std::string name;  // as written, with its '!'
};

// A value that fits one Res_value, before linking.
struct ParsedItem {
  enum class Kind : uint8_t {
    Literal,       // `literal`: @null, @empty, a color, bool, integer, float, dimension, fraction
    Reference,     // @`ref`
    AttrRef,       // ?`ref`
    String,        // `text`
    StyledString,  // `text` and `spans`
    Raw,           // `text`, a style item to read against the format of its attribute
    Id,            // the value of an id resource
  };
  Kind kind = Kind::Literal;
  uint32_t formats = 0;  // of a Reference to a macro: what its contents may be read as
  Value literal;
  ResName ref;
  std::string text;
  std::vector<SpanData> spans;
  Source source;
};

// A <macro>, whose contents aapt2 link reads in place of each @macro/ that names it, as what may be
// there. It is no resource of the table.
struct ParsedMacro {
  std::string name;
  // Raw where it depends on the place: `text` is then what is written, and `string` what a string
  // makes of it. What a Reference refers to is resolved where the macro is.
  ParsedItem contents;
  std::string string;
  Source source;
};

struct ParsedStyle {
  struct Item {
    ResName attr;
    ParsedItem value;
  };
  std::optional<ResName> parent;
  std::vector<Item> items;
};

struct ParsedArray {
  struct Item {
    ParsedItem value;
    bool disabled = false;  // by its flag: linked, but left out of the array
  };
  std::vector<Item> items;
};

struct ParsedPlurals {
  // By Quantity, all six. Not a std::array, see ParsedValue.
  std::vector<std::optional<ParsedItem>> items = std::vector<std::optional<ParsedItem>>(6);
};

struct ParsedAttr {
  struct Symbol {
    std::string name;  // of an id resource
    uint32_t value = 0;
    IntFormat format = IntFormat::Dec;
    Source source;
  };
  uint32_t formats = kFormatAny;
  // An <attr> of a <declare-styleable>, which yields to another of its file, as aapt2 compile
  // has it, but not to one of another file, which aapt2 link merges (#81).
  bool weak = false;
  int32_t min = std::numeric_limits<int32_t>::min();
  int32_t max = std::numeric_limits<int32_t>::max();
  std::vector<Symbol> symbols;  // in the order of their names
};

struct ParsedStyleable {
  struct Attr {
    ResName name;
    Source source;  // of the <attr>
  };
  std::vector<Attr> attrs;
};

using ParsedValue = std::variant<ParsedItem, ParsedStyle, ParsedArray, ParsedPlurals, ParsedAttr,
                                 ParsedStyleable, FileData>;
// A load holds one for each value, nearly all of them a ParsedItem, and a variant is as large as
// the largest of its types: what would be larger than that goes on the heap (#310). The room is for
// the variant's own index.
static_assert(sizeof(ParsedValue) <= sizeof(ParsedItem) + 2 * sizeof(void*),
              "nothing in a ParsedValue is larger than a ParsedItem");

struct ParsedResource {
  ResType type = ResType::Anim;
  std::string name;
  Config config;
  std::string product;  // product="", which only the table builder looks at
  Flag flag;
  // The package written before the name, resolved, of an <attr> a <declare-styleable> defines:
  // "" or the package being loaded defines it there, and another package's is left out. And the
  // package of an id @+pkg:id/ makes, as written: one a values file makes is left out in another
  // package as well (#131), and one an XML file makes fails there, but in android (#83).
  std::string package;
  // Of an id @+id.x/ makes, "id.x" (ResName::otherType), which the table builder has no type for.
  std::string otherType;
  bool inXmlFile = false;  // an id an XML file makes, for the check of its package
  // A resource of a values file, whose name the table builder checks as AddResourcesToTable does,
  // when it adds it: the scanner checks those of the ids it makes, with words of its own, and the
  // table builder that of the id of a <public type="id"> with the symbol (#162).
  bool checkName = false;
  // An id @+id/ makes in a values file. A name it cannot have is an error that fails nothing: the
  // @+id/ is then not a reference but text, which fails only where text cannot be (#339).
  bool ofReference = false;
  // How many of the resources that follow are its own: aapt2's child_resources, each followed by
  // its own in turn, which go in only if it does (#159).
  size_t children = 0;
  ParsedValue value;
  Source source;
};

// aapt2's Visibility::Level: <java-symbol> or <symbol> make a resource private, <public> public.
enum class Visibility : uint8_t { Undefined, Private, Public };

// <public type="" name=""/>, <java-symbol>, <symbol>, or a <public name=""/> of a <public-group>,
// <staging-public-group> or <staging-public-group-final>, which leaves the visibility Undefined:
// each of a resource that must have a value, but for the last.
struct SymbolDecl {
  ResType type = ResType::Anim;
  std::string name;
  Visibility visibility = Visibility::Undefined;
  bool staged = false;            // of a <staging-public-group>
  std::optional<ResId> id;        // <public id="">, or by its place in a group
  std::optional<ResId> stagedId;  // by its place in a <staging-public-group-final>
  Source source;
  // How many resources of the folder were read before it, which places it among them, as aapt2
  // compile adds them to the table of a file in the order written (#154).
  size_t position = 0;
};

// An attribute of an XML file as aapt2's XmlReferenceLinker links it (#132): the <attr> its
// namespace names, and its value, read against that <attr>, or as anything without one.
struct ParsedXmlAttribute {
  std::string ns;  // the URI, "" for none
  std::string name;
  // pkg:attr/name of an attribute in a namespace of a package (namespacePackage), the package ""
  // for http://schemas.android.com/apk/res-auto.
  std::optional<ResName> attr;
  // A Literal for @null and @empty, a Reference or AttrRef with its package resolved as an XML
  // namespace prefix, or the text of anything else, Raw. Of all of them `text` is what is written.
  ParsedItem value;
};

// An element of an XML file, or text in one, as XmlTree::Node has it.
struct ParsedXmlNode {
  XmlTree::Kind kind = XmlTree::Kind::Element;
  int line = 0;
  uint32_t parent = 0;
  std::string ns;
  std::string name;  // of an element, or the text
  struct Namespace {
    std::string prefix;
    std::string uri;
    int line = 0;
  };
  std::vector<Namespace> namespaces;
  size_t attributes = 0;  // how many of ParsedXmlFile::attributes, after those of the nodes before
};

// What an XML file holds, or one that an <aapt:attr> in it does, which aapt2 compile makes a file
// of its own, but for the elements a feature flag takes out of it.
struct ParsedXmlFile {
  ResType type = ResType::Anim;
  Config config;
  std::string name;  // of its resource
  SourceFile source;
  // The package whose file aapt2 link takes it for, if not the one being loaded: "a" of a$b.xml. It
  // is the package of what its attributes name with none, too.
  std::string package;
  // Why aapt2 link cannot read the file, which stops it before it links any of the type, or none.
  // The file then has nothing else.
  std::optional<Diagnostic> unreadable;
  std::vector<ParsedXmlNode> nodes;  // in the order written, the root first
  std::vector<ParsedXmlAttribute> attributes;
  // The errors of the android:featureFlag="" of its elements, which aapt2 link gives in place of
  // those of its attributes.
  std::vector<Diagnostic> flagErrors;
};

// What a res/ folder holds, in the order read: the resources of a file together, which the table
// builder merges as aapt2 compile does the file before link merges the files (#88).
struct ParsedFolder {
  // A deque, as buildPackage takes each from the front, which frees it as it goes, but in MSVC.
  std::deque<ParsedResource> resources;
  std::vector<SymbolDecl> symbols;
  std::vector<ParsedMacro> macros;
  std::vector<ParsedXmlFile> xmlFiles;
  // Of more folders than one (mergeFolders), how many resources come before the values of each
  // configuration, which are together one file to compile. None of one folder.
  std::vector<size_t> mergedValues;
  // An error of each file that compiles to the .flat name of a file before it, as values/a.xml to
  // that of values-/a.xml (#122). aapt2 compiles both, and link, which only runs if compile gave
  // no error, fails on the archive that holds the name twice before anything else (#158).
  std::vector<Diagnostic> sameFlatName;
};

inline void Diagnostics::error(const Source& where, std::string message) {
  harmlessError(where, std::move(message));
  failed_ = true;
}

inline void Diagnostics::harmlessError(const Source& where, std::string message) {
  errors_.push_back({where.file, where.line, std::move(message)});
  positions_.push_back(folder_ ? Position{folder_->resources.size(), folder_->symbols.size()}
                               : Position{});
}

inline void Diagnostics::notice(const Source& where, std::string message) {
  notices_.push_back({where.file, where.line, message});
  harmlessError(where, std::move(message));
}

// aapt2's IsValidResourceEntryName: an XID_Start character or '_', then XID_Continue ones, '.' and
// '-' (#336, #338). So "é", "가" and "a٣", but not "٣", "a€" or anything past U+FFFF (core/Xid.h),
// and of ASCII letters, digits, '_', '.' and '-', not starting with a digit, '.' or '-'.
bool isValidEntryName(std::string_view name);

// The id resource that @+id/`name`, in a values file or an attribute of an XML file, or an <enum>
// or <flag> makes, or a <public type="id"> defines: weak, its value only standing for its ResId.
// It is in `config`: the default configuration but for that of a <public>, which is in that of
// its folder, as any value there is (#82), and has the `product` of that <public>, which
// ProductFilter checks as any value's (#136). The one place that says what such a resource is,
// for the values parser and the scanner (#90).
ParsedResource makeIdResource(std::string name, const Source& source, const Config& config = {},
                              std::string product = {});

// Attribute::MaskString: "reference|color", "any" for kFormatAny.
std::string formatsToString(uint32_t formats);

}  // namespace hydroid::res::detail
