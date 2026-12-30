# Cardputer ADV RNG

[![Cardputer ADV firmware](https://github.com/kaini-industries/cardputer-rng/actions/workflows/firmware.yml/badge.svg?branch=main)](https://github.com/kaini-industries/cardputer-rng/actions/workflows/firmware.yml)

Play heads vs. tails, roll one or two dice, or explore a 256-byte random key on a stock [M5Stack Cardputer ADV](https://docs.m5stack.com/en/core/Cardputer-Adv). The app runs on battery using the ESP32-S3 hardware random number generator and the built-in BMI270 motion sensor. No wiring, network connection, or shaking required.

[v0.5 Launcher BIN](https://github.com/kaini-industries/cardputer-rng/releases/download/v0.5/Cardputer-RNG-ADV-v0.5.bin) · [v0.5 release notes](https://github.com/kaini-industries/cardputer-rng/releases/tag/v0.5) · [Project ZIP (main)](https://github.com/kaini-industries/cardputer-rng/archive/refs/heads/main.zip) · [Install](#install) · [Controls](#controls) · [Build and test](#build-and-test)

![A 2–1 win for heads, two sixes totaling 12, and a natural 20 on a single d20](docs/images/adv-games.png)

## What's new in v0.5

- **Double dice.** Highlight a die and press **2** to roll a pair. The big number is the total. The two rolls appear underneath. Press **Enter** to reroll the pair.
- **Best of three.** Open **Flip a Coin** and press **Space**. Call heads or tails, then flip with **Enter**. The first side to score twice wins. Press **Enter** again for the first flip of a rematch.
- **Gold celebrations.** Matching dice earn **DOUBLES!** A 20 on a single d20 earns **NAT 20!** A pair totaling 20 doesn't count as a natural 20.

[See all 15 simulated screens](docs/images/adv-screens.png), rendered from the 240 × 135 framebuffer with test data.

> [!WARNING]
> **Upgrading from v0.1 or v0.2?** Leave the expansion bus disconnected. The old transistor circuit can exceed the [ESP32-S3 GPIO voltage limit](https://docs.espressif.com/projects/esp-faq/en/latest/hardware-related/hardware-design.html#what-is-the-voltage-tolerance-of-gpios-of-esp-chips). Power off the board and unplug USB before removing any old wiring.

## Install

This build targets the **Cardputer ADV only**. Back up anything you want to keep on the board before changing firmware. The old CoreS3 build used a different partition layout.

### Keep bmorcelli Launcher

Copy [`Cardputer-RNG-ADV-v0.5.bin`](https://github.com/kaini-industries/cardputer-rng/releases/download/v0.5/Cardputer-RNG-ADV-v0.5.bin) to your SD card. It's the same app as [`firmware.bin`](bin/cardputer-adv/firmware.bin) in this v0.5 checkout. Install it from [Launcher](https://github.com/bmorcelli/Launcher) and leave **Boot to Launcher** enabled. The standalone flash and PlatformIO upload instructions below replace Launcher.

The included v0.5 app uses **782,352 bytes**, leaving **4,080 bytes free** in a 768 KiB slot. Slot sizes depend on your installed apps. Check the image with `python3 tools/verify_firmware.py --slot-size 0xc0000 bin/cardputer-adv` from the project root. Substitute your slot size in bytes if it differs.

### Standalone installation

1. Extract [`cardputer-adv-v0.5-firmware.zip`](https://github.com/kaini-industries/cardputer-rng/releases/download/v0.5/cardputer-adv-v0.5-firmware.zip) and open the folder containing `SHA256SUMS` in a terminal. If you're using the project ZIP, open [`bin/cardputer-adv/`](bin/cardputer-adv/) instead. Keep the four images, [manifest](bin/cardputer-adv/manifest.json), and [checksums](bin/cardputer-adv/SHA256SUMS) from the same build together.
2. Connect the ADV with a USB data cable. If it doesn't enter [download mode](https://docs.m5stack.com/en/core/Cardputer-Adv#download-mode), switch it off, hold **G0** while connecting USB, then release G0 once it powers up.
3. With [esptool 5](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html) installed, replace `PORT` with the ADV's serial port and flash the matching image set.

```sh
shasum -a 256 -c SHA256SUMS && \
esptool --chip esp32s3 --port PORT write-flash 0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

On Linux, replace `shasum -a 256` with `sha256sum`. Flashing starts only if all checksums pass. If any check fails, download the package again before flashing. Reset the ADV with G0 released to open the menu.

Prefer PlatformIO? Follow [Build and test](#build-and-test), then run `pio run -e cardputer-adv -t upload` from the project root.

## Controls

**Tap <kbd>&#96;</kbd> (backtick) to go back.** It's the top-left key, just left of <kbd>1</kbd>. Each tap goes back one screen. From a dice result, tap once for the die picker and again for the main menu. Holding the key won't skip a screen.

No modifier is needed in this build. If you're still running the original v0.3 release, hold **Fn** while tapping backtick. That shortcut still works here too.

Use **`;`** to move up and **`.`** to move down. Hold either key to repeat. **Enter** selects an item.

| Screen | Controls | Backtick |
| --- | --- | --- |
| Flip a Coin | **Enter** flips once. **Space** switches between single flips and best of three, resetting the score. | Returns to the main menu. Reopening starts in single-flip mode. |
| Best of three | **Enter** flips once. Watch the scores in the top corners. After a win, **Enter** starts a rematch. | Leaves the match and returns to the main menu. |
| Die picker | Choose d4, d6, d8, d10, d12, d20, or d100. Press **Enter** for one die or **2** for a pair. | Returns to the main menu. |
| Dice result | **Enter** rerolls the same number and size of dice. **Space** opens the die picker. | Returns to the die picker. Press again for the main menu. |
| Generate Key | Generation starts immediately. | Cancels generation, clears the partial result, and returns to the menu. |
| Key display | **Space** changes format. **Comma** and **slash** change pages. **Enter** replaces the result. | Clears the result and returns to the menu. |
| USB export | Press and release **U** alone, then **Y** alone to confirm. **N** cancels or stops and keeps the result. | Stops the export, clears the result, and returns to the menu. |

## Reading a result

The eight hex characters at the top are a short fingerprint, the first four bytes of SHA-256 over the whole result. Switch views and the fingerprint stays the same. **`+IMU`** means at least one fresh accelerometer or gyroscope report contributed. Even a stationary board can supply fresh reports.

| View | How to read it | Pages |
| --- | --- | --- |
| OTP | Two-digit groups from 00 to 49. Each accepted byte is divided by 5 and rounded down. | 1–2 |
| Digits | A digit from 0 to 9. Each accepted byte is divided by 25 and rounded down. | 1 |
| Hex | Two hexadecimal characters per byte, in order. | 2 |
| Binary | Four groups of eight bits per row, most significant bit first. | 5 |

OTP and Digits skip bytes 250–255. Several input values map to each decimal output. **Hex and Binary preserve all 256 bytes.**

## USB export

The result stays on the ADV by default. Open a trusted USB serial monitor at 115200 baud with DTR enabled. For example, run `pio device monitor -b 115200`. The port may change after flashing.

Press and release **U**, then press and release **Y** within ten seconds. The app sends the **entire key in all four formats** regardless of the displayed page. The text uses LF line endings, continuous binary digits, and 32 bytes per line of compact hex.

- Press **N** to stop and keep the result on screen or tap **backtick** to clear it and return to the menu. Stopping cannot recall bytes already sent. Monitor logs and copies on the computer can persist.
- A reset, disconnect, suspend, USB setup request, or expired prompt cancels confirmation. Retry with a fresh U and Y. A retry after a partial row starts on a new line.
- During transfer, the app checks input between batches. It checks for a stalled packet after 250 ms and limits the full transfer to ten seconds. A successful local write cannot confirm receipt.
- If a packet remains stuck, the app detaches USB and disables export until restart. The controller may retain that packet in RAM. Restarting clears it and the current result.

## How randomness works

**Coin and dice.** A flip takes one bit from `esp_random()`. Dice use rejection sampling so each face has the same number of accepted input values. A pair uses two independent rolls, then adds them together. Both results are decided before the scramble animation. Neither game depends on motion.

**Key generation.** [Startup](src/main.cpp) checks the board, display, framebuffer, and keyboard. It enables the Bluetooth controller with modem sleep disabled to keep the [ESP32-S3 hardware RNG's radio source](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/random.html) active. The app does not scan, advertise, pair, or send keys over Bluetooth.

[KeySession](src/key_session.h) polls the IMU on every screen. It hashes fresh sensor flags and the corresponding X, Y, and Z readings. Each request draws eight 32-byte blocks from `esp_fill_random()`, one per frame. When motion data is available, HMAC-SHA256 combines the new block as the key with the accumulated motion digest as the message. Each digest is used once. Without fresh reports, the app keeps the new hardware block directly.

The app displays a result only after all eight blocks finish. Cancelling, leaving, or regenerating clears the previous key and fingerprint. If the radio controller stops, the app clears the key and halts. The app does not intentionally save results to flash. A system crash dump could contain fragments of data in memory.

**Treat generated keys as experimental.** The 2,048-bit output length describes the size of a result. Physical entropy has not been measured, and the app assigns no entropy estimate to motion.

## Build and test

Use Python 3.11, PlatformIO Core 6.1.18, and Clang with C++20 and sanitizer support. Run these commands from the project root on macOS or Linux.

```sh
python3.11 -m venv .venv
source .venv/bin/activate
python -m pip install platformio==6.1.18
pio run -e cardputer-adv
python tools/test_host.py
python -m unittest discover -s test -p 'test_*.py' -v
python tools/verify_firmware.py --slot-size 0xc0000
python tools/verify_firmware.py --slot-size 0xc0000 bin/cardputer-adv
```

[PlatformIO](platformio.ini) uses the StampS3 profile with the ADV display, 8 MB flash, `default_8MB.csv`, and no PSRAM. The [CardGFX renderer](lib/cardgfx/README.md) allocates one 64,800-byte RGB565 framebuffer in internal RAM.

After changing firmware sources, rebuild with PlatformIO. Run `python tools/verify_firmware.py --package bin/cardputer-adv` to refresh the checked-in package, then verify that directory again. The verifier compares an embedded digest of the build inputs with the current source tree. [GitHub Actions](.github/workflows/firmware.yml) runs the host tests, builds the firmware, checks both packages, and uploads the build with its Git revision.

### What has been checked

The [automated tests](test/README) include six C++ host suites and Python checks for firmware packaging and the extended verifier. To repeat the optional extended checks after building, run `python test/extended/check_host.py`. They covered 1,000 simulated play sessions, 28,027 screen comparisons, 4,096 key generations against an independent reference, and USB interruption and retry. The game tests use deliberately balanced inputs.

The v0.5 simulations check all six ways to finish a best-of-three match, rematches, both celebrations, and pairs at every die size up to `100 + 100`. They also exercise the ADV keyboard driver with simulated key presses. These new game modes still need a physical playtest.

On a Cardputer ADV, a temporary **v0.4** test build fed switch events through the ADV keyboard driver and checked the rendered pixels. It confirmed one-key Back, **Fn + backtick**, all seven single dice, cancelling key generation, paging, the four `+IMU` headers, and leaving the USB prompt without sending a key.

### Try it on the board

- Boot on battery and again over USB. Try a single flip, then press **Space** and play a match. Check that a rematch resets the scores before the first flip lands.
- Highlight d6, press **2**, and check the sum. Reroll with **Enter**. Tap **backtick** for the picker, press **Enter** for one die, then tap **backtick** twice to reach the menu.
- Generate disposable results at rest and in motion. Look for `+IMU`, switch formats, and verify that the fingerprint stays fixed.
- Try cancelling, regenerating, and leaving the key screen. Check that USB stays quiet until confirmation.
- To compare all four exported formats, close other serial monitors and run `python tools/check_device.py --port PORT` with pyserial installed. Use fresh disposable results only. The checker prints aggregate counts and saves no key data.

## Changes in v0.4

- Tap the top-left backtick key to go back one screen. Holding it won't skip a level. **Fn + backtick** still works.
- All seven dice have larger labels, the coin turns smoothly, and the page keys appear beside the page count.
- The firmware verifier can check your Launcher slot size. GitHub Actions checks both the packaged app and the new build against a 768 KiB slot.

## Changes in v0.3

- Switched to the stock ADV and its built-in IMU. Removed the external noise circuit, CoreS3 image, and unused BLE printer code.
- Added a larger menu, navigation hints, a gold coin prompt, and grouped binary bytes.
- Fixed queued Enter presses after Back and interrupted USB transfers. Export now requires explicit confirmation.
- Added host tests, firmware verification, and automated builds.

## License

[MIT](LICENSE). See [third-party notices](THIRD_PARTY.md) for the libraries and framework.
