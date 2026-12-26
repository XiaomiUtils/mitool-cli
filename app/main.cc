#include <cstdio>
#include <exception>
#include <print>

#include <CLI/CLI.hpp>

namespace mitool::app {

void registerFastbootCommand(CLI::App &app);
void registerFindCommand(CLI::App &app);
void registerInstallCommand(CLI::App &app);
void registerUtilsCommand(CLI::App &app);

} // namespace mitool::app

namespace {

constexpr const char *kAsciiArt =
    " __  __ ___ _____ ___   ___  _           ____ _     ___ \n"
    "|  \\/  |_ _|_   _/ _ \\ / _ \\| |         / ___| |   |_ _|\n"
    "| |\\/| || |  | || | | | | | | |   _____| |   | |    | | \n"
    "| |  | || |  | || |_| | |_| | |__|_____| |___| |___ | | \n"
    "|_|  |_|___| |_| \\___/ \\___/|_____|     \\____|_____|___|\n";

} // namespace

int main(int argc, char *argv[]) {
  CLI::App app{"Find, verify and sideload Xiaomi firmware"};
  app.set_version_flag("-V,--version", "mitool " MITOOL_VERSION);
  app.require_subcommand(1, 1);

  mitool::app::registerFindCommand(app);
  mitool::app::registerFastbootCommand(app);
  mitool::app::registerInstallCommand(app);
  mitool::app::registerUtilsCommand(app);

  if (argc == 1) {
    std::println("{}\n{}", kAsciiArt, app.help("mitool"));
    return 0;
  }
  try {
    argv = app.ensure_utf8(argv);
    app.parse(argc, argv);
  } catch (const CLI::ParseError &error) {
    return app.exit(error);
  } catch (const std::exception &error) {
    std::println(stderr, "[ERROR] {}", error.what());
    return 1;
  }
  return 0;
}
