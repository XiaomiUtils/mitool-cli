"""Black-box CLI tests. Only the fixture adb may be invoked."""

import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path

CLI, ADB_DIR = sys.argv[1:3]
del sys.argv[1:3]


class Sandbox(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.env = dict(os.environ, PATH=ADB_DIR, TEST_DEVICES="ABC\tsideload")
        self.log = self.root / "commands.log"

    def cli(self, *args, error=False, stdin=""):
        result = subprocess.run(
            [CLI, *args],
            env=self.env,
            cwd=self.root,
            timeout=20,
            check=False,
            input=stdin,
            capture_output=True,
            encoding="utf-8",
            errors="replace",
        )
        self.assertGreaterEqual(result.returncode, 0, result)
        if error:
            self.assertNotEqual(result.returncode, 0, result)
            self.assertTrue(result.stderr.strip(), result)
            return result.stderr
        self.assertEqual(result.returncode, 0, result)
        return result.stdout


class CliTests(Sandbox):
    def setUp(self):
        super().setUp()
        self.rom = self.root / "rom & test file.zip"
        with zipfile.ZipFile(self.rom, "w", zipfile.ZIP_DEFLATED) as rom:
            rom.writestr("payload.bin", b"fixture")
            rom.writestr(
                "META-INF/com/android/metadata",
                "pre-device=xun|xun_global\r\npost-build-incremental=OS3.0\n",
            )
        self.install = ("install", "--file", self.rom)
        self.send = (
            *self.install,
            "--execute",
            "--serial",
            "ABC",
            "--mode",
            "recovery",
        )

    def test_usage(self):
        self.assertIn("find", self.cli())
        self.assertTrue(self.cli("--version").startswith("mitool "))
        self.cli("find", "--device", "xun", error=True)
        self.cli("find", "--connected", "--device", "xun", error=True)
        self.cli("find", "--serial", "ABC", error=True)
        self.cli("find", "--output-dir", "unused", error=True)
        self.cli("utils", "--parse-version", "", error=True)
        self.cli("utils", "--verify-md5", "file", error=True)
        self.assertFalse(self.log.exists())

    def test_version_parser(self):
        for version, expected in [
            ("os2.0.5.0.vmumixm", "OS2.0.5.0.VMUMIXM"),
            ("V12.0.16.0.QCDMIXM", "MIUI-V12.0.16.0.QCDMIXM"),
            ("MIUI-V13.0.1.0.SABCNEU", "MIUI-V13.0.1.0.SABCNEU"),
            ("OS1.0.6.0.UABRUXM.A12", "MIUI-V1.0.6.0.UABRUXM.A12"),
            ("OS3.0.1.0.WABTRXM", "_tr_global"),
        ]:
            with self.subTest(version=version):
                self.assertIn(expected, self.cli("utils", "--parse-version", version))
        for bad in [
            "bad",
            "X2.0.5.0.VMUMIXM",
            "OS2.0.5.0.VMUZZXM",
            "V9999999999999.1.2.3.RABCNEU",
            "OS2.0.1.0.VMUMIXM.A",
        ]:
            self.cli("utils", "--parse-version", bad, error=True)

    def test_md5(self):
        checksum = hashlib.md5(self.rom.read_bytes()).hexdigest().upper()
        self.assertIn("matches", self.cli("utils", "--verify-md5", self.rom, checksum))
        self.assertIn("matches", self.cli(*self.install, "--md5", checksum))
        self.assertIn("32", self.cli(*self.install, "--md5", "invalid", error=True))
        self.assertIn("mismatch", self.cli(*self.send, "--md5", "0" * 32, error=True))
        self.assertFalse(self.log.exists())

    def test_inspection_is_offline(self):
        self.assertIn("OS3.0", self.cli(*self.install))
        self.assertIn(
            "xun|xun_global",
            self.cli(
                *self.install, "--device", "xun", "--dry-run", "--mode", "recovery"
            ),
        )
        self.cli(*self.send, "--device", "xu", error=True)
        self.cli(*self.install, "--mode", "fastboot", error=True)
        self.cli(*self.install, "--execute", error=True)
        self.cli(*self.send, "--dry-run", error=True)
        self.assertFalse(self.log.exists())

    def test_bad_packages(self):
        self.rom.write_bytes(b"not a zip")
        self.cli(*self.send, error=True)
        with zipfile.ZipFile(self.rom, "w") as archive:
            archive.writestr("readme.txt", "This is not firmware.")
        self.cli(*self.send, error=True)
        with zipfile.ZipFile(self.rom, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("payload.bin", "payload")
            archive.writestr("META-INF/com/android/metadata", "x" * 65537)
        self.cli(*self.send, error=True)
        self.cli("install", "--file", self.root, error=True)
        self.assertFalse(self.log.exists())

    def test_fastboot_requires_wipe_confirmation(self):
        path = self.root / "firmware.tgz"
        with tarfile.open(path, "w:gz") as archive:
            for file in ("rom/flash_all.sh", "rom/images/boot.img"):
                header = tarfile.TarInfo(file)
                header.size = 3
                archive.addfile(header, io.BytesIO(b"abc"))
        args = ("install", "--file", path)
        self.assertIn("Fastboot", self.cli(*args))
        self.cli(*args, "--execute", "--serial", "ABC", error=True)
        self.assertFalse((self.root / "rom").exists())
        self.assertFalse(self.log.exists())

    def test_platform_tools_cache(self):
        self.env["PATH"] = str(self.root / "no-system-tools")
        (self.root / "downloads").mkdir()
        osname = (
            "win"
            if os.name == "nt"
            else "darwin"
            if sys.platform == "darwin"
            else "linux"
        )
        archive = self.root / "downloads" / f"platform-tools_r37.0.3-{osname}.zip"
        archive.write_bytes(b"bad")
        self.assertIn("SHA-256", self.cli("devices", error=True))
        self.assertFalse((self.root / "tools").exists())
        local = self.root / "tools" / "adb"
        local.mkdir(parents=True)
        name = "adb.exe" if os.name == "nt" else "adb"
        shutil.copy2(Path(ADB_DIR) / name, local / name)
        self.assertIn("ABC", self.cli("devices"))

    def test_fastboot_execution_and_logs(self):
        tools = self.root / "path with spaces"
        tools.mkdir()
        ext = ".exe" if os.name == "nt" else ""
        shutil.copy2(Path(ADB_DIR) / ("adb" + ext), tools / ("fastboot" + ext))
        self.env.update(
            PATH=str(tools), TEST_FASTBOOT="1", TEST_DEVICES="ABC\tfastboot"
        )
        path = self.root / "fastboot image.tgz"
        args = (
            "install",
            "--mode",
            "fastboot",
            "--file",
            path,
            "--serial",
            "ABC",
            "--execute",
            "--wipe-data",
        )

        def package(code, extra=None):
            shell = f"echo serial=$ANDROID_SERIAL args=$*; echo error-output >&2; exit {code}\n"
            bat = f"@echo serial=%ANDROID_SERIAL% args=%*\r\n@echo error-output 1>&2\r\n@exit /b {code}\r\n"
            with tarfile.open(path, "w:gz") as archive:
                for name, payload in (
                    ("rom/flash_all.sh", shell),
                    ("rom/flash_all.bat", bat),
                    ("rom/images/boot.img", "image"),
                ):
                    info = tarfile.TarInfo(
                        name.replace("rom/", "xun_global_images_OS2/")
                    )
                    info.size = len(payload)
                    archive.addfile(info, io.BytesIO(payload.encode()))
                if extra:
                    archive.addfile(extra)

        package(13)
        error = self.cli(*args, error=True)
        self.assertIn("error-output", error)
        self.assertIn("exit 13", error)
        log = next((self.root / "logs").glob("*.log")).read_text()
        self.assertIn("error-output", log)
        self.assertIn("serial=ABC args=-s ABC", log)
        self.assertIn("exit 13", log)
        package(0)
        self.cli(*args)
        self.env["TEST_WRONG_PRODUCT"] = "1"
        self.assertIn("product does not match", self.cli(*args, error=True))
        del self.env["TEST_WRONG_PRODUCT"]
        self.env["TEST_DEVICES"] += "\nDEF\tfastboot"
        self.assertIn("only the selected", self.cli(*args, error=True))
        package(0, tarfile.TarInfo("../escape"))
        self.assertIn("Unsafe", self.cli(*args, error=True))
        link = tarfile.TarInfo("rom/link")
        link.type = tarfile.SYMTYPE
        link.linkname = "../escape"
        package(0, link)
        self.assertIn("Links", self.cli(*args, error=True))
        self.assertFalse((self.root / "escape").exists())
        self.assertFalse(list(self.root.glob(".mitool-*")))

    def test_adb_selection(self):
        self.env["TEST_DEVICES"] = "ABC\tdevice\nDEF\toffline"
        self.assertIn("offline", self.cli("devices"))
        self.assertIn("Multiple", self.cli("find", "--connected", error=True))
        self.cli(*self.send, error=True)
        self.cli(*self.install, "--execute", "--serial", "missing", error=True)
        self.assertEqual(set(self.log.read_text().splitlines()), {"devices"})

    def test_unavailable_cli_log_stops_before_transfer(self):
        (self.root / "logs").write_text("occupied")
        self.assertIn("Cannot create logs directory", self.cli(*self.send, error=True))
        self.assertFalse(self.log.exists())

    def test_adb_transfer(self):
        self.env["TEST_DEVICES"] = "ABC\tsideload\nDEF\tdevice"
        self.assertIn("Transfer finished", self.cli(*self.send))
        self.assertEqual(
            self.log.read_text().splitlines(),
            ["devices", f"-s\tABC\tsideload\t{self.rom}"],
        )
        self.env.update(TEST_ADB_FAIL="1", TEST_ADB_OUTPUT="1")
        error = self.cli(*self.send, error=True)
        self.assertIn("17", error)
        self.assertIn("Installation log:", error)
        self.assertIn("transfer-out", error)
        self.assertIn("transfer-err", error)
        logs = "".join(p.read_text() for p in (self.root / "logs").glob("*.log"))
        self.assertIn("transfer-out", logs)
        self.assertIn("transfer-err", logs)
        self.assertNotIn("DEF\tdevice", logs)


if __name__ == "__main__":
    unittest.main(verbosity=2)
