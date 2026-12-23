#include "core/Xml.h"

#include <expat.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <utility>
#include <vector>

namespace hydroid::res::detail {
namespace {

constexpr std::string_view kXmlNamespace = "http://www.w3.org/XML/1998/namespace";
constexpr std::string_view kAuto = "http://schemas.android.com/apk/res-auto";
constexpr std::string_view kPublic = "http://schemas.android.com/apk/res/";
constexpr std::string_view kPrivate = "http://schemas.android.com/apk/prv/res/";

// The URI that xmlns:`prefix` (xmlns="" for an empty one) declares on `node` or an ancestor.
std::optional<std::string> namespaceOf(pugi::xml_node node, std::string_view prefix) {
  if (prefix == "xml") return std::string(kXmlNamespace);
  const std::string attr = prefix.empty() ? "xmlns" : "xmlns:" + std::string(prefix);
  for (; node; node = node.parent()) {
    if (pugi::xml_attribute a = node.attribute(attr.c_str())) return std::string(a.value());
  }
  return std::nullopt;
}

// The separator aapt2's kXmlNamespaceSep gives expat, which fails on a namespace URI that has it.
constexpr XML_Char kNamespaceSeparator = 1;

// "p:name" of the "uri<sep>name<sep>p" expat gives for a name with a prefix, and "name" of
// "uri<sep>name" (a default namespace) or "name" (none).
std::string qualifiedName(const XML_Char* expanded) {
  const std::string_view name = expanded;
  const size_t uriEnd = name.find(kNamespaceSeparator);
  if (uriEnd == std::string_view::npos) return std::string(name);
  const size_t localEnd = name.find(kNamespaceSeparator, uriEnd + 1);
  const std::string_view local = name.substr(uriEnd + 1, localEnd - (uriEnd + 1));
  if (localEnd == std::string_view::npos) return std::string(local);
  return std::string(name.substr(localEnd + 1)) + ":" + std::string(local);
}

// pugixml says it has no memory for a node, an attribute or a string by giving an empty one or
// false, not by throwing (#263): these throw std::bad_alloc then, rather than build a tree with a
// piece left out, which a load would take as the whole file.
pugi::xml_node appendChild(pugi::xml_node parent, pugi::xml_node_type type) {
  pugi::xml_node node = parent.append_child(type);
  if (!node) throw std::bad_alloc();
  return node;
}

void setName(pugi::xml_node node, const char* name) {
  if (!node.set_name(name)) throw std::bad_alloc();
}

void setValue(pugi::xml_node node, const char* value, size_t size) {
  if (!node.set_value(value, size)) throw std::bad_alloc();
}

// Named after it is added, as append_attribute(name) gives an attribute with no name when there is
// no memory for the name, and says nothing; an empty name needs none.
void appendAttribute(pugi::xml_node element, const char* name, const char* value) {
  pugi::xml_attribute attr = element.append_attribute("");
  if (!attr || !attr.set_name(name) || !attr.set_value(value)) throw std::bad_alloc();
}

// The tree of what expat reads, as aapt2 gets it: the entities a DTD declares expanded, an
// undeclared one skipped past an external DTD, and the attributes an ATTLIST defaults added after
// those written. Elements keep their prefixed names and xmlns attributes. Text is a node for each
// piece expat reports, with the line expat gives it, as XmlPullParser makes a text event of each:
// a value joins them, and each piece of plain text between resources is an error of its own.
struct TreeBuilder {
  XML_Parser parser;
  XmlExtent extent;
  std::unordered_map<const void*, int>* lines;
  std::unordered_set<const void*>* afterComment;
  // The element being read, or the document before and after the root.
  pugi::xml_node node;
  // xmlns attributes for the next element, which expat reports before it.
  std::vector<std::pair<std::string, std::string>> namespaces{};
  bool inCdata = false;
  // Whether a comment is the last thing read.
  bool comment = false;
  // What a handler threw, which load() throws again once XML_Parse is back (#256).
  std::exception_ptr error{};

