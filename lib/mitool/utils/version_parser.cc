module;

#include <algorithm>
#include <charconv>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>

module mitool.utils.version_parser;

import mitool.core.error;
import mitool.core.types;

namespace {

// Consume exactly one decimal component and the following dot.
bool takeNumber(std::string_view &text, int &value) {
  if (text.empty() || text.front() < '0' || text.front() > '9') {
    return false;
  }
  const auto end = text.data() + text.size();
  const auto [next, ec] = std::from_chars(text.data(), end, value);
  if (ec != std::errc{} || next == end || *next != '.') {
    return false;
  }
  text.remove_prefix(next - text.data() + 1);
  return true;
}

bool isLetter(char c) { return c >= 'A' && c <= 'Z'; }

} // namespace

namespace mitool::utils {

core::Result<core::VersionData> parseVersion(std::string_view input) {
  static const std::unordered_map<std::string_view, std::string> regions = {
      {"MI", "_global"},    {"EU", "_eea_global"}, {"RU", "_ru_global"},
      {"TW", "_tw_global"}, {"ID", "_id_global"},  {"IN", "_in_global"},
      {"TR", "_tr_global"}, {"JP", "_jp_global"},  {"CN", ""},
  };
  const auto invalid = [] {
    return std::unexpected(core::Error{
        core::ErrorCode::ParseError,
        "Expected a version like V12.0.16.0.QCDMIXM or OS2.0.5.0.VMUMIXM"});
  };
  if (input.size() > 80) {
    return invalid();
  }
  std::string normalized(input);
  for (auto &ch : normalized) {
    if (ch >= 'a' && ch <= 'z') {
      ch -= 'a' - 'A';
    }
  }
  std::string_view text(normalized);
  if (text.starts_with("MIUI-V")) {
    text.remove_prefix(5);
  }
  core::VersionData data{};
  if (text.starts_with("OS")) {
    data.os_name = "OS";
  } else if (text.starts_with('V')) {
    data.os_name = "V";
  } else {
    return invalid();
  }

  text.remove_prefix(data.os_name.size());
  if (!takeNumber(text, data.os_ver) || data.os_ver == 0 ||
      !takeNumber(text, data.major) || !takeNumber(text, data.minor) ||
      !takeNumber(text, data.patch) || text.size() < 7 ||
      !std::ranges::all_of(text.substr(0, 7), isLetter)) {
    return invalid();
  }
  if (text.size() > 7) {
    if (text.size() < 10 || text[7] != '.' || !isLetter(text[8]) ||
        text.find_first_not_of("0123456789", 9) != std::string_view::npos) {
      return invalid();
    }
    data.sota = text.substr(8);
  }

  data.android_l = text.substr(0, 1);
  data.device = text.substr(1, 2);
  data.region = text.substr(3, 2);
  data.carrier = text.substr(5, 2);
  const auto region = regions.find(data.region);
  if (region == regions.end()) {
    return std::unexpected(core::Error{core::ErrorCode::ParseError,
                                       "Unsupported region: " + data.region});
  }
  data.region_full = region->second;
  if (text.front() < 'M' || text.front() > 'X') {
    return std::unexpected(
        core::Error{core::ErrorCode::ParseError,
                    "Unsupported Android code: " + data.android_l});
  }
  data.android_v = 6 + (text.front() - 'M');

  // The OTA protocol uses different prefixes from the on-device version.
  std::string_view prefix = "MIUI-V";
  if (data.os_name == "OS" && data.os_ver > 1) {
    prefix = "OS";
  } else if (data.os_name == "V" && data.os_ver > 13) {
    prefix = "";
  }
  data.full_ver = std::format("{}{}.{}.{}.{}.{}", prefix, data.os_ver,
                              data.major, data.minor, data.patch, text);
  return data;
}

} // namespace mitool::utils
