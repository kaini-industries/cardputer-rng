"""Exercise release checks without a board, compiler or PlatformIO installation."""

import hashlib
import io
import json
import os
import shlex
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch
from zipfile import ZipFile

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools import verify_firmware as fw
from tools import package_preview as preview


def image(app, identity=b""):
    header = bytearray(24)
    header[:4] = b"\xe9\x01\x02\x3f"
    header[12], header[23] = 9, 1
    payload = b"\x32\x54\xcd\xab" + identity if app else b"\x50\0\0\0"
    payload += bytes(-len(payload) % 4)
    check = 0xEF
    for byte in payload:
        check ^= byte
    data = header + struct.pack("<II", 0x3C000020, len(payload)) + payload
    data += bytes(15 - len(data) % 16) + bytes([check])
    return data + hashlib.sha256(data).digest()


def table(layout=fw.LAYOUT):
    data = b"".join(struct.pack("<2sBBII16sI", b"\xaaP", kind, sub, start, size,
                                label.encode(), 0) for label, kind, sub, start, size in layout)
    return (data + b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(data).digest()).ljust(3072, b"\xff")


class FirmwareTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.build = Path(temp.name)
        self.out = self.build / "release"
        root = self.build / "project"
        self.enterContext(patch.object(fw, "ROOT", root))
        self.inputs = ["platformio.ini", "src/main.cpp", "src/ui.h", "include/custom.hpp",
                       "lib/panel/src/panel.cpp", "lib/panel/library.json", "lib/input/input.h"]
        for name in self.inputs:
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        self.source = fw.source_sha256(root)
        self.marker = fw.SOURCE_TAG + self.source.encode() + b"\0"
        (self.build / "bootloader.bin").write_bytes(image(False))
        (self.build / "firmware.bin").write_bytes(image(True, self.marker))
        (self.build / "partitions.bin").write_bytes(table())
        self.ota = self.build / "boot_app0.bin"
        ota = bytearray(b"\xff" * 8192)
        ota[:4], ota[28:32], ota[4096:4100] = b"\x01\0\0\0", bytes.fromhex("9a984347"), bytes(4)
        self.ota.write_bytes(ota)

    def test_package_round_trip(self):
        fw.verify(self.build, self.out, self.ota)
        self.assertEqual(fw.verify(self.out), (len(image(True, self.marker)), 0x330000))
        manifest = json.loads((self.out / "manifest.json").read_text())
        self.assertEqual(manifest["source_sha256"], self.source)
        self.assertEqual(manifest["environment"], "cardputer-adv")
        self.assertEqual(manifest["target_models"], ["Cardputer", "Cardputer v1.1", "Cardputer-Adv"])
        self.assertEqual({name: info["offset"] for name, info in manifest["images"].items()},
                         {"bootloader.bin": 0, "partitions.bin": 0x8000,
                          "boot_app0.bin": 0xE000, "firmware.bin": 0x10000})
        for line in (self.out / "SHA256SUMS").read_text().splitlines():
            digest, name = line.split()
            self.assertEqual(digest, hashlib.sha256((self.out / name).read_bytes()).hexdigest())
        for name in ("manifest.json", "SHA256SUMS", "boot_app0.bin"):
            with self.subTest(name=name):
                path = self.out / name
                original = path.read_bytes()
                path.write_bytes(b"damaged")
                with self.assertRaisesRegex(ValueError, name):
                    fw.verify(self.out)
                path.write_bytes(original)

    def test_missing_release_files(self):
        fw.verify(self.build, self.out, self.ota)
        for path in list(self.out.iterdir()):
            with self.subTest(name=path.name):
                original = path.read_bytes()
                path.unlink()
                with self.assertRaises(FileNotFoundError):
                    fw.verify(self.out)
                path.write_bytes(original)
        for name in ("manifest.json", "SHA256SUMS", "boot_app0.bin"):
            (self.out / name).unlink()
        with patch.object(sys, "argv", ["verify_firmware.py", str(self.out)]), redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as error:
                fw.main()
            self.assertEqual(error.exception.code, 2)
        with patch.object(sys, "argv", ["verify_firmware.py", "--raw-build", str(self.out)]):
            with redirect_stdout(io.StringIO()):
                fw.main()

    def test_build_flags_identify_sources(self):
        output = io.StringIO()
        with patch.object(sys, "argv", ["verify_firmware.py", "--build-flags"]), redirect_stdout(output):
            fw.main()
        self.assertEqual(shlex.split(output.getvalue()), [f'-DCARDPUTER_SOURCE_SHA256="{self.source}"'])

    def test_benchmark_image_is_never_packaged(self):
        for marker in (b"ADV-BENCH-v1", fw.BENCHMARK_SCHEMA.encode()):
            with self.subTest(marker=marker):
                (self.build / "firmware.bin").write_bytes(image(True, self.marker + marker))
                with self.assertRaisesRegex(ValueError, "benchmark"):
                    fw.verify(self.build, self.out, self.ota)
                self.assertFalse(self.out.exists())

    def prepare_preview(self):
        raw = fw.ROOT / ".pio/build/cardputer-adv"
        raw.mkdir(parents=True)
        for name in ("bootloader.bin", "firmware.bin", "partitions.bin"):
            (raw / name).write_bytes((self.build / name).read_bytes())
        packages = self.build / "packages"
        ota = packages / "framework-arduinoespressif32/tools/partitions/boot_app0.bin"
        ota.parent.mkdir(parents=True)
        ota.write_bytes(self.ota.read_bytes())
        self.enterContext(patch.dict(os.environ, {"PLATFORMIO_PACKAGES_DIR": str(packages)}))
        for name in preview.NOTICES:
            (fw.ROOT / name).write_text(name)
        self.revision = "a" * 40 + "-dirty\n"
        self.enterContext(patch.object(preview, "revision", return_value=self.revision))
        return raw

    def test_preview_build_verify_and_repeat(self):
        raw = self.prepare_preview()
        output = fw.ROOT / "release/universal-preview"
        with patch.object(preview.subprocess, "run") as run, redirect_stdout(io.StringIO()):
            with patch.object(sys, "argv", ["package_preview.py"]):
                preview.main()
            run.assert_called_once_with(["pio", "run", "-e", "cardputer-adv"], cwd=fw.ROOT, check=True)
            with patch.object(sys, "argv", ["package_preview.py", "--verify", str(output)]):
                preview.main()
            original = (output / "SHA256SUMS").read_bytes()
            (output / "personal.txt").write_text("keep")
            with patch.object(sys, "argv", ["package_preview.py", "--skip-build", "--output", str(output)]):
                preview.main()
            self.assertEqual(run.call_count, 1)
        self.assertEqual((output / "personal.txt").read_text(), "keep")
        self.assertEqual((output / "SHA256SUMS").read_bytes(), original)
        self.assertEqual((output / "REVISION").read_text(), self.revision)
        with ZipFile(output / preview.STANDALONE) as archive:
            self.assertEqual(archive.read("firmware.bin"), (output / preview.LAUNCHER).read_bytes())
            self.assertEqual(archive.read("firmware.bin"), (raw / "firmware.bin").read_bytes())
            for name in preview.EXTRAS:
                self.assertEqual(archive.read(name), (output / name).read_bytes())

    def test_preview_refuses_conflicts_and_failed_rebuilds(self):
        raw = self.prepare_preview()
        self.out.mkdir()
        (self.out / "LICENSE").write_text("unrelated")
        with self.assertRaisesRegex(ValueError, "refusing"):
            preview.package_preview(self.out, self.revision)
        self.assertEqual((self.out / "LICENSE").read_text(), "unrelated")
        (self.out / "LICENSE").unlink()
        preview.package_preview(self.out, self.revision)
        original = {path.name: path.read_bytes() for path in self.out.iterdir()}
        for identity, reason in [(b"stale", "source identity"),
                                 (self.marker + bytes(0xc0000), "Launcher slot")]:
            with self.subTest(reason=reason):
                (raw / "firmware.bin").write_bytes(image(True, identity))
                with self.assertRaisesRegex(ValueError, reason):
                    preview.package_preview(self.out, self.revision)
                self.assertEqual({p.name: p.read_bytes() for p in self.out.iterdir()}, original)

    def test_preview_verification_checks_contents_beyond_outer_checksums(self):
        self.prepare_preview()
        preview.package_preview(self.out, self.revision)
        with self.assertRaisesRegex(ValueError, "REVISION"):
            preview.verify_preview(self.out, "another revision")
        launcher = self.out / preview.LAUNCHER
        original = launcher.read_bytes()
        launcher.write_bytes(image(True, self.marker + b"other app"))
        with self.assertRaisesRegex(ValueError, "SHA256SUMS"):
            preview.verify_preview(self.out, self.revision)
        with self.assertRaisesRegex(ValueError, "refusing"):
            preview.package_preview(self.out, self.revision)
        (self.out / "SHA256SUMS").write_bytes(preview.checksums(self.out))
        with self.assertRaisesRegex(ValueError, "apps differ"):
            preview.verify_preview(self.out, self.revision)
        launcher.write_bytes(original)
        with ZipFile(self.out / preview.STANDALONE, "a") as archive:
            archive.writestr("../unexpected-file", "unexpected")
        (self.out / "SHA256SUMS").write_bytes(preview.checksums(self.out))
        with self.assertRaisesRegex(ValueError, "ZIP entries"):
            preview.verify_preview(self.out, self.revision)

    def test_unidentified_or_ambiguous_build_is_rejected(self):
        for marker in (b"", self.marker * 2, self.marker[:-2] + b"X\0"):
            with self.subTest(marker=marker):
                (self.build / "firmware.bin").write_bytes(image(True, marker))
                with self.assertRaisesRegex(ValueError, "source identity"):
                    fw.verify(self.build, self.out, self.ota)
                self.assertFalse(self.out.exists())

    def test_stale_sources_cannot_be_repackaged(self):
        fw.verify(self.build, self.out, self.ota)
        for name in self.inputs:
            with self.subTest(name=name):
                path = fw.ROOT / name
                path.write_text("changed")
                with self.assertRaisesRegex(ValueError, "source identity"):
                    fw.verify(self.out)
                with self.assertRaisesRegex(ValueError, "source identity"):
                    fw.verify(self.build, self.build / "stale", self.ota)
                self.assertFalse((self.build / "stale").exists())
                path.write_text(name)
        (fw.ROOT / "src/ui.h").rename(fw.ROOT / "src/renamed.h")
        with self.assertRaisesRegex(ValueError, "source identity"):
            fw.verify(self.out)

    def test_docs_and_examples_do_not_change_source_identity(self):
        for name in ("README.md", "lib/panel/README.md", "include/README", "lib/panel/examples/main.cpp"):
            path = fw.ROOT / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("documentation")
        self.assertEqual(fw.source_sha256(fw.ROOT), self.source)

    def test_invalid_images_are_never_packaged(self):
        for name in ("bootloader.bin", "firmware.bin"):
            path = self.build / name
            original = path.read_bytes()
            errors = {0: "header", 3: "8 MB", 12: "ESP32-S3", -1: "digest"}
            for byte, reason in errors.items():
                with self.subTest(name=name, byte=byte):
                    bad = bytearray(original)
                    bad[byte] ^= 0x10
                    path.write_bytes(bad)
                    with self.assertRaisesRegex(ValueError, reason):
                        fw.verify(self.build, self.out, self.ota)
                    self.assertFalse(self.out.exists())
            path.write_bytes(original)

    def test_partition_bounds_and_checksum(self):
        for start in (0x700000, 0x800000):
            layout = fw.LAYOUT[:-1] + (("coredump", 1, 3, start, 0x10000),)
            with self.assertRaisesRegex(ValueError, "overlaps|exceeds"):
                fw.check_partitions(table(layout))
        bad = bytearray(table())
        bad[32 * len(fw.LAYOUT) + 16] ^= 1
        with self.assertRaisesRegex(ValueError, "MD5"):
            fw.check_partitions(bad)

    def test_oversized_application(self):
        (self.build / "firmware.bin").write_bytes(bytes(0x330001))
        with self.assertRaisesRegex(ValueError, "exceeds"):
            fw.verify(self.build)

    def test_slot_limit_counts_the_entire_file_before_packaging(self):
        size = (self.build / "firmware.bin").stat().st_size
        with self.assertRaisesRegex(ValueError, "exceeds.*Launcher slot"):
            fw.verify(self.build, self.out, self.ota, slot_size=size - 1)
        self.assertFalse(self.out.exists())
        fw.verify(self.build, self.out, self.ota, slot_size=size)
        self.assertEqual(fw.verify(self.out), (size, 0x330000))
        with self.assertRaisesRegex(ValueError, "exceeds.*Launcher slot"):
            fw.verify(self.out, slot_size=size - 1)

    def test_slot_size_cli(self):
        fw.verify(self.build, self.out, self.ota)
        size = (self.out / "firmware.bin").stat().st_size
        for value in ("0xc0000", "786432"):
            args = ["verify_firmware.py", "--slot-size", value, str(self.out)]
            output = io.StringIO()
            with self.subTest(value=value), patch.object(sys, "argv", args), redirect_stdout(output):
                fw.main()
                self.assertIn(f"{0xc0000 - size} bytes free", output.getvalue())

    def test_invalid_slot_size_cli(self):
        for value in ("0", "-1", "0x800001", "768KB"):
            args = ["verify_firmware.py", "--slot-size", value, "--raw-build", str(self.build)]
            error = io.StringIO()
            with self.subTest(value=value), patch.object(sys, "argv", args), redirect_stderr(error):
                with self.assertRaises(SystemExit) as result:
                    fw.main()
                self.assertEqual(result.exception.code, 2)
                self.assertIn("--slot-size", error.getvalue().splitlines()[-1])

    def test_wrong_ota_initializer(self):
        self.ota.write_bytes(bytes(8192))
        with self.assertRaisesRegex(ValueError, "boot_app0"):
            fw.verify(self.build, self.out, self.ota)
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
