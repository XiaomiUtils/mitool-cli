module;
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

export module mitool.services.process;
import mitool.core.error;

export namespace mitool::services {
struct Command {
  std::filesystem::path program;
  std::vector<std::string> arguments;
  std::ostream *log = nullptr;
  bool query = true;
  std::filesystem::path workingDirectory{};
  std::filesystem::path platformDirectory{};
  std::string serial{};
  bool includeStderr = false;
};
core::Result<std::string> runCommand(const Command &command);
} // namespace mitool::services
