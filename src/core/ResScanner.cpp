#include "core/FileOffsetBits.h"

#include "core/ResScanner.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "core/PathUtf8.h"
#include "core/ValuesParser.h"
#include "core/Whitespace.h"
#include "core/Xml.h"
#include "hydroid/res/ConfigParser.h"

#ifdef _WIN32
#include <share.h>
#else
#include <dirent.h>
#include <sys/stat.h>

#include <cerrno>
#endif

namespace hydroid::res::detail {
namespace {

namespace fs = std::filesystem;

enum class Listing { Read, CannotOpen, CannotRead };

// Calls `f` with the path of each entry of `dir`, elsewhere than Windows "." and ".." among them,
// and a function that tells whether it is a folder once links are followed, or sets why that
// cannot be told. It is told only when asked, as most entries never are.
// Elsewhere than Windows it reads the folder by opendir() and readdir(), not by a
// directory_iterator, which in libstdc++ allocates where an exception cannot leave, so that a
// failed allocation there ends the program (#262). What allocates here is hydroid's own, whose
// std::bad_alloc leaves addPackage.
template <typename F>
Listing forEachEntry(const fs::path& dir, F f) {
#ifdef _WIN32
  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  if (ec) return Listing::CannotOpen;
  // increment(ec) rather than a range-for, whose ++ throws filesystem_error out of addPackage.
  for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
    const fs::directory_entry& e = *it;
    f(e.path(), [&](std::error_code& kind) { return e.is_directory(kind); });
  }
  return ec ? Listing::CannotRead : Listing::Read;
#else
  const std::unique_ptr<DIR, int (*)(DIR*)> d(opendir(dir.c_str()), closedir);
  if (!d) return Listing::CannotOpen;
  for (;;) {
    errno = 0;
    const dirent* entry = readdir(d.get());
    static_assert(sizeof(entry->d_ino) == 8, "FileOffsetBits.h is not the first include");
    if (!entry) return errno != 0 ? Listing::CannotRead : Listing::Read;
    const unsigned char type = entry->d_type;
    fs::path path = dir / entry->d_name;
    // The kind readdir() gives, but for a link, or where the file system gives none: then the
    // kind of what the path leads to, as directory_entry::is_directory() follows links.
    const auto isDirectory = [&](std::error_code& kind) {
      kind.clear();
      if (type != DT_LNK && type != DT_UNKNOWN) return type == DT_DIR;
      struct stat st;
      if (stat(path.c_str(), &st) != 0) {
        kind.assign(errno, std::generic_category());
        return false;
      }
      return S_ISDIR(st.st_mode);
    };
    f(path, isDirectory);
  }
#endif
}

// The entries of `dir` that are not hidden and are of the kind asked, by UTF-8 name. On Windows,
// aapt2 lists names in the ANSI code page and opens each by that name read as UTF-8, so it does
// not find one whose name is not Unicode text, a lone surrogate (#111): a folder of res/ so named
// has nothing in it, and anything so named in a type folder, a folder too, is not found. (It
// does not find a name past the ANSI code page either, é.txt as e.txt, which hydroid reads, as
// aapt2 does on other systems.)
// A folder that cannot be opened or read to its end is an error (#85), and so is an entry of res/
// whose kind cannot be told, as a junction or link to a folder that denies it, so that a load
// never quietly lacks, say, values-fr/. A link to nothing is left out, as aapt2 leaves it, since
// nothing is behind it to lack. aapt2 37.0.0 on Windows leaves such a folder out without
// a word; its own message for a folder it fails to open is "failed to open directory", which
// hydroid's is, the same everywhere, as the system's may not be UTF-8 (Windows writes it in the
// ANSI code page). In a type folder, as in aapt2's FileCollection, only folders are left out:
// anything else, a link to nothing or one whose kind cannot be told too, is a file, which read()
// fails on (#86).
std::vector<std::pair<std::string, fs::path>> list(const fs::path& dir, bool directories,
                                                   Diagnostics& diag) {
  std::vector<std::pair<std::string, fs::path>> out;
  const Listing listing = forEachEntry(dir, [&](fs::path path, const auto& isDirectory) {
    std::string name = utf8(path.filename());
    if (name.empty() || name[0] == '.') return;  // file::IsHidden
    if (!isUnicode(path.filename())) {
      if (!directories) diag.error({path, 0}, "file not found");
      return;
    }
    std::error_code kind;
    const bool directory = isDirectory(kind);
    if (directories && !directory) {
      if (kind && kind != std::errc::no_such_file_or_directory) {
        diag.error({path, 0}, "failed to open directory");
      }
      return;
    }
    if (!directories && directory) return;
    out.emplace_back(std::move(name), std::move(path));
  });
  if (listing == Listing::CannotOpen) {
    diag.error({dir, 0}, "failed to open directory");
    return out;
  }
  if (listing == Listing::CannotRead) diag.error({dir, 0}, "failed to read directory");
  std::sort(out.begin(), out.end());
  return out;
}

// The bytes of `path` into `text`, or why they cannot be had: aapt2's "failed to open file" for a
// file that cannot be opened, a link to nothing among them, and for what is not a file once links
// are followed, as a pipe, which aapt2 would open and wait on until something wrote to it (#86).
// It reads by stdio, whose ferror() tells a failed read from the end of the file: through an
// ifstream, MSVC's ends a failed read as if the file ended there, and libstdc++'s throws.
const char* read(const fs::path& path, std::string* text) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) return "failed to open file";
#ifdef _WIN32
  // Shared for reading and writing, as fopen() opens it; _wfopen_s() would not share it.
  std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(_wfsopen(path.c_str(), L"rb", _SH_DENYNO),
                                                    std::fclose);
