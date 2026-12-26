#include <memory>
#include <print>
#include <stdexcept>
#include <string>
#include <vector>

#include "options.h"
#include <CLI/CLI.hpp>

import mitool.core.error;
import mitool.core.types;
import mitool.utils.hash_verifier;
import mitool.utils.version_parser;

namespace {

struct UtilsOptions {
  std::string version;
  std::vector<std::string> md5_args; // file, expected MD5
};

std::string getOsName(const std::string &osName) {
  return (osName == "OS") ? "HyperOS" : "MIUI";
}

void printVersionInfo(const mitool::core::VersionData &data) {
  std::println("OS Name:       {}", getOsName(data.os_name));
  std::println("OS Ver:        {}", data.os_ver);
  std::println("Android:       {:.1f} ({})", data.android_v, data.android_l);
  std::println("Region:        {} ({})", data.region,
               data.region_full.empty() ? "China" : data.region_full);
  std::println("Device:        {}", data.device);
  if (!data.sota.empty()) {
    std::println("SOTA:          {}", data.sota);
  }
  std::println("Version:       {}", data.full_ver);
}

void runParseVersion(const std::string &version) {
  const auto parsed = mitool::utils::parseVersion(version);
  if (!parsed) {
    throw std::runtime_error(parsed.error().message);
  }
  printVersionInfo(*parsed);
}

void runVerifyMd5(const std::vector<std::string> &args) {
  const auto verified =
      mitool::utils::verifyMd5(mitool::app::fromUtf8(args.at(0)), args.at(1));
  if (!verified) {
    throw std::runtime_error(verified.error().message);
  }
  std::println("[INFO] MD5 matches: {}", args[1]);
}

} // namespace

namespace mitool::app {

void registerUtilsCommand(CLI::App &app) {
  auto *utilsCmd =
      app.add_subcommand("utils", "Helper tools: version parser, hash check");

  auto options = std::make_shared<UtilsOptions>();

  utilsCmd
      ->add_option("--parse-version", options->version,
                   "Parse a firmware version string and show its details")
      ->check(nonEmpty);
  utilsCmd
      ->add_option("--verify-md5", options->md5_args,
                   "Check a file against an expected MD5: <file> <md5>")
      ->expected(2)
      ->check(nonEmpty);
  utilsCmd->require_option(1);

  utilsCmd->callback([options]() {
    if (!options->version.empty()) {
      runParseVersion(options->version);
    } else {
      runVerifyMd5(options->md5_args);
    }
  });
}

} // namespace mitool::app
