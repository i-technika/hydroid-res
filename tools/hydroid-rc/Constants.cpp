#include "Constants.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

#include "core/Utf8.h"
#include "core/Xid.h"
#include "hydroid/res/Value.h"

namespace hydroid::rc {
namespace {

using res::ResId;
using res::ResType;

// The first character of a text in UTF-8, and its bytes: one, with the code point 0, for a byte
// that is of none, as the name of a file can have on Linux.
struct Character {
  uint32_t codePoint;
  size_t size;
};

Character firstOf(std::string_view text) {
  res::detail::Utf8Reader reader(text);
  const uint32_t c = reader.next();
  if (reader.invalid()) return {0, 1};
  return {c, c < 0x80 ? size_t{1} : c < 0x800 ? size_t{2} : c < 0x10000 ? size_t{3} : size_t{4}};
}

// Whether every language here takes the character in an identifier, and as the first of one. Past
// ASCII, C++ and Swift take what Unicode has for that, XID_Continue and XID_Start, of which Xid.h
// has those to U+FFFF. C# goes by the general category, and takes a few of them not, or not first.
bool isOfIdentifier(uint32_t c) {
  if (c < 0x80) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
  }
  const bool isNotInCSharp = c == 0xb7 || c == 0x387 || (c >= 0x1369 && c <= 0x1371) ||
                             c == 0x19da || c == 0x2118 || c == 0x212e;
  return !isNotInCSharp && res::detail::isXidContinue(c);
}

bool isFirstOfIdentifier(uint32_t c) {
  if (c < 0x80) return isOfIdentifier(c) && !(c >= '0' && c <= '9');
  return c != 0x1885 && c != 0x1886 && isOfIdentifier(c) && res::detail::isXidStart(c);
}

// Keywords, each list in the order of its bytes. A name that is one gets an underscore after it in
// C++, backticks in Swift and an @ before it in C#. Another name here is another in the code that
// uses it, so nothing is taken out, and only what does not compile is put in.
constexpr std::string_view kCppKeywords[] = {
    "alignas",
    "alignof",
    "and",
    "and_eq",
    "asm",
    "auto",
    "bitand",
    "bitor",
    "bool",
    "break",
    "case",
    "catch",
    "char",
    "char16_t",
    "char32_t",
    "char8_t",
    "class",
    "co_await",
    "co_return",
    "co_yield",
    "compl",
    "concept",
    "const",
    "const_cast",
    "consteval",
    "constexpr",
    "constinit",
    "continue",
    "contract_assert",
    "decltype",
    "default",
    "delete",
    "do",
    "double",
    "dynamic_cast",
    "else",
    "enum",
    "explicit",
    "export",
    "extern",
    "false",
    "float",
    "for",
    "friend",
    "goto",
    "if",
    "inline",
    "int",
    "long",
    "mutable",
    "namespace",
    "new",
    "noexcept",
    "not",
    "not_eq",
    "nullptr",
    "operator",
    "or",
    "or_eq",
    "private",
    "protected",
    "public",
    "register",
    "reinterpret_cast",
    "requires",
    "return",
    "short",
    "signed",
    "sizeof",
    "static",
    "static_assert",
    "static_cast",
    "struct",
    "switch",
    "template",
    "this",
    "thread_local",
    "throw",
    "true",
    "try",
    "typedef",
    "typeid",
    "typename",
    "typeof",
    "union",
    "unsigned",
    "using",
    "virtual",
    "void",
    "volatile",
    "wchar_t",
    "while",
    "xor",
    "xor_eq",
};

// Macros with no arguments, which a header before that of the constants may have, or one before the
// code that uses them: of <windows.h> and what it includes, the headers of C, Objective-C, Xlib.h
// of X11, and GCC itself (linux). They get an underscore on every platform, for the same code to
// compile on all.
constexpr std::string_view kCppMacros[] = {
    "ABSOLUTE",    "ALTERNATE", "APIENTRY", "Always",       "BUFSIZ",
    "Bool",        "CALLBACK",  "CONST",    "DELETE",       "DIFFERENCE",
    "DOMAIN",      "EOF",       "ERROR",    "EXIT_FAILURE", "EXIT_SUCCESS",
    "FALSE",       "FAR",       "False",    "HUGE",         "I",
    "IGNORE",      "IN",        "INFINITE", "INFINITY",     "NAN",
    "NEAR",        "NO",        "NO_ERROR", "NULL",         "Nil",
    "None",        "OPAQUE",    "OPTIONAL", "OUT",          "OVERFLOW",
    "PASCAL",      "RAND_MAX",  "RELATIVE", "SING",         "STRICT",
    "SYNCHRONIZE", "Status",    "Success",  "THIS",         "THIS_",
    "TRANSPARENT", "TRUE",      "True",     "UNDERFLOW",    "UNICODE",
    "VOID",        "WINAPI",    "WINDING",  "YES",          "cdecl",
    "complex",     "errno",     "far",      "hyper",        "i386",
    "imaginary",   "interface", "linux",    "near",         "nil",
    "noreturn",    "pascal",    "small",    "stderr",       "stdin",
    "stdout",      "unix",
};

constexpr std::string_view kSwiftKeywords[] = {
    "Any",         "as",          "associatedtype",
    "await",       "break",       "case",
    "catch",       "class",       "continue",
    "default",     "defer",       "deinit",
    "do",          "else",        "enum",
    "extension",   "fallthrough", "false",
    "fileprivate", "for",         "func",
    "guard",       "if",          "import",
    "in",          "inout",       "internal",
    "is",          "let",         "nil",
    "open",        "operator",    "precedencegroup",
    "private",     "protocol",    "public",
    "repeat",      "rethrows",    "return",
    "static",      "struct",      "subscript",
    "super",       "switch",      "throw",
    "throws",      "true",        "try",
    "typealias",   "var",         "where",
    "while",
};

// What is another thing after a dot in Swift, as R.string.self is R.string itself, or no name, even
// in backticks: these get an underscore.
constexpr std::string_view kSwiftMembers[] = {"Protocol", "Self", "Type", "_", "init", "self"};

constexpr std::string_view kCSharpKeywords[] = {
    "__arglist", "__makeref", "__reftype", "__refvalue", "abstract", "as",         "base",
    "bool",      "break",     "byte",      "case",       "catch",    "char",       "checked",
    "class",     "const",     "continue",  "decimal",    "default",  "delegate",   "do",
    "double",    "else",      "enum",      "event",      "explicit", "extern",     "false",
    "finally",   "fixed",     "float",     "for",        "foreach",  "goto",       "if",
    "implicit",  "in",        "int",       "interface",  "internal", "is",         "lock",
    "long",      "namespace", "new",       "null",       "object",   "operator",   "out",
    "override",  "params",    "private",   "protected",  "public",   "readonly",   "ref",
    "return",    "sbyte",     "sealed",    "short",      "sizeof",   "stackalloc", "static",
    "string",    "struct",    "switch",    "this",       "throw",    "true",       "try",
    "typeof",    "uint",      "ulong",     "unchecked",  "unsafe",   "ushort",     "using",
    "virtual",   "void",      "volatile",  "while",
};

template <size_t N>
bool isIn(const std::string_view (&names)[N], std::string_view name) {
  return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

// A field of R as an identifier of `language`.
std::string identifier(std::string field, Language language) {
  if (field.empty() || !isFirstOfIdentifier(firstOf(field).codePoint)) {
    field.insert(0, 1, '_');  // raw/1st.txt
  }
  switch (language) {
    case Language::Cpp:
      // More than one for THIS, as THIS_ is a macro too.
      while (isIn(kCppKeywords, field) || isIn(kCppMacros, field)) field += '_';
      break;
    case Language::Swift:
      if (isIn(kSwiftMembers, field)) return field + '_';
      if (isIn(kSwiftKeywords, field)) return '`' + field + '`';
      break;
    case Language::CSharp:
      if (isIn(kCSharpKeywords, field)) return '@' + field;
      break;
  }
  return field;
}

// The name of what holds the constants of `type`: "string", and in C# "String".
std::string typeName(ResType type, Language language) {
  std::string name = res::toString(type);
  if (language != Language::CSharp) return identifier(std::move(name), language);
  name[0] = static_cast<char>(name[0] - 'a' + 'A');
  return name;
}

// A constant of R, as it is written.
struct Constant {
  std::string name;
  std::string of;  // what it is of, for an error: "string/a.b", or "my.attr of styleable/MyView"
  // Its value: an id, the ids of a styleable or the place of an attribute in them.
  enum class Kind { Id, Ids, Index } kind = Kind::Id;
  ResId id = 0;
  std::vector<ResId> ids;
  size_t index = 0;
};

// The constants of a type, with the name of what holds them.
struct Group {
  std::string name;
  std::vector<Constant> constants;
};

std::vector<Group> groupsOf(const Constants& constants, Language language) {
  // In C# a class has no member of its own name: that gets an underscore.
  const auto named = [&](const Group& in, std::string field) {
    std::string name = identifier(std::move(field), language);
    if (language == Language::CSharp && name == in.name) name += '_';
    return name;
  };
  std::vector<Group> groups;
  for (const Constants::Type& type : constants.types) {
    Group group;
    group.name = typeName(type.type, language);
    for (const Constants::Resource& resource : type.resources) {
      Constant constant;
      constant.name = named(group, fieldName(resource.name));
      constant.of = std::string(res::toString(type.type)) + '/' + resource.name;
      constant.id = resource.id;
      group.constants.push_back(std::move(constant));
    }
    groups.push_back(std::move(group));
  }
  if (constants.styleables.empty()) return groups;
  Group group;
  group.name = typeName(ResType::Styleable, language);
  for (const Constants::Styleable& styleable : constants.styleables) {
    Constant array;
    array.name = named(group, fieldName(styleable.name));
    array.of = "styleable/" + styleable.name;
    array.kind = Constant::Kind::Ids;
    for (const auto& attr : styleable.attrs) array.ids.push_back(attr.id);
    const std::string of = array.of;
    group.constants.push_back(std::move(array));
    for (size_t i = 0; i < styleable.attrs.size(); i++) {
      const Constants::Styleable::Attr& attr = styleable.attrs[i];
      // One that is there twice has the last of its places, as in R.java.
      if (i + 1 < styleable.attrs.size() && styleable.attrs[i + 1].id == attr.id) continue;
      if (!attr.hasPlace) continue;
      Constant index;
      index.name = named(group, fieldName(styleable, attr));
      index.of = (attr.package.empty() ? "" : attr.package + ':') + attr.name + " of " + of;
      index.kind = Constant::Kind::Index;
      index.index = i;
      group.constants.push_back(std::move(index));
    }
  }
  groups.push_back(std::move(group));
  return groups;
}

std::string hex(ResId id) {
  char text[16];
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(id));
  return text;
}

// The ids of an array, on lines that start with `indent` where there are more than one line has.
std::string list(const std::vector<ResId>& ids, const std::string& indent) {
  constexpr size_t kOnALine = 6;
  std::string text;
  for (size_t i = 0; i < ids.size(); i++) {
    if (i > 0) text += ',';
    if (ids.size() > kOnALine && i % kOnALine == 0) {
      text += '\n' + indent + "    ";
    } else if (i > 0) {
      text += ' ';
    }
    text += hex(ids[i]);
  }
  if (ids.size() > kOnALine) text += '\n' + indent;
  return text;
}

constexpr std::string_view kAbout =
    "Made by hydroid-rc: do not edit. The ids are those of the .hrt file made of the same "
    "resources, and of no other. A file that is linked again as it loads (relink) may get others: "
    "its resources are found by name.";

// What R is in may be called Int, so the types are named with their module. codeOf takes no Swift.
std::string swift(const std::vector<Group>& groups, const CodeOptions& options) {
  const std::string access = options.isPublic ? "public " : "";
  std::string text = "// " + std::string(kAbout) + "\n\n";
  std::string indent;
  const auto open = [&](const std::string& name) {
    text += indent + access + "enum " + name + " {\n";
    indent += "    ";
  };
  const auto close = [&] {
    indent.resize(indent.size() - 4);
    text += indent + "}\n";
  };
  for (const std::string& name : options.in) open(identifier(name, Language::Swift));
  open("R");
  for (const Group& group : groups) {
    open(group.name);
    for (const Constant& constant : group.constants) {
      text += indent + access + "static let " + constant.name;
      switch (constant.kind) {
        case Constant::Kind::Id: text += ": Swift.UInt32 = " + hex(constant.id); break;
        case Constant::Kind::Ids:
          text += ": [Swift.UInt32] = [" + list(constant.ids, indent) + ']';
          break;
        case Constant::Kind::Index:
          text += ": Swift.Int = " + std::to_string(constant.index);
          break;
      }
      text += '\n';
    }
    close();
  }
  while (!indent.empty()) close();
  return text;
}

// What R is in may have a part called std, so that of the library is ::std.
std::string cpp(const std::vector<Group>& groups, const CodeOptions& options, bool hasStyleables) {
  std::string in;
  for (const std::string& name : options.in) in += identifier(name, Language::Cpp) + "::";
  in += 'R';
  std::string text = "// " + std::string(kAbout) + "\n\n#pragma once\n\n";
  text += hasStyleables ? "#include <array>\n#include <cstddef>\n#include <cstdint>\n"
                          "#include <vector>\n\n"
                        : "#include <cstdint>\n\n";
  text += "namespace " + in + " {\n\n";
  if (hasStyleables) {
    text +=
        "// The attributes of a <declare-styleable>, as hydroid::res::obtainStyledAttributes takes "
        "them, and\n"
        "// with data() and size() hydroid_res_obtain_styled_attributes.\n"
        "template <::std::size_t N>\n"
        "struct Styleable {\n"
        "  ::std::array<::std::uint32_t, N> ids;\n\n"
        "  constexpr const ::std::uint32_t* data() const { return ids.data(); }\n"
        "  constexpr ::std::size_t size() const { return N; }\n"
        "  operator ::std::vector<::std::uint32_t>() const { return {ids.begin(), ids.end()}; }\n"
        "};\n\n";
  }
  for (const Group& group : groups) {
    text += "namespace " + group.name + " {\n";
    for (const Constant& constant : group.constants) {
      text += "inline constexpr ";
      switch (constant.kind) {
        case Constant::Kind::Id:
          text += "::std::uint32_t " + constant.name + " = " + hex(constant.id);
          break;
        case Constant::Kind::Ids:
          // By its whole name, as a styleable may be called Styleable, or R.
          text += "::" + in + "::Styleable<" + std::to_string(constant.ids.size()) + "> " +
                  constant.name + " = {";
          if (!constant.ids.empty()) text += "{{" + list(constant.ids, "") + "}}";
          text += '}';
          break;
        case Constant::Kind::Index:
          text += "::std::size_t " + constant.name + " = " + std::to_string(constant.index);
          break;
      }
      text += ";\n";
    }
    text += "}  // namespace " + group.name + "\n\n";
  }
  text += "}  // namespace " + in + '\n';
  return text;
}

std::string csharp(const std::vector<Group>& groups, const CodeOptions& options) {
  const std::string access = options.isPublic ? "public " : "internal ";
  // <auto-generated/> keeps analyzers off it. A resource may be called Equals, which hides that of
  // object (0108), and none has a comment (1591).
  std::string text = "// <auto-generated/>\n// " + std::string(kAbout) +
                     "\n\n#pragma warning disable 0108, 1591\n\n";
  std::string indent;
  const auto open = [&](const std::string& what) {
    text += indent + what + '\n' + indent + "{\n";
    indent += "    ";
  };
  const auto close = [&] {
    indent.resize(indent.size() - 4);
    text += indent + "}\n";
  };
  std::string in;
  for (const std::string& name : options.in) {
    if (!in.empty()) in += '.';
    in += identifier(name, Language::CSharp);
  }
  if (!in.empty()) open("namespace " + in);
  open(access + "static class R");
  for (const Group& group : groups) {
    open("public static class " + group.name);
    for (const Constant& constant : group.constants) {
      text += indent + "public ";
      switch (constant.kind) {
        case Constant::Kind::Id:
          text += "const uint " + constant.name + " = " + hex(constant.id);
          break;
        case Constant::Kind::Ids:
          text += "static readonly uint[] " + constant.name + " = { " + list(constant.ids, indent) +
                  " }";
          break;
        case Constant::Kind::Index:
          text += "const int " + constant.name + " = " + std::to_string(constant.index);
          break;
      }
      text += ";\n";
    }
    close();
  }
  while (!indent.empty()) close();
  return text;
}

// "R.string.a_b", as `language` writes it.
std::string inR(const std::string& group, const std::string& name, Language language) {
  const std::string_view of = language == Language::Cpp ? "::" : ".";
  return 'R' + std::string(of) + group + std::string(of) + name;
}

}  // namespace

