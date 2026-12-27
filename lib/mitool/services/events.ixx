module;

#include <cstdint>
#include <functional>
#include <string_view>

export module mitool.services.events;

export namespace mitool::services {

enum class MessageKind { Diagnostic, ToolStdout, ToolStderr };

struct TransferProgress {
  // Recovery can request the same block more than once.
  std::uint64_t bytesSent;
  std::uint64_t fileSize;
  std::uint32_t blockIndex;
};

// Synchronous, scoped to one call. Copy text before retaining it. Tool output
// arrives in chunks and can contain partial lines. Query results stay private.
struct ServiceCallbacks {
  std::function<void(MessageKind, std::string_view)> onMessage;
  std::function<void(TransferProgress)> onTransfer;
  // Required when reconnect is requested. Return false to cancel.
  std::function<bool()> onReconnect;

  void message(std::string_view text,
               MessageKind kind = MessageKind::Diagnostic) const noexcept {
    notify(onMessage, kind, text);
  }

  void transferred(TransferProgress progress) const noexcept {
    notify(onTransfer, progress);
  }

private:
  // Keep observer exceptions out of device writes and libuv callbacks.
  template <typename F, typename... Args>
  static void notify(const F &callback, Args... args) noexcept {
    if (callback) {
      try {
        callback(args...);
      } catch (...) {
        // Notifications are best effort. Reconnection decisions are separate.
      }
    }
  }
};

} // namespace mitool::services
