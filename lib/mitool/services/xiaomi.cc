module;

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

module mitool.services.xiaomi;
import mitool.core.error;
import mitool.services.adb;
import mitool.services.firmware;
import mitool.utils.hash_verifier;

namespace {

using namespace mitool::services;
#ifdef _WIN32
struct Network {
  Network() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data))
      throw std::runtime_error("Cannot initialize Winsock");
  }
  ~Network() { WSACleanup(); }
};
using Socket = SOCKET;
constexpr Socket invalidSocket = INVALID_SOCKET;
#else
using Socket = int;
constexpr Socket invalidSocket = -1;
#endif

// A timed socket may return EINTR even with SA_RESTART. Only retry
// the interrupted system call, never a service request or a flash.
void socketError(const char *operation) {
#ifdef _WIN32
  const auto code = WSAGetLastError();
  if (code == WSAEINTR)
    return;
#else
  const int code = errno;
  if (code == EINTR)
    return;
#endif
  throw std::system_error(code, std::system_category(), operation);
}

unsigned number(std::string_view text, int base = 10) {
  unsigned n{};
  const auto [end, ec] =
      std::from_chars(text.data(), text.data() + text.size(), n, base);
  if (ec != std::errc{} || end != text.data() + text.size())
    throw std::runtime_error("Invalid numeric response from ADB or recovery");
  return n;
}

unsigned adbPort() {
  const char *port = std::getenv("ANDROID_ADB_SERVER_PORT");
  const auto value = port ? number(port) : 5037;
  if (!value || value > 65535 || std::getenv("ADB_SERVER_SOCKET") ||
      std::getenv("ANDROID_ADB_SERVER_ADDRESS"))
    throw std::runtime_error("Xiaomi sideload requires a local ADB server. Use "
                             "ANDROID_ADB_SERVER_PORT for a custom port.");
  return value;
}

// ADB smart socket. Select the serial on every connection before opening
// a device service. Never print the service string, which can carry Validate.
class Channel {
  Socket socket_ = invalidSocket;

public:
  Channel() = default;
  Channel(const Channel &) = delete;
  Channel &operator=(const Channel &) = delete;
  ~Channel() {
    if (socket_ == invalidSocket)
      return;
#ifdef _WIN32
    closesocket(socket_);
#else
    close(socket_);
#endif
  }

  void open(const std::string &serial, const std::string &service,
            bool transfer = false) {
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(static_cast<unsigned short>(adbPort()));
    socket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_ == invalidSocket ||
        connect(socket_, reinterpret_cast<sockaddr *>(&local), sizeof(local)) !=
            0)
      throw std::runtime_error("Cannot connect to local ADB server");
#ifdef _WIN32
    const DWORD timeout = transfer ? 300000 : 15000;
#else
    const timeval timeout{transfer ? 300 : 15, 0};
#endif
    for (int option : {SO_RCVTIMEO, SO_SNDTIMEO}) {
      if (setsockopt(socket_, SOL_SOCKET, option,
                     reinterpret_cast<const char *>(&timeout),
                     sizeof(timeout)) != 0)
        throw std::runtime_error("Cannot configure ADB timeout");
    }
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled));
#endif
    request("host:transport:" + serial, "ADB transport selection");
    request(service, transfer ? "Xiaomi sideload-host" : service);
  }

  void write(std::string_view data) {
    while (!data.empty()) {
#ifdef MSG_NOSIGNAL
      constexpr int flags = MSG_NOSIGNAL;
#else
      constexpr int flags = 0;
#endif
      const auto sent =
          send(socket_, data.data(), static_cast<int>(data.size()), flags);
      if (sent < 0) {
        socketError("Sending ADB data");
        continue;
      }
      if (!sent)
        throw std::runtime_error("ADB socket closed while sending data");
      data.remove_prefix(sent);
    }
  }

  std::string read(int length) {
    std::string out(length, '\0');
    for (int pos = 0; pos < length;) {
      const auto n = recv(socket_, out.data() + pos, length - pos, 0);
      if (n < 0) {
        socketError("Receiving ADB data");
        continue;
      }
      if (!n)
        throw std::runtime_error(std::format(
            "ADB closed the connection after {} of {} bytes while reading {}",
            pos, length, length == 4 ? "service status" : "a block request"));
      pos += static_cast<int>(n);
    }
    return out;
  }

  void request(const std::string &value, const std::string &label) {
    if (value.size() > 0xffff)
      throw std::runtime_error("ADB service name too long");
    write(std::format("{:04x}{}", value.size(), value));
    if (read(4) != "OKAY")
      throw std::runtime_error(label + " rejected by ADB or recovery");
  }

  std::string property() {
    std::string text;
    while (text.size() < 512) {
      char c;
      const auto n = recv(socket_, &c, 1, 0);
      if (n < 0) {
        socketError("Reading recovery property");
        continue;
      }
      if (!n || c == '\0' || c == '\n' || c == '\r')
        break;
      if (c < ' ' || c > '~')
        throw std::runtime_error("Invalid recovery property");
      text += c;
    }
    if (text.empty() || text.size() >= 512)
      throw std::runtime_error("Missing or oversized recovery property");
    return text;
  }
};

