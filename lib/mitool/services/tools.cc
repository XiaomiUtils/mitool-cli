module;

#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <uv.h>
#ifndef _WIN32
#include <unistd.h>
#endif

module mitool.services.tools;
import mitool.core.error;
import mitool.services.firmware;
import mitool.utils.hash_verifier;

namespace fs = std::filesystem;

namespace {
using namespace mitool::core;
#if defined(_WIN32)
constexpr char platform[] = "win";
constexpr char sha[] =
    "89d108360a3bf2924d3bea837239edaccc22fd6ff5befd3787c4348a9fe4f09d";
constexpr char pathSeparator = ';';
#elif defined(__APPLE__)
constexpr char platform[] = "darwin";
constexpr char sha[] =
    "df21339b9371fef9b19264404338dc686f59a88a1dce634b963da344909001d6";
constexpr char pathSeparator = ':';
#elif defined(__linux__)
constexpr char platform[] = "linux";
constexpr char sha[] =
    "214548146cadb2ca3508143d8a1d4be4c59de5bb837253e3ede89ed74cf450d1";
constexpr char pathSeparator = ':';
#endif

bool executable(const fs::path &file) {
  std::error_code ec;
  if (!fs::is_regular_file(file, ec))
    return false;
#ifdef _WIN32
  return true;
#else
  return access(file.c_str(), X_OK) == 0;
#endif
}

std::unexpected<Error> fail(std::string text) {
  return std::unexpected(Error{ErrorCode::IoError, std::move(text)});
}

fs::path relativeEntry(const char *entry) {
  if (!entry || !*entry)
    return {};
  std::string_view name(entry);
  if (name.starts_with('/') || name.find_first_of("\\:\r\n") != name.npos)
    return {};
  fs::path result;
  while (!name.empty()) {
    const auto next = name.find('/');
    const auto part = name.substr(0, next);
    if (part != "." && !part.empty()) {
      if (part == ".." || part.ends_with('.') || part.ends_with(' '))
        return {};
#ifdef _WIN32
      auto base = std::string(part.substr(0, part.find('.')));
      for (auto &ch : base)
        if (ch >= 'a' && ch <= 'z')
          ch -= 32;
      if (base == "CON" || base == "PRN" || base == "NUL" || base == "AUX" ||
          (base.size() == 4 &&
           (base.starts_with("COM") || base.starts_with("LPT"))))
        return {};
#endif
      result /= std::u8string(part.begin(), part.end());
    }
    if (next == name.npos)
      break;
    name.remove_prefix(next + 1);
  }
  return result;
}
} // namespace

