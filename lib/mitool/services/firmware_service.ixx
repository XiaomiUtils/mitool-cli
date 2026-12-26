module;

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

export module mitool.services.firmware;

import mitool.core.error;
import mitool.core.types;

export namespace mitool::services {

// Called during download: bytes received and total bytes
// (total == 0 if size is unknown).
using ProgressCallback =
    std::function<void(std::int64_t downloaded, std::int64_t total)>;

// Searches for the latest available OTA firmware for the device.
core::Result<core::UpdateInfo> findLatestUpdate(std::string_view device,
                                                std::string_view osVersion);

// Build the same HTTPS URLs used for downloading.
std::vector<std::string> downloadUrls(const core::UpdateInfo &info);

// Downloads the firmware from info into the directory and returns the file
// path.
core::Result<std::filesystem::path>
downloadFirmware(const core::UpdateInfo &info,
                 const std::filesystem::path &directory,
                 const ProgressCallback &onProgress = {});

struct FastbootRom {
  std::string id, name, key, file, url;
};

core::Result<std::vector<FastbootRom>> fastbootCatalog();
core::Result<void> downloadAsset(const std::string &url,
                                 const std::filesystem::path &target,
                                 const ProgressCallback &onProgress = {});

struct RecoveryIdentity {
  std::string device, version, codebase, branch, sn, region, language;
  int zone{};
};

core::Result<std::string> requestValidation(const RecoveryIdentity &phone,
                                            const std::string &md5);

} // namespace mitool::services
