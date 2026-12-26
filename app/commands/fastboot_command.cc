#include <algorithm>
#include <cctype>
#include <iostream>
#include <memory>
#include <print>
#include <stdexcept>
#include <string>
#include <vector>

#include "options.h"
#include "progress.h"
#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

import mitool.core.error;
import mitool.services.firmware;
import mitool.services.install;

namespace mitool::app {
namespace {
struct FastbootOptions {
  std::string query, id, serial;
  std::string output = "downloads";
  bool json = false;
  bool download = false;
  bool execute = false;
  bool wipe = false;
};
std::string lower(std::string text) {
  for (auto &ch : text)
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}

void fastboot(FastbootOptions options) {
  if (options.execute && !options.wipe)
    throw CLI::ValidationError(
        "--execute", "flash_all erases data. Confirm with --wipe-data.");
  if (options.json && options.download && options.id.empty())
    throw CLI::ValidationError("--json",
                               "Provide --id for non-interactive downloads.");
  auto catalog = services::fastbootCatalog();
  if (!catalog)
    throw std::runtime_error(catalog.error().message);
  auto &roms = *catalog;
  const auto query = lower(options.query);
  std::erase_if(roms, [&](const auto &rom) {
    return (!options.id.empty() && rom.id != options.id) ||
           !lower(rom.name + " " + rom.key + " " + rom.file).contains(query);
  });
  if (roms.empty())
    throw std::runtime_error("No matching Fastboot package");
  nlohmann::json result = nlohmann::json::array();
  for (const auto &rom : roms) {
    if (options.json)
      result.push_back({{"id", rom.id},
                        {"name", rom.name},
                        {"key", rom.key},
                        {"file", rom.file},
                        {"url", rom.url}});
    else
      std::println("{:>6}  {}\n        {}", rom.id, rom.name, rom.file);
  }
  if (options.download || options.execute) {
    if (options.id.empty()) {
      std::cerr << "Select a package ID (empty cancels): " << std::flush;
      if (!std::getline(std::cin, options.id) || options.id.empty())
        throw std::runtime_error("Download cancelled");
    }
    std::erase_if(roms, [&](const auto &rom) { return rom.id != options.id; });
    if (roms.size() != 1)
      throw std::runtime_error("Select one valid package ID from this list");
    auto &rom = roms.front();
    auto path = fromUtf8(options.output) / rom.file;
    {
      ProgressPrinter progress;
      auto saved =
          services::downloadAsset(rom.url, path, [&](auto now, auto size) {
            if (!options.json)
              progress.update(now, size);
          });
      if (!saved)
        throw std::runtime_error(saved.error().message);
    }
    if (options.json)
      result[0]["path"] = toUtf8(path);
    else
      std::println("Downloaded {}", toUtf8(path));
    if (options.execute) {
      services::InstallRequest request{};
      request.firmware_path = path;
      request.mode = services::InstallMode::Fastboot;
      request.serial = options.serial;
      request.wipeData = options.wipe;
      auto status = services::installFirmware(request);
      if (!status)
        throw std::runtime_error(status.error().message);
      std::println("flash_all completed. Check the device.");
    }
  }
  if (options.json)
    std::println("{}", result.dump(2));
}
} // namespace

void registerFastbootCommand(CLI::App &app) {
  auto *cmd = app.add_subcommand(
      "fastboot", "Browse the official Xiaomi Fastboot catalogue");
  auto options = std::make_shared<FastbootOptions>();
  cmd->add_option("--search", options->query,
                  "Model, codename, build or region")
      ->check(nonEmpty);
  auto *id =
      cmd->add_option("--id", options->id, "Select a package by catalogue ID")
          ->check(nonEmpty);
  auto *json =
      cmd->add_flag("--json", options->json, "Print matching packages as JSON");
  cmd->add_flag("--download", options->download,
                "Download selected TGZ (prompts for an ID if omitted)");
  cmd->add_option("-o,--output-dir", options->output,
                  "Download directory (default: downloads)")
      ->check(nonEmpty);
  auto *serial =
      cmd->add_option("--serial", options->serial, "Target Fastboot serial")
          ->check(nonEmpty);
  auto *wipe = cmd->add_flag("--wipe-data", options->wipe,
                             "Confirm flash_all may erase all user data")
                   ->disable_flag_override();
  auto *send =
      cmd->add_flag(
             "--execute", options->execute,
             "Download, extract and run the selected ROM's flash_all script")
          ->disable_flag_override()
          ->needs(serial)
          ->needs(id)
          ->needs(wipe)
          ->excludes(json);
  serial->needs(send);
  wipe->needs(send);
  cmd->callback([options] { fastboot(*options); });
}
} // namespace mitool::app