namespace mitool::services {
std::string utf8Path(const fs::path &path) {
  const auto data = path.u8string();
  return {data.begin(), data.end()};
}

StagingDirectory::StagingDirectory(const fs::path &parent) {
  fs::create_directories(parent);
  const auto pattern = utf8Path(fs::absolute(parent) / ".mitool-XXXXXX");
  uv_fs_t operation{};
  const auto status =
      uv_fs_mkdtemp(nullptr, &operation, pattern.c_str(), nullptr);
  if (status >= 0) {
    std::string_view actual(operation.path);
    path_ = std::u8string(actual.begin(), actual.end());
  }
  uv_fs_req_cleanup(&operation);
  if (status < 0)
    throw std::runtime_error(std::string("Cannot create working directory: ") +
                             uv_strerror(status));
}

StagingDirectory::~StagingDirectory() {
  std::error_code ignored;
  fs::remove_all(path_, ignored);
}

core::Result<void> StagingDirectory::unpack(const fs::path &file,
                                            bool platformTools) const {
  std::unique_ptr<archive, decltype(&archive_read_free)> reader(
      archive_read_new(), &archive_read_free);
  auto *ar = reader.get();
  if (!ar)
    return fail("Cannot initialize archive reader");
  if (platformTools) {
    archive_read_support_format_zip_seekable(ar);
  } else {
    archive_read_support_filter_gzip(ar);
    archive_read_support_format_tar(ar);
  }
#ifdef _WIN32
  const auto opened = archive_read_open_filename_w(ar, file.c_str(), 65536);
#else
  const auto opened = archive_read_open_filename(ar, file.c_str(), 65536);
#endif
  if (opened != ARCHIVE_OK)
    return fail("Cannot open archive for extraction");
  archive_entry *entry = nullptr;
  std::uint64_t remaining = platformTools ? (256ULL << 20) : (128ULL << 30);
  std::array<char, 65536> buffer;
  for (int i = 0;; ++i) {
    const auto status = archive_read_next_header(ar, &entry);
    if (status == ARCHIVE_EOF)
      break;
    if (status != ARCHIVE_OK || i >= 100000)
      return fail("Invalid or oversized archive");
    const auto type = archive_entry_filetype(entry);
    if (archive_entry_hardlink(entry) || archive_entry_symlink(entry) ||
        (type != AE_IFDIR && type != AE_IFREG))
      return fail("Links and special archive entries are not supported");
    const auto raw = archive_entry_pathname(entry);
    if (type == AE_IFDIR && raw &&
        (std::string_view(raw) == "./" || std::string_view(raw) == "."))
      continue;
    const auto name = relativeEntry(raw);
    if (name.empty())
      return fail("Unsafe archive path");
    const auto dest = path_ / name;
    if (type == AE_IFDIR) {
      fs::create_directories(dest);
      continue;
    }
    fs::create_directories(dest.parent_path());
    std::ofstream out(dest, std::ios::binary | std::ios::noreplace);
    if (!out)
      return fail("Cannot create file or duplicate archive entry: " +
                  utf8Path(name));
    for (;;) {
      const auto count = archive_read_data(ar, buffer.data(), buffer.size());
      if (count < 0 || static_cast<std::uint64_t>(count) > remaining)
        return fail("Damaged archive or extraction limit reached at " +
                    utf8Path(name));
      if (!count)
        break;
      remaining -= count;
      if (!out.write(buffer.data(), count))
        return fail("Write failed: " + utf8Path(name));
    }
    out.close();
    if (!out)
      return fail("Failed to close " + utf8Path(name));
#ifndef _WIN32
    if (archive_entry_perm(entry) & 0111)
      fs::permissions(dest, fs::perms::owner_exec, fs::perm_options::add);
#endif
  }
  if (archive_read_close(ar) != ARCHIVE_OK)
    return fail("Archive read failed");
  return {};
}

core::Result<fs::path> ensureTool(Tool tool) {
  std::string name = tool == Tool::Adb ? "adb" : "fastboot";
#ifdef _WIN32
  name += ".exe";
#endif
  std::array<char, 65536> env;
  auto size = env.size();
  if (uv_os_getenv("PATH", env.data(), &size) == 0) {
    std::istringstream paths(env.data());
    for (std::string dir; std::getline(paths, dir, pathSeparator);) {
      if (dir.empty())
        continue;
      const auto candidate =
          fs::path(std::u8string(dir.begin(), dir.end())) / name;
      if (executable(candidate))
        return fs::absolute(candidate);
    }
  }
  const auto local = fs::absolute("tools/adb");
  if (executable(local / name))
    return local / name;
  if (fs::exists(local))
    return fail("Incomplete tools/adb directory. Install platform-tools on "
                "PATH or move the incomplete directory.");
  const auto archiveName =
      std::string("platform-tools_r37.0.3-") + platform + ".zip";
  const auto package = fs::path("downloads") / archiveName;
  if (!fs::exists(package)) {
    const auto saved = downloadAsset(
        "https://dl.google.com/android/repository/" + archiveName, package);
    if (!saved)
      return std::unexpected(saved.error());
  }
  auto digest = utils::computeSha256(package);
  if (!digest)
    return std::unexpected(digest.error());
  if (*digest != sha)
    return fail("Platform-tools SHA-256 mismatch. Remove " + utf8Path(package) +
                " and retry.");
  StagingDirectory staging(local.parent_path());
  auto unpack = staging.unpack(package, true);
  if (!unpack)
    return std::unexpected(unpack.error());
  const auto root = staging.path() / "platform-tools";
#ifndef _WIN32
  for (const auto *binary : {"adb", "fastboot"}) {
    fs::permissions(root / binary, fs::perms::owner_exec,
                    fs::perm_options::add);
  }
#endif
  if (!executable(root / name))
    return fail("Android platform-tools archive is incomplete");
  fs::rename(root, local);
  return local / name;
}
} // namespace mitool::services
