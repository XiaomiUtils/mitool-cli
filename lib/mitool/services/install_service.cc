module;

#include <array>
#include <chrono>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <archive.h>
#include <archive_entry.h>

module mitool.services.install;

import mitool.core.error;
import mitool.services.adb;
import mitool.services.process;
import mitool.services.tools;
import mitool.services.xiaomi;
import mitool.utils.hash_verifier;

namespace {

using mitool::core::Error;
using mitool::core::ErrorCode;
using mitool::core::Result;
using mitool::services::InstallMode;
using mitool::services::PackageInfo;
using Reader = std::unique_ptr<archive, decltype(&archive_read_free)>;

std::unexpected<Error> invalid(std::string message) {
  return std::unexpected(Error{ErrorCode::InvalidPackage, std::move(message)});
}

Result<void> readMetadata(archive *reader, PackageInfo &info) {
  // Never allocate based on an untrusted entry size.
  std::string data;
  std::array<char, 4096> chunk;
  for (;;) {
    const auto count = archive_read_data(reader, chunk.data(), chunk.size());
    if (count < 0 || data.size() + count > 64 * 1024) {
      return invalid("Unreadable or oversized OTA metadata");
    }
    if (!count) {
      break;
    }
    data.append(chunk.data(), count);
  }

  std::istringstream lines(data);
  std::string line;
  while (std::getline(lines, line)) {
    if (line.ends_with('\r')) {
      line.pop_back();
    }
    if (line.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "0123456789-_.=|:/+, ") != std::string::npos) {
      continue;
    }
    if (line.starts_with("pre-device=")) {
      if (!info.devices.empty()) {
        return invalid("Duplicate pre-device in OTA metadata");
      }
      info.devices = line.substr(11);
    } else if (line.starts_with("post-build-incremental=")) {
      info.build = line.substr(23);
    }
  }
  return {};
}

Result<PackageInfo> inspectArchive(const std::filesystem::path &path) {
  Reader reader(archive_read_new(), &archive_read_free);
  if (!reader) {
    return invalid("Cannot initialize archive reader");
  }
  auto *ar = reader.get();
  archive_read_support_filter_gzip(ar);
  archive_read_support_format_zip_seekable(ar);
  archive_read_support_format_tar(ar);
#ifdef _WIN32
  const auto opened = archive_read_open_filename_w(ar, path.c_str(), 65536);
#else
  const auto opened = archive_read_open_filename(ar, path.c_str(), 65536);
#endif
  if (opened != ARCHIVE_OK) {
    return invalid("Cannot open package as a Recovery ZIP or Fastboot TAR/TGZ");
  }

  PackageInfo info{};
  bool metadata = false;
  bool payload = false;
  bool updater = false;
  bool images = false;
  bool script = false;
  archive_entry *entry = nullptr;
  for (int count = 0;; ++count) {
    const auto status = archive_read_next_header(ar, &entry);
    if (status == ARCHIVE_EOF) {
      break;
    }
    if (status != ARCHIVE_OK || count >= 100000) {
      return invalid("Corrupt archive or too many entries");
    }
    if (archive_entry_filetype(entry) != AE_IFREG ||
        archive_entry_size(entry) <= 0 || !archive_entry_pathname(entry)) {
      continue;
    }
    const std::string_view name = archive_entry_pathname(entry);
    if ((archive_format(ar) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP) {
      if (archive_entry_is_encrypted(entry) > 0) {
        return invalid("Encrypted ZIP entries are unsupported");
      }
      if (name == "META-INF/com/android/metadata") {
        if (metadata) {
          return invalid("Duplicate OTA metadata entry");
        }
        metadata = true;
        if (auto result = readMetadata(ar, info); !result) {
          return std::unexpected(result.error());
        }
      }
      payload |= name == "payload.bin";
      updater |= name == "META-INF/com/google/android/update-binary";
    } else {
      const auto base = name.substr(name.rfind('/') + 1);
      images |= (name.starts_with("images/") || name.contains("/images/")) &&
                base.ends_with(".img");
      script |= base == "flash_all.sh" || base == "flash_all.bat";
    }
  }
  if (payload || updater) {
    info.mode = InstallMode::Recovery;
  } else if (images && script) {
    info.mode = InstallMode::Fastboot;
  } else {
    return invalid(
        "No OTA payload, recovery updater or Fastboot image set found");
  }
  return info;
}

} // namespace

