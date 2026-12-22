#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/Whitespace.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/ValueParser.h"

namespace hydroid::res {
namespace {

// aapt2's util::Split: the parts of `s` between each `separator`, one even of "".
std::vector<std::string_view> split(std::string_view s, char separator) {
  std::vector<std::string_view> parts;
  while (true) {
    const size_t end = s.find(separator);
    parts.push_back(s.substr(0, end));
    if (end == std::string_view::npos) return parts;
    s.remove_prefix(end + 1);
  }
}

}  // namespace

// aapt2's ParseFeatureFlagsParameter (cmd/Util.cpp), but for what LoadOptions has no place for.
bool parseFeatureFlags(std::string_view text, std::map<std::string, bool>& flags,
                       std::string* error) {
  const auto fail = [error](std::string why) {
    if (error) *error = std::move(why);
    return false;
  };
  if (text.empty()) return true;
  if (text[0] == '@') {
    return fail("feature flags are not read from a file: " + std::string(text));
  }
  std::map<std::string, bool> read = flags;
  for (const std::string_view flag : split(text, ',')) {
    const auto malformed = [&] {
      return fail("Invalid feature flag and optional value '" + std::string(flag) +
                  "'. Must be in the format 'flag_name[:ro|:READ_ONLY|:READ_WRITE][=true|false]'");
    };
    const std::vector<std::string_view> parts = split(flag, '=');
    if (parts.size() > 2) return malformed();
    const std::string_view name = detail::trim(parts[0]);
    if (name.empty()) {
      return fail("No name given for one or more flags in: " + std::string(text));
    }
    const std::vector<std::string_view> nameParts = split(name, ':');
    if (nameParts.size() > 2) return malformed();
    if (nameParts.size() == 2 && nameParts[1] != "ro" && nameParts[1] != "READ_ONLY" &&
        nameParts[1] != "READ_WRITE") {
      return malformed();
    }
    std::string key(nameParts[0]);
    if (parts.size() < 2 || detail::trim(parts[1]).empty()) {
      read.erase(key);  // one given a value before has none now
      continue;
    }
    const std::optional<Value> value = parseBool(parts[1]);
    if (!value) {
      return fail("Invalid value for feature flag '" + std::string(flag) +
                  "'. Value must be 'true' or 'false'");
    }
    read.insert_or_assign(std::move(key), value->boolValue());
  }
  flags = std::move(read);
  return true;
}

}  // namespace hydroid::res
