"""Run a standalone mitool_lib client without a terminal or real devices."""

import subprocess
import unittest
import zipfile

from test_cli import CLI, Sandbox


class LibraryTests(Sandbox):
    def test_headless_installation(self):
        with zipfile.ZipFile(self.root / "test.zip", "w") as archive:
            archive.writestr("payload.bin", b"fixture")
        self.env["TEST_ADB_OUTPUT"] = "1"
        result = subprocess.run(
            [CLI],
            cwd=self.root,
            env=self.env,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            timeout=20,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result)
        self.assertEqual(result.stdout, b"")
        self.assertEqual(result.stderr, b"")
        self.assertFalse((self.root / "logs").exists())
        # A missing reconnect callback must fail before contacting ADB.
        self.assertEqual(self.log.read_text().splitlines().count("devices"), 3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
