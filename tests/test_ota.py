"""Offline OTA fixture for the real CLI, including TLS, HTTP and file I/O."""

import base64
import hashlib
import json
import socketserver
import ssl
import subprocess
import sys
import threading
import unittest
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import ClassVar
from urllib.parse import parse_qs

from test_cli import Sandbox

OPENSSL = sys.argv.pop(1)
OTA = "update.miui.com"
CATALOG = "sgp-api.buy.mi.com"
MIRROR = "ultimateota.d.miui.com"
PAYLOAD = b"small test package"
VERSION = "OS2.0.9.0.VMUMIXM"


def codec(data, decrypt=False):
    # Exercise interoperability with the existing OTA wire format.
    result = subprocess.run(
        [
            OPENSSL,
            "enc",
            "-aes-128-cbc",
            "-d" if decrypt else "-e",
            "-K",
            b"miuiotavalided11".hex(),
            "-iv",
            b"0102030405060708".hex(),
        ],
        input=base64.b64decode(data) if decrypt else data,
        capture_output=True,
        check=True,
    ).stdout
    return result if decrypt else base64.b64encode(result)


class Fixture(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_CONNECT(self):
        # Terminate requests locally. Never connect to the target host.
        if self.path not in (
            OTA + ":443",
            "mirror.test:443",
            CATALOG + ":443",
            MIRROR + ":443",
        ):
            self.send_error(403)
            return
        self.send_response(200)
        self.end_headers()
        self.server.tls_attempted = True
        try:
            with self.server.tls.wrap_socket(self.connection, server_side=True) as tls:
                self.connection = tls
                self.rfile = tls.makefile("rb")
                self.wfile = tls.makefile("wb", buffering=0)
                self.handle_one_request()
        except (ssl.SSLError, ConnectionError):
            # A client rejecting the certificate can abort before the first GET.
            if not self.server.expect_rejection:
                raise
        self.close_connection = True

    def reply(self, body, status=200):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/updates/miotaV3.php":
            self.send_error(404)
            return
        body = self.rfile.read(int(self.headers["Content-Length"]))
        self.server.query = json.loads(codec(parse_qs(body)[b"q"][0], decrypt=True))
        self.reply(codec(json.dumps(self.server.ota).encode()))

    def do_GET(self):
        self.server.hits.append(self.path)
        if self.path == "/bbs/api/global/phone/getlinepackagelist":
            self.reply(json.dumps(self.server.catalog).encode())
        elif self.path.startswith("/404/"):
            self.reply(b"Not Found", 404)
        elif self.path.startswith("/bad/"):
            self.reply(b"damaged")
        else:
            self.reply(PAYLOAD)


class Assistant(socketserver.StreamRequestHandler):
    props: ClassVar[dict] = {
        b"getdevice:": b"xun",
        b"getversion:": b"OS2.0.5.0.VMUMIXM",
        b"getsn:": b"private-serial",
        b"getcodebase:": b"15.0",
        b"getbranch:": b"F",
        b"getregion:": b"GL",
        b"getlanguage:": b"en-US",
        b"getromzone:": b"2",
    }

    def command(self):
        return self.rfile.read(int(self.rfile.read(4), 16))

    def handle(self):
        self.connection.settimeout(4)
        if self.command() != b"host:transport:ABC":
            self.wfile.write(b"FAIL")
            return
        self.wfile.write(b"OKAY")
        service = self.command()
        self.wfile.write(b"OKAY")
        if service in self.props:
            self.wfile.write(self.props[service] + b"\n")
            return
        self.server.service = service
        if self.server.fail:
            self.wfile.write(self.server.fail)
            return
        # The recovery can read blocks in any order, including a partial tail.
        for n in (1, 0):
            self.wfile.write(f"{n:08d}".encode())
            self.server.received[n] = self.rfile.read(
                min(65536, self.server.size - n * 65536)
            )
        self.wfile.write(b"DONEDONE")


class OtaTests(Sandbox):
    def setUp(self):
        super().setUp()
        cert, key = self.root / "cert.pem", self.root / "key.pem"
        subprocess.run(
            [
                OPENSSL,
                "req",
                "-new",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-nodes",
                "-keyout",
                key,
                "-out",
                cert,
                "-days",
                "1",
                "-subj",
                "/CN=mirror.test",
                "-addext",
                f"subjectAltName=DNS:mirror.test,DNS:{OTA},DNS:{CATALOG},DNS:{MIRROR}",
            ],
            check=True,
            capture_output=True,
        )
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Fixture)
        self.addCleanup(self.server.server_close)
        self.server.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.server.tls.load_cert_chain(cert, key)
        self.server.tls_attempted = False
        self.server.expect_rejection = False
        self.server.hits = []
        self.server.ota = {
            "LatestRom": {
                "device": "xun_global",
                "filename": "ota.zip?t=123&s=ab%2Bcd",
                "version": VERSION,
                "filesize": len(PAYLOAD),
                "md5": hashlib.md5(PAYLOAD).hexdigest(),
            },
            "MirrorList": [
                "file:///etc",
                "http://mirror.test/404/",
                "https://mirror.test/bad",
                "https://mirror.test/ok",
            ],
        }
        proxy = "http://127.0.0.1:" + str(self.server.server_port)
        self.env.update(
            https_proxy=proxy,
            HTTPS_PROXY=proxy,
            NO_PROXY="",
            no_proxy="",
            CURL_CA_BUNDLE=str(cert),
            TEST_DEVICES="ABC\tdevice",
        )
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.shutdown)
        self.args = (
            "find",
            "--connected",
            "--json",
            "--download",
            "-o",
            "dir with space",
        )
        self.target = self.root / "dir with space" / f"xun_global_{VERSION}.zip"

    def test_default_trust_rejects_self_signed_certificate(self):
        self.env.pop("CURL_CA_BUNDLE")
        self.env.pop("SSL_CERT_FILE", None)
        self.server.expect_rejection = True
        self.server.catalog = {"code": 0, "data": []}
        error = self.cli("fastboot", "--json", error=True)
        self.assertRegex(error, "(?i)certificate|SSL|TLS")
        self.assertTrue(self.server.tls_attempted)
        self.assertFalse(self.server.hits)

    def test_catalogue_and_download(self):
        self.server.catalog = {
            "code": 0,
            "data": [
                {
                    "id": 11,
                    "package_name": "★ Pad Global Fastboot File Download",
                    "package_url": f"https://{MIRROR}/rom/xun.tgz?t=123&s=xyz",
                    "key": "xun_global",
                },
                {
                    "id": 12,
                    "package_name": "Invalid",
                    "package_url": "file:///etc/unsafe.tgz",
                },
                {
                    "id": 13,
                    "package_name": "Invalid",
                    "package_url": "https://example.org/a.tgz",
                },
            ],
        }
        rows = json.loads(self.cli("fastboot", "--search", "XUN", "--json"))
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["name"], "Pad Global")
        self.cli("fastboot", "--id", "12", "--download", error=True)
        self.cli("fastboot", "--download", stdin="11\n")
        self.assertEqual((self.root / "downloads/xun.tgz").read_bytes(), PAYLOAD)
        self.assertEqual(self.server.hits[-1], "/rom/xun.tgz?t=123&s=xyz")
        self.cli("fastboot", "--id", "11", "--execute", "--serial", "ABC", error=True)

    def test_mi_assistant(self):
        package = self.root / "update.zip"
        with zipfile.ZipFile(package, "w") as archive:
            archive.writestr("payload.bin", b"firmware" * 10000)
            archive.writestr("META-INF/com/android/metadata", b"pre-device=xun")
        raw = package.read_bytes()
        assistant = socketserver.TCPServer(("127.0.0.1", 0), Assistant)
        self.addCleanup(assistant.server_close)
        assistant.received = {}
        assistant.size = len(raw)
        assistant.service = None
        assistant.fail = False
        threading.Thread(target=assistant.serve_forever, daemon=True).start()
        self.addCleanup(assistant.shutdown)
        self.env.update(
            TEST_DEVICES="ABC\tsideload",
            ANDROID_ADB_SERVER_PORT=str(assistant.server_address[1]),
        )
        self.env.pop("ADB_SERVER_SOCKET", None)
        self.env.pop("ANDROID_ADB_SERVER_ADDRESS", None)
        args = ("install", "--file", package, "--serial", "ABC", "--execute")
        self.server.ota = {"PkgRom": {}}
        self.assertIn("Validate", self.cli(*args, error=True))
        self.assertIsNone(assistant.service)
        self.assertEqual(self.server.query["pkg"], hashlib.md5(raw).hexdigest())
        self.assertEqual(self.server.query["options"], {"zone": 2})
        self.assertEqual(self.server.query["sn"], "private-serial")
        self.server.ota = {"PkgRom": {"Validate": "server-token"}}
        cancelled = self.cli(*args, "--reconnect", stdin="", error=True)
        self.assertIn("press Enter", cancelled)
        self.assertIn("Reconnect cancelled", cancelled)
        self.assertIsNone(assistant.service)
        self.cli(*args, "--mode", "xiaomi", "--reconnect", stdin="\n")
        self.assertEqual(
            assistant.service, f"sideload-host:{len(raw)}:65536:server-token:0".encode()
        )
        self.assertEqual(assistant.received[0] + assistant.received[1], raw)
        assistant.fail = b"FAILFAIL"
        self.assertIn("FAILFAIL", self.cli(*args, error=True))
        assistant.fail = b"000"
        self.assertIn("3 of 8 bytes", self.cli(*args, error=True))
        assistant.fail = b"99999999"
        self.assertIn("past EOF", self.cli(*args, error=True))
        logs = "".join(p.read_text() for p in (self.root / "logs").glob("*.log"))
        self.assertIn("FAILFAIL", logs)
        self.assertNotIn("server-token", logs)
        self.assertNotIn("private-serial", logs)

    def test_find_download_fallback_and_reuse(self):
        result = json.loads(self.cli(*self.args))
        self.assertEqual(self.server.query["d"], "xun_global")
        self.assertEqual(self.server.query["v"], "OS2.0.5.0.VMUMIXM")
        self.assertEqual(result["file_name"], "ota.zip")
        self.assertEqual(len(result["urls"]), 3)
        self.assertEqual(
            self.server.hits,
            [f"/{m}/{VERSION}/ota.zip?t=123&s=ab%2Bcd" for m in ("404", "bad", "ok")],
        )
        self.assertEqual(Path(result["path"]), self.target.relative_to(self.root))
        self.assertEqual(self.target.read_bytes(), PAYLOAD)
        self.assertFalse(list(self.target.parent.glob("*.part")))
        self.cli(*self.args)
        self.assertEqual(len(self.server.hits), 3)
        self.target.write_bytes(b"keep me")
        self.cli(*self.args, error=True)
        self.assertEqual(self.target.read_bytes(), b"keep me")

    def test_no_partial_or_unsafe_files(self):
        self.server.ota["MirrorList"].pop()
        self.assertIn("MD5 mismatch", self.cli(*self.args, error=True))
        self.assertFalse(list(self.target.parent.iterdir()))
        self.server.ota["LatestRom"]["device"] = "../escape"
        self.assertIn("Invalid OTA", self.cli(*self.args, error=True))
        self.assertEqual(len(self.server.hits), 2)
        self.assertFalse(list(self.root.glob("*.zip")))

    def test_stale_partial_is_untouched(self):
        self.target.parent.mkdir()
        partial = self.target.with_suffix(".zip.part")
        partial.write_bytes(b"other transfer")
        self.assertIn(".part", self.cli(*self.args, error=True))
        self.assertEqual(partial.read_bytes(), b"other transfer")
        self.assertFalse(self.server.hits)

    def test_no_update(self):
        self.server.ota = {}
        self.assertIn(
            "No update",
            self.cli(
                "find",
                "--device",
                "xun",
                "--os-version",
                "OS2.0.5.0.VMUMIXM",
                error=True,
            ),
        )
        self.assertFalse(self.log.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
