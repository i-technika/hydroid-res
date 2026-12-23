#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string_view>

#include "hydroid/res/Export.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/Theme.h"
#include "hydroid/res/Value.h"

// The XML files of a table, layouts, drawables, menus and all, as Android's Resources.getLayout and
// getXml give them: the tree aapt2 makes of each (XmlTree), which is not the file as written.
//   - An attribute of a namespace of a package has the id of its <attr>, and every attribute has a
//     value already: "16dp" is a Dimension, "@color/a" a Reference, "center|top" of android:gravity
//     an Int. One of no such namespace is read as any literal, but for an enum or a flag. What
//     reads as none is a String, of which only the \-escapes are read: its quotes and whitespace
//     stay. Where the attribute takes a string, a dimension or a fraction that aapt2 takes and
//     hydroid does not, as "3e12dp" or "1e39%" (ValueParser.h), is one too, without a word. All
//     after a \u0000 of a String is NUL (Package::strings).
//   - The attributes of an element are in the order of their ids, then those with none.
//   - Comments are gone, the attributes and the xmlns of tools: too, and text that is whitespace
//     alone. Of other text, what whitespace it starts or ends with is one space.
//   - An <aapt:attr> is gone from the element it is in, which has a reference to what it holds, a
//     file of its own, in its place. So are the elements that android:featureFlag leaves out.
//   - Any text or name too large for an APK is STRING_TOO_LARGE, as a long android:pathData can be
//     (Diagnostic).
// golden/aapt2/ holds what `aapt2 dump xmltree` prints of those of the framework, the golden app
// and more, and XmlTreeTest checks the trees against them.

namespace hydroid::res {

// xmlns:prefix="uri", or xmlns="uri" with no prefix.
struct XmlNamespace {
  std::string_view prefix;
  std::string_view uri;
  int line = 0;
};

struct XmlAttribute {
  std::string_view ns;  // the URI, "" for none
  std::string_view name;
  ResId attr = 0;         // 0 for none, or of the package android while it is not in the table
  Value value;            // of the kinds XmlTree::Attribute says
  std::string_view text;  // of a String
};

// An element of an XML file, the text in one, or none. It points into the table, as do the texts it
// gives, and is good for as long as a pointer into it is (ResourceTable::addPackage).
class XmlNode {
 public:
  XmlNode() = default;
  // The root of `tree`, which is of `package`.
  XmlNode(const Package& package, const XmlTree& tree) : XmlNode(package, tree, 0) {}

  explicit operator bool() const { return tree_ != nullptr; }
  // Whether they are the same place of the same tree, or both none.
  friend bool operator==(const XmlNode& a, const XmlNode& b) {
    return a.tree_ == b.tree_ && a.index_ == b.index_;
  }
  friend bool operator!=(const XmlNode& a, const XmlNode& b) { return !(a == b); }

  // What follows is of a node that is there.

  bool isElement() const { return node().kind == XmlTree::Kind::Element; }
  bool isText() const { return node().kind == XmlTree::Kind::Text; }
  // In the file, from 1: of the start tag, or of where the text starts.
  int line() const { return node().line; }
  // Of an element: its namespace, "" for none, and its name. "" of text.
  HYDROID_RES_API std::string_view ns() const;
  HYDROID_RES_API std::string_view name() const;
  // Of text. "" of an element.
  HYDROID_RES_API std::string_view text() const;

  // The attributes of an element, 0 of text. `index` is less than attributeCount().
  HYDROID_RES_API size_t attributeCount() const;
  HYDROID_RES_API XmlAttribute attribute(size_t index) const;
  // The xmlns of an element that is not that of tools:, in the order written.
  HYDROID_RES_API size_t namespaceCount() const;
  HYDROID_RES_API XmlNamespace namespaceAt(size_t index) const;

  // None for the root, and for an element with nothing in it or the last in another.
  HYDROID_RES_API XmlNode parent() const;
  HYDROID_RES_API XmlNode firstChild() const;
  HYDROID_RES_API XmlNode nextSibling() const;
  // As those, past any text.
  HYDROID_RES_API XmlNode firstElement() const;
  HYDROID_RES_API XmlNode nextElement() const;
  // The next in the order written of what is in `root`, which this is or is in: what is in this
  // first. None after the last.
  HYDROID_RES_API XmlNode next(const XmlNode& root) const;

  const Package& package() const { return *package_; }

 private:
  XmlNode(const Package& package, const XmlTree& tree, uint32_t index)
      : package_(&package), tree_(&tree), index_(index) {}

  const XmlTree::Node& node() const { return tree_->nodes[index_]; }
  XmlNode at(uint32_t index) const { return XmlNode(*package_, *tree_, index); }
  std::string_view string(uint32_t index) const { return package_->strings[index]; }

  const Package* package_ = nullptr;
  const XmlTree* tree_ = nullptr;
  uint32_t index_ = 0;
};

// The root element of the XML file `value` is, a File of `package`, or none if it is no such file.
HYDROID_RES_API XmlNode xmlRoot(const Package& package, const Value& value);
// Of the file `id` is for the configuration of `resources`, its references followed: getLayout,
// getXml, getAnimation. None if it leads to no XML file.
HYDROID_RES_API XmlNode xmlRoot(const Resources& resources, ResId id,
                                uint32_t* generation = nullptr);

// `element` as obtainStyledAttributes reads one: its attributes that have an id, and its style="",
// which has no namespace. It has copies of the texts, and points to nothing of the table. `source`
// is the resource of the file, as Android has it that was asked for: the `id` of xmlRoot().
HYDROID_RES_API AttributeSet attributeSet(const XmlNode& element, ResId source = 0);

// What is in `root`, itself first, as `aapt2 dump xmltree` prints a file.
HYDROID_RES_API void dump(std::ostream& os, const XmlNode& root);

}  // namespace hydroid::res
