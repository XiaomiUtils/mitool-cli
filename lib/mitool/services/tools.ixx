module;
#include <filesystem>
#include <string>
#include <string_view>

export module mitool.services.tools;
import mitool.core.error;

export namespace mitool::services {
enum class Tool { Adb, Fastboot };

core::Result<std::filesystem::path> ensureTool(Tool tool);
std::string utf8Path(const std::filesystem::path &path);

// Each archive is unpacked in a new private directory. No links or overwrites.
class StagingDirectory {
public:
  explicit StagingDirectory(const std::filesystem::path &parent);
  StagingDirectory(const StagingDirectory &) = delete;
  StagingDirectory &operator=(const StagingDirectory &) = delete;
  ~StagingDirectory();
  const std::filesystem::path &path() const { return path_; }
  core::Result<void> unpack(const std::filesystem::path &archive,
                            bool platformTools) const;

private:
  std::filesystem::path path_;
};
} // namespace mitool::services