Constants constantsOf(const res::ResourceTable& table, const res::Package& package) {
  // The framework has thousands that are not public, of which android.R has none.
  const bool publicAlone = package.name == "android";
  std::map<ResType, Constants::Type> types;
  Constants constants;
  std::map<ResType, std::set<std::string_view>> seen;
  for (const res::TypeTable& type : package.types) {
    // As in aapt2, R.attr has the private ones too.
    const ResType in = type.type == ResType::AttrPrivate ? ResType::Attr : type.type;
    for (const res::Entry& entry : type.entries) {
      const std::string_view name = entry.name;
      if (name.find('$') != std::string_view::npos || (publicAlone && !entry.isPublic)) continue;
      // A name is there twice only as STRING_TOO_LARGE or staged. The first is the one that
      // ResourceTable::find finds.
      if (!seen[in].insert(name).second) continue;
      if (in != ResType::Styleable) {
        Constants::Type& to = types[in];
        to.type = in;
        to.resources.push_back({std::string(name), res::makeResId(package.id, type.id, entry.id)});
        continue;
      }
      Constants::Styleable styleable;
      styleable.name = name;
      // One made by <item type="styleable"> has some other value, and no attributes.
      if (!entry.candidates.empty() &&
          entry.candidates[0].value.kind() == res::ValueKind::StyleableDecl) {
        for (const ResId id : package.styleables[entry.candidates[0].value.index()].attrs) {
          const res::Package* const of = id == 0 ? nullptr : table.package(res::packageId(id));
          const res::Entry* const attr = of == nullptr ? nullptr : of->entry(id);
          if (attr == nullptr) continue;  // the table has every one it was made with
          styleable.attrs.push_back({of == &package ? std::string() : std::string(of->name),
                                     std::string(attr->name), id, !publicAlone || attr->isPublic});
        }
      }
      std::stable_sort(styleable.attrs.begin(), styleable.attrs.end(),
                       [](const auto& a, const auto& b) { return a.id < b.id; });
      constants.styleables.push_back(std::move(styleable));
    }
  }
  for (auto& [type, of] : types) constants.types.push_back(std::move(of));
  return constants;
}