#else
  std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(std::fopen(path.c_str(), "rb"), std::fclose);
#endif
  if (!f) return "failed to open file";
  text->clear();
  char buffer[16384];
  while (const size_t n = std::fread(buffer, 1, sizeof buffer, f.get())) text->append(buffer, n);
  return std::ferror(f.get()) ? "failed to read file" : nullptr;
}

// ExtractResourcePathData: the resource name is the file name up to .9.png, else up to its last
// '.', and its extension what follows.
void splitFileName(const std::string& file, std::string* name, std::string* extension) {
  constexpr std::string_view kNinePatch = ".9.png";
  if (file.size() > kNinePatch.size() &&
      file.compare(file.size() - kNinePatch.size(), kNinePatch.size(), kNinePatch) == 0) {
    *name = file.substr(0, file.size() - kNinePatch.size());
    *extension = "9.png";
  } else if (const size_t dot = file.rfind('.'); dot != std::string::npos) {
    *name = file.substr(0, dot);
    *extension = file.substr(dot + 1);
  } else {
    *name = file;
    extension->clear();
  }
}

// How deep the elements of an XML file may be in one another, each <aapt:attr> and what it holds
// included. aapt2 37.0.0 on Windows runs out of stack and crashes, with no error, past 970, and
// past 695 <aapt:attr>s in one another with an element between, 1,392 in all. What is kept of files
// in one another is of the square of how many there are, so that they need a limit here too.
constexpr int kMaxFileDepth = 2000;

// How deep they may be in what link reads as one file (#300). It is a protobuf message, which may
// have others 100 deep: an element is two of them, and so are a text and an xmlns.
constexpr int kMaxLinkedDepth = 50;

// The elements of a tree in document order. No function that goes through a file of any depth calls
// itself for the elements in one, which would run out of stack (#300).
class Elements {
 public:
  explicit Elements(pugi::xml_node root) : root_(root), element_(root) {}

  pugi::xml_node element() const { return element_; }  // none past the last
  int depth() const { return depth_; }                 // 1 for the root

