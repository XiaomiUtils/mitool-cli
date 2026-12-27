module;
#include <filesystem>
#include <string>

export module mitool.services.xiaomi;
import mitool.core.error;
export import mitool.services.events;

export namespace mitool::services {
core::Result<void> xiaomiSideload(const std::filesystem::path &file,
                                  const std::string &serial,
                                  const std::string &targets, bool reconnect,
                                  const ServiceCallbacks &callbacks = {});
}
