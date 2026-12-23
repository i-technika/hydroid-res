// Values XML as aapt2 compile reads it (ResourceParser), and the parts of it the scanner and the
// table builder share.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "core/Parsed.h"
#include "hydroid/res/Config.h"

namespace hydroid::res::detail {

// Reads `xml`, the text of the values file `file` in a folder of `config`, into `out`: its
// resources, the ids its @+id/ references make, the attributes its <declare-styleable>s define
// and the ids of the names of their <enum>s and <flag>s. Problems go to `diag`.
void parseValues(std::string_view xml, const std::filesystem::path& file, const Config& config,
                 const LoadOptions& options, ParsedFolder& out, Diagnostics& diag);

// A reference as aapt2's ResourceUtils reads one: @[+][*][package:]type/entry, or
// ?[package:][attr/]entry, with whitespace around. The package is as written, not resolved. The
// type may be one no ResType stands for (ResName::otherType), which no package hydroid loads has:
// @+id.x/ has `create` too, but the table builder does not make the id (#293).
// @* makes it a private reference (ResName::privateReference). Any other * before the package, as
// in ?*android:attr/x or @**android:string/x, stays in it: only the table builder, which reads what
// a values file has as link does, drops one, and an @ (#292).
struct ParsedReference {
  ResName name;
  bool attr = false;    // ?
  bool create = false;  // @+id/, which also makes the id
};
std::optional<ParsedReference> parseReference(std::string_view text);

// ResourceUtils::ParseResourceName: [*][@][package:]type/entry, where * makes it a private
// reference. nullopt if any of the three is written and empty, or the type is not one a reference
// names.
std::optional<ResName> parseResourceName(std::string_view text);

// ResourceUtils::ParseXmlAttributeName: [*][package:]entry, an attr, where * only marks a private
// reference. Without a package, or with nothing after its ':', the entry is the whole trimmed text,
// * and all: aapt2 then looks for attr/*n or com.probe:attr/com.probe: (#84). The package is as
// written, not resolved.
ResName parseAttributeName(std::string_view text);

// The text of a string as aapt2's StringBuilder makes it of `raw`, with no tags: whitespace runs
// collapse to one space outside "quotes", which are dropped, and \-escapes are read. nullopt with
// `error` for an unescaped apostrophe, a bad \u or text that is not UTF-8.
std::optional<std::string> buildString(std::string_view raw, std::string* error);

// The text of an attribute of an XML file that is a string, as XmlFlattener makes it of `raw`: only
// \-escapes are read (StringBuilder's preserve_spaces), and at a bad \u it ends, with no error.
std::string buildXmlString(std::string_view raw);

}  // namespace hydroid::res::detail
