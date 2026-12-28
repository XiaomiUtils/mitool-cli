<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/mitool-dark.svg">
    <img src="assets/mitool-light.svg" alt="MiTool CLI" width="270">
  </picture>
</p>

<p align="center">
  <strong>Find Xiaomi firmware and inspect ROMs from your terminal.</strong><br>
  <sub>Unofficial project. MiTool is not affiliated with Xiaomi.</sub>
</p>

<p align="center">
  <strong><a href="https://github.com/XiaomiUtils/mitool-cli/releases">Releases</a></strong>
</p>

> [!WARNING]
> **Flashing is experimental.** Fastboot scripts and Xiaomi recovery authorization still need testing on physical devices. Back up your data before using `--execute`. Fastboot can erase all user data.

<p align="center">
  <img src="assets/find.gif" alt="MiTool finds an OTA update for xun_global from OS2.0.5.0.VMUMIXM to OS2.0.209.0.VMUMIXM. The package is 4.4 GB." width="792">
</p>

## Quick start

Download the x86-64 archive for Windows or Linux. Extract it and add its `bin` directory
to your `PATH`. You can also run `.\bin\mitool.exe` on Windows or `./bin/mitool` on Linux
from the extracted directory.

Try the Redmi Pad SE example above. This checks for an OTA update without connecting a device or downloading a ROM.

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM
```

Replace `xun` with your device codename. Set `--os-version` to the build **currently installed**.

To download the update, keep the installed version and add `--download`.

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM --download
```

With `--download`, MiTool checks again and downloads the **Latest ROM** Xiaomi offers
for your device and region at that moment. In the demo, the device runs
`OS2.0.5.0.VMUMIXM` and MiTool would download **`OS2.0.209.0.VMUMIXM`**.

## Why MiTool?

Already use MiFlash? Use MiTool to find a Fastboot package for your model and region
before opening MiFlash. You can also check for OTA updates, inspect a local archive
offline or pass search results to a script as JSON.

| Task | Command |
| --- | --- |
| Browse Fastboot packages | `mitool fastboot --search xun` |
| Export search results | `mitool fastboot --search xun --json` |
| Check for an update over ADB | `mitool find --connected` |
| Inspect a local ROM without flashing | `mitool install --file update.zip --dry-run` |

Run `mitool --help` or `mitool <command> --help` for all options.

## Documentation

- [Downloads and flashing](docs/flashing.md) covers device selection, package checks, Mi Assistant, ADB sideload and Fastboot.
- [Building and testing](docs/building.md) covers CMake, Conan, HTTPS backends and embedding `mitool_lib`.

[Report an issue](https://github.com/XiaomiUtils/mitool-cli/issues/new) · [Build and test](https://github.com/XiaomiUtils/mitool-cli/actions/workflows/cmake-multi-platform.yml) · [GNU GPLv3](LICENSE)