  // To the next element, or to the next that is not in this one unless `enter`.
  void next(bool enter = true) {
    if (enter) {
      if (const pugi::xml_node child = firstElement(element_.first_child())) {
        element_ = child;
        depth_++;
        return;
      }
    }
    for (; element_ != root_; element_ = element_.parent(), depth_--) {
      if (const pugi::xml_node sibling = firstElement(element_.next_sibling())) {
        element_ = sibling;
        return;
      }
    }
    element_ = pugi::xml_node();
  }

 private:
  // `node` or the first element after it in the element it is in.
  static pugi::xml_node firstElement(pugi::xml_node node) {
    while (node && node.type() != pugi::node_element) node = node.next_sibling();
    return node;
  }

  pugi::xml_node root_;
  pugi::xml_node element_;
  int depth_ = 1;
};

// What an XML file gives the table builder: the ids that @+id/ in one makes, as aapt2's
// XmlIdCollector collects them; the XML each <aapt:attr> in it holds, which aapt2's
// InlineXmlFormatParser makes a file of its own, named $l__0 for the first of the file l; and the
// elements and text of each of these files, for the table builder to link as aapt2 link's
// XmlReferenceLinker does (#132), but the attributes of tools:, which link leaves alone though
// their ids are made, and the elements a feature flag takes out before, whose ids and files are
// made too (#298).
class XmlFileCollector {
 public:
  // The file itself, or one an <aapt:attr> in it holds.
  struct Document {
    pugi::xml_node root;
    std::string name;               // of its resource
    std::vector<uint32_t> inlined;  // FileRef::inlined
  };

  XmlFileCollector(const XmlDocument& doc, const fs::path& file, const std::string& package,
                   ResType type, const LoadOptions& options, ParsedFolder& out, Diagnostics& diag)
      : doc_(doc),
        file_(file),
        package_(package),
        type_(type),
        options_(options),
        out_(out),
        diag_(diag) {}

  // The documents of the file, named `name`: itself, then those in it. None on an error.
  std::vector<Document> collect(const std::string& name) {
    for (Elements e(doc_.root()); e.element(); e.next()) {
      if (e.depth() <= kMaxFileDepth) continue;
      diag_.error(at(e.element()),
                  "elements are nested more than " + std::to_string(kMaxFileDepth) + " deep");
      return {};
    }
    // aapt2 compile goes no further in a file with an error in its ids, nor past the first inline
    // file it cannot make.
    const size_t errors = diag_.errors().size();
    collectIds();
    if (diag_.errors().size() != errors || !extract({doc_.root(), name, {}})) return {};
    std::rotate(documents_.begin(), documents_.end() - 1, documents_.end());
    return std::move(documents_);
  }

  // What link reads of `document` into `out`: its elements and text, with the attributes that name
  // the files taken out of it, and the errors of the flags of its elements, or why it cannot read
  // it.
  void collectLinked(const Document& document, ParsedXmlFile& out) const {
    if (const pugi::xml_node deep = tooDeep(document.root)) {
      out.unreadable =
          Diagnostic{file_, doc_.line(deep),
                     "failed to parse proto XML: elements, and the text and xmlns in them, are "
                     "nested more than " +
                         std::to_string(kMaxLinkedDepth) + " deep"};
      return;
    }
    addLinked(document.root, /*parent=*/0, /*isRoot=*/true,
              document.inlined.empty() ? pugi::xml_node() : document.root, out);
    // XmlReferenceLinker reads the name as NameMangler writes that of a resource of a static
    // library, package$name (#301). A '$' at the start, as the name of the XML an <aapt:attr> holds
    // has, gives no package.
    const size_t dollar = document.name.find('$');
    if (dollar == std::string::npos || dollar == 0) return;
    if (document.name.compare(0, dollar, package_) == 0) return;
    out.package = document.name.substr(0, dollar);
    for (ParsedXmlAttribute& attribute : out.attributes) {
      if (attribute.attr && attribute.attr->package.empty()) attribute.attr->package = out.package;
      ResName& ref = attribute.value.ref;
      if (ref.package.empty()) ref.package = out.package;
    }
  }

