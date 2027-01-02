"""Exercise local handoff safety using synthetic ZIPs. No toolchain or board needed."""
from hashlib import sha256
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prepare_handoff as handoff

ADV, C5 = handoff.ADV, handoff.C5
COMMIT = "12345678" * 5
VERSION = handoff.adv_version()


class HandoffTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.source = Path(tmp.name)
        self.out = self.source / "handoff"
        self.node_version = handoff.c5_version()
        self.c5 = bytes(48) + self.node_version.encode().ljust(32, b"\0") + bytes(96)
        self.adv = b"DURIN ADV " + VERSION.encode() + b"\0" + self.c5
        self.pack()

    def pack(self, *, adv=None, c5=None, extra=None, stale=None):
        lines = []
        for board, payload in ((ADV, adv or self.adv), (C5, c5 or self.c5)):
            archive = self.source / f"{board}.zip"
            with ZipFile(archive, "w") as z:
                sha = "0" * 40 if stale == board else COMMIT
                z.writestr(f"{board}/README.txt", f"Commit {sha}\n")
                z.writestr(f"{board}/firmware.bin", payload)
                for name in ["flash_args", "partitions.bin", "bootloader.bin"]:
                    z.writestr(f"{board}/{name}", name)
                if board == C5:
                    z.writestr(f"{board}/ota_data_initial.bin", b"\xff" * 8192)
                if board == extra:
                    z.writestr(f"{board}/firmware.factory.bin", b"padded image")
            lines.append(f"{sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n")
        (self.source / "SHA256SUMS.txt").write_bytes("".join(lines).encode())

    def stage(self):
        handoff.stage(self.source, self.out, COMMIT, VERSION, "sample/durin", "42")

    def test_clean_pair_and_manifest(self):
        self.stage()
        self.stage()  # An unchanged retry is safe.
        files = {p.relative_to(self.out).as_posix(): p.read_bytes()
                 for p in self.out.rglob("*") if p.is_file()}
        manifest = files.pop("SHA256SUMS.txt")
        self.assertEqual(manifest, "".join(f"{sha256(data).hexdigest()}  {name}\n"
                                          for name, data in sorted(files.items())).encode())
        self.assertEqual(set(files), {"START-HERE.txt", "REPORT.txt", "CLUSTER-HEALTH.html",
                                      f"recovery-only/{C5}.zip",
                                      *(f"{ADV}/{name}" for name in (
                                          "bootloader.bin", "partitions.bin", "firmware.bin",
                                          "flash_args", "README.txt"))})
        self.assertEqual(files["CLUSTER-HEALTH.html"],
                         (handoff.ROOT / "tools/cluster-health.html").read_bytes())
        self.assertEqual(files[f"{ADV}/firmware.bin"], self.adv)
        self.assertEqual(files[f"recovery-only/{C5}.zip"], (self.source / f"{C5}.zip").read_bytes())
        for doc in ("START-HERE.txt", "REPORT.txt"):
            for value in (COMMIT, VERSION, self.node_version):
                self.assertIn(value.encode(), files[doc])
        self.assertIn(b"https://github.com/sample/durin/actions/runs/42", files["START-HERE.txt"])

    def test_changed_zip(self):
        with (self.source / f"{C5}.zip").open("ab") as archive:
            archive.write(b"modified after verification")
        with self.assertRaisesRegex(ValueError, "verified pair"):
            self.stage()
        self.assertFalse(self.out.exists())

    def test_inconsistent_pair_even_with_matching_checksums(self):
        misleading = self.c5 + b"DURIN ADV " + VERSION.encode() + b"\0"
        wrong_node = self.c5[:48] + b"9.9.9".ljust(32, b"\0") + self.c5[80:]
        cases = {
            "stale ADV commit": {"stale": ADV},
            "stale C5 commit": {"stale": C5},
            "extra ADV file": {"extra": ADV},
            "extra C5 file": {"extra": C5},
            "unrelated version string": {"adv": b"library " + VERSION.encode() + b"\0" + self.c5},
            "wrong ADV version": {"adv": b"stale\0" + self.c5},
            "previous ADV release": {"adv": b"DURIN ADV 1.0\0" + self.c5},
            "longer ADV version": {"adv": b"DURIN ADV " + VERSION.encode() + b"0\0" + self.c5},
            "ADV label only in C5": {"adv": b"old\0" + misleading, "c5": misleading},
            "wrong C5 version": {"adv": self.adv.replace(self.c5, wrong_node), "c5": wrong_node},
            "duplicate C5 app": {"adv": self.adv + self.c5},
            "mismatched C5 app": {"c5": self.c5 + b"mismatch"},
            "incremental app": {"adv": self.adv + b"DURIN_CI_INCREMENTAL_NODE"},
        }
        for label, case in cases.items():
            with self.subTest(label):
                self.out = self.source / label
                self.pack(**case)
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertFalse(self.out.exists())

    def test_completed_report_survives_retry(self):
        self.stage()
        report = self.out / "REPORT.txt"
        report.write_bytes(b"completed report")
        with self.assertRaisesRegex(ValueError, "REPORT.txt"):
            self.stage()
        self.assertEqual(report.read_bytes(), b"completed report")

    def test_does_not_overwrite_local_files(self):
        for name in ("notes.csv", "SHA256SUMS.txt", "START-HERE.txt"):
            with self.subTest(name=name):
                self.out = self.source / ("test-" + name)
                self.out.mkdir()
                path = self.out / name
                path.write_bytes(b"preserve me")
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertEqual(path.read_bytes(), b"preserve me")
                self.assertEqual(list(self.out.iterdir()), [path])


if __name__ == "__main__":
    unittest.main()
