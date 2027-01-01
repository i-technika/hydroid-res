// android.app.LocaleConfig.parseLocaleConfig: on the file itself, as res/ holds it, with its two
// attributes read as aapt2 compiles them (parseLocaleConfig), and on the tree a table has of it
// (getLocaleConfig).

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "core/ResScanner.h"
#include "core/TableBuilder.h"
#include "core/ValuesParser.h"
#include "core/Whitespace.h"
#include "core/Xml.h"
#include "hydroid/res/ConfigParser.h"
#include "hydroid/res/Resources.h"
#include "hydroid/res/XmlTree.h"

namespace hydroid::res {
namespace {

// A String of Android's ends at its first NUL.
std::string upToNul(std::string_view s) { return std::string(s.substr(0, s.find('\0'))); }

// TypedArray.getString of the attribute android:`name` of `element`, whose format is string: the
// text aapt2 writes of it, up to its first NUL, where Android's String ends. nullopt, Android's
// null, if there is none, or it is @null or @empty. A reference stays as it is written.
std::optional<std::string> androidString(pugi::xml_node element, std::string_view name) {
  for (pugi::xml_attribute a : element.attributes()) {
    if (detail::isNamespaceDeclaration(a)) continue;
    if (detail::localName(a.name()) == name &&
        detail::attributeNamespace(element, a) == detail::kAndroidNamespace) {
      const std::string_view text = detail::trim(a.value());
      if (text == "@null" || text == "@empty") return std::nullopt;
      std::string value = detail::buildXmlString(a.value());
      detail::writeToPool(value);
      return upToNul(value);
    }
  }
  return std::nullopt;
}

// The same of an element of a tree, with a reference followed. The attribute is looked for by its
// name, as it has no id while the package android is not in the table.
std::optional<std::string> androidString(const Resources& resources, const XmlNode& element,
                                         std::string_view name) {
  const size_t count = element.attributeCount();
  for (size_t i = 0; i < count; i++) {
    const XmlAttribute a = element.attribute(i);
    if (a.name != name || a.ns != detail::kAndroidNamespace) continue;
    if (a.value.kind() == ValueKind::String) return upToNul(a.text);
    Value value = a.value;
    if (value.kind() == ValueKind::Reference) {
      // One that leads to nothing is left as it is.
      if (const std::optional<ResolvedValue> to = resources.resolve(element.package(), value)) {
        value = to->value;
        const uint32_t index = value.kind() == ValueKind::String ||
                                       value.kind() == ValueKind::StyledString ||
                                       value.kind() == ValueKind::File
                                   ? value.index()
                                   : 0;
        switch (value.kind()) {
          case ValueKind::String: return upToNul(to->package->strings[index]);
          case ValueKind::StyledString: return upToNul(to->package->styledStrings[index].text);
          case ValueKind::File: return upToNul(to->package->files[index].path);
          default: break;
        }
      }
    }
    // The text TypedValue.coerceToString makes of any other is of no language, whatever it is. It
    // counts only where a default is compared with the names, and is here as there for a reference
    // and a whole number, and the same for all of another kind.
    switch (value.kind()) {
      case ValueKind::Null:
      case ValueKind::Empty: return std::nullopt;
      case ValueKind::Reference: return "@" + std::to_string(value.ref());
      case ValueKind::AttrRef: return "?" + std::to_string(value.ref());
      case ValueKind::Int: return std::to_string(value.intValue());
      default: return "#" + std::to_string(static_cast<int>(value.kind()));
    }
  }
  return std::nullopt;
}

// Locale.forLanguageTag, which leaves out the first subtag that is not well-formed and all those
// after it: the locale of the longest run of subtags from the first that parseLanguageTag reads,
// or nullopt if there is none, for the root locale, which has no language. Where parseLanguageTag
// and the JDK differ, it is as parseLanguageTag reads: an extended language, as yue of
// zh-yue-HK, which the JDK takes for the language, is read as no well-formed subtag, so zh.
std::optional<Config> forLanguageTag(std::string_view tag) {
  for (;;) {
    if (std::optional<Config> locale = parseLanguageTag(tag)) return locale;
    const size_t dash = tag.rfind('-');
    if (dash == std::string_view::npos) return std::nullopt;
    tag = tag.substr(0, dash);
  }
}

// What parseLocaleConfig makes of the names and the default, once they are read as text.
class Builder {
 public:
  // The android:name of a <locale>, in the order written.
  void add(const std::optional<std::string>& name) {
    // LocaleConfig joins the names with ',' and has LocaleList.forLanguageTags split them again,
    // so a name of several is several locales. A <locale> without a name is "null" to it, a
    // language no user's locale is of, and a name with no language is the root locale, which
    // matches no other: both are left out, as they would change nothing.
    if (!name || !names_.insert(*name).second) return;
    std::string_view rest = *name;
    for (;;) {
      const size_t comma = rest.find(',');
      if (std::optional<Config> locale = forLanguageTag(rest.substr(0, comma))) {
        // LocaleList drops a locale it already has.
        bool seen = false;
        for (const Config& s : config_.supported) seen = seen || s == *locale;
        if (!seen) config_.supported.push_back(*locale);
      }
      if (comma == std::string_view::npos) break;
      rest.remove_prefix(comma + 1);
    }
  }

