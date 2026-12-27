module;
#include <array>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <uv.h>
#include <vector>

module mitool.services.process;
import mitool.core.error;
import mitool.services.tools;

namespace {
using namespace mitool::services;
using namespace mitool::core;

std::unexpected<Error> failure(std::string text) {
  return std::unexpected(Error{ErrorCode::DeviceError, std::move(text)});
}

struct Process {
  uv_loop_t loop{};
  uv_process_t child{};
  uv_pipe_t output{}, errors{};
  uv_timer_t timer{};
  std::array<char, 16384> buffer{};
  std::string result;
  const Command *command{};
  const ServiceCallbacks *callbacks{};
  std::int64_t status = -1;
  int signal = 0;
  int error = 0;
  bool initialized = false;

  ~Process() {
    if (!initialized)
      return;
    uv_walk(
        &loop,
        [](uv_handle_t *h, void *) {
          if (!uv_is_closing(h))
            uv_close(h, nullptr);
        },
        nullptr);
    uv_run(&loop, UV_RUN_DEFAULT);
    uv_loop_close(&loop);
  }

  void stop(int reason) {
    error = reason;
    if (!uv_is_closing(reinterpret_cast<uv_handle_t *>(&child)))
      uv_process_kill(&child, SIGKILL);
    for (auto *pipe : {&output, &errors}) {
      auto *h = reinterpret_cast<uv_handle_t *>(pipe);
      if (!uv_is_closing(h))
        uv_close(h, nullptr);
    }
  }

  static void consume(uv_stream_t *stream, std::ptrdiff_t count,
                      const uv_buf_t *buf) {
    auto &self = *static_cast<Process *>(stream->loop->data);
    if (count == UV_EOF) {
      uv_close(reinterpret_cast<uv_handle_t *>(stream), nullptr);
      return;
    }
    if (count < 0) {
      self.stop(static_cast<int>(count));
      return;
    }
    if (!count)
      return;
    try {
      const bool stdoutPipe =
          stream == reinterpret_cast<uv_stream_t *>(&self.output);
      const std::string_view chunk(buf->base, static_cast<std::size_t>(count));
      if (self.command->query && (stdoutPipe || self.command->includeStderr)) {
        if (self.result.size() + chunk.size() > 65536) {
          self.stop(UV_ENOBUFS);
          return;
        }
        self.result.append(chunk);
      } else {
        self.callbacks->message(chunk, stdoutPipe ? MessageKind::ToolStdout
                                                  : MessageKind::ToolStderr);
      }
    } catch (...) {
      self.stop(UV_EIO);
    }
  }
};

// Pass the selected platform-tools directory and device to the script only.
bool scriptEnvironment(const Command &cmd, std::vector<std::string> &env) {
  uv_env_item_t *items = nullptr;
  int count = 0;
  if (uv_os_environ(&items, &count) < 0)
    return false;
  std::string path = utf8Path(cmd.platformDirectory);
  for (int i = 0; i < count; ++i) {
    std::string name = items[i].name;
    auto key = name;
#ifdef _WIN32
    for (auto &c : key)
      if (c >= 'a' && c <= 'z')
        c -= 32;
#endif
    if (key == "PATH") {
#ifdef _WIN32
      path += ';';
#else
      path += ':';
#endif
      path += items[i].value;
    } else if (key != "ANDROID_SERIAL")
      env.push_back(name + "=" + items[i].value);
  }
  uv_os_free_environ(items, count);
  env.push_back("PATH=" + path);
  env.push_back("ANDROID_SERIAL=" + cmd.serial);
  return true;
}

std::vector<char *> pointers(std::vector<std::string> &strings) {
  std::vector<char *> result;
  for (auto &text : strings)
    result.push_back(text.data());
  result.push_back(nullptr);
  return result;
}
} // namespace

namespace mitool::services {
core::Result<std::string> runCommand(const Command &cmd,
                                     const ServiceCallbacks &callbacks) {
  Process proc;
  if (int rc = uv_loop_init(&proc.loop); rc < 0)
    return failure(uv_strerror(rc));
  proc.initialized = true;
  proc.command = &cmd;
  proc.callbacks = &callbacks;
  proc.loop.data = &proc;
  uv_stdio_container_t io[3]{};
  for (int i = 1; i <= 2; ++i) {
    auto *pipe = i == 1 ? &proc.output : &proc.errors;
    if (int rc = uv_pipe_init(&proc.loop, pipe, 0); rc < 0)
      return failure(uv_strerror(rc));
    io[i].flags =
        static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_WRITABLE_PIPE);
    io[i].data.stream = reinterpret_cast<uv_stream_t *>(pipe);
  }
  if (cmd.query) {
    if (int rc = uv_timer_init(&proc.loop, &proc.timer); rc < 0)
      return failure(uv_strerror(rc));
  }
  std::vector<std::string> args{utf8Path(cmd.program)};
  args.insert(args.end(), cmd.arguments.begin(), cmd.arguments.end());
  auto argv = pointers(args);
  std::vector<std::string> env;
  if (!cmd.platformDirectory.empty() && !scriptEnvironment(cmd, env))
    return failure("Cannot prepare environment for flash_all");
  auto envp = pointers(env);
  std::string cwd = utf8Path(cmd.workingDirectory);
  uv_process_options_t opts{};
  opts.file = argv.front();
  opts.args = argv.data();
  opts.env = env.empty() ? nullptr : envp.data();
  opts.cwd = cwd.empty() ? nullptr : cwd.c_str();
  opts.stdio = io;
  opts.stdio_count = 3;
  opts.exit_cb = [](uv_process_t *child, std::int64_t status, int signal) {
    auto &self = *static_cast<Process *>(child->loop->data);
    self.status = status;
    self.signal = signal;
    uv_close(reinterpret_cast<uv_handle_t *>(child), nullptr);
  };
  callbacks.message(std::format("Starting {} {}\n", args.front(),
                                args.size() > 1 ? args[1] : ""));
  int rc = uv_spawn(&proc.loop, &proc.child, &opts);
  if (rc < 0)
    return failure("Cannot start " + args[0] + ": " + uv_strerror(rc));
  if (cmd.query) {
    uv_timer_start(
        &proc.timer,
        [](uv_timer_t *timer) {
          static_cast<Process *>(timer->loop->data)->stop(UV_ETIMEDOUT);
        },
        15000, 0);
    uv_unref(reinterpret_cast<uv_handle_t *>(&proc.timer));
  }
  for (int i = 1; i <= 2; ++i) {
    rc = uv_read_start(
        io[i].data.stream,
        [](uv_handle_t *handle, std::size_t, uv_buf_t *buf) {
          auto &self = *static_cast<Process *>(handle->loop->data);
          *buf = uv_buf_init(self.buffer.data(),
                             static_cast<unsigned>(self.buffer.size()));
        },
        Process::consume);
    if (rc < 0) {
      proc.stop(rc);
      break;
    }
  }
  uv_run(&proc.loop, UV_RUN_DEFAULT);
  if (proc.error)
    return failure(args[0] + ": " + uv_strerror(proc.error));
  if (proc.status != 0 || proc.signal != 0)
    return failure(std::format("{} failed (exit {}, signal {})", args[0],
                               proc.status, proc.signal));
  while (!proc.result.empty() &&
         std::string_view(" \t\r\n").contains(proc.result.back()))
    proc.result.pop_back();
  return proc.result;
}
} // namespace mitool::services
