#!/usr/bin/env python3
"""Check a universal Cardputer build or release directory, optionally packaging it."""

import argparse
import hashlib
import json
import os
import struct
from functools import reduce
from operator import xor
from pathlib import Path
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[1]
ENVIRONMENT = "cardputer-adv"
TARGET_MODELS = ("Cardputer", "Cardputer v1.1", "Cardputer-Adv")
LAUNCHER_SLOT = 0xC0000
FLASH_BYTES = 8 * 1024 * 1024
# Arduino-ESP32 3.3.5 tools/partitions/default_8MB.csv and tools/pioarduino-build.py
# Pin the complete layout so a build with a different OTA scheme cannot be shipped.
LAYOUT = (
    # label, type, subtype, offset, size
    ("nvs",      1, 0x02, 0x009000, 0x005000),
    ("otadata",  1, 0x00, 0x00E000, 0x002000),
    ("app0",     0, 0x10, 0x010000, 0x330000),
    ("app1",     0, 0x11, 0x340000, 0x330000),
    ("spiffs",   1, 0x82, 0x670000, 0x180000),
    ("coredump", 1, 0x03, 0x7F0000, 0x010000),
)
TABLE_OFFSET = 0x8000
OTA_SHA256 = "f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0"
SOURCE_TAG = b"cardputer-source-sha256:"
BENCHMARK_SCHEMA = "ADV-BENCH-v3"
SOURCE_SUFFIXES = {
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inc", ".inl",
    ".ipp", ".tpp", ".ino", ".s", ".asm", ".ld",
}