 private:
  // An <aapt:attr>, and the attribute it stands for in the element it is in.
  struct Inline {
    pugi::xml_node element;
    ParsedXmlAttribute attribute;  // but for its value
  };

  // An attribute as aapt2 reads it. The views are of the tree.
  struct Attribute {
    std::string ns;         // the URI
    std::string_view name;  // with no prefix
    std::string_view value;
  };

  // The attributes of `element`, but for its xmlns, in the order aapt2 keeps them in, and so gives
  // their errors in: by namespace, then by name (#299).
  static std::vector<Attribute> attributesOf(pugi::xml_node element) {
    std::vector<Attribute> out;
    for (pugi::xml_attribute a : element.attributes()) {
      if (isNamespaceDeclaration(a)) continue;
      out.push_back({attributeNamespace(element, a), localName(a.name()), a.value()});
    }
    std::sort(out.begin(), out.end(), [](const Attribute& a, const Attribute& b) {
      return std::tie(a.ns, a.name) < std::tie(b.ns, b.name);
    });
    return out;
  }

  static bool isInline(pugi::xml_node element) {
    return localName(element.name()) == "attr" && elementNamespace(element) == kAaptNamespace;
  }

  Source at(pugi::xml_node node) const { return {file_, doc_.line(node)}; }

  void collectIds() {
    for (Elements e(doc_.root()); e.element(); e.next()) {
      for (const Attribute& a : attributesOf(e.element())) {
        const std::optional<ParsedReference> ref = parseReference(a.value);
        if (ref && ref->create) collectId(ref->name, at(e.element()));
      }
    }
  }

  // The first element of the document `root` that is past kMaxLinkedDepth, or that has text or an
  // xmlns that is, or none.
  static pugi::xml_node tooDeep(pugi::xml_node root) {
    for (Elements e(root); e.element();) {
      const pugi::xml_node element = e.element();
      const bool other = isInline(element);
      if (!other && e.depth() > kMaxLinkedDepth) return element;
      if (!other && e.depth() == kMaxLinkedDepth) {
        for (pugi::xml_node child : element.children()) {
          if (child.type() != pugi::node_element) return element;
        }
        for (pugi::xml_attribute a : element.attributes()) {
          if (isNamespaceDeclaration(a)) return element;
        }
      }
      e.next(/*enter=*/!other);
    }
    return {};
  }

  void collectId(const ResName& name, const Source& source) {
    if (!isValidEntryName(name.entry)) {
      // The id as written, with no package where it is this one, as the table builder's errors
      // give it (#172).
      const bool own = name.package.empty() || name.package == package_;
      diag_.error(source, "id '" + (own ? "" : name.package + ":") + name.typeName() + "/" +
                              name.entry + "' has an invalid entry name");
      return;
    }
    // The package as written, which the table builder checks (#83): aapt2 does not read it as an
    // XML namespace prefix here, though link reads the reference so.
    if (!seen_.insert(name.package + ":" + name.typeName() + "/" + name.entry).second) return;
    out_.resources.push_back(makeIdResource(name.entry, source));
    out_.resources.back().package = name.package;
    out_.resources.back().otherType = name.otherType;
    out_.resources.back().inXmlFile = true;
  }

  // Each <aapt:attr> of the document `root`, but for those in another, which are of the file it
  // holds. False if any does not say what it stands for.
  bool findInlines(pugi::xml_node root, pugi::xml_node inlineRoot, std::vector<Inline>& out) {
    bool ok = true;
    for (Elements e(root); e.element();) {
      const bool found = isInline(e.element());
      if (found) ok &= addInline(e.element(), inlineRoot, out);
      e.next(/*enter=*/!found);
    }
    return ok;
  }

