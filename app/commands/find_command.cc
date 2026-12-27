#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <memory>
#include <print>
#include <stdexcept>
#include <string>

#include "options.h"
#include "progress.h"
#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

import mitool.app.service_io;
import mitool.core.error;
import mitool.core.types;
import mitool.services.firmware;
import mitool.services.adb;

namespace {

struct FindOptions {
  std::string device;
  std::string os_version;
  std::string serial;
  std::string directory = "rom_downloads";
  bool connected = false;
  bool download = false;
  bool json = false;
};

void printUpdateInfo(const mitool::core::UpdateInfo &info) {
  constexpr const char *separator =
      "├─────────────────────────────────────────────────────────────────";

  std::println(
      "┌─────────────────────────────────────────────────────────────────");
  std::println("│  Xiaomi OTA — Update Information");
  std::println("{}", separator);
  std::println("│  Device          :  {}", info.device);
  std::println("│  Current ROM     :  {}", info.current_rom);
  std::println("│  Latest ROM      :  {}", info.latest_rom);
  std::println("│  Android version :  {}", info.android_ver);
  std::println("│  File size       :  {}", info.file_size);
  std::println("│  Applicable from :  {}", info.applicable_from);
  std::println("│  MD5             :  {}", info.md5);
  std::println("{}", separator);
  std::println("│  Changelog:");
  for (std::size_t i = 0; i < info.changelog.size(); ++i) {
    std::println("│    {}. {}", i + 1, info.changelog[i]);
  }
  std::println(
      "└─────────────────────────────────────────────────────────────────");
}

std::string downloadUpdate(const mitool::core::UpdateInfo &info,
                           const FindOptions &options) {
  mitool::app::ProgressPrinter progress;
  const auto downloaded = mitool::services::downloadFirmware(
      info, mitool::app::fromUtf8(options.directory),
      [&](std::int64_t now, std::int64_t total) {
        if (!options.json) {
          progress.update(now, total);
        }
      });
  if (!downloaded) {
    throw std::runtime_error(downloaded.error().message);
  }
  return mitool::app::toUtf8(*downloaded);
}

void runFind(FindOptions options) {
  if (options.connected) {
    const auto build = mitool::services::readDeviceBuild(
        options.serial, mitool::app::terminalCallbacks());
    if (!build) {
      throw std::runtime_error(build.error().message);
    }
    options.device = build->device;
    options.os_version = build->version;
  } else if (options.device.empty() || options.os_version.empty()) {
    throw CLI::ValidationError(
        "find", "Specify --device and --os-version, or --connected");
  }
  std::ranges::transform(options.device, options.device.begin(),
                         [](unsigned char ch) { return std::tolower(ch); });
  const auto info =
      mitool::services::findLatestUpdate(options.device, options.os_version);
  if (!info) {
    throw std::runtime_error(info.error().message);
  }
  if (!options.json) {
    printUpdateInfo(*info);
  }
  const auto path = options.download ? downloadUpdate(*info, options) : "";
  if (options.json) {
    nlohmann::json result = {
        {"device", info->device},
        {"current_rom", info->current_rom},
        {"latest_rom", info->latest_rom},
        {"android_version", info->android_ver},
        {"file_size", info->file_size},
        {"applicable_from", info->applicable_from},
        {"md5", info->md5},
        {"file_name", info->file_name.substr(0, info->file_name.find('?'))},
        {"changelog", info->changelog},
        {"urls", mitool::services::downloadUrls(*info)}};
    if (options.download) {
      result["path"] = path;
    }
    std::println("{}", result.dump(2));
  } else if (options.download) {
    std::println("[INFO] Verified firmware: {}", path);
  }
}

} // namespace

namespace mitool::app {

void registerFindCommand(CLI::App &app) {
  auto *cmd =
      app.add_subcommand("find", "Find the latest available OTA update");
  auto options = std::make_shared<FindOptions>();
  auto *device = cmd->add_option("--device", options->device, "Device codename")
                     ->check(nonEmpty);
  auto *version = cmd->add_option("--os-version", options->os_version,
                                  "Installed OS version")
                      ->check(nonEmpty);
  auto *connected = cmd->add_flag("--connected", options->connected,
                                  "Read codename and version via ADB")
                        ->excludes(device)
                        ->excludes(version);
  cmd->add_option("--serial", options->serial, "Select a connected ADB device")
      ->needs(connected)
      ->check(nonEmpty);
  auto *download = cmd->add_flag("--download", options->download,
                                 "Download and verify the update");
  cmd->add_option("-o,--output-dir", options->directory,
                  "Destination (default: rom_downloads)")
      ->needs(download)
      ->check(nonEmpty);
  cmd->add_flag("--json", options->json,
                "Print machine-readable metadata and HTTPS links");
  cmd->callback([options]() { runFind(*options); });
}

} // namespace mitool::app