  // The LocaleConfig of the names added, with android:defaultLocale. nullopt, with why in `error`,
  // if that is none of them.
  std::optional<LocaleConfig> build(const std::optional<std::string>& defaultLocale,
                                    std::string& error) && {
    if (defaultLocale) {
      // LocaleConfig takes it only if it is, letter for letter, one of the names.
      if (names_.count(*defaultLocale) == 0) {
        error = "default locale '" + *defaultLocale + "' is not one of the <locale> names";
        return std::nullopt;
      }
      // A default with no language is the root locale, which ResourcesImpl gives AssetManager2 as
      // "und": a language of its own, which no value is of.
      config_.defaultLocale = forLanguageTag(*defaultLocale);
      if (!config_.defaultLocale) config_.defaultLocale = parseLanguageTag("und");
    }
    return std::move(config_);
  }

 private:
  // The names as Android has them, whole, of which the default must be one.
  std::set<std::string> names_;
  LocaleConfig config_;
};

// XmlUtils.beginDocument: the root must be <locale-config>.
constexpr std::string_view kRoot = "locale-config";
std::string notTheRoot(std::string_view name) {
  return "expected <locale-config>, not <" + std::string(name) + ">";
}

// The path of a file in its res/ folder, or none where it is no UTF-8, as a damaged .hrt file may
// have it, on which u8path throws on Windows.
std::filesystem::path pathOf(const FileRef& file) {
  try {
    return std::filesystem::u8path(file.source.view());
  } catch (const std::system_error&) {
    return {};
  }
}

}  // namespace

std::optional<LocaleConfig> parseLocaleConfig(const std::filesystem::path& file,
                                              std::vector<Diagnostic>* errors) {
  const auto fail = [&](int line, std::string message) -> std::optional<LocaleConfig> {
    if (errors != nullptr) errors->push_back({file, line, std::move(message)});
    return std::nullopt;
  };
  std::string text;
  if (const char* why = detail::readFile(file, &text)) return fail(0, why);
  detail::XmlDocument doc;
  std::string why;
  int line = 0;
  if (!doc.load(text, detail::XmlExtent::Document, &why, &line)) {
    return fail(line, "xml parser error: " + why);
  }
  const pugi::xml_node root = doc.root();
  if (detail::localName(root.name()) != kRoot) return fail(doc.line(root), notTheRoot(root.name()));

  Builder builder;
  // Only the children of the root, as XmlUtils.nextElementWithin gives them; others are skipped.
  for (pugi::xml_node child : root.children()) {
    if (child.type() == pugi::node_element && detail::localName(child.name()) == "locale") {
      builder.add(androidString(child, "name"));
    }
  }
  std::optional<LocaleConfig> config =
      std::move(builder).build(androidString(root, "defaultLocale"), why);
  return config ? config : fail(doc.line(root), std::move(why));
}

std::optional<LocaleConfig> getLocaleConfig(const Resources& resources, ResId id,
                                            std::vector<Diagnostic>* errors) {
  const std::optional<ResolvedValue> value = resources.getValue(id);
  const XmlNode root = value ? xmlRoot(*value->package, value->value) : XmlNode();
  const auto fail = [&](std::string message) -> std::optional<LocaleConfig> {
    if (errors == nullptr) return std::nullopt;
    Diagnostic error{{}, 0, std::move(message)};
    if (root) {
      error.file = pathOf(value->package->files[value->value.index()]);
      error.line = root.line();
    }
    errors->push_back(std::move(error));
    return std::nullopt;
  };
  if (!root) return fail("the resource of the LocaleConfig is not there, or is no XML file");
  if (root.name() != kRoot) return fail(notTheRoot(root.name()));

  Builder builder;
  for (XmlNode child = root.firstElement(); child; child = child.nextElement()) {
    if (child.name() == "locale") builder.add(androidString(resources, child, "name"));
  }
  std::string why;
  std::optional<LocaleConfig> config =
      std::move(builder).build(androidString(resources, root, "defaultLocale"), why);
  return config ? config : fail(std::move(why));
}

}  // namespace hydroid::res