def source_sha256(root):
    """Identify project build inputs independently of checkout location and timestamps."""
    inputs = [root / "platformio.ini"]
    for folder in ("src", "include", "lib"):
        for path in (root / folder).rglob("*"):
            if folder == "lib" and {"examples", "reference", "test", "tests"}.intersection(
                    path.relative_to(root).parts[2:-1]):
                continue
            if path.suffix.lower() not in SOURCE_SUFFIXES and path.name not in {
                    "library.json", "library.properties"}:
                continue
            if path.is_file():
                inputs.append(path)
    digest = hashlib.sha256()
    for path in sorted(inputs, key=lambda p: p.relative_to(root).as_posix()):
        digest.update(path.relative_to(root).as_posix().encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


def check_partitions(data):
    if len(data) != 0xC00:
        raise ValueError("expected a 3072-byte partition table")
    partitions = {}
    end = TABLE_OFFSET + 0x1000
    for index, expected in enumerate(LAYOUT):
        entry = struct.unpack_from("<2sBBII16sI", data, 32 * index)
        magic, kind, subtype, offset, size, label, flags = entry
        name = label.rstrip(b"\0").decode("ascii")
        if offset < end or not size or offset + size > FLASH_BYTES:
            raise ValueError(f"{name} overlaps another region or exceeds flash")
        if magic != b"\xaa\x50" or flags or (name, kind, subtype, offset, size) != expected:
            raise ValueError(f"partition {index} differs from default_8MB.csv")
        end = offset + size
        partitions[name] = dict(offset=offset, size=size, end_exclusive=end)
    pos = 32 * len(LAYOUT)
    # ESP-IDF's on-disk partition checksum record, followed by erased flash.
    checksum = hashlib.md5(data[:pos]).digest()
    footer = b"\xeb\xeb" + b"\xff" * 14 + checksum
    if data[pos:] != footer.ljust(len(data) - pos, b"\xff"):
        raise ValueError("malformed partition table or invalid MD5")
    return partitions


def check_image(name, data, capacity):
    if len(data) > capacity:
        raise ValueError(f"{name} exceeds its {capacity}-byte flash region")
    if len(data) < 64 or data[0] != 0xE9 or not 1 <= data[1] <= 16:
        raise ValueError(f"{name} has an invalid ESP image header")
    if data[12:14] != b"\x09\x00" or data[3] >> 4 != 3:
        raise ValueError(f"{name} must declare ESP32-S3 and 8 MB flash")
    # Distinguish the ESP-IDF app descriptor from the bootloader descriptor.
    marker = b"\x32\x54\xcd\xab" if name == "firmware.bin" else b"\x50"
    if not data.startswith(marker, 32):
        raise ValueError(f"unexpected image type for {name}")
    if data[23] != 1 or hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError(f"{name} has a missing or invalid SHA256 digest")
    pos, checksum = 24, 0xEF
    for _ in range(data[1]):
        if pos + 8 > len(data) - 32:
            raise ValueError(f"{name} has a truncated segment header")
        size = struct.unpack_from("<I", data, pos + 4)[0]
        pos += 8
        if size % 4 or pos + size > len(data) - 32:
            raise ValueError(f"{name} has an invalid segment size")
        checksum = reduce(xor, data[pos:pos + size], checksum)
        pos += size
    if data[pos:-32] != bytes(15 - pos % 16) + bytes([checksum]):
        raise ValueError(f"{name} has invalid padding or segment checksum")


def package_files(images, partitions, source_id):
    offsets = {"bootloader.bin": 0, "partitions.bin": TABLE_OFFSET,
               "boot_app0.bin": partitions["otadata"]["offset"],
               "firmware.bin": partitions["app0"]["offset"]}
    sums = {name: hashlib.sha256(images[name]).hexdigest() for name in offsets}
    if sums["boot_app0.bin"] != OTA_SHA256:
        raise ValueError("boot_app0.bin differs from Arduino-ESP32 3.3.5")
    metadata = {
        "environment": ENVIRONMENT,
        "target_models": TARGET_MODELS,
        "chip": "esp32s3",
        "flash_bytes": FLASH_BYTES,
        "source_sha256": source_id,
        "platformio_ini_sha256": hashlib.sha256((ROOT / "platformio.ini").read_bytes()).hexdigest(),
        "partitions": partitions,
        "images": {name: dict(offset=offset, size=len(images[name]), sha256=sums[name])
                   for name, offset in offsets.items()},
    }
    manifest = (json.dumps(metadata, indent=2) + "\n").encode()
    sums["manifest.json"] = hashlib.sha256(manifest).hexdigest()
    checksums = "".join(f"{digest}  {name}\n" for name, digest in sums.items())
    return {**images, "manifest.json": manifest, "SHA256SUMS": checksums.encode()}


def verify(build, package=None, boot_app0=None, *, release=None, slot_size=None):
    # A directory passed on its own is a release, even if metadata is missing.
    if release is None:
        release = package is None and boot_app0 is None
    if release and (package or boot_app0):
        raise ValueError("release verification cannot override or replace package files")
    images = {name: (build / name).read_bytes()
              for name in ("bootloader.bin", "partitions.bin", "firmware.bin")}
    parts = check_partitions(images["partitions.bin"])
    check_image("bootloader.bin", images["bootloader.bin"], TABLE_OFFSET)
    app = images["firmware.bin"]
    check_image("firmware.bin", app, parts["app0"]["size"])
    if b"ADV-BENCH-v" in app:
        raise ValueError("firmware.bin contains benchmark instrumentation. Rebuild the shipping firmware")
    # A Launcher installation can have a smaller slot than standalone app0.
    # Count the whole file, including alignment padding and the appended digest.
    if slot_size is not None:
        if not 0 < slot_size <= FLASH_BYTES:
            raise ValueError(f"--slot-size must be between 1 and {FLASH_BYTES} bytes")
        if len(app) > slot_size:
            raise ValueError(f"firmware.bin ({len(app)} bytes) exceeds the {slot_size}-byte Launcher slot")
    # Check the marker compiled into main.cpp before generating any metadata.
    # A build left over from before a source edit must never be relabelled.
    source_id = source_sha256(ROOT)
    if app.count(SOURCE_TAG) != 1 or SOURCE_TAG + source_id.encode() + b"\0" not in app:
        raise ValueError("firmware.bin has missing or stale source identity. Rebuild with PlatformIO")
    if release or package or boot_app0:
        core = Path(os.getenv("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
        packages = Path(os.getenv("PLATFORMIO_PACKAGES_DIR", core / "packages"))
        default = packages / "framework-arduinoespressif32/tools/partitions/boot_app0.bin"
        ota = build / "boot_app0.bin" if release else boot_app0 or default
        images["boot_app0.bin"] = ota.read_bytes()
        files = package_files(images, parts, source_id)
        if release:
            for name in ("manifest.json", "SHA256SUMS"):
                if files[name] != (build / name).read_bytes():
                    raise ValueError(f"{name} disagrees with images or platformio.ini")
        if package:
            package.mkdir(parents=True, exist_ok=True)
            with TemporaryDirectory(dir=package) as staging:
                for name, data in files.items():
                    (Path(staging) / name).write_bytes(data)
                for name in files:
                    (Path(staging) / name).replace(package / name)
    return len(app), parts["app0"]["size"]


def parse_slot_size(text):
    try:
        return int(text, 16 if text.lower().startswith("0x") else 10)
    except ValueError:
        raise argparse.ArgumentTypeError("expected decimal or 0x-prefixed hexadecimal bytes") from None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release", nargs="?", type=Path, help="verify a complete release directory")
    parser.add_argument("--raw-build", type=Path, help="use an alternate PlatformIO build directory")
    parser.add_argument("--build-flags", action="store_true", help="emit the PlatformIO source identity flag")
    parser.add_argument("--package", type=Path, help="write the verified images and checksums here")
    parser.add_argument("--boot-app0", type=Path, help="override the Arduino boot_app0.bin path")
    parser.add_argument("--slot-size", type=parse_slot_size, metavar="BYTES",
                        help="also require firmware.bin to fit a Launcher slot (e.g. 0xc0000 or 786432)")
    args = parser.parse_args()
    if args.release and (args.raw_build or args.package or args.boot_app0):
        parser.error("release verification cannot use raw build or packaging options")
    try:
        if args.build_flags:
            if args.release or args.raw_build or args.package or args.boot_app0 or args.slot_size is not None:
                parser.error("--build-flags must be used alone")
            print(f"""-DCARDPUTER_SOURCE_SHA256='"{source_sha256(ROOT)}"'""")
            return
        build = args.release or args.raw_build or ROOT / ".pio/build" / ENVIRONMENT
        used, size = verify(build, args.package, args.boot_app0, release=args.release is not None,
                            slot_size=args.slot_size)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"Verified ESP32-S3, 8 MB, default_8MB.csv. Firmware uses {used}/{size} bytes.")
    if args.slot_size is not None:
        print(f"Firmware fits the {args.slot_size}-byte Launcher slot with {args.slot_size - used} bytes free.")


if __name__ == "__main__":
    main()
