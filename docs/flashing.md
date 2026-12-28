[MiTool CLI](../README.md) / Downloads and flashing

# Downloads and flashing

> [!WARNING]
> **Flashing is experimental.** Xiaomi recovery authorization and Fastboot scripts
> still need testing on real devices. Inspect the package and back up your data before using `--execute`.

Use `find` for OTA updates and `fastboot --search` for Fastboot packages.
Both searches work without USB. To inspect an archive you already have, use
`mitool install --file update.zip --dry-run`.

## Search with a connected device

Enable USB debugging and authorize the computer on the phone for discovery.

```sh
mitool devices
mitool find --connected
mitool find --connected --serial ABC123 --json
```

With multiple connected devices, select one by serial. The phone must be in
the `device` state. MiTool reads `ro.product.device` and
`ro.build.version.incremental` via ADB. Only the codename, build information
and standard OTA request fields go to the server. The ADB serial stays local.

### Platform-Tools

For both `adb` and `fastboot`, MiTool checks PATH first, then `tools/adb/`.
If the requested tool is missing, MiTool downloads the matching Google
[SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools)
37.0.3 archive into `downloads/` and checks its pinned SHA-256 before
extracting it into `tools/adb/`. Windows, Linux and macOS have independent
archives. Google's SDK terms apply. To use your own version, put it on PATH.
Paths are relative to the current working directory. Use a trusted writable
directory and run without administrator privileges.

## Download an OTA update

Pass your **installed** build to `--os-version`, including its region suffix.
To see what Xiaomi offers for that build, run a search.

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM
```

Keep the same `--os-version` when you add `--download`. MiTool runs a fresh
search and saves the package shown as **Latest ROM** in that response.
If Xiaomi offers a newer build between searches, the second run downloads it.

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM --download -o ./roms
```

Here is how to read the [example output](../README.md).

| Field | Example | Meaning |
| --- | --- | --- |
| Current ROM | `OS2.0.5.0.VMUMIXM` | Installed build supplied to `--os-version` |
| Latest ROM | `OS2.0.209.0.VMUMIXM` | OTA package selected by `--download` |

### Mirrors and verification

Downloads default to `rom_downloads/`. MiTool tries mirrors in order and
checks the MD5 returned by the OTA server before renaming a `.part` file.
A matching existing ZIP is reused. An existing mismatched file is left intact.
A forced interruption can leave a `.part` file. Check for an active transfer
before moving a leftover file out of the way.

### JSON output

```sh
mitool find --device xun --os-version OS2.0.5.0.VMUMIXM --json
```

`find --json` writes one JSON object to stdout on success. Its `urls` array
contains HTTPS download links, including any time-limited query parameters.
Run the search again if the links expire. With `--download`, `path` contains
the verified local file. Diagnostics go to stderr and failures exit nonzero.

## Select a Fastboot ROM

```sh
mitool fastboot --search xun
mitool fastboot --search "Redmi Pad SE" --json
```

Check the model, region and build. For a download, choose the ID in the current results.
Here `1783` is an example.

```sh
mitool fastboot --search xun --download
mitool fastboot --id 1783 --download -o ./roms
```

Search checks the name, package key and filename. The list comes from the
[Xiaomi catalogue](https://sgp-api.buy.mi.com/bbs/api/global/phone/getlinepackagelist).
An interactive download prompts for the displayed package ID. With `--json`,
provide `--id` to download. IDs and URLs can change. Fastboot packages default to
`downloads/`. Existing files are preserved. The catalogue supplies no full
MD5, so Fastboot downloads do not claim OTA checksum verification.

## Inspect a ROM

Replace the example paths with your files and `EXPECTED_MD5` with the expected checksum.

```sh
mitool install --file update.zip --device xun --mode xiaomi
mitool install --file rom.tgz --mode fastboot
mitool utils --parse-version V12.0.16.0.QCDMIXM
mitool utils --verify-md5 update.zip EXPECTED_MD5
```

`install` defaults to local inspection. `--md5` checks the whole file against
a known checksum. `--device` requires an exact match in the ZIP's
`pre-device` metadata. Inspection detects archive structure. It cannot
establish authenticity, rollback compatibility or a valid vendor signature.

## Install a Recovery ZIP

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

## Run a Fastboot package

> [!CAUTION]
> **This runs code from the archive and can erase all user data.**
> Replace `1783` with the current package ID and `ABC123` with the target serial.

Only use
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

## Diagnostics

Each installation attempt writes a separate `logs/install-*.log`. Script
output and error messages also appear in the terminal. Check logs for device
identifiers and paths before sharing them. MiTool reports a nonzero exit on
transfer, authorization or script failure.

For details about HTTPS trust stores, see [Building and testing](building.md).