  void add(pugi::xml_node added) {
    (*lines)[added.internal_object()] = static_cast<int>(XML_GetCurrentLineNumber(parser));
  }
};

// Runs `f` on the TreeBuilder of a handler. No exception leaves a handler, as it would have to
// unwind through expat, which is C and says nothing of C++ exceptions: an expat built without
// unwind tables, as a system one may be, would end the program there. The expat of CI's GCC builds
// has them, and let them through before as well (#256). What `f` throws, as std::bad_alloc, is
// kept, and the parser stopped; a handler that expat still calls after that does nothing.
template <typename F>
void handle(void* data, F&& f) {
  TreeBuilder& b = *static_cast<TreeBuilder*>(data);
  if (b.error) return;
  try {
    f(b);
  } catch (...) {
    b.error = std::current_exception();
    XML_StopParser(b.parser, XML_FALSE);
  }
}

void XMLCALL startNamespace(void* data, const XML_Char* prefix, const XML_Char* uri) {
  handle(data, [&](TreeBuilder& b) {
    b.namespaces.emplace_back(prefix ? "xmlns:" + std::string(prefix) : "xmlns", uri ? uri : "");
  });
}

void XMLCALL startElement(void* data, const XML_Char* name, const XML_Char** attrs) {
  handle(data, [&](TreeBuilder& b) {
    pugi::xml_node element = appendChild(b.node, pugi::node_element);
    setName(element, qualifiedName(name).c_str());
    for (const auto& [attr, uri] : b.namespaces)
      appendAttribute(element, attr.c_str(), uri.c_str());
    b.namespaces.clear();
    b.comment = false;
    for (; *attrs; attrs += 2) {
      appendAttribute(element, qualifiedName(attrs[0]).c_str(), attrs[1]);
    }
    b.add(element);
    b.node = element;
  });
}

void XMLCALL endElement(void* data, const XML_Char*) {
  handle(data, [&](TreeBuilder& b) {
    b.node = b.node.parent();
    b.comment = false;
    // XmlExtent::RootElement: past the root's end tag, expat reads no more.
    if (b.extent == XmlExtent::RootElement && b.node.type() == pugi::node_document) {
      XML_StopParser(b.parser, XML_FALSE);
    }
  });
}

void XMLCALL characters(void* data, const XML_Char* s, int length) {
  handle(data, [&](TreeBuilder& b) {
    pugi::xml_node text = appendChild(b.node, b.inCdata ? pugi::node_cdata : pugi::node_pcdata);
    setValue(text, s, static_cast<size_t>(length));
    b.add(text);
    if (b.comment) b.afterComment->insert(text.internal_object());
    b.comment = false;
  });
}

void XMLCALL comment(void* data, const XML_Char*) {
  handle(data, [](TreeBuilder& b) { b.comment = true; });
}

void XMLCALL startCdata(void* data) {
  handle(data, [](TreeBuilder& b) { b.inCdata = true; });
}

void XMLCALL endCdata(void* data) {
  handle(data, [](TreeBuilder& b) { b.inCdata = false; });
}

}  // namespace

bool XmlDocument::load(std::string_view text, XmlExtent extent, std::string* error,
                       int* errorLine) {
  doc_.reset();
  lines_.clear();
  unclosed_.clear();
  afterComment_.clear();
  const std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> parser(
      XML_ParserCreateNS(nullptr, kNamespaceSeparator), XML_ParserFree);
  if (!parser) {
    *error = "out of memory";
    *errorLine = 0;
    return false;
  }
  TreeBuilder builder{parser.get(), extent, &lines_, &afterComment_, doc_};
  XML_SetUserData(parser.get(), &builder);
  XML_SetReturnNSTriplet(parser.get(), XML_TRUE);
  XML_SetStartNamespaceDeclHandler(parser.get(), startNamespace);
  XML_SetElementHandler(parser.get(), startElement, endElement);
  XML_SetCharacterDataHandler(parser.get(), characters);
  XML_SetCommentHandler(parser.get(), comment);
  XML_SetCdataSectionHandler(parser.get(), startCdata, endCdata);
  // XML_Parse takes an int length, so a text past INT_MAX goes in parts.
  for (std::string_view rest = text;;) {
    const size_t size = std::min<size_t>(rest.size(), INT_MAX);
    const bool last = size == rest.size();
    const XML_Status status = XML_Parse(parser.get(), rest.data(), static_cast<int>(size), last);
    if (builder.error) std::rethrow_exception(builder.error);
    if (status != XML_STATUS_OK) {
      // XML_StopParser at the root's end tag.
      if (XML_GetErrorCode(parser.get()) == XML_ERROR_ABORTED) return true;
      *error = XML_ErrorString(XML_GetErrorCode(parser.get()));
      *errorLine = static_cast<int>(XML_GetCurrentLineNumber(parser.get()));
      for (pugi::xml_node n = builder.node; n.type() == pugi::node_element; n = n.parent()) {
        unclosed_.insert(n.internal_object());
      }
      return false;
    }
    if (last) return true;
    rest.remove_prefix(size);
  }
}

int XmlDocument::line(pugi::xml_node node) const {
  const auto it = lines_.find(node.internal_object());
  return it == lines_.end() ? 0 : it->second;
}

bool XmlDocument::isAfterComment(pugi::xml_node text) const {
  return afterComment_.count(text.internal_object()) != 0;
}

bool XmlDocument::isUnclosed(pugi::xml_node element) const {
  return unclosed_.count(element.internal_object()) != 0;
}

std::string_view localName(const char* name) {
  const char* colon = std::strchr(name, ':');
  return colon ? std::string_view(colon + 1) : std::string_view(name);
}

std::string elementNamespace(pugi::xml_node element) {
  const std::string_view name = element.name();
  const size_t colon = name.find(':');
  return namespaceOf(element, colon == std::string_view::npos ? "" : name.substr(0, colon))
      .value_or("");
}

std::string attributeNamespace(pugi::xml_node element, pugi::xml_attribute attr) {
  const std::string_view name = attr.name();
  const size_t colon = name.find(':');
  if (colon == std::string_view::npos) return {};
  return namespaceOf(element, name.substr(0, colon)).value_or("");
}

NamespaceScope::NamespaceScope(pugi::xml_node element) {
  std::vector<pugi::xml_node> ancestors;
  for (; element; element = element.parent()) ancestors.push_back(element);
  for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) enter(*it);
}

