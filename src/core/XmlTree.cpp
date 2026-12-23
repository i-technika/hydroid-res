#include "hydroid/res/XmlTree.h"

#include <optional>
#include <string>

namespace hydroid::res {

std::string_view XmlNode::ns() const { return isElement() ? string(node().ns) : ""; }

std::string_view XmlNode::name() const { return isElement() ? string(node().name) : ""; }

std::string_view XmlNode::text() const { return isText() ? string(node().name) : ""; }

size_t XmlNode::attributeCount() const {
  const size_t next = index_ + 1;
  const size_t end =
      next < tree_->nodes.size() ? tree_->nodes[next].firstAttribute : tree_->attributes.size();
  return end - node().firstAttribute;
}

XmlAttribute XmlNode::attribute(size_t index) const {
  const XmlTree::Attribute& a = tree_->attributes[node().firstAttribute + index];
  XmlAttribute out;
  out.ns = string(a.ns);
  out.name = string(a.name);
  out.attr = a.attr;
  out.value = a.value;
  if (a.value.kind() == ValueKind::String) out.text = string(a.value.index());
  return out;
}

size_t XmlNode::namespaceCount() const {
  const size_t next = index_ + 1;
  const size_t end =
      next < tree_->nodes.size() ? tree_->nodes[next].firstNamespace : tree_->namespaces.size();
  return end - node().firstNamespace;
}

XmlNamespace XmlNode::namespaceAt(size_t index) const {
  const XmlTree::Namespace& n = tree_->namespaces[node().firstNamespace + index];
  return {string(n.prefix), string(n.uri), n.line};
}

XmlNode XmlNode::parent() const { return index_ == 0 ? XmlNode() : at(node().parent); }

XmlNode XmlNode::firstChild() const { return node().end > index_ + 1 ? at(index_ + 1) : XmlNode(); }

XmlNode XmlNode::nextSibling() const {
  if (index_ == 0) return {};
  const uint32_t end = node().end;
  return end < tree_->nodes[node().parent].end ? at(end) : XmlNode();
}

XmlNode XmlNode::firstElement() const {
  const XmlNode child = firstChild();
  return !child || child.isElement() ? child : child.nextElement();
}

XmlNode XmlNode::nextElement() const {
  XmlNode sibling = nextSibling();
  while (sibling && !sibling.isElement()) sibling = sibling.nextSibling();
  return sibling;
}

XmlNode XmlNode::next(const XmlNode& root) const {
  return index_ + 1 < root.node().end ? at(index_ + 1) : XmlNode();
}

XmlNode xmlRoot(const Package& package, const Value& value) {
  if (value.kind() != ValueKind::File) return {};
  const FileRef& file = package.files[value.index()];
  if (file.type != FileType::Xml || file.xmlTree >= package.xmlTrees.size()) return {};
  return XmlNode(package, package.xmlTrees[file.xmlTree]);
}

XmlNode xmlRoot(const Resources& resources, ResId id, uint32_t* generation) {
  const std::optional<ResolvedValue> value = resources.getValue(id, /*density=*/0, generation);
  return value ? xmlRoot(*value->package, value->value) : XmlNode();
}

AttributeSet attributeSet(const XmlNode& element, ResId source) {
  AttributeSet out;
  out.source = source;
  const size_t count = element.attributeCount();
  out.attributes.reserve(count);
  for (size_t i = 0; i < count; i++) {
    const XmlAttribute a = element.attribute(i);
    if (a.attr != 0) {
      out.attributes.push_back({a.attr, a.value, std::string(a.text)});
    } else if (a.ns.empty() && a.name == "style") {
      out.style = a.value;
    }
  }
  return out;
}

}  // namespace hydroid::res
