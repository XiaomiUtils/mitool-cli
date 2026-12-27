// Test-only platform-tools stand-in. Never connects to an ADB server.
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
  using namespace std::literals;
  std::ofstream log("commands.log", std::ios::app);
  for (int i = 1; i < argc; ++i) {
    log << (i == 1 ? "" : "\t") << argv[i];
  }
  log << '\n';
  if (argc == 2 && argv[1] == "devices"sv) {
    if (!std::getenv("TEST_FASTBOOT"))
      std::cout << "List of devices attached\n";
    if (const auto *list = std::getenv("TEST_DEVICES")) {
      std::cout << list << '\n';
    }
    return 0;
  }
  if (argc >= 4 && argv[1] == "-s"sv && argv[2] == "ABC"sv) {
    if (argc == 5 && argv[3] == "getvar"sv && argv[4] == "product"sv) {
      std::cerr << "product: "
                << (std::getenv("TEST_WRONG_PRODUCT") ? "wrong" : "xun")
                << '\n';
      return 0;
    }
    if (argc == 6 && argv[3] == "shell"sv && argv[4] == "getprop"sv) {
      if (argv[5] == "ro.product.device"sv) {
        std::cout << "xun\n";
        return 0;
      }
      if (argv[5] == "ro.build.version.incremental"sv) {
        std::cout << "OS2.0.5.0.VMUMIXM\n";
        return 0;
      }
    }
    if (argc == 5 && argv[3] == "sideload"sv) {
      if (std::getenv("TEST_ADB_OUTPUT")) {
        std::cout << "transfer-out\n";
        std::cerr << "transfer-err\n";
      }
      return std::getenv("TEST_ADB_FAIL") ? 17 : 0;
    }
  }
  return 19;
}