namespace mitool::services {

core::Result<PackageInfo> inspectFirmware(const InstallRequest &request) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(request.firmware_path, ec)) {
    return std::unexpected(core::Error{core::ErrorCode::IoError,
                                       "Expected a readable firmware file"});
  }
  if (!request.expected_md5.empty()) {
    if (auto result =
            utils::verifyMd5(request.firmware_path, request.expected_md5);
        !result) {
      return std::unexpected(result.error());
    }
  }

  auto info = inspectArchive(request.firmware_path);
  if (!info) {
    return info;
  }
  if (request.mode != InstallMode::Auto && request.mode != info->mode &&
      !(request.mode == InstallMode::Xiaomi &&
        info->mode == InstallMode::Recovery)) {
    return invalid("Package format does not match --mode");
  }
  if (!request.device.empty()) {
    std::istringstream devices(info->devices);
    std::string name;
    while (std::getline(devices, name, '|')) {
      if (name == request.device) {
        return info;
      }
    }
    return invalid("OTA metadata does not list the requested --device");
  }
  return info;
}

namespace {
namespace fs = std::filesystem;

core::Result<void> flashFastboot(const InstallRequest &request,
                                 std::ostream &log) {
  if (!request.wipeData)
    return invalid("flash_all erases device data. Back up first and add "
                   "--wipe-data to confirm.");
  if (request.serial.starts_with('-') ||
      request.serial.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLM"
                                       "NOPQRSTUVWXYZ0123456789._:-") !=
          std::string::npos)
    return invalid("Invalid Fastboot serial");
  log << "Extracting Fastboot package\n" << std::flush;
  StagingDirectory stage(fs::current_path());
  auto unpack = stage.unpack(request.firmware_path, false);
  if (!unpack)
    return unpack;
#ifdef _WIN32
  constexpr auto script = "flash_all.bat";
#else
  constexpr auto script = "flash_all.sh";
#endif
  fs::path directory;
  for (const auto &item : fs::recursive_directory_iterator(stage.path())) {
    if (item.path().filename() != script || !item.is_regular_file())
      continue;
    if (!directory.empty())
      return invalid("Ambiguous Fastboot package: multiple flash_all scripts");
    directory = item.path().parent_path();
  }
  if (directory.empty() || !fs::is_directory(directory / "images"))
    return invalid(std::string("Expected images/ next to ") + script);
  bool image = false;
  for (const auto &file : fs::directory_iterator(directory / "images"))
    if (file.is_regular_file() && file.path().extension() == ".img" &&
        file.file_size() > 0)
      image = true;
  if (!image || !fs::file_size(directory / script))
    return invalid("Incomplete Fastboot package");

