module;

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

export module mitool.services.adb;

import mitool.core.error;
export import mitool.services.events;

export namespace mitool::services {

struct AdbDevice {
  std::string serial;
  std::string state;
};

struct DeviceBuild {
  std::string device;
  std::string version;
};

core::Result<std::vector<AdbDevice>>
listDevices(const ServiceCallbacks &callbacks = {});
core::Result<void> checkSideload(std::string_view serial,
                                 const ServiceCallbacks &callbacks = {});
core::Result<DeviceBuild>
readDeviceBuild(std::string_view serial = {},
                const ServiceCallbacks &callbacks = {});
core::Result<void> sideload(const std::filesystem::path &file,
                            std::string_view serial,
                            const ServiceCallbacks &callbacks = {});

} // namespace mitool::services
