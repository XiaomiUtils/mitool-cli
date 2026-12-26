module;

#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

export module mitool.services.adb;

import mitool.core.error;

export namespace mitool::services {

struct AdbDevice {
  std::string serial;
  std::string state;
};

struct DeviceBuild {
  std::string device;
  std::string version;
};

core::Result<std::vector<AdbDevice>> listDevices(std::ostream *log = nullptr);
core::Result<void> checkSideload(std::string_view serial, std::ostream &log);
core::Result<DeviceBuild> readDeviceBuild(std::string_view serial = {});
core::Result<void> sideload(const std::filesystem::path &file,
                            std::string_view serial, std::ostream &log);

} // namespace mitool::services
