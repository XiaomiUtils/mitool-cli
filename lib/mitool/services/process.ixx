module;
#include <filesystem>
#include <string>
#include <vector>

export module mitool.services.process;
import mitool.core.error;
export import mitool.services.events;

export namespace mitool::services {
struct Command {
  std::filesystem::path program;
  std::vector<std::string> arguments;
  bool query = true;
  std::filesystem::path workingDirectory{};
  std::filesystem::path platformDirectory{};
  std::string serial{};
  bool includeStderr = false;
};
core::Result<std::string> runCommand(const Command &command,
                                     const ServiceCallbacks &callbacks = {});
} // namespace mitool::services
