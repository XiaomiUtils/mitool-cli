module;

#include <expected>
#include <filesystem>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <ostream>

module mitool.services.adb;

import mitool.core.error;
import mitool.services.tools;
import mitool.services.process;

namespace {

using mitool::core::Error;
using mitool::core::ErrorCode;
using mitool::core::Result;
using mitool::services::AdbDevice;

std::unexpected<Error> adbError(std::string message) {
  return std::unexpected(Error{ErrorCode::DeviceError, std::move(message)});
}

Result<std::string> runAdb(std::vector<std::string> args,
                           std::ostream *log = nullptr, bool query = true) {
  using namespace mitool::services;
  const auto adb = ensureTool(Tool::Adb);
  if (!adb)
    return std::unexpected(adb.error());
  return runCommand({*adb, std::move(args), log, query});
}

Result<AdbDevice> selectDevice(std::string_view serial, std::string_view state,
                               std::ostream *log = nullptr) {
  const auto devices = mitool::services::listDevices(log);
  if (!devices) {
    return std::unexpected(devices.error());
  }
  const AdbDevice *selected = nullptr;
  for (const auto &device : *devices) {
    if (!serial.empty() && device.serial != serial) {
      continue;
    }
    if (selected) {
      return adbError("Multiple devices found. Specify a unique --serial.");
    }
    selected = &device;
  }
  if (!selected) {
    return adbError(
        "ADB device not found. Run 'mitool devices' to check the connection.");
  }
  if (selected->state != state) {
    return adbError(std::format("Device '{}' is '{}', expected '{}'.",
                                selected->serial, selected->state, state));
  }
  return *selected;
}

} // namespace

namespace mitool::services {

core::Result<std::vector<AdbDevice>> listDevices(std::ostream *log) {
  const auto response = runAdb({"devices"}, log);
  if (!response) {
    return std::unexpected(response.error());
  }
  std::vector<AdbDevice> devices;
  std::istringstream lines(*response);
  std::string line;
  while (std::getline(lines, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos || tab == 0) {
      continue;
    }
    if (line.ends_with('\r')) {
      line.pop_back();
    }
    devices.push_back({line.substr(0, tab), line.substr(tab + 1)});
  }
  return devices;
}

core::Result<DeviceBuild> readDeviceBuild(std::string_view serial) {
  const auto device = selectDevice(serial, "device");
  if (!device) {
    return std::unexpected(device.error());
  }
  auto get = [&](const char *name) {
    return runAdb({"-s", device->serial, "shell", "getprop", name});
  };
  auto code = get("ro.product.device");
  if (!code) {
    return std::unexpected(code.error());
  }
  auto version = get("ro.build.version.incremental");
  if (!version) {
    return std::unexpected(version.error());
  }
  return DeviceBuild{*code, *version};
}

core::Result<void> checkSideload(std::string_view serial, std::ostream &log) {
  if (serial.empty())
    return adbError("Specify a device serial.");
  auto device = selectDevice(serial, "sideload", &log);
  if (!device)
    return std::unexpected(device.error());
  return {};
}

core::Result<void> sideload(const std::filesystem::path &file,
                            std::string_view serial, std::ostream &log) {
  auto ready = checkSideload(serial, log);
  if (!ready)
    return ready;
  const auto sent = runAdb({"-s", std::string(serial), "sideload",
                            utf8Path(std::filesystem::absolute(file))},
                           &log, false);
  if (!sent)
    return std::unexpected(sent.error());
  return {};
}
} // namespace mitool::services
