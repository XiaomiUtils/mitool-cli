module;

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

export module mitool.app.service_io;

import mitool.core.error;
import mitool.services.install;

namespace mitool::app {

export services::ServiceCallbacks
terminalCallbacks(std::ostream *log = nullptr) {
  services::ServiceCallbacks callbacks;
  callbacks.onMessage = [log](services::MessageKind kind,
                              std::string_view text) {
    if (log)
      log->write(text.data(), static_cast<std::streamsize>(text.size()))
          .flush();
    if (kind != services::MessageKind::Diagnostic) {
      std::fwrite(text.data(), 1, text.size(), stderr);
      std::fflush(stderr);
    }
  };
  return callbacks;
}

// Both CLI entry points use the same log policy and reconnect prompt.
export void installWithLog(const services::InstallRequest &request) {
  std::error_code ec;
  std::filesystem::create_directories("logs", ec);
  if (ec)
    throw std::runtime_error("Cannot create logs directory: " + ec.message());
  const auto stamp =
      std::chrono::system_clock::now().time_since_epoch().count();
  const auto path = std::format("logs/install-{}.log", stamp);
  std::ofstream log(path, std::ios::noreplace);
  if (!log)
    throw std::runtime_error("Cannot open installation log: " + path);
  std::cerr << "Installation log: " << path << '\n';

  auto callbacks = terminalCallbacks(&log);
  callbacks.onReconnect = [] {
    std::cerr << "Re-enter Mi Assistant on the same device, then press Enter. "
              << std::flush;
    std::string line;
    return std::cerr && std::getline(std::cin, line);
  };
  std::uint64_t lastMiB = 0;
  callbacks.onTransfer = [&](services::TransferProgress progress) {
    const auto mib = progress.bytesSent / (1024 * 1024);
    if (mib >= lastMiB + 16) {
      lastMiB = mib;
      log << std::format("Sent {} bytes, last block {:08}\n",
                         progress.bytesSent, progress.blockIndex)
          << std::flush;
      std::cerr << "\rSent " << mib << " MiB" << std::flush;
    }
  };

  const auto result = services::installFirmware(request, callbacks);
  if (lastMiB)
    std::cerr << '\n';
  if (result)
    log << "\nCommand completed. Check the device for the final result.\n";
  else
    log << "\nERROR: " << result.error().message << '\n';
  log.close();
  if (!log)
    std::cerr << "Warning: could not finish writing " << path << '\n';
  if (!result)
    throw std::runtime_error(result.error().message + " (see " + path + ")");
}

} // namespace mitool::app