RecoveryIdentity identity(const std::string &serial,
                          const ServiceCallbacks &callbacks) {
  const auto get = [&](const char *name) {
    callbacks.message(std::format("Reading {}\n", name));
    Channel channel;
    channel.open(serial, name);
    return channel.property();
  };
  RecoveryIdentity device;
  device.device = get("getdevice:");
  device.version = get("getversion:");
  device.sn = get("getsn:");
  device.codebase = get("getcodebase:");
  device.branch = get("getbranch:");
  device.language = get("getlanguage:");
  device.region = get("getregion:");
  const auto zone = number(get("getromzone:"));
  if (zone > 2147483647U)
    throw std::runtime_error("Invalid recovery zone");
  device.zone = static_cast<int>(zone);
  return device;
}

void transfer(const std::filesystem::path &file, const std::string &serial,
              const std::string &validation,
              const ServiceCallbacks &callbacks) {
  std::ifstream input(file, std::ios::binary);
  const auto size = std::filesystem::file_size(file);
  if (!input || !size)
    throw std::runtime_error("Cannot read sideload package");
  std::array<char, 65536> block;
  Channel channel;
  callbacks.message(
      std::format("Opening Xiaomi sideload-host ({} bytes)\n", size));
  channel.open(
      serial,
      std::format("sideload-host:{}:{}:{}:0", size, block.size(), validation),
      true);
  std::uint64_t total = 0;
  for (;;) {
    auto message = channel.read(8);
    if (message == "DONEDONE" && total > 0)
      break;
    if (message == "FAILFAIL")
      throw std::runtime_error("Recovery reported FAILFAIL");
    if (message.find_first_not_of("0123456789") != message.npos)
      throw std::runtime_error("Unexpected sideload status from recovery");
    const auto index = number(message);
    const auto offset = std::uint64_t(index) * block.size();
    if (offset >= size)
      throw std::runtime_error("Recovery requested a block past EOF");
    const auto length = std::min<std::uint64_t>(block.size(), size - offset);
    input.seekg(static_cast<std::streamoff>(offset));
    if (!input.read(block.data(), static_cast<std::streamsize>(length)))
      throw std::runtime_error("Cannot read requested firmware block");
    channel.write({block.data(), static_cast<std::size_t>(length)});
    total += length;
    callbacks.transferred({total, size, index});
  }
  callbacks.message(
      std::format("Transfer complete, {} bytes requested\n", total));
}
} // namespace

namespace mitool::services {
core::Result<void> xiaomiSideload(const std::filesystem::path &file,
                                  const std::string &serial,
                                  const std::string &targets, bool reconnect,
                                  const ServiceCallbacks &callbacks) {
  if (reconnect && !callbacks.onReconnect)
    return std::unexpected(core::Error{core::ErrorCode::InvalidArgument,
                                       "Reconnection requires a callback"});
  try {
#ifdef _WIN32
    Network network;
#endif
    if (auto ready = checkSideload(serial, callbacks); !ready)
      return ready;
    const auto phone = identity(serial, callbacks);
    if (!targets.empty()) {
      bool match = false;
      std::istringstream names(targets);
      for (std::string name; std::getline(names, name, '|');)
        if (!name.empty() &&
            (phone.device == name || phone.device.starts_with(name + "_")))
          match = true;
      if (!match)
        throw std::runtime_error(
            "Mi Assistant device does not match OTA metadata");
    }
    callbacks.message(std::format("Hashing package for {} running {}\n",
                                  phone.device, phone.version));
    auto digest = utils::computeMd5(file);
    if (!digest)
      return std::unexpected(digest.error());
    callbacks.message(std::format(
        "Requesting package authorization from Xiaomi, MD5 {}\n", *digest));
    auto validation = requestValidation(phone, *digest);
    if (!validation)
      return std::unexpected(validation.error());
    if (reconnect) {
      bool confirmed;
      try {
        confirmed = callbacks.onReconnect();
      } catch (...) {
        throw std::runtime_error("Reconnect callback failed");
      }
      if (!confirmed)
        throw std::runtime_error("Reconnect cancelled");
    }
    if (auto ready = checkSideload(serial, callbacks); !ready)
      return ready;
    transfer(file, serial, *validation, callbacks);
    return {};
  } catch (const std::exception &e) {
    return std::unexpected(core::Error{core::ErrorCode::DeviceError, e.what()});
  }
}
} // namespace mitool::services
