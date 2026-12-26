module;
#include <filesystem>
#include <iosfwd>
#include <string>

export module mitool.services.xiaomi;
import mitool.core.error;

export namespace mitool::services {
core::Result<void> xiaomiSideload(const std::filesystem::path &file,
                                  const std::string &serial,
                                  const std::string &targets, bool reconnect,
                                  std::ostream &log);
}