  const auto tool = ensureTool(Tool::Fastboot);
  if (!tool)
    return std::unexpected(tool.error());
  const auto devices = runCommand({*tool, {"devices"}, &log});
  if (!devices)
    return std::unexpected(devices.error());
  std::istringstream rows(*devices);
  std::string serial, state, extra;
  // Vendor scripts may omit -s on individual commands.
  if (!(rows >> serial >> state) || serial != request.serial ||
      state != "fastboot" || (rows >> extra))
    return invalid("Connect only the selected device in Fastboot mode.");
  // Xiaomi names official ROM roots <product>[_<region>]_images_...
  // getvar is written to stderr by some platform-tools releases.
  const auto folder = utf8Path(directory.filename());
  if (folder.contains("_images_")) {
    Command query{*tool, {"-s", request.serial, "getvar", "product"}, &log};
    query.includeStderr = true;
    const auto product = runCommand(query);
    if (!product)
      return std::unexpected(product.error());
    std::istringstream lines(*product);
    std::string line, code;
    while (std::getline(lines, line)) {
      if (auto pos = line.find("product:"); pos != std::string::npos) {
        std::istringstream value(line.substr(pos + 8));
        value >> code;
        break;
      }
    }
    log << "Fastboot product: " << code << '\n';
    if (code.empty() || !folder.starts_with(code + "_"))
      return invalid(
          "Fastboot product does not match the Xiaomi package directory");
  }
  log << "Running " << script << " in " << utf8Path(directory) << '\n'
      << std::flush;
#ifdef _WIN32
  const auto *systemRoot = std::getenv("SystemRoot");
  if (!systemRoot)
    return invalid("Missing Windows SystemRoot");
  const auto shell = fs::path(systemRoot) / "System32" / "cmd.exe";
  Command command{shell,         {"/d", "/c", script, "-s", request.serial},
                  &log,          false,
                  directory,     tool->parent_path(),
                  request.serial};
#else
  Command command{"/bin/bash",   {"./flash_all.sh", "-s", request.serial},
                  &log,          false,
                  directory,     tool->parent_path(),
                  request.serial};
#endif
  auto result = runCommand(command);
  if (!result)
    return std::unexpected(result.error());
  return {};
}

core::Result<void> execute(const InstallRequest &request, std::ostream &log) {
  if (request.serial.empty())
    return invalid("Missing target serial");
  log << "Package: " << utf8Path(request.firmware_path) << '\n' << std::flush;
  // Avoid decompressing a multi-gigabyte TGZ twice when Fastboot was explicit.
  if (request.mode == InstallMode::Fastboot ||
      (request.mode == InstallMode::Auto && request.wipeData)) {
    if (request.reconnect || !request.device.empty())
      return invalid("--reconnect and --device require a recovery ZIP");
    if (!fs::is_regular_file(request.firmware_path))
      return invalid("Expected a regular Fastboot archive");
    if (!request.expected_md5.empty()) {
      if (auto verified =
              utils::verifyMd5(request.firmware_path, request.expected_md5);
          !verified)
        return verified;
    }
    return flashFastboot(request, log);
  }
  const auto info = inspectFirmware(request);
  if (!info)
    return std::unexpected(info.error());
  if (info->mode == InstallMode::Fastboot) {
    if (request.reconnect)
      return invalid("--reconnect requires Xiaomi recovery");
    return flashFastboot(request, log);
  }
  if (request.wipeData)
    return invalid("--wipe-data is only valid for Fastboot");
  if (request.mode == InstallMode::Recovery) {
    if (request.reconnect)
      return invalid("--reconnect requires Xiaomi recovery");
    return sideload(request.firmware_path, request.serial, log);
  }
  return xiaomiSideload(request.firmware_path, request.serial, info->devices,
                        request.reconnect, log);
}
} // namespace

core::Result<void> installFirmware(const InstallRequest &request) {
  std::error_code ec;
  fs::create_directories("logs", ec);
  if (ec)
    return invalid("Cannot create logs directory: " + ec.message());
  const auto stamp =
      std::chrono::system_clock::now().time_since_epoch().count();
  const auto path = std::format("logs/install-{}.log", stamp);
  std::ofstream log(path, std::ios::noreplace);
  if (!log)
    return invalid("Cannot open installation log: " + path);
  std::cerr << "Installation log: " << path << '\n';
  core::Result<void> result;
  try {
    result = execute(request, log);
  } catch (const std::exception &error) {
    result =
        std::unexpected(core::Error{core::ErrorCode::IoError, error.what()});
  }
  if (!result) {
    log << "\nERROR: " << result.error().message << '\n';
    result.error().message += " (see " + path + ")";
  } else {
    log << "\nCommand completed. Check the device for the final result.\n";
  }
  log.flush();
  if (!log)
    std::cerr << "Warning: could not finish writing " << path << '\n';
  return result;
}
} // namespace mitool::services
