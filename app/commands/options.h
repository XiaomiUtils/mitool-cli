#pragma once

#include <filesystem>
#include <string>

namespace mitool::app {

inline std::string nonEmpty(const std::string &value) {
  return value.empty() ? "Value must not be empty" : "";
}

inline std::filesystem::path fromUtf8(const std::string &value) {
  return std::u8string(value.begin(), value.end());
}

inline std::string toUtf8(const std::filesystem::path &path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

} // namespace mitool::app
