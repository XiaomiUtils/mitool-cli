[MiTool CLI](../README.md) / Building and testing

# Building and testing

For prebuilt Windows and Linux x86-64 packages, see [Releases](https://github.com/XiaomiUtils/mitool-cli/releases).

## Prerequisites

Use a C++23 compiler with module support, CMake 3.30+, Ninja, Python 3 and
Conan 2. On Windows use a current Visual Studio Developer PowerShell.
On Linux use GCC 14+ or Clang with a matching `clang-scan-deps` and libc++.
If you have multiple compilers, set `CC` and `CXX` before detecting the profile.

```sh
python -m pip install "conan>=2,<3" "cmake>=3.30" ninja
conan profile detect
```

## Install dependencies

For the Windows release configuration, layer the WinIDN profile over your
MSVC profile. Add `-DMITOOL_TEST_WINDOWS_CURL=ON` to the CMake configure
command below to check both native backends with CTest.

```powershell
conan install . -of=build --build=missing -s compiler.cppstd=23 -pr:h default -pr:h ./profiles/winidn
```

On other platforms, use the standard install command. On Windows without
the MSVC overlay this selects Schannel and GNU libidn2.

```sh
conan install . -of=build --build=missing -s compiler.cppstd=23
```

## Configure and build

Run these commands on either platform.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=conan_toolchain.cmake"
cmake --build build
ctest --test-dir build --output-on-failure
```

The executable is `build/bin/mitool` or `build/bin/mitool.exe`. To install it,
run `cmake --install build --prefix <destination>`. Skip profile detection if
you already have a compatible Conan profile.

Alternatively, install the development packages for OpenSSL, libcurl 7.85+,
libarchive, CLI11, nlohmann-json and libuv, then omit the Conan steps and
toolchain argument. System libuv can be discovered via pkg-config.

## Tests

Tests isolate fake ADB and Fastboot tools from the application directory.
The Mi Assistant fixture simulates a local ADB server and block reads.
The Fastboot fixture uses harmless scripts in synthetic archives.
The HTTPS integration tests require the OpenSSL command-line tool on PATH
at configure time. They serve all OTA responses and mirror files locally.
No phone or external network access is needed to run tests.
Use `-DBUILD_TESTING=OFF` for a build without test dependencies.

The test fixtures simulate devices. Physical testing of Fastboot scripts and Xiaomi
recovery authorization is still pending.

## HTTPS and certificates

Windows releases use Schannel and the Windows certificate store for HTTPS,
and WinIDN for internationalized domain names. No separate CA bundle is
required. Other platforms use libcurl's default trust store. To supply a
custom PEM bundle, set `CURL_CA_BUNDLE` or `SSL_CERT_FILE` (in that order).
OpenSSL Crypto is still used for Xiaomi OTA messages and file checksums.

## Embedding mitool_lib

Link the CMake target `mitool_lib` and import `mitool.services.install` and
`mitool.core.error`. The caller handles user consent, console output and log
files. Calling `installFirmware(request)` returns a `core::Result<void>`
without opening a log or prompting for input.

Pass a `ServiceCallbacks` object as the second argument to receive events.
Callbacks run synchronously on the calling thread for the duration of the
operation. A GUI can run the operation on a worker thread.

- `onMessage(kind, text)` receives diagnostics and chunks of tool output.
  Copy the string view before queuing it for another thread.
- `onTransfer(progress)` reports each Xiaomi sideload block. Recovery can
  request blocks repeatedly, so bytes sent can exceed the file size.
- `onReconnect()` must be supplied when `request.reconnect` is true. Return
  true to continue after re-entry into Mi Assistant. Returning false or
  throwing stops the operation before the transfer.

Message and progress callbacks are optional. Exceptions from these observers
are ignored so a display failure cannot interrupt a device write.
The ADB and process APIs also accept callbacks in place of log streams.

## Releases

A push to `main` publishes a `dev-<short SHA>` prerelease after all build
and test jobs pass. Pushing a stable tag such as `v1.2.3` publishes a stable
GitHub release for that tag. Both include Linux x86-64 TAR.GZ, Windows x86-64
ZIP and `SHA256SUMS`. Pull requests and manual workflow runs produce test
artifacts only. No macOS release is currently built.

## Protocol references

- [XiaomiUT](https://github.com/XiaomiUtils/XiaomiUT) for the Fastboot catalogue.
- [xiaomi_adb_sideload](https://github.com/GautamGreat/xiaomi_adb_sideload)
  for Xiaomi recovery queries and the validation flow.
