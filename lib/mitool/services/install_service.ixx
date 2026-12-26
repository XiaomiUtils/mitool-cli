module;

#include <filesystem>
#include <string>

export module mitool.services.install;

import mitool.core.error;

export namespace mitool::services {

enum class InstallMode { Auto, Recovery, Xiaomi, Fastboot };

struct InstallRequest {
  std::filesystem::path firmware_path;
  std::string expected_md5;
  InstallMode mode = InstallMode::Auto;
  std::string device;
  std::string serial;
  bool wipeData = false;
  bool reconnect = false;
};

struct PackageInfo {
  InstallMode mode;
  std::string devices;
  std::string build;
};

// Local inspection only. Does not extract files, start adb or validate
// signatures.
core::Result<PackageInfo> inspectFirmware(const InstallRequest &request);

// Execute only after explicit CLI consent. Every attempt has a diagnostic log.
core::Result<void> installFirmware(const InstallRequest &request);

} // namespace mitool::services