  bool addInline(pugi::xml_node element, pugi::xml_node inlineRoot, std::vector<Inline>& out) {
    const pugi::xml_attribute name = element.attribute("name");
    if (!name) {
      diag_.error(at(element), "missing 'name' attribute");
      return false;
    }
    Inline found{element, {}};
    ResName attr = parseAttributeName(name.value());
    found.attribute.name = attr.entry;
    // With no package the attribute has no namespace, as one written with no prefix.
    if (!attr.package.empty()) {
      std::optional<NamespacePackage> package = prefixPackage(element, attr.package, inlineRoot);
      if (!package) {
        diag_.error(at(element), "invalid namespace prefix '" + attr.package + "'");
        return false;
      }
      package->isPrivate |= attr.privateReference;
      found.attribute.ns = packageNamespace(*package);
      attr.package = std::move(package->package);
      attr.privateReference = package->isPrivate;
      found.attribute.attr = std::move(attr);
    }
    out.push_back(std::move(found));
    return true;
  }

  // A document whose <aapt:attr>s are being taken out, and the first of them that is not yet.
  struct Extraction {
    Document document;
    std::vector<Inline> inlines;
    uint32_t next = 0;
  };

  // Puts `file` in documents_ after those its <aapt:attr>s hold, each after those in it, and the
  // attribute each stands for in added_.
  bool extract(Document file) {
    std::vector<Extraction> open;  // each of an <aapt:attr> of the one before
    const auto start = [&](Document document) {
      Extraction& e = open.emplace_back();
      e.document = std::move(document);
      const pugi::xml_node root = e.document.root;
      return findInlines(root, e.document.inlined.empty() ? pugi::xml_node() : root, e.inlines);
    };
    if (!start(std::move(file))) return false;
    while (!open.empty()) {
      const Document& document = open.back().document;
      std::vector<Inline>& inlines = open.back().inlines;
      if (open.back().next == inlines.size()) {
        documents_.push_back(std::move(open.back().document));
        open.pop_back();
        continue;
      }
      const uint32_t i = open.back().next++;
      const pugi::xml_node element = inlines[i].element;
      Document held;
      held.name = "$" + document.name + "__" + std::to_string(i);
      held.inlined = document.inlined;
      held.inlined.push_back(i);
      for (pugi::xml_node child : element.children()) {
        if (child.type() != pugi::node_element) {
          if (trim(child.value()).empty()) continue;
          diag_.error(at(child), "can't extract text into its own resource");
          return false;
        }
        if (held.root) {
          diag_.error(at(child), "inline XML resources must have a single root");
          return false;
        }
        held.root = child;
      }
      // aapt2 has no words for this one, and crashes on it.
      if (!held.root) {
        diag_.error(at(element), "inline XML resource has no root");
        return false;
      }
      if (element == document.root) {
        diag_.error(at(element), "no suitable parent for inheriting attribute");
        return false;
      }
      ParsedXmlAttribute attribute = std::move(inlines[i].attribute);
      attribute.value.kind = ParsedItem::Kind::Reference;
      attribute.value.ref = {"", type_, held.name};
      attribute.value.text = "@" + attribute.value.ref.typeName() + "/" + held.name;
      attribute.value.source = at(element.parent());
      added_.emplace_back(element.parent(), std::move(attribute));
      // aapt2 goes on past an error in an <aapt:attr> in this one, which leaves it where it is, for
      // link and the app to come upon; it is an error here.
      if (!start(std::move(held))) return false;
    }
    return true;
  }

  // aapt2's FeatureFlagsFilter: whether the android:featureFlag of `element`, "name" or "!name",
  // takes it out of its file, with all in it, before link looks at any attribute of the file
  // (#298). A flag the options do not have, "" too, is an error.
  bool disabled(pugi::xml_node element, std::vector<Diagnostic>& errors) const {
    const std::optional<std::string> text = featureFlag(element);
    if (!text) return false;
    std::string flag(trim(*text));
    const bool negated = !flag.empty() && flag[0] == '!';
    if (negated) flag.erase(0, 1);
    const auto value = options_.featureFlags.find(flag);
    if (value != options_.featureFlags.end()) return value->second == negated;
    errors.push_back({file_, doc_.line(element),
                      "element '" + std::string(localName(element.name())) + "' has flag '" + flag +
                          "' not found in flags from --feature_flags parameter"});
    return false;
  }

