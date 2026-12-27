// Exercises the public API without linking the CLI. The Python fixture supplies
// a local package and a fake adb on an isolated PATH.
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

import mitool.core.error;
import mitool.services.install;

int main() {
  using namespace mitool::services;
  if (!std::getenv("TEST_ADB_OUTPUT"))
    return 1;
  InstallRequest request{};
  request.firmware_path = "test.zip";
  request.mode = InstallMode::Xiaomi;
  request.serial = "ABC";
  request.reconnect = true;
  const auto missing = installFirmware(request);
  if (missing ||
      missing.error().code != mitool::core::ErrorCode::InvalidArgument)
    return 2;

  request.mode = InstallMode::Recovery;
  request.reconnect = false;
  if (!installFirmware(request))
    return 3;

  std::string diagnostics, output, errors;
  ServiceCallbacks callbacks;
  callbacks.onMessage = [&](MessageKind kind, std::string_view chunk) {
    switch (kind) {
    case MessageKind::Diagnostic:
      diagnostics += chunk;
      break;
    case MessageKind::ToolStdout:
      output += chunk;
      break;
    case MessageKind::ToolStderr:
      errors += chunk;
      break;
    }
  };
  if (!installFirmware(request, callbacks))
    return 4;
  if (!diagnostics.contains("test.zip") ||
      diagnostics.contains("ABC\tsideload") ||
      !output.contains("transfer-out") || output.contains("ABC\tsideload") ||
      !errors.contains("transfer-err"))
    return 5;

  callbacks.onMessage = [](MessageKind, std::string_view) {
    throw std::runtime_error("Observer unavailable");
  };
  if (!installFirmware(request, callbacks))
    return 6;
}
