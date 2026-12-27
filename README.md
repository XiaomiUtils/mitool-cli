# MiTool-CLI

Search Xiaomi's OTA and Fastboot catalogues, inspect ROMs locally and install
a selected package via Mi Assistant, standard ADB sideload or Fastboot.

**Experimental flashing support.** Fastboot scripts and Xiaomi recovery
authorization need separate validation on physical devices before release.
Inspect the ROM and back up your data before using `--execute`.

[![Build and test](https://github.com/XiaomiUtils/mitool-cli/actions/workflows/cmake-multi-platform.yml/badge.svg)](https://github.com/XiaomiUtils/mitool-cli/actions/workflows/cmake-multi-platform.yml)
[![License](https://img.shields.io/badge/license-GPLv3-green)](LICENSE)

## Quick start

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM --download -o ./roms
mitool install --file ./roms/firmware.zip --dry-run
```

Use the **installed** version for the search. Replace the example ZIP path
with the actual path printed after download. Run `mitool --help` or
`mitool <command> --help` for options.

### Search with a connected phone

Enable USB debugging and authorize the computer on the phone for discovery.
For both `adb` and `fastboot`, MiTool checks PATH first, then `tools/adb/`.
If the requested tool is missing, MiTool downloads the matching Google
[SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools)
37.0.3 archive into `downloads/` and checks its pinned SHA-256 before
extracting it into `tools/adb/`. Windows, Linux and macOS have independent
archives. Google's SDK terms apply. To use your own version, put it on PATH.
Paths are relative to the current working directory. Use a trusted writable
directory and run without administrator privileges.

```sh
mitool devices
mitool find --connected
mitool find --connected --serial ABC123 --json
```

With multiple connected devices, select one by serial. The phone must be in
the `device` state. MiTool reads `ro.product.device` and
`ro.build.version.incremental` via ADB. Only the codename, build information
and standard OTA request fields go to the server. The ADB serial stays local.

### Downloads and JSON

`find --json` writes one JSON object to stdout on success. Its `urls` array
contains HTTPS download links, including any time-limited query parameters.
Run the search again if the links expire. With `--download`, `path` contains
the verified local file. Diagnostics go to stderr and failures exit nonzero.

Downloads default to `rom_downloads/`. MiTool tries mirrors in order and
checks the MD5 returned by the OTA server before renaming a `.part` file.
A matching existing ZIP is reused. An existing mismatched file is left intact.
A forced interruption can leave a `.part` file. Check for an active transfer
before moving a leftover file out of the way.

Windows releases use Schannel and the Windows certificate store for HTTPS,
and WinIDN for internationalized domain names. No separate CA bundle is
required. Other platforms use libcurl's default trust store. To supply a
custom PEM bundle, set `CURL_CA_BUNDLE` or `SSL_CERT_FILE` (in that order).
OpenSSL Crypto is still used for Xiaomi OTA messages and file checksums.

### Select a Fastboot ROM

```sh
mitool fastboot --search xun
mitool fastboot --search "Redmi Pad SE" --json
mitool fastboot --search xun --download
mitool fastboot --id 1783 --download -o ./roms
```

Search checks the name, package key and filename. The list comes from the
[Xiaomi catalogue](https://sgp-api.buy.mi.com/bbs/api/global/phone/getlinepackagelist).
An interactive download prompts for the displayed package ID. With `--json`,
provide `--id` to download. IDs and URLs can change. Check the device,
region and build in the current listing. Fastboot packages default to
`downloads/`. Existing files are preserved. The catalogue supplies no full
MD5, so Fastboot downloads do not claim OTA checksum verification.

### Inspect a ROM

```sh
mitool install --file update.zip --device xun --mode xiaomi
mitool install --file rom.tgz --mode fastboot
mitool utils --parse-version V12.0.16.0.QCDMIXM
mitool utils --verify-md5 update.zip <expected-md5>
```

`install` defaults to local inspection. `--md5` checks the whole file against
a known checksum. `--device` requires an exact match in the ZIP's
`pre-device` metadata. Inspection detects archive structure. It cannot
establish authenticity, rollback compatibility or a valid vendor signature.

### Install a Recovery ZIP

1. Select **Connect with Mi Assistant** in Xiaomi recovery.
2. Run `mitool devices` and confirm the intended serial shows `sideload`.
3. Supply the actual serial and firmware path. Installation may start immediately.

```sh
mitool install --file update.zip --mode xiaomi --serial ABC123 --execute
```

For ZIPs, `--mode auto` selects Xiaomi. MiTool queries the recovery over the
local ADB server (port 5037 or `ANDROID_ADB_SERVER_PORT`). It sends the
recovery device information, including its serial, version, branch, region,
language, ROM zone and package MD5, to Xiaomi over HTTPS. Only a successful
`PkgRom.Validate` response enables the Xiaomi `sideload-host` transfer.
The authorization stays in memory. Add `--reconnect` to wait after validation
while you manually re-enter Mi Assistant on the same phone.

Use `--mode recovery` explicitly for standard `adb sideload` on a compatible
non-Mi-Assistant recovery. MiTool never falls back to this mode after
a Xiaomi rejection. Always check the final result on the device.

### Run a Fastboot package

**This runs code from the archive and can erase all user data.** Only use
trusted packages for the exact model and region. Confirm that the bootloader
allows flashing. Connect just the intended phone in Fastboot mode.

```sh
# Download the selected ROM and flash it in one operation
mitool fastboot --id 1783 --serial ABC123 --execute --wipe-data

# Or use an existing local TGZ
mitool install --file rom.tgz --mode fastboot --serial ABC123 --execute --wipe-data
```

The archive is staged in a fresh directory with path, link and duplicate-file
checks. Allow enough disk space for both the archive and expanded images.
MiTool looks for one `flash_all.bat` on Windows or `flash_all.sh` on Unix,
next to an `images/` directory. It checks the serial and queries the product
when the ROM root follows Xiaomi's `<product>_..._images_...` convention.
It passes `-s SERIAL` and `ANDROID_SERIAL` to the script. It never selects
`flash_all_lock`. Vendor scripts can perform arbitrary actions and may ignore
a failed subcommand. Review the output and device state.

### Diagnostics

Each installation attempt writes a separate `logs/install-*.log`. Script
output and error messages also appear in the terminal. Check logs for device
identifiers and paths before sharing them. MiTool reports a nonzero exit on
transfer, authorization or script failure.

### Embedding mitool_lib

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

## Build

Use a C++23 compiler with module support, CMake 3.30+, Ninja, Python 3 and
Conan 2. On Windows use a current Visual Studio Developer PowerShell.
On Linux use GCC 14+ or Clang with a matching `clang-scan-deps` and libc++.
If you have multiple compilers, set `CC` and `CXX` before detecting the profile.

```sh
python -m pip install "conan>=2,<3" "cmake>=3.30" ninja
conan profile detect
```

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

Then configure, build and test on either platform.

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

Tests isolate fake ADB and Fastboot tools from the application directory.
The Mi Assistant fixture simulates a local ADB server and block reads.
The Fastboot fixture uses harmless scripts in synthetic archives.
The HTTPS integration tests require the OpenSSL command-line tool on PATH
at configure time. They serve all OTA responses and mirror files locally.
No phone or external network access is needed to run tests.
Use `-DBUILD_TESTING=OFF` for a build without test dependencies.

## Protocol references

- [XiaomiUT](https://github.com/XiaomiUtils/XiaomiUT) for the Fastboot catalogue.
- [xiaomi_adb_sideload](https://github.com/GautamGreat/xiaomi_adb_sideload)
  for Xiaomi recovery queries and the validation flow.

## License

[GNU GPLv3](LICENSE)
