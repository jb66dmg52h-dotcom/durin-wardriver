"""Offline package and browser checks. No firmware build or serial device needed."""
from base64 import b64decode
from hashlib import md5, sha256
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_installer as installer
import stage_downloads as downloads

SHA = "ab" * 20
NAME = "durin-cardputer-adv"


def image():
    data = bytearray(4096)
    data[0], data[12], data[23] = 0xE9, 9, 1
    data[32:36] = b"\x32\x54\xcd\xab"
    label = b"DURIN ADV " + installer.adv_version().encode() + b"\0"
    data[100:100 + len(label)] = label
    data[-32:] = sha256(data[:-32]).digest()
    return bytes(data)


def table():
    records = b"".join(struct.pack("<HBBII16sI", 0x50AA, *entry, 0) for entry in (
        (1, 2, 0x9000, 0x6000, b"nvs"), (1, 1, 0xf000, 0x1000, b"phy_init"),
        (0, 0, 0x10000, 0x7f0000, b"factory"),
    ))
    checksum = md5(records, usedforsecurity=False).digest()
    return (records + b"\xeb\xeb" + b"\xff" * 14 + checksum).ljust(0xc00, b"\xff")


class Installer(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.checks = self.folder / "SHA256SUMS.txt"
        self.files = {
            "README.txt": (f"Durin for M5Stack Cardputer ADV (8 MiB)\nCommit {SHA}\n"
                           'esptool --chip esp32s3 --port PORT write-flash "@flash_args"\n').encode(),
            "flash_args": (b"--flash-mode dio --flash-freq 80m --flash-size 8MB\n"
                           b"0x0000 bootloader.bin\n0x8000 partitions.bin\n0x10000 firmware.bin\n"),
            "bootloader.bin": image(), "partitions.bin": table(), "firmware.bin": image(),
        }

    def package(self, changes=None):
        path = self.folder / (NAME + ".zip")
        with ZipFile(path, "w") as z:
            for name, data in {**self.files, **(changes or {})}.items():
                z.writestr(f"{NAME}/{name}", data)
        digest = sha256(path.read_bytes()).hexdigest()
        self.checks.write_bytes((f"{digest}  {NAME}.zip\n" +
                                 "0" * 64 + "  durin-xiao-esp32c5.zip\n").encode())
        return digest

    def test_checksums_and_commit(self):
        self.package()
        with self.assertRaises(ValueError):
            installer.load_package(self.folder, "0" * 40)
        checks = self.checks.read_bytes()
        for invalid in (checks + checks, b"a" * 64 + checks[64:], checks.replace(b"adv", b"c5")):
            self.checks.write_bytes(invalid)
            with self.assertRaises(ValueError):
                installer.load_package(self.folder, SHA)

    def test_refuse_bad_plan_even_if_checksum_matches(self):
        for name, data in [
            ("flash_args", self.files["flash_args"].replace(b"0x8000", b"0x9000")),
            ("bootloader.bin", image().ljust(0x8004, b"\xff")),
            ("firmware.bin", image().ljust(0x7f0004, b"\xff")),
            ("firmware.bin", image()[:12] + b"\x17" + image()[13:]),
            ("firmware.bin", image()[:-32] + b"\x00" * 32),
            ("partitions.bin", table().replace(b"nvs", b"ota")),
            ("partitions.bin", b""), ("firmware.factory.bin", image()), ("../secret", b"hidden"),
        ]:
            with self.subTest(name=name):
                self.package({name: data})
                with self.assertRaises(ValueError):
                    installer.load_package(self.folder, SHA)

    def test_bundled_page(self):
        digest = self.package()
        out = self.folder / "out"
        installer.build(self.folder, out, SHA)
        page = out / "durin-cardputer-adv.html"
        self.assertEqual((out / "SHA256SUMS.txt").read_text(),
                         f"{sha256(page.read_bytes()).hexdigest()}  {page.name}\n")
        html = page.read_text("utf8")
        self.assertIn("default-src 'none'", html)
        self.assertIn("@espressif/esptool-js", html)
        self.assertNotRegex(html, r"<script[^>]*\bsrc=")
        data = json.loads(re.search(r'id="payload">(.*?)</script>', html)[1])
        self.assertEqual(data["zipHash"], digest)
        for part, (name, address, _) in zip(data["parts"], installer.LAYOUT, strict=True):
            self.assertEqual(address, part["address"])
            self.assertEqual(self.files[name], b64decode(part["data"]))
        subprocess.run(["node", str(ROOT / "tests/test_installer.mjs"), str(page)], check=True)

    def test_downloads_match_the_same_build(self):
        self.package()
        # The installer test fixture uses a placeholder second checksum.
        node = self.folder / "durin-xiao-esp32c5.zip"
        node.write_bytes(b"synthetic second package")
        self.checks.write_bytes(downloads.manifest({
            name: (self.folder / name).read_bytes() for name in (NAME + ".zip", node.name)
        }))
        html = self.folder / "installer"
        out = self.folder / "downloads"
        installer.build(self.folder, html, SHA)
        def stage():
            downloads.stage(self.folder, html, out, SHA, "sample/durin")
        stage()
        names = (NAME + ".zip", node.name, NAME + ".html", "durin-display.html", "QUICK-START.txt")
        self.assertEqual({p.name for p in out.iterdir()}, {*names, "SHA256SUMS.txt"})
        expected = "".join(f"{sha256((out / n).read_bytes()).hexdigest()}  {n}\n" for n in names)
        self.assertEqual((out / "SHA256SUMS.txt").read_bytes(), expected.encode())
        self.assertIn(f"sample/durin/blob/{SHA}/", (out / "QUICK-START.txt").read_text())
        self.assertEqual((out / installer.HTML).read_bytes(), (html / installer.HTML).read_bytes())
        unknown = out / "private.csv"
        unknown.write_bytes(b"unrelated")
        with self.assertRaisesRegex(ValueError, "dedicated"):
            stage()
        self.assertEqual(unknown.read_bytes(), b"unrelated")
        page = html / installer.HTML
        page.write_bytes(page.read_bytes().replace(SHA.encode(), b"0" * 40))
        with self.assertRaisesRegex(ValueError, "Installer checksum"):
            stage()
        (html / "SHA256SUMS.txt").write_bytes(downloads.manifest({installer.HTML: page.read_bytes()}))
        with self.assertRaisesRegex(ValueError, "Installer and USB"):
            stage()
        node.write_bytes(b"different")
        with self.assertRaisesRegex(ValueError, "Firmware archive"):
            stage()


if __name__ == "__main__":
    unittest.main()