  // The android:featureFlag of `element`: the one written, or else the one an <aapt:attr> stands
  // for, which names its file, and so no flag.
  std::optional<std::string> featureFlag(pugi::xml_node element) const {
    for (pugi::xml_attribute a : element.attributes()) {
      if (isFeatureFlag(attributeNamespace(element, a), localName(a.name()))) return a.value();
    }
    for (const auto& [parent, attribute] : added_) {
      if (parent == element && isFeatureFlag(attribute)) {
        return attribute.value.text;
      }
    }
    return std::nullopt;
  }

  static bool isFeatureFlag(std::string_view ns, std::string_view name) {
    return ns == kAndroidNamespace && name == "featureFlag";
  }

  static bool isFeatureFlag(const ParsedXmlAttribute& added) {
    return added.attr && added.attr->package == "android" && !added.attr->privateReference &&
           added.attr->entry == "featureFlag";
  }

  // `element`, whose own flag aapt2 has looked at, or not at all if it is the root of its file, and
  // what is in it, which is no deeper than kMaxLinkedDepth. aapt2 takes the android:featureFlag off
  // an element once it has looked at it, so that only that of a root is linked.
  void addLinked(pugi::xml_node element, uint32_t parent, bool isRoot, pugi::xml_node inlineRoot,
                 ParsedXmlFile& out) const {
    const auto index = static_cast<uint32_t>(out.nodes.size());
    const size_t attributesBefore = out.attributes.size();
    ParsedXmlNode node;
    node.line = doc_.line(element);
    node.parent = parent;
    node.ns = elementNamespace(element);
    node.name = localName(element.name());
    // The root of what an <aapt:attr> holds has the xmlns of the file's root, not its own.
    const pugi::xml_node declares = isRoot ? doc_.root() : element;
    for (pugi::xml_attribute a : declares.attributes()) {
      if (!isNamespaceDeclaration(a) || a.value() == kToolsNamespace) continue;
      node.namespaces.push_back(
          {std::string(declaredPrefix(a)), std::string(a.value()), doc_.line(declares)});
    }
    for (const Attribute& a : attributesOf(element)) {
      if (a.ns == kToolsNamespace || (!isRoot && isFeatureFlag(a.ns, a.name))) continue;
      ParsedXmlAttribute attribute;
      attribute.ns = a.ns;
      attribute.name = a.name;
      if (std::optional<NamespacePackage> package = namespacePackage(a.ns)) {
        attribute.attr = ResName{std::move(package->package), ResType::Attr, std::string(a.name)};
        attribute.attr->privateReference = package->isPrivate;
      }
      // ResourceUtils::TryParseItemForAttribute reads @null, @empty and references first, as
      // any attribute takes them.
      ParsedItem& value = attribute.value;
      value.source = at(element);
      value.text = a.value;
      const std::string_view text = trim(a.value);
      if (text == "@null" || text == "@empty") {
        value.literal = text == "@null" ? Value::null() : Value::empty();
      } else if (const std::optional<ParsedReference> ref = parseReference(a.value)) {
        value.kind = ref->attr ? ParsedItem::Kind::AttrRef : ParsedItem::Kind::Reference;
        value.ref = ref->name;
        resolvePackage(element, value.ref, inlineRoot);
      } else {
        value.kind = ParsedItem::Kind::Raw;
      }
      out.attributes.push_back(std::move(attribute));
    }
    // Those of its <aapt:attr>s aapt2 adds after them, in the order written.
    for (const auto& [holder, attribute] : added_) {
      if (holder == element && (isRoot || !isFeatureFlag(attribute))) {
        out.attributes.push_back(attribute);
      }
    }
    node.attributes = out.attributes.size() - attributesBefore;
    out.nodes.push_back(std::move(node));
    // aapt2 looks at the flags of all the children before it goes into any, so the errors of theirs
    // come before those of what is in them.
    std::vector<pugi::xml_node> kept;
    for (pugi::xml_node child : element.children()) {
      if (child.type() != pugi::node_element ||
          (!isInline(child) && !disabled(child, out.flagErrors))) {
        kept.push_back(child);
      }
    }
    for (size_t i = 0; i < kept.size(); i++) {
      const pugi::xml_node child = kept[i];
      if (child.type() == pugi::node_element) {
        addLinked(child, index, /*isRoot=*/false, inlineRoot, out);
        continue;
      }
      // The pieces of one text, which end at a comment, and at an element, taken out or not.
      std::string text = child.value();
      while (i + 1 < kept.size() && kept[i + 1] == kept[i].next_sibling() &&
             kept[i + 1].type() != pugi::node_element && !doc_.isAfterComment(kept[i + 1])) {
        text += kept[++i].value();
      }
      addText(text, doc_.line(child), index, out);
    }
  }

