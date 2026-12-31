#!/usr/bin/env python3
"""Build and verify the universal Cardputer preview. This tool produces no stable releases."""

import argparse
import hashlib
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile, ZipInfo

if __package__:
    from . import verify_firmware as fw
else:
    import verify_firmware as fw


LAUNCHER = "Cardputer-RNG-Universal-Preview.bin"
STANDALONE = "cardputer-rng-universal-preview-firmware.zip"
NOTICES = ("LICENSE", "THIRD_PARTY.md")
EXTRAS = (*NOTICES, "REVISION")
ASSETS = (LAUNCHER, STANDALONE, *EXTRAS)
CONTENTS = ("bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin",
            "manifest.json", "SHA256SUMS", *EXTRAS)


def revision():
    def git(*args):
        return subprocess.check_output(["git", "--no-optional-locks", *args], cwd=fw.ROOT, text=True).strip()

    head = git("rev-parse", "--verify", "HEAD")
    changes = git("status", "--porcelain", "--", "src", "include", "lib", "platformio.ini", *NOTICES)
    return head + ("-dirty" if changes else "") + "\n"


def checksums(directory):
    lines = []
    for name in ASSETS:
        with (directory / name).open("rb") as stream:
            lines.append(f"{hashlib.file_digest(stream, 'sha256').hexdigest()}  {name}\n")
    return "".join(lines).encode()


def verify_preview(directory, revision_text):
    """Check the distributable files themselves, including the app inside the ZIP."""
    if (directory / "SHA256SUMS").read_bytes() != checksums(directory):
        raise ValueError("preview SHA256SUMS disagrees with the published files")
    if (directory / "REVISION").read_bytes() != revision_text.encode():
        raise ValueError("preview REVISION differs from this checkout")
    for name in NOTICES:
        if (directory / name).read_bytes() != (fw.ROOT / name).read_bytes():
            raise ValueError(f"preview {name} differs from this checkout")

    with TemporaryDirectory() as tmp, ZipFile(directory / STANDALONE) as archive:
        if sorted(archive.namelist()) != sorted(CONTENTS):
            raise ValueError("unexpected or missing standalone ZIP entries")
        if sum(item.file_size for item in archive.infolist()) > fw.FLASH_BYTES:
            raise ValueError("oversized standalone ZIP contents")
        package = Path(tmp)
        for name in CONTENTS:
            data = archive.read(name)
            if name in EXTRAS and data != (directory / name).read_bytes():
                raise ValueError(f"standalone {name} differs from the preview")
            (package / name).write_bytes(data)
        used, _ = fw.verify(package, slot_size=fw.LAUNCHER_SLOT)
        if (package / "firmware.bin").read_bytes() != (directory / LAUNCHER).read_bytes():
            raise ValueError("Launcher and standalone apps differ")
        return used


def stage_preview(directory, revision_text):
    with TemporaryDirectory() as tmp:
        package = Path(tmp)
        fw.verify(fw.ROOT / ".pio/build" / fw.ENVIRONMENT, package, slot_size=fw.LAUNCHER_SLOT)
        for name in NOTICES:
            (directory / name).write_bytes((fw.ROOT / name).read_bytes())
        (directory / "REVISION").write_text(revision_text, encoding="ascii", newline="\n")
        (directory / LAUNCHER).write_bytes((package / "firmware.bin").read_bytes())
        with ZipFile(directory / STANDALONE, "w") as archive:
            for name in CONTENTS:
                source = directory if name in EXTRAS else package
                # Fixed dates make repeated packaging of the same build reproducible.
                archive.writestr(ZipInfo(name), (source / name).read_bytes(), compress_type=ZIP_DEFLATED)
        (directory / "SHA256SUMS").write_bytes(checksums(directory))
    verify_preview(directory, revision_text)


def package_preview(output, revision_text):
    # Only replace a complete, intact previous preview. Never empty the output directory.
    output.mkdir(parents=True, exist_ok=True)
    names = (*ASSETS, "SHA256SUMS")
    paths = [output / name for name in names]
    if any(path.exists() or path.is_symlink() for path in paths):
        if (not all(path.is_file() and not path.is_symlink() for path in paths)
                or (output / "SHA256SUMS").read_bytes() != checksums(output)):
            raise ValueError(f"refusing to replace unrelated or modified files in {output}. Use --output DIR")
    with TemporaryDirectory(dir=output) as tmp:
        stage_preview(Path(tmp), revision_text)
        for path in paths:
            (Path(tmp) / path.name).replace(path)
    return verify_preview(output, revision_text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="destination (default: release/universal-preview)")
    parser.add_argument("--skip-build", action="store_true", help="package an existing PlatformIO build")
    parser.add_argument("--verify", type=Path, metavar="DIR", help="only verify a preview against this checkout")
    args = parser.parse_args()
    if args.verify and (args.output or args.skip_build):
        parser.error("--verify must be used alone")
    try:
        if args.verify:
            output = args.verify
            used = verify_preview(output, revision())
        else:
            if not args.skip_build:
                subprocess.run(["pio", "run", "-e", fw.ENVIRONMENT], cwd=fw.ROOT, check=True)
            output = args.output or fw.ROOT / "release/universal-preview"
            used = package_preview(output, revision())
    except (OSError, ValueError, BadZipFile, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))
    print(f"Verified universal preview in {output}. Launcher uses {used}/{fw.LAUNCHER_SLOT} bytes.")


if __name__ == "__main__":
    main()