std::string fieldName(std::string_view name) {
  std::string field;
  while (!name.empty()) {
    const Character c = firstOf(name);
    if (isOfIdentifier(c.codePoint)) {
      field += name.substr(0, c.size);
    } else {
      field += '_';
    }
    name.remove_prefix(c.size);
  }
  return field;
}

std::string fieldName(const Constants::Styleable& styleable,
                      const Constants::Styleable::Attr& attr) {
  std::string field = fieldName(styleable.name) + '_';
  if (!attr.package.empty()) field += fieldName(attr.package) + '_';
  return field + fieldName(attr.name);
}

std::optional<std::vector<std::string>> parseNamespace(std::string_view text) {
  std::vector<std::string> parts;
  while (true) {
    const size_t dot = text.find('.');
    const std::string part(text.substr(0, dot));
    if (part.empty() || !isFirstOfIdentifier(firstOf(part).codePoint) || fieldName(part) != part) {
      return std::nullopt;
    }
    parts.push_back(part);
    if (dot == std::string_view::npos) return parts;
    text.remove_prefix(dot + 1);
  }
}

std::optional<std::string> codeOf(const Constants& constants, Language language,
                                  const CodeOptions& options, std::vector<std::string>& errors) {
  if (language == Language::Swift &&
      std::find(options.in.begin(), options.in.end(), "Swift") != options.in.end()) {
    errors.push_back(
        "--r-namespace Swift would hide the module Swift, which --r-swift needs: give another "
        "name");
    return std::nullopt;
  }
  const std::vector<Group> groups = groupsOf(constants, language);
  bool clashes = false;
  for (const Group& group : groups) {
    std::map<std::string_view, const Constant*> byName;
    for (const Constant& constant : group.constants) {
      const auto [other, isNew] = byName.emplace(constant.name, &constant);
      if (isNew) continue;
      clashes = true;
      errors.push_back(other->second->of + " and " + constant.of + " would both be " +
                       inR(group.name, constant.name, language) + ": rename one");
    }
  }
  if (clashes) return std::nullopt;
  std::string text;
  switch (language) {
    case Language::Swift: text = swift(groups, options); break;
    case Language::Cpp: text = cpp(groups, options, !constants.styleables.empty()); break;
    case Language::CSharp: text = csharp(groups, options); break;
  }
  // By a byte order mark MSVC reads UTF-8, without /utf-8 too. The others do anyway.
  const bool isAscii = std::all_of(text.begin(), text.end(),
                                   [](char c) { return static_cast<unsigned char>(c) < 0x80; });
  if (language == Language::Cpp && !isAscii) text.insert(0, "\xef\xbb\xbf");
  return text;
}

}  // namespace hydroid::rc
