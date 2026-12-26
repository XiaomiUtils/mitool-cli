#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <format>
#include <print>
#include <string>

namespace mitool::app {
constexpr int kProgressBarWidth = 20;
constexpr double kProgressUpdateIntervalSec = 0.1;

inline std::string humanSize(std::int64_t bytes) {
  constexpr std::int64_t kilobyte = 1024;
  constexpr std::int64_t megabyte = kilobyte * 1024;
  constexpr std::int64_t gigabyte = megabyte * 1024;

  if (bytes >= gigabyte) {
    return std::format("{:.2f} GiB", static_cast<double>(bytes) / gigabyte);
  }
  if (bytes >= megabyte) {
    return std::format("{:.1f} MiB", static_cast<double>(bytes) / megabyte);
  }
  if (bytes >= kilobyte) {
    return std::format("{:.1f} KiB", static_cast<double>(bytes) / kilobyte);
  }
  return std::format("{} B", bytes);
}

class ProgressPrinter {
public:
  void update(std::int64_t downloaded, std::int64_t total) {
    const auto now = Clock::now();
    if (downloaded < previous_) {
      start_ = now;
    }
    previous_ = downloaded;
    if (downloaded <= 0 || std::chrono::duration<double>(now - last_).count() <
                               kProgressUpdateIntervalSec) {
      return;
    }
    last_ = now;
    const auto seconds = std::chrono::duration<double>(now - start_).count();
    const auto rate = seconds > 0 ? downloaded / seconds : 0;
    const double ratio =
        total > 0 ? std::min(1.0, static_cast<double>(downloaded) / total) : 0;
    const auto filled = static_cast<int>(ratio * kProgressBarWidth);
    const auto bar =
        std::string(filled, '=') + std::string(kProgressBarWidth - filled, ' ');
    const auto percent = total > 0 ? std::format("{:.0f}%", 100 * ratio) : "?";
    std::print(stderr, "\r[{}] {:>4} {:>9} / {:>9}  {:>6.1f} MiB/s", bar,
               percent, humanSize(downloaded),
               total > 0 ? humanSize(total) : "?", rate / (1024 * 1024));
    std::fflush(stderr);
  }

  ~ProgressPrinter() {
    if (last_ != Clock::time_point{}) {
      std::println(stderr, "");
    }
  }

private:
  using Clock = std::chrono::steady_clock;
  Clock::time_point start_{Clock::now()};
  Clock::time_point last_{};
  std::int64_t previous_ = 0;
};

} // namespace mitool::app