  // Text as XmlFlattener writes it: none if it is whitespace alone, and with one space for all that
  // is before or after it.
  static void addText(std::string_view text, int line, uint32_t parent, ParsedXmlFile& out) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty()) return;
    ParsedXmlNode node;
    node.kind = XmlTree::Kind::Text;
    node.line = line;
    node.parent = parent;
    if (isSpace(static_cast<unsigned char>(text.front()))) node.name += ' ';
    node.name += trimmed;
    if (isSpace(static_cast<unsigned char>(text.back()))) node.name += ' ';
    out.nodes.push_back(std::move(node));
  }

  const XmlDocument& doc_;
  const SourceFile file_;
  const std::string& package_;
  ResType type_;
  const LoadOptions& options_;
  ParsedFolder& out_;
  Diagnostics& diag_;
  std::set<std::string> seen_;
  std::vector<Document> documents_;
  // The attribute that takes the place of each <aapt:attr>, and the element that gets it.
  std::vector<std::pair<pugi::xml_node, ParsedXmlAttribute>> added_;
};

}  // namespace

const char* readFile(const fs::path& path, std::string* text) { return read(path, text); }

void scanResFolder(const fs::path& res, const std::string& package, const LoadOptions& options,
                   ParsedFolder& out, Diagnostics& diag) {
  std::error_code ec;
  if (!fs::is_directory(res, ec)) {
    diag.error({res, 0}, "not a folder");
    return;
  }
  // The files in the order of their folder/name as bytes, the order in which the golden files have
  // aapt2 link merge the .flat files (#80): res/values-land/a.xml ('-' is 0x2D) before
  // res/values/a.xml ('/' is 0x2F), not each folder's files after the folder before it. Link keeps
  // the first of two values that agree, so the order shows. aapt2 has no one order of its own:
  // compile --dir keeps the files by their native path, where Windows's '\' (0x5C) puts
  // values-v21/ before values-v2/, and link merges the zip compile writes in an order that
  // changes with the names in it.
  struct File {
    std::string path;  // folder/name, by which the files are read
    std::string dirName;
    std::string fileName;
    fs::path file;
  };
  std::vector<File> files;
  for (const auto& [dirName, dir] : list(res, /*directories=*/true, diag)) {
    for (auto& [fileName, file] : list(dir, /*directories=*/false, diag)) {
      files.push_back({dirName + "/" + fileName, dirName, std::move(fileName), std::move(file)});
    }
  }
  std::sort(files.begin(), files.end(),
            [](const File& a, const File& b) { return a.path < b.path; });
  std::map<std::string, std::string> flats;  // compiled name -> folder/name
  for (const auto& [path, dirName, fileName, file] : files) {
    const std::optional<ResDir> resDir = parseResDir(dirName);
    const bool values = resDir && resDir->type == "values";
    const std::optional<ResType> type = resDir ? parseResType(resDir->type) : std::nullopt;
    if (!resDir) {
      // aapt2 names the qualifiers, what follows the first '-'.
      diag.error({file, 0}, "invalid configuration '" + dirName.substr(dirName.find('-') + 1) +
                                "' in folder name '" + dirName + "'");
      continue;
    }
    std::string name;
    std::string extension;
    splitFileName(fileName, &name, &extension);
    if (!values && !type) {
      diag.error({file, 0}, "invalid file path: no resource type '" + resDir->type + "'");
      continue;
    }
    if (values && extension != "xml") {
      diag.error({file, 0}, "invalid file path: not an .xml file in " + dirName);
      continue;
    }
    // aapt2 compiles everything in xml/ as XML, and .xml files elsewhere but in raw/.
    const bool xml =
        !values && *type != ResType::Raw && (*type == ResType::Xml || extension == "xml");
    const bool png =
        !values && *type != ResType::Raw && (extension == "png" || extension == "9.png");
    // aapt2 reserves '.' in the name of a file it compiles, as values, XML or PNG, though not of
    // one it copies as it is, as raw/a.b.txt or drawable/a.b.jpg (#121).
    if ((values || xml || png) && name.find('.') != std::string::npos) {
      diag.error({file, 0}, "file name cannot contain '.' other than for specifying the extension");
      continue;
    }
    // The name aapt2 compile gives the file: the folder's name, less a '-' nothing follows, '_'
    // and the file's name, with .arsc for the .xml of a values file, then .flat. aapt2 link
    // fails on two files of one name, "Duplicate entries in archive", as values-/a.xml and
    // values/a.xml (#122), but compile reads and compiles both, so the second is read too, and
    // its errors are compile's (#158).
    const size_t dash = dirName.find('-');
    std::string flat =
        dash != std::string::npos && dash + 1 == dirName.size() ? dirName.substr(0, dash) : dirName;
    flat += "_" + (values ? name + ".arsc" : fileName) + ".flat";
    if (const auto [it, added] = flats.emplace(flat, path); !added) {
      out.sameFlatName.push_back(
          {file, 0,
           "Duplicate entries in archive: compiles to " + flat + ", as " + it->second + " does"});
    }
    std::string text;
    if (const char* why = read(file, &text)) {
      diag.error({file, 0}, why);
      continue;
    }
    if (values) {
      parseValues(text, file, resDir->config, options, out, diag);
      continue;
    }

    // The path aapt2 link gives it: the name, then what follows the file name's first '.'.
    std::string folder = "res/" + std::string(toString(*type));
    if (resDir->config != Config{}) folder += "-" + toString(resDir->config);
    const size_t dot = fileName.find('.');
    const std::string end = dot != std::string::npos ? fileName.substr(dot) : std::string();
    FileData ref;
    ref.path = folder + "/" + name + end;
    // Where it is in res/, as its folder and name were read: the same however res/ was named.
    ref.source = path;
    const auto add = [&, type = *type, &source = file, &config = resDir->config](
                         const std::string& resourceName, FileData value) {
      ParsedResource resource;
      resource.type = type;
      resource.name = resourceName;
      resource.config = config;
      resource.value = std::move(value);
      resource.source = {source, 0};
      out.resources.push_back(std::move(resource));
    };
    if (xml) {
      ref.type = FileType::Xml;
      XmlDocument doc;
      std::string why;
      int line = 0;
      if (!doc.load(text, XmlExtent::Document, &why, &line)) {
        diag.error({file, line}, "xml parser error: " + why);
        continue;
      }
      XmlFileCollector collector(doc, file, package, *type, options, out, diag);
      for (const XmlFileCollector::Document& document : collector.collect(name)) {
        FileData part = ref;
        part.path = folder + "/" + document.name + end;
        part.inlined = document.inlined;
        ParsedXmlFile linked;
        linked.type = *type;
        linked.config = resDir->config;
        linked.name = document.name;
        linked.source = file;
        collector.collectLinked(document, linked);
        out.xmlFiles.push_back(std::move(linked));
        add(document.name, std::move(part));
      }
      continue;
    }
    if (png) ref.type = FileType::Png;
    add(name, std::move(ref));
  }
}

}  // namespace hydroid::res::detail
