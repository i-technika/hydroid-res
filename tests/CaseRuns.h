// The long runs of one character that golden/aapt2/table_cases.json has short names for, as
// "{b*32768}", in the files of its cases and in what aapt2 dumps of them (#385).

#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace hydroid::res::test {

class CaseRuns {
 public:
  // Of the whole of the golden file.
  explicit CaseRuns(const nlohmann::json& golden) {
    for (const auto& [name, run] : golden.at("runs").items()) {
      const std::string unit = run.at(0).get<std::string>();
      const size_t count = run.at(1).get<size_t>();
      std::string text;
      text.reserve(unit.size() * count);
      for (size_t i = 0; i < count; i++) text += unit;
      runs_.emplace_back(name, std::move(text));
    }
  }

  // The string `text` with each run in place of its name.
  std::string in(const nlohmann::json& text) const {
    std::string out = text.get<std::string>();
    for (const auto& [name, run] : runs_) {
      for (size_t at = 0; (at = out.find(name, at)) != std::string::npos; at += run.size()) {
        out.replace(at, name.size(), run);
      }
    }
    return out;
  }

 private:
  std::vector<std::pair<std::string, std::string>> runs_;
};

}  // namespace hydroid::res::test
