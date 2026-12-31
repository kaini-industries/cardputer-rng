#!/usr/bin/env python3
"""Build a pair of disposable ADV measurements. Never upload or open a port."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import verify_firmware as fw

BASELINE = "508e1339c90bd123670d5e5676f4f12705281b7f"
SCHEMA = fw.BENCHMARK_SCHEMA
OUTPUT = ROOT / "release/adv-benchmark"
IMAGES = ("baseline", "candidate")


def copy_inputs(project, image):
    directories = ("src", "include", "lib")
    if image == "baseline":
        tag = subprocess.check_output(["git", "rev-parse", "v0.8^{commit}"], cwd=ROOT, text=True)
        if tag.strip() != BASELINE:
            raise ValueError("expected the original v0.8 tag")
        # The v0.8 tree has no tracked include/ directory.
        data = subprocess.check_output(["git", "archive", BASELINE, "platformio.ini", "src", "lib"], cwd=ROOT)
        with tarfile.open(fileobj=io.BytesIO(data)) as tree:
            tree.extractall(path=project, filter="data")
    else:
        shutil.copyfile(ROOT / "platformio.ini", project / "platformio.ini")
        for name in directories:
            if (ROOT / name).exists():
                shutil.copytree(ROOT / name, project / name)
    (project / "tools").mkdir()
    shutil.copyfile(ROOT / "tools/verify_firmware.py", project / "tools/verify_firmware.py")


def instrument(project, image, source):
    def patch(path, before, after):
        file = project / path
        text = file.read_text()
        if text.count(before) != 1:
            raise ValueError(f"expected one benchmark insertion point in {path}: {before!r}")
        file.write_text(text.replace(before, after))

    # Keep the original loop, input polling, scene routing and display transfers intact.
    patch("src/main.cpp", "void setup() {", "void applicationSetup() {")
    patch("src/main.cpp", "void loop() {", "void applicationLoop() {")
    with (project / "src/main.cpp").open("a") as main:
        main.write(f'\n#define BENCH_SCHEMA "{SCHEMA}"\n#define BENCH_IMAGE "{image}"\n#define BENCH_SOURCE "{source}"\n')
        main.write((HERE / "benchmark.h").read_text())
    shutil.copyfile(HERE / "hooks.h", project / "lib/cardgfx/src/bench_hooks.h")
    for filename in ("lib/cardgfx/src/cardgfx.cpp", "lib/cardgfx/src/cardgfx_input.cpp", "lib/cardgfx/src/cardgfx_hal.cpp",
                     "src/key_session.h", "src/pad_printer.cpp", "src/usb_export.cpp"):
        path = project / filename
        path.write_text('#include "bench_hooks.h"\n' + path.read_text())

    frame = "s_sceneManager.processFrame(dt, s_inputManager, s_framebuffer, s_activeTheme);"
    patch("lib/cardgfx/src/cardgfx.cpp", frame, frame + "\n    Bench::workComplete();")
    inputs = "lib/cardgfx/src/cardgfx_input.cpp"
    g0 = "const bool g0 = M5Cardputer.BtnA.isPressed();"
    patch(inputs, g0, "const auto count = Bench::inject();\n    " + g0)
    patch(inputs, "m_heldCount = M5Cardputer.Keyboard.isPressed() + g0;", "m_heldCount = count + g0;")
    push = "M5Cardputer.Display.pushImage(x, y, w, h, buffer);"
    patch("lib/cardgfx/src/cardgfx_hal.cpp", push,
          f"const auto start = micros();\n    {push}\n    Bench::transfer(x, y, w, h, start, micros());")
    fill = "esp_fill_random(block, BLOCK_SIZE);"
    patch("src/key_session.h", fill, fill + "\n        ++Bench::draws;")
    patch("src/rng_scene.h", "    RNGScene() :", """    bool benchIdle() const {
        return session.status() == KeySession::State::Idle && !session.data();
    }
    bool benchReady() const {
        return session.status() == KeySession::State::Ready && session.usedImu();
    }
    RNGScene() :""")
    patch("src/sources_scene.h", "    explicit SourcesScene(",
          "    bool benchLive(bool still) const { return sky.still == still && sky.history.active() == 3; }\n"
          "    explicit SourcesScene(")
    # No USB key packets or printer commands, even if a later change opens a flow.
    for file, entry, failure in (
        ("usb_export.cpp", "bool UsbExport::request() {", "false"),
        ("usb_export.cpp", "UsbExport::Result UsbExport::send(const uint8_t* data, size_t length) {", "Result::Failed"),
        ("pad_printer.cpp", "bool PadPrinter::open(unsigned baud) {", "false"),
        ("pad_printer.cpp", "PadPrinter::Result PadPrinter::tick(const KeySession& session) {", "Result::Failed"),
    ):
        patch("src/" + file, entry, entry + f"\n    if (Bench::blockOutput()) return {failure};")


def collect(project, image, source, destination):
    build = project / ".pio/build" / fw.ENVIRONMENT
    files = {name: (build / name).read_bytes() for name in ("firmware.bin", "partitions.bin", "bootloader.bin")}
    core = Path(os.getenv("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
    packages = Path(os.getenv("PLATFORMIO_PACKAGES_DIR", core / "packages"))
    files["boot_app0.bin"] = (packages / "framework-arduinoespressif32/tools/partitions/boot_app0.bin").read_bytes()
    if hashlib.sha256(files["boot_app0.bin"]).hexdigest() != fw.OTA_SHA256:
        raise ValueError("unexpected OTA initializer")
    fw.check_partitions(files["partitions.bin"])
    fw.check_image("bootloader.bin", files["bootloader.bin"], fw.TABLE_OFFSET)
    app = files["firmware.bin"]
    fw.check_image("firmware.bin", app, fw.LAUNCHER_SLOT)
    instrumented = fw.source_sha256(project)
    if (SCHEMA.encode() not in app or source.encode() not in app
            or fw.SOURCE_TAG + instrumented.encode() + b"\0" not in app):
        raise ValueError("missing or stale benchmark identity")
    metadata = dict(schema=SCHEMA, image=image, source_sha256=source, instrumented_source_sha256=instrumented,
                    firmware_sha256=hashlib.sha256(app).hexdigest(), firmware_bytes=len(app), baseline=BASELINE)
    files["BENCHMARK.json"] = (json.dumps(metadata, indent=2) + "\n").encode()
    files["SHA256SUMS"] = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n"
                                  for name, data in files.items()).encode()
    destination.mkdir()
    for name, data in files.items():
        (destination / name).write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    local = Path.home() / ".platformio/penv/bin/pio"
    parser.add_argument("--pio", default=str(local) if local.is_file() else "pio")
    args = parser.parse_args()
    version = subprocess.check_output([args.pio, "--version"], text=True).strip()
    if version != "PlatformIO Core, version 6.1.18":
        parser.error(f"expected PlatformIO Core 6.1.18, got {version}")
    OUTPUT.parent.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=OUTPUT.parent, prefix=".adv-benchmark-") as temp:
        stage = Path(temp)
        for image in IMAGES:
            project = stage / (image + "-project")
            project.mkdir()
            copy_inputs(project, image)
            source = fw.source_sha256(project)
            instrument(project, image, source)
            subprocess.run([args.pio, "run", "-e", fw.ENVIRONMENT], cwd=project, check=True)
            collect(project, image, source, stage / image)
        if json.loads((stage / "candidate/BENCHMARK.json").read_bytes())["source_sha256"] != fw.source_sha256(ROOT):
            raise ValueError("candidate changed during the build. Run again with a stable checkout")
        for image in IMAGES:
            target = OUTPUT / image
            target.mkdir(parents=True, exist_ok=True)
            for file in (stage / image).iterdir():
                file.replace(target / file.name)
            print(f"ADV measurement only: {target / 'firmware.bin'}")


if __name__ == "__main__":
    main()
