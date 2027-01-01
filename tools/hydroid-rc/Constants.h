// The constants that code names the resources of a package by, as Android's R, which hydroid-rc
// writes in Swift, C++ and C#.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::rc {

// What R has of a package, as aapt2 puts it in R.java and R.txt: every resource but those with a $
// in their name, as the XML in an <aapt:attr> has. Not one whose every value is of a feature flag
// that is off, which aapt2 has there and a table has not. Of the package android it is what is
// public, as android.R has it: a styleable has the ids of all its attributes, and the places of
// those that are public.
struct Constants {
  struct Resource {
    std::string name;  // "Theme.App"
    res::ResId id;
  };
  // Those of a type, private attributes among the others, in the order of their ids.
  struct Type {
    res::ResType type;
    std::vector<Resource> resources;
  };
  // A <declare-styleable>, with its attributes in the order of their ids, which is that of the
  // array in R, and not always that of the table.
  struct Styleable {
    struct Attr {
      std::string package;  // "" for that of the styleable
      std::string name;
      res::ResId id;
      bool hasPlace;  // whether R has a constant of its place
    };
    std::string name;
    std::vector<Attr> attrs;
  };
  std::vector<Type> types;  // but for styleable, in the order of ResType, each with a resource
  std::vector<Styleable> styleables;
};

// Those of `package` of `table`, which has the packages it names something of.
Constants constantsOf(const res::ResourceTable& table, const res::Package& package);

// The name that R has for a resource, "Theme_App": each character that an identifier cannot have,
// in one of the languages, is an underscore. aapt2 does so with . and - alone. The others are those
// of the name of a file, which can have any, and the few that a name in values/ can have and one in
// C# not, as a middle dot (U+00B7).
std::string fieldName(std::string_view name);
// That of the place of an attribute in the array of a styleable: "MyView_android_text".
std::string fieldName(const Constants::Styleable& styleable,
                      const Constants::Styleable::Attr& attr);

enum class Language { Swift, Cpp, CSharp };

struct CodeOptions {
  // The parts of the name of what R is in, none for nothing: a namespace, and in Swift, which has
  // none, an enum.
  std::vector<std::string> in;
  bool isPublic = false;  // for other modules too, in Swift and C#
};

// "a.b" as CodeOptions::in, or nullopt for what is no name of a namespace.
std::optional<std::vector<std::string>> parseNamespace(std::string_view text);

// The source file of `constants` in `language`. nullopt where two of them would have one name, and
// for a namespace that the language cannot have here, with what to say of each in `errors`.
std::optional<std::string> codeOf(const Constants& constants, Language language,
                                  const CodeOptions& options, std::vector<std::string>& errors);

}  // namespace hydroid::rc
