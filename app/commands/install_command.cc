#include <map>
#include <memory>
#include <print>
#include <stdexcept>
#include <string>

#include "options.h"
#include <CLI/CLI.hpp>

import mitool.core.error;
import mitool.services.adb;
import mitool.services.install;

namespace {

using mitool::services::InstallMode;

struct InstallOptions {
  mitool::services::InstallRequest request;
  std::string file;
  bool execute = false;
};

void runInstall(InstallOptions &options) {
  auto &request = options.request;
  request.firmware_path = mitool::app::fromUtf8(options.file);
  if (options.execute) {
    auto result = mitool::services::installFirmware(request);
    if (!result) {
      throw std::runtime_error(result.error().message);
    }
    std::println(
        "Transfer finished. Check the installation result on the device.");
    return;
  }
  const auto info = mitool::services::inspectFirmware(request);
  if (!info) {
    throw std::runtime_error(info.error().message);
  }
  std::println("Package: {}", info->mode == InstallMode::Recovery
                                  ? "Recovery ZIP"
                                  : "Fastboot TAR");
  if (!info->devices.empty()) {
    std::println("Target devices: {}", info->devices);
  }
  if (!info->build.empty()) {
    std::println("Target build: {}", info->build);
  }
  std::println("MD5: {}",
               request.expected_md5.empty() ? "not checked" : "matches");
  std::println("Dry run. No device was contacted.");
}

void runDevices() {
  const auto devices = mitool::services::listDevices();
  if (!devices) {
    throw std::runtime_error(devices.error().message);
  }
  if (devices->empty()) {
    std::println("No ADB devices found.");
    return;
  }
  std::println("{:<24} STATE", "SERIAL");
  for (const auto &device : *devices) {
    std::println("{:<24} {}", device.serial, device.state);
  }
}

} // namespace

namespace mitool::app {

void registerInstallCommand(CLI::App &app) {
  app.add_subcommand("devices", "List ADB devices and their states")
      ->callback(runDevices);

  auto *cmd = app.add_subcommand(
      "install",
      "Inspect a ROM or run Xiaomi sideload, standard recovery or Fastboot");
  auto options = std::make_shared<InstallOptions>();
  auto &request = options->request;
  const std::map<std::string, InstallMode> modes{
      {"auto", InstallMode::Auto},
      {"recovery", InstallMode::Recovery},
      {"fastboot", InstallMode::Fastboot},
      {"xiaomi", InstallMode::Xiaomi},
  };
  cmd->add_option("--file", options->file, "Path to firmware ZIP or TAR/TGZ")
      ->required();
  cmd->add_option("--md5", request.expected_md5, "Expected MD5")
      ->check(nonEmpty);
  cmd->add_option("--mode", request.mode,
                  "auto selects Xiaomi for ZIP. recovery uses standard ADB")
      ->transform(CLI::CheckedTransformer(modes, CLI::ignore_case));
  cmd->add_option("--device", request.device,
                  "Require a codename in OTA pre-device metadata")
      ->check(nonEmpty);
  auto *dry = cmd->add_flag("--dry-run", "Only inspect the package (default)");
  auto *serial = cmd->add_option("--serial", request.serial, "Target serial")
                     ->check(nonEmpty);
  auto *execute = cmd->add_flag("--execute", options->execute,
                                "Flash the selected device. Xiaomi mode sends "
                                "device info and ROM MD5 to Xiaomi")
                      ->disable_flag_override()
                      ->needs(serial)
                      ->excludes(dry);
  serial->needs(execute);
  cmd->add_flag("--wipe-data", request.wipeData,
                "Confirm data erasure by Fastboot flash_all")
      ->disable_flag_override()
      ->needs(execute);
  cmd->add_flag("--reconnect", request.reconnect,
                "Wait for re-entry into Mi Assistant after validation")
      ->disable_flag_override()
      ->needs(execute);
  cmd->callback([options]() { runInstall(*options); });
}

} // namespace mitool::app