void NamespaceScope::enter(pugi::xml_node child) {
  for (pugi::xml_attribute a : child.attributes()) {
    if (isNamespaceDeclaration(a)) uris_[declaredPrefix(a)].push_back(a.value());
  }
}

void NamespaceScope::leave(pugi::xml_node child) {
  for (pugi::xml_attribute a : child.attributes()) {
    if (isNamespaceDeclaration(a)) uris_[declaredPrefix(a)].pop_back();
  }
}

std::string_view NamespaceScope::ofElement(pugi::xml_node element) const {
  const std::string_view name = element.name();
  const size_t colon = name.find(':');
  return of(colon == std::string_view::npos ? std::string_view() : name.substr(0, colon));
}

std::string_view NamespaceScope::ofAttribute(pugi::xml_attribute attr) const {
  const std::string_view name = attr.name();
  const size_t colon = name.find(':');
  return colon == std::string_view::npos ? std::string_view() : of(name.substr(0, colon));
}

std::string_view NamespaceScope::of(std::string_view prefix) const {
  if (prefix == "xml") return kXmlNamespace;
  const auto it = uris_.find(prefix);
  return it == uris_.end() || it->second.empty() ? std::string_view() : it->second.back();
}

bool isNamespaceDeclaration(pugi::xml_attribute attr) {
  const std::string_view name = attr.name();
  return name == "xmlns" || name.rfind("xmlns:", 0) == 0;
}

std::string_view declaredPrefix(pugi::xml_attribute declaration) {
  const std::string_view name = declaration.name();
  const size_t colon = name.find(':');
  return colon == std::string_view::npos ? std::string_view() : name.substr(colon + 1);
}

std::string packageNamespace(const NamespacePackage& package) {
  if (package.package.empty()) return std::string(kAuto);
  return std::string(package.isPrivate ? kPrivate : kPublic) + package.package;
}

std::optional<NamespacePackage> namespacePackage(std::string_view uri) {
  if (uri == kAuto) return NamespacePackage{};
  for (std::string_view prefix : {kPublic, kPrivate}) {
    if (uri.size() > prefix.size() && uri.compare(0, prefix.size(), prefix) == 0) {
      return NamespacePackage{std::string(uri.substr(prefix.size())), prefix == kPrivate};
    }
  }
  return std::nullopt;
}

std::optional<NamespacePackage> prefixPackage(pugi::xml_node node, std::string_view prefix,
                                              pugi::xml_node inlineRoot) {
  // aapt2 keeps only the xmlns that name a package (PackageAwareVisitor, XmlPullParser), so one
  // of another namespace, as xmlns:p="urn:x", does not hide a package p further out (#140).
  const std::string attr = "xmlns:" + std::string(prefix);
  for (; node; node = node.parent()) {
    const bool last = inlineRoot && node == inlineRoot;
    if (last) {
      node = node.root().find_child(
          [](const pugi::xml_node& child) { return child.type() == pugi::node_element; });
    }
    if (pugi::xml_attribute a = node.attribute(attr.c_str())) {
      if (std::optional<NamespacePackage> package = namespacePackage(a.value())) return package;
    }
    if (last) break;
  }
  return std::nullopt;
}

void resolvePackage(pugi::xml_node node, ResName& name, pugi::xml_node inlineRoot) {
  if (name.package.empty()) return;
  if (std::optional<NamespacePackage> package = prefixPackage(node, name.package, inlineRoot)) {
    name.package = std::move(package->package);
    name.privateReference |= package->isPrivate;
  }
}

}  // namespace hydroid::res::detail
