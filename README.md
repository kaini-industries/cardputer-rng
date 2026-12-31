# Cardputer RNG · Universal preview

Generate a 256-byte random key on the original M5Stack Cardputer, v1.1 or ADV and print one or two matching pads over the Grove port. Choose **00–49** or **1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZ**. Key generation, coin flips and dice work on battery without a printer or network connection.

**This branch is a preview.** All three models use one image. Automated tests cover simulated boards. Preview 5 still needs hands-on testing. Stable release requires a [physical ADV comparison](test/adv_benchmark/README.md) against [v0.8](https://github.com/kaini-industries/cardputer-rng/releases/tag/v0.8), the existing ADV-only release.

[Launcher BIN](bin/cardputer-adv/firmware.bin) · [Standalone files](bin/cardputer-adv/) · [Install](#install) · [Grove printing](#print-a-pad-over-grove) · [Controls](#controls) · [Build and test](#build-and-test) · [Implementation and release plan](docs/universal-firmware.md)

| Model | Keyboard | Entropy Sources with **E** | **Space** |
| --- | --- | --- | --- |
| [Original K132](https://docs.m5stack.com/en/core/Cardputer) | Matrix | Hardware RNG skyline | Technical details |
| [v1.1 K132-V11](https://docs.m5stack.com/en/core/Cardputer_v1.1) | Matrix | Hardware RNG skyline | Technical details |
| [ADV](https://docs.m5stack.com/en/core/Cardputer-Adv) | TCA8418 | Night Relay | Still view with live labels |

On the original and v1.1, tap **E** to see the sun rise over the city. Hold **Shift** while pressing **E** to skip the sunrise. **Space** opens [technical details](docs/entropy-sources.md) at any time, including during the sunrise. Press **Space** again for the settled skyline. **Enter** generates a key and **backtick** restores your menu selection.

![Simulated original Cardputer showing the hardware RNG skyline](docs/images/original-sources-skyline.png)

## Changes in the fifth universal preview

- On the original and v1.1, a quick **Space** tap in Sources opens Details once. You can follow it with a second Space or **Enter**, including after **Shift + E**.
- Overlapping G0 and backtick count as one Back action. A new Enter or E held through the end of a Back release can take effect on the next frame. Releasing that key early or pressing another key cancels it.
- The ADV checks for stale keyboard events on startup and tracks queued keys across G0. A brief I²C error gets one retry. If the reader still cannot service the keyboard or detects an overflow, the app stops before the next output step, clears the result and shows **Keyboard read failed**. Restart before continuing. Bytes already sent cannot be recalled.
- The [ADV comparison](test/adv_benchmark/README.md) measures rendering and transfer work on redraw frames. It checks timing reports against the maximum transfer gap and the test timeout. Use fresh v3 measurement builds for both sides.

On the original and v1.1, **N** and **Back** are saved between screen updates. Only Sources also saves **Space**. Hold **Enter** long enough for a screen update, then release it. For two levels of navigation, release both Back controls between presses.

## Night Relay on the ADV

Press **E** from any main menu choice to open [Entropy Sources](docs/entropy-sources.md). Mint slashes from the left tower mark fresh accelerometer reports. Paired pink dots from the right mark gyroscope reports. When both sensors report in the same 200 ms interval, a white line joins the two halves of the sun.

![Night Relay on the simulated ADV, showing both sensors, individual reports, still mode and a quiet interval](docs/images/entropy-sources.gif)

**Space** toggles a still view with live status labels. **Enter** starts key generation immediately. **Backtick** returns to your previous menu choice.

Sensors can report even when the ADV is sitting still. **IDLE** means there were no recent reports, which can include failed reads. **OFF** means the IMU is disabled or did not initialize. Night Relay shows recent activity without estimating entropy or key strength. The animation uses the existing sensor poll and draws no random bytes.

[Download the v0.8 screenshots](https://github.com/kaini-industries/cardputer-rng/releases/download/v0.8/cardputer-adv-v0.8-screenshots.zip) at the ADV’s native 240 × 135 resolution. The previews use simulated data.

## Changes in v0.7

[Watch the startup animation](docs/images/adv-startup.gif). Green hexadecimal rain reveals the RNG logo, then the menu opens after 1.8 seconds. Tap **Enter** to skip straight to the menu. Press it again to select an item. The rain uses a visual pattern independent of key generation.

The skyline continues into coin flips and dice rolls. The picker previews each die in wireframe. Alternating mint and white rows help you track a key across the screen, and a separate USB prompt shows which formats will leave the device.

![Startup, menu, generation, coin match, die picker, pair result, key, USB confirmation and print preview on the simulated ADV](docs/images/adv-night.png)

## Changes in v0.6

[View the simulated v0.6 key and print previews](docs/images/adv-printer.png).

Press **P** on the key screen to preview an indexed numeric or alphanumeric pad. Each slip carries the key's eight-character hex fingerprint. You can send up to two matching copies per key.

Printing has been tested in simulation only. Before connecting a printer, [check the logic levels and wire a separate power supply](#wire-the-printer). Press **T** in print setup to try a test slip without sending key material.

## Install

> [!WARNING]
> **Upgrading from v0.1 or v0.2?** Leave the expansion bus disconnected. The old transistor circuit can exceed the [ESP32-S3 GPIO voltage limit](https://docs.espressif.com/projects/esp-faq/en/latest/hardware-related/hardware-design.html#what-is-the-voltage-tolerance-of-gpios-of-esp-chips). Power off the board and unplug USB before removing any old wiring.

Back up your device before changing firmware. Use files from one preview build. The legacy folder name `cardputer-adv` is shared by all three targets. Verify the [checksums](bin/cardputer-adv/SHA256SUMS) for the branch files or use the checksums bundled with the preview.

### Keep bmorcelli Launcher

Copy `Cardputer-RNG-Universal-Preview.bin` or the branch's [firmware.bin](bin/cardputer-adv/firmware.bin) to your SD card. Install it from [Launcher](https://github.com/bmorcelli/Launcher) and leave **Boot to Launcher** enabled. The app runs from internal flash once installed. The standalone flash and PlatformIO upload instructions below replace Launcher.

The checked-in app uses **758,992 bytes**, leaving **27,440 bytes free** in a 768 KiB slot. Slot sizes depend on your installed apps. Check the image with `python3 tools/verify_firmware.py --slot-size 0xc0000 bin/cardputer-adv` from the project root. Substitute your slot size in bytes if it differs.

### Standalone installation

1. Extract `cardputer-rng-universal-preview-firmware.zip` and open the extracted folder in a terminal, or use [bin/cardputer-adv/](bin/cardputer-adv/) on this branch. Keep the four images, manifest and checksums from the same build together.
2. Connect the Cardputer with a USB data cable. If necessary, use the download mode directions for your model in the manufacturer links above.
3. With [esptool 5](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html) installed, replace `PORT` with the Cardputer's serial port and flash the matching image set.

```sh
shasum -a 256 -c SHA256SUMS && \
esptool --chip esp32s3 --port PORT write-flash 0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

On Linux, replace `shasum -a 256` with `sha256sum`. Flashing starts only if all checksums pass. If any check fails, download the package again before flashing. Reset the device with G0 released to open the menu.

Prefer PlatformIO? Follow [Build and test](#build-and-test), then run `pio run -e cardputer-adv -t upload` from the project root.

## Print a pad over Grove

### Why the printer needs its own supply

The [Oreilet B0GJDZKYKV](https://www.amazon.com/dp/B0GJDZKYKV) lists **5–9 V DC and 2.5 A working current**. At 5 V that works out to 12.5 W. We recommend a **separate regulated 5 V supply rated for at least 3 A**. Check the voltage, polarity and peak current requirements on your unit before choosing the supply.

The [Cardputer ADV specifications](https://docs.m5stack.com/en/core/Cardputer-Adv) identify a 5 V Grove pin but give **no continuous current rating** for it.

| Current | What the source says |
| --- | --- |
| 3 A peak | The [ADV schematic, sheet 1](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1178/Sch_M5CardputerAdv_v1.0_2025_06_20_17_19_58.pdf#page=1) shows the [SY7088 boost converter](https://www.silergy.com/productsview/SY20508DGC) on the 5 V output path. Its [3 A limit applies to the internal switch](https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/datasheet/core/SY7088-Silergy.pdf#page=3). |
| 1 A continuous | An [ADV owner asking about the expansion header](https://www.reddit.com/r/CardPuter/comments/1w17f85) reports that M5Stack recommended this limit for the **whole device**. |
| 300 mA | [Atomic Creations](https://atomiccreations.co/blogs/news/cardputer-gpio-pinout) uses this conservative design limit for Grove peripherals. It is an independent recommendation. |

Supplying 12.5 W from a 3.7 V battery would draw about 3.38 A before conversion losses. Keep the printer on external power even when the Cardputer is plugged into USB.

### Wire the printer

> [!WARNING]
> Switch off both devices, disconnect the printer supply and unplug USB before wiring. **Leave the red Grove 5 V wire disconnected.** Use the printer's TTL serial connector. RS-232 voltages can damage the Cardputer.

![Cardputer ADV Grove white GPIO1 TX to printer TTL RX after checking logic levels, black to shared ground, red and yellow disconnected. A separate regulated 5 V supply connects directly to the printer’s positive and negative POWER terminals.](docs/images/grove-printer-wiring.svg)

The diagram shows the ADV. All three models use Grove GPIO1 for TX and share ground. Confirm the pin labels against the model links above. Follow the markings on your printer for the physical pin order and polarity. The wire colors below refer to the [ADV Grove cable](https://docs.m5stack.com/en/core/Cardputer-Adv) only.

| From | To |
| --- | --- |
| Grove white, GPIO1 (UART1 TX) | Printer **TTL RX** after the logic check below |
| Grove black, GND | Printer **TTL GND**, shared with supply negative |
| Grove yellow (GPIO2) and red (5 V) | Leave both disconnected and insulate separately |
| External supply +5 V | Printer **POWER +** |
| External supply 0 V | Printer **POWER −** |

Run **both** power leads directly from the supply to the printer. The black Grove wire provides the signal reference. If the printer already connects TTL GND to POWER − internally, no extra ground jumper is needed. Leave the printer's TTL VCC, TX and CTS disconnected.

**Check the RX voltage before connecting GPIO1.** The [ESP32-S3 datasheet, table 5-4](https://documentation.espressif.com/esp32-s3_datasheet_en.pdf#page=65) gives a minimum high output of 2.64 V at 3.3 V under high-impedance load. [Standard TTL](https://www.ti.com/lit/sg/sdyu001ac/sdyu001ac.pdf#page=5) accepts a high at 2.0 V. The [EM5822H specifications](https://en.donnwei.com/?page_id=24880&post_type=products) list TTL but omit RX thresholds and pull-up voltage. Connect directly only after confirming that RX accepts 3.3 V logic and cannot pull GPIO1 above 3.3 V. If conversion is needed, use a one-way level shifter matched to the verified RX ratings.

### Test first

1. Load paper, power the printer and Cardputer, then choose **Generate Key**. Press and release **P** for **Grove Print**.
2. Press **B** to cycle 9600, 19200, 38400, 57600 and 115200 baud (8N1). The setting lasts until restart. The [EM5822H specification](https://en.donnwei.com/?page_id=24880&post_type=products) suggests 9600 as a starting point. Check your unit's serial settings.
3. Tap **T**. The test slip contains fixed samples and the baud rate only. Verify the following lines print clearly without wrapping. Check that you can distinguish `0` from `O` and `1` from `I`. If output is missing or garbled, check power, TTL wiring and baud before sending a pad.

```text
GROVE TEST  9600  8N1
001| 00 01 02 03  46 47 48 49
001| 12345 67890 ABCDE FGHIJ
021| KLMNO PQRST UVWXY Z
END TEST
```

### Print and check the copies

Press **Space** in print setup to choose the format. **1** or **2** sets the copy count. The default is one numeric copy unless you opened setup from the alphanumeric view. Compare the first two rows with the preview. Press and release **Y** alone to send the whole pad. **N** cancels or stops the job. Backtick stops it, clears the key and returns to the menu. Setup expires after 30 seconds of inactivity.

- **Read the slip.** The eight hex characters match the key fingerprint on screen. `N` gives the number of accepted pairs or symbols. The number before `|` is the one-based position of the first item on that row. Numeric rows hold eight pairs. Alphanumeric rows hold twenty symbols in groups of five. The final row can be shorter.
- **Check delivery.** The [printer code](src/pad_printer.cpp) sends one line at a time with ESC/POS initialization and a paper feed between copies. The connection is transmit-only. “Sent” confirms local UART output only. Check the matching `END` fingerprint, the count, and every row on both slips. Destroy incomplete or mismatched sets and generate a fresh key.
- **Two attempts per key.** You can send two identical copies together or send one twice. Each copy counts from its first write, even if interrupted or the printer has no paper. The format locks after the first attempt. Test slips don't count. There is no automatic retry. Press and release **Enter** alone on the key screen for a fresh key.

Treat the two slips as copies of a single pad. Use each position only once. All views come from the same 256 bytes. Keep the printer, wiring, and paper private. USB export is separate and sends the underlying key, so avoid it for paper-only use. The firmware prints pad material only and does not encode or decode messages.

## Controls

**Tap <kbd>&#96;</kbd> (backtick) to go back.** It's the top-left key, just left of <kbd>1</kbd>. Each tap goes back one screen. From a dice result, tap once for the die picker and again for the main menu. Holding the key won't skip a screen.

No modifier is needed in this build. If you're still running the original v0.3 release, hold **Fn** while tapping backtick. That shortcut still works here too.

Use **`;`** to move up and **`.`** to move down. Hold either key to repeat. **Enter** selects an item.

| Screen | Controls | Backtick |
| --- | --- | --- |
| Main menu | **E** opens Entropy Sources from any highlighted choice. **Enter** selects the highlighted choice. | Stays on the menu. |
| Entropy Sources | **Space** toggles skyline/details on the original and v1.1 or animation/still mode on ADV. **Enter** starts generation. | Restores the previous menu choice. |
| Flip a Coin | **Enter** flips once. **Space** switches between single flips and best of three, resetting the score. | Returns to the main menu. Reopening starts in single-flip mode. |
| Best of three | **Enter** flips once. Watch the scores in the top corners. After a win, **Enter** starts a rematch. | Leaves the match and returns to the main menu. |
| Die picker | Choose d4, d6, d8, d10, d12, d20, or d100. Press **Enter** for one die or **2** for a pair. | Returns to the main menu. |
| Dice result | **Enter** rerolls the same number and size of dice. **Space** opens the die picker. | Returns to the die picker. Press again for the main menu. |
| Generate Key | Generation starts immediately. | Cancels generation, clears the partial result, and returns to the menu. |
| Key display | **Space** changes format. **Comma** and **slash** change pages. **P** opens print setup. Press and release **Enter** alone to replace the result. | Clears the result and returns to the menu. |
| Grove Print | **Space** changes format. **1/2** selects copies. **B** changes baud. **T** sends a test. **Y** prints. **N** cancels or stops. | Stops printing, clears the result and returns to the menu. |
| USB export | Press and release **U** alone, then **Y** alone to confirm. **N** cancels or stops and keeps the result. | Stops the export, clears the result, and returns to the menu. |

## Reading a result

The eight hex characters at the top are a short fingerprint, the first four bytes of SHA-256 over the whole result. Switch views and the fingerprint stays the same. **`+IMU`** means at least one fresh accelerometer or gyroscope report contributed. Even a stationary board can supply fresh reports.

| View | How to read it | Pages |
| --- | --- | --- |
| OTP | Two-digit groups from 00 to 49. Each accepted byte is divided by 5 and rounded down. | 1–2 |
| Digits | A digit from 0 to 9. Each accepted byte is divided by 25 and rounded down. | 1 |
| Hex | Two hexadecimal characters per byte, in order. | 2 |
| Binary | Four groups of eight bits per row, most significant bit first. | 5 |
| Alphanum | Symbols from `1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZ`, grouped in fives. Divide each accepted byte by 7 and round down for the zero-based symbol index. | 1 |

OTP and Digits skip bytes 250–255. Alphanum skips 252–255. This gives every pair five possible input bytes and every alphanumeric symbol seven, avoiding bias for uniformly random input. Counts vary by key. **Hex and Binary preserve all 256 bytes.**

## USB export

The result stays on the Cardputer by default. Open a trusted USB serial monitor at 115200 baud with DTR enabled. For example, run `pio device monitor -b 115200`. The port may change after flashing.

Press and release **U**, then press and release **Y** within ten seconds. The app sends the **entire key** in the original four USB sections (OTP, Digits, Binary and Hex) regardless of the displayed page. The text uses LF line endings, continuous binary digits, and 32 bytes per line of compact hex.

- Press **N** to stop and keep the result on screen or tap **backtick** to clear it and return to the menu. Stopping cannot recall bytes already sent. Monitor logs and copies on the computer can persist.
- A reset, disconnect, suspend, USB setup request, or expired prompt cancels confirmation. Retry with a fresh U and Y. A retry after a partial row starts on a new line.
- During transfer, the app checks input between batches. It checks for a stalled packet after 250 ms and limits the full transfer to ten seconds. A successful local write cannot confirm receipt.
- If a packet remains stuck, the app detaches USB and disables export until restart. The controller may retain that packet in RAM. Restarting clears it and the current result.

## How randomness works

**Coin and dice.** A flip takes one bit from `esp_random()`. Dice use rejection sampling so each face has the same number of accepted input values. A pair uses two independent rolls, then adds them together. Both results are decided before the scramble animation. Neither game depends on motion.

**Key generation.** [Startup](src/main.cpp) checks the board, display, framebuffer, and keyboard. It enables the Bluetooth controller with modem sleep disabled to keep the [ESP32-S3 hardware RNG's radio source](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/random.html) active. The app does not scan, advertise, pair, or send keys over Bluetooth.

Every model uses the same hardware RNG. The original and v1.1 have no onboard motion sensor and need no substitute input. On the ADV, [KeySession](src/key_session.h) polls the enabled IMU on every screen. It hashes fresh sensor flags and the corresponding X, Y, and Z readings. Each request draws eight 32-byte blocks from `esp_fill_random()`, one per frame. When motion data is available, HMAC-SHA256 combines the new block as the key with the accumulated motion digest as the message. Each digest is used once. Without fresh reports, the app keeps the new hardware block directly.

The app displays a result only after all eight blocks finish. Cancelling, leaving, or regenerating clears the previous key and fingerprint. If the radio controller stops, the app clears the key and halts. The app does not intentionally save results to flash. A system crash dump could contain fragments of data in memory.

**Treat generated keys as experimental.** The 2,048-bit output length describes the size of a result. Physical entropy and statistical independence have not been verified on this device. The app assigns no entropy estimate to motion.

## Build and test

Use Python 3.11, PlatformIO Core 6.1.18, and Clang with C++20 and sanitizer support. Run these commands from the project root on macOS or Linux.

```sh
python3.11 -m venv .venv
source .venv/bin/activate
python -m pip install platformio==6.1.18
pio run -e cardputer-adv
python tools/test_host.py
python test/extended/check_host.py
python -m unittest discover -s test -p 'test_*.py' -v
python tools/verify_firmware.py --slot-size 0xc0000
python tools/verify_firmware.py --slot-size 0xc0000 bin/cardputer-adv
python tools/package_preview.py --skip-build
python tools/package_preview.py --verify release/universal-preview
```

[PlatformIO](platformio.ini) keeps the environment name `cardputer-adv` for all three models. It uses the StampS3 profile with automatic Cardputer detection, 8 MB flash, `default_8MB.csv`, and no PSRAM. The [CardGFX renderer](lib/cardgfx/README.md) allocates one 64,800-byte RGB565 framebuffer in internal RAM.

After changing firmware sources, rebuild with PlatformIO. Run `python tools/verify_firmware.py --package bin/cardputer-adv` to refresh the checked-in package, then verify that directory again. The verifier compares an embedded digest of the build inputs with the current source tree. [GitHub Actions](.github/workflows/firmware.yml) runs the host tests, builds the firmware, checks both packages, and uploads a preview artifact with the Git revision. The local packaging commands create the Launcher BIN, standalone ZIP and checksums under `release/universal-preview/`.

### What has been checked

The [automated tests](test/README) exercise both keyboard drivers, with and without onboard motion, and check controller loss, cancellation, USB confirmation, both pad formats and the two-copy limit. The extended checks include 1,000 simulated rounds and 4,096 deterministic key sessions compared with an independent reference, including 1,024 without an IMU. These tests cannot establish physical timing or entropy.

**Earlier ADV evidence.** A temporary Night Relay test build passed [61 checks on a USB-powered ADV](docs/entropy-sources.md#verification) using the onboard sensors, display and simulated key presses. Physical verification of this universal build is pending on all three models.

The v0.5 simulations check all six ways to finish a best-of-three match, rematches, both celebrations, and pairs at every die size up to `100 + 100`. They also exercise the ADV keyboard driver with simulated key presses. These new game modes still need a physical playtest.

On a Cardputer ADV, a temporary **v0.4** test build fed switch events through the ADV keyboard driver and checked the rendered pixels. It confirmed one-key Back, **Fn + backtick**, all seven single dice, cancelling key generation, paging, the four `+IMU` headers, and leaving the USB prompt without sending a key.

### Try it on the board

- Boot on battery and watch the rain give way to the menu. Boot again over USB and hold **Enter** during the rain. The menu should stay on **Generate Key** without starting a request.
- Restart from Launcher and try a warm reset. Check that the first fresh **Enter** works after each boot. If you see **Board unclear. Power cycle** or a keyboard error, turn off the device, disconnect USB and accessories, and restart. Record any recurring error and the board revision.
- Highlight **Roll Dice**, tap **E**, then try **Space** twice. On the original or v1.1, try a quick Space during sunrise. Check the four details rows, then return to the settled skyline. Try **Shift + E** from the menu to skip motion, release both keys, then tap Space. Try a quick Space followed by Enter with disposable data. On the ADV, check the first key after a cold boot and a Launcher restart. The labels should keep updating while the trails are hidden. Tap backtick and check that **Roll Dice** stays selected. Reopen Sources and tap **Enter** to generate a disposable key.
- Try a single flip, then press **Space** and play a match. Check that a rematch resets the scores before the first flip lands.
- Highlight d6, press **2**, and check the sum. Reroll with **Enter**. Tap **backtick** for the picker, press **Enter** for one die, then tap **backtick** twice to reach the menu.
- Generate disposable results at rest and in motion. Expect a plain header on both originals and `+IMU` only when reports contributed on the ADV. Switch formats and verify that the fingerprint stays fixed.
- Try Enter together with P and then with U on the key screen. Verify the fingerprint stays fixed and no output starts. Release all keys, then press and release Enter alone to replace the result. Check that Back still clears it.
- On either original, release Space and tap Enter promptly. Check for a fresh generation screen. Repeat with both keys held together and check that no generation starts.
- Follow the [Grove test](#test-first). With disposable data, compare two numeric slips, check that a third is blocked, then generate a new key for an alphanumeric pair. Stop a job with **N** and verify no further rows start.
- On ADV, test the first key after a warm restart and check that no action occurs until you press a key. Confirm that G0 returns to the menu without replaying a queued selection.
- Try stopping an already confirmed disposable transfer with a short N tap. Try again with backtick followed quickly by Shift or Ctrl and check that the menu returns. Bytes already submitted cannot be recalled.
- To compare all four exported formats, close other serial monitors and run `python tools/check_device.py --port PORT` with pyserial installed. Use fresh disposable results only. The checker prints aggregate counts and saves no key data.

## Changes in v0.5

![A 2–1 win for heads, two sixes totaling 12, and a natural 20 on a single d20](docs/images/adv-games.png)

- **Double dice.** Highlight a die and press **2** to roll a pair. The big number is the total. The two rolls appear underneath. Press **Enter** to reroll the pair.
- **Best of three.** Open **Flip a Coin** and press **Space**. Call heads or tails, then flip with **Enter**. The first side to score twice wins. Press **Enter** again for the first flip of a rematch.
- **Gold celebrations.** Matching dice earn **DOUBLES!** A 20 on a single d20 earns **NAT 20!** A pair totaling 20 doesn't count as a natural 20.

[See the v0.5 simulated screens](docs/images/adv-screens.png), rendered from the 240 × 135 framebuffer with test data.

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
