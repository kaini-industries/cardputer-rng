"""Run the firmware logic against simulated devices under Clang sanitizers."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "test/host"
GFX = ROOT / "lib/cardgfx/src"
CRYPTO = ROOT / ".pio/libdeps/cardputer-adv/Crypto"
CARDPUTER = CRYPTO.parent / "M5Cardputer/src"


def test_keyboard(flags, sources, tmp):
    # Compile the real ADV keyboard reader with a simulated TCA8418 FIFO.
    # Rebuild the firmware objects with that reader's types, separate from
    # the snapshot keyboard used in other suites.
    reader = [CARDPUTER / f"{unit}.cpp" for unit in (
        "M5Cardputer", "utility/Keyboard/Keyboard",
        "utility/Keyboard/KeyboardReader/TCA8418",
        "utility/Adafruit_TCA8418/Adafruit_TCA8418",
    )]
    exe = Path(tmp) / "keyboard"
    includes = ["-I" + str(CARDPUTER), "-I" + str(HOST / "keyboard_stubs")]
    for first, second in (("M5Cardputer.h", "cardgfx.h"), ("cardgfx.h", "M5Cardputer.h")):
        subprocess.run([flags[0], *includes, *flags[1:], "-funsigned-char", "-x", "c++",
                        "-fsyntax-only", "-"], check=True, text=True,
                       input=f"#include <{first}>\n#include <{second}>\n")
    # Link all ADV suites against the same keyboard and app objects.
    compile_flags = [flags[0], *includes, *flags[1:], "-funsigned-char"]
    objects = []
    for i, source in enumerate([*sources, *reader]):
        obj = Path(tmp) / f"keyboard-{i}.o"
        subprocess.run([*compile_flags, "-c", source, "-o", obj], check=True)
        objects.append(obj)
    subprocess.run([*compile_flags, HOST / "keyboard.cpp", *objects, "-o", exe], check=True)
    subprocess.run([exe], check=True)

    # The startup, queue and bus fault tests use the real HAL. The original
    # keyboard fixture substitutes a display recorder and defines its own stubs.
    for source in (GFX / "cardgfx_hal.cpp", HOST / "keyboard_stubs/unused_matrix.cpp"):
        obj = Path(tmp) / f"{source.stem}.o"
        subprocess.run([*compile_flags, "-c", source, "-o", obj], check=True)
        objects.append(obj)
    board = Path(tmp) / "board"
    subprocess.run([*compile_flags, HOST / "board.cpp", *objects, "-o", board], check=True)
    for model in ("cold", "warm"):
        subprocess.run([board, model], check=True)
        subprocess.run([board, model, "fail"], check=True)
    boot = Path(tmp) / "adv_boot_events"
    subprocess.run([*compile_flags, HOST / "adv_boot_events.cpp", *objects, "-o", boot], check=True)
    for model in ("cold", "warm"):
        for scenario in ("press", "release", "full", "burst", "busy", "stuck"):
            subprocess.run([boot, model, scenario], check=True)
    print("ADV startup arrival and bounded drain checks passed.", flush=True)

    queue = Path(tmp) / "adv_queue"
    subprocess.run([*compile_flags, HOST / "adv_queue.cpp", *objects, "-o", queue], check=True)
    subprocess.run([queue], check=True)

    faults = Path(tmp) / "adv_faults"
    subprocess.run([*compile_flags, HOST / "adv_faults.cpp", *objects, "-o", faults], check=True)
    subprocess.run([faults, "warm", "keys", "clean"], check=True)
    for model in ("cold", "warm"):
        subprocess.run([faults, model, "g0", "empty"], check=True)
    for mode in ("clean", "retry", "stuck"):
        for model in ("cold", "warm"):
            for check in ("status", "g0"):
                subprocess.run([faults, model, check, mode], check=True)
        for check in ("flush", "count"):
            subprocess.run([faults, "warm", check, mode], check=True)
        for output in ("usb", "printer"):
            stops = ("event", "status", "write", "overflow") if mode == "stuck" else ("n", "back", "g0")
            for stop in stops:
                subprocess.run([faults, "cold", output, mode, stop], check=True)
    for model in ("cold", "warm"):
        subprocess.run([faults, model, "g0count", "stuck"], check=True)
        for check in ("g0down", "g0up"):
            for mode in ("early", "late"):
                subprocess.run([faults, model, check, mode], check=True)
    for output in ("usb", "printer"):
        for mode in ("early", "late"):
            for action in ("n", "back", "prompt", "replace", "release"):
                subprocess.run([faults, "cold", output, mode, action], check=True)
    print("ADV key map, IRQ race, startup, queue and output checks passed under bus faults.", flush=True)


def main():
    if not (CRYPTO / "SHA256.cpp").is_file() or not (CARDPUTER / "M5Cardputer.cpp").is_file():
        sys.exit("Build with 'pio run -e cardputer-adv' to install the pinned libraries first.")
    flags = [
        os.environ.get("CXX", "clang++"), "-std=c++20", "-O1", "-g",
        "-fno-omit-frame-pointer", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", "-DCARDGFX_USE_PSRAM=0", "-DESP32",
        "-Wall", "-Wextra", "-Wno-unused-parameter",
    ]
    if sys.platform.startswith("linux"):
        flags.append("-DHOST_BUILD")  # Crypto uses the system endian.h on Linux.
    flags += ["-I" + str(path) for path in (HOST / "stubs", ROOT / "src", GFX, CRYPTO, CARDPUTER)]

    gfx = sorted(p for p in GFX.glob("*.cpp") if p.name != "cardgfx_hal.cpp")
    crypto = [CRYPTO / f"{unit}.cpp" for unit in ("Crypto", "Hash", "SHA256")]
    usb = ROOT / "src/usb_export.cpp"
    printer = ROOT / "src/pad_printer.cpp"
    firmware = crypto + gfx + [usb, printer]
    suites = {"key_session": crypto, "key_view": [], "usb_export": [usb, crypto[0]],
              "pad_printer": [printer, *crypto],
              "gfx": gfx, "app": firmware}
    with tempfile.TemporaryDirectory(prefix="cardputer-tests-") as tmp:
        objects = {}
        for name, sources in suites.items():
            for source in sources:
                if source not in objects:
                    obj = Path(tmp) / f"{source.stem}.o"
                    subprocess.run([*flags, "-c", source, "-o", obj], check=True)
                    objects[source] = obj
            exe = Path(tmp) / name
            subprocess.run([*flags, HOST / f"{name}.cpp",
                            *(objects[p] for p in sources), "-o", exe], check=True)
            subprocess.run([exe], check=True)
        test_keyboard(flags, firmware, tmp)


if __name__ == "__main__":
    main()
