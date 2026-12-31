# Universal Cardputer implementation and release plan

**Status — second universal preview on `codex/cardputer-universal`.** The branch starts at [ADV v0.8](https://github.com/kaini-industries/cardputer-rng/releases/tag/v0.8) (`508e133`). The preview implements the full app in one image. Keep the published ADV release available until a physical comparison shows that the candidate preserves ADV performance.

## Compatibility and evidence

| Hardware | Driver and supplemental input | Entropy Sources | Physical preview test |
| --- | --- | --- | --- |
| [Original K132](https://docs.m5stack.com/en/core/Cardputer) | GPIO matrix, no onboard IMU | Static skyline and technical details | Pending |
| [K132-V11](https://docs.m5stack.com/en/core/Cardputer_v1.1) | GPIO matrix, no onboard IMU | Static skyline and technical details | Pending |
| [ADV](https://docs.m5stack.com/en/core/Cardputer-Adv) | TCA8418, fresh onboard motion when available | Night Relay and still mode | Pending, required for stable |

All three get startup and skip, menu shortcuts, 256-byte keys, every key view and page, fingerprints, cancellation, coin matches, single and paired dice, USB confirmation and all four export formats, plus both Grove pad formats and the two-copy limit. Record physical results separately for each revision even though the original and v1.1 share a software path. Printing has only been simulated.

## Implementation sequence

1. **Keep a common boot path.** [PlatformIO](../platformio.ini) retains the existing environment and partition layout. The pinned M5GFX version uses the ADV board definition as a detection hint. The [hardware layer](../lib/cardgfx/src/cardgfx_hal.cpp) checks the detected board before enabling a keyboard. Matrix inputs G8 and G9 must independently follow weak pulls. ADV must respond to a read of the keyboard configuration register. Fixed, tied or ambiguous matrix signals stop startup. On the ADV, the existing configuration readback still runs after keyboard initialization. [Setup](../src/main.cpp) accepts only the two detected Cardputer families and stops on initialization or controller failure. Test cold boots and restarts on each physical model before claiming hardware coverage. Recheck detection when upgrading M5GFX, M5Unified or M5Cardputer.
2. **Preserve the RNG contract.** Follow the [ESP32-S3 hardware RNG operating conditions](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/random.html). Keep Bluetooth enabled with modem sleep off, without pairing, advertising or scanning. Verify controller availability on startup, each loop and around each hardware fill. [KeySession](../src/key_session.h) requires eight fresh 32-byte draws for every key. Without fresh motion each block goes directly into the result. On ADV, pending motion contributes once via the existing HMAC-SHA256 path. Never replace a draw with motion, a timer, a keyboard event or a software fallback. Clear partial results on cancellation and stop on controller loss. Keep coin and die sampling independent of the display.
3. **Adapt the source display once at setup.** Use board identity to choose the [Sources scene](../src/sources_scene.h). Keep ADV animation, polling cadence and partial redraws intact, including OFF when its IMU is disabled or uninitialized. An enabled driver can return no fresh data after read errors, yielding IDLE once the activity history expires. On the original family, use the existing framebuffer for a still skyline and a Space-toggle [details view](entropy-sources.md). Enter generates and Back restores the previous menu selection. Neither presentation requests random bytes or shows an entropy score.
4. **Exercise both input paths.** [Host tests](../test/README) drive both pinned readers with simulated GPIO and I²C, including hold, overlap, Back, modifiers, startup skip and single-key confirmation. On the original family, a 4 ms timer scans the physical matrix between UI frames. It preserves missed N and Back presses and records overlapping keys. Only the frame loop acts on requests. Replacing a result requires an isolated Enter press and release. Exercise generation with and without an IMU. Interrupt each fill and each output state. Require zero new key-bearing writes after shutdown. Confirm that animation never changes a result, and that returning to the menu clears it.
5. **Ship a matched preview.** Follow the [build and test commands](../README.md#build-and-test). The [verifier](../tools/verify_firmware.py) checks the ESP32-S3 images, expected partitions, source identity, target list and slot budget. The [packager](../tools/package_preview.py) verifies the BIN against the app inside the ZIP, the revision, checksums and notices. [CI](../.github/workflows/firmware.yml) produces a preview artifact. Publication and stable promotion remain separate decisions.
6. **Compare before promotion.** Use the procedure below on the same physical ADV, then check the uninstrumented preview with real keys. Retain one binary if it passes. If a regression repeats, identify the extra work or memory, fix it and rerun both suites. Consider separate variants only if measurements show the common image cannot meet the ADV budget. Keep the same hardware randomness requirements in any variant.

## Automated acceptance record

| Check | Local result for this preview |
| --- | --- |
| Launcher footprint | 755,904 of 786,432 bytes, up 3,152 from v0.8, with 30,528 remaining |
| Display memory | One 64,800-byte RGB565 framebuffer in internal RAM, no PSRAM |
| Host regression | Nine sanitizer suites, including both keyboard readers, 396 short cancellation timings, startup wiring checks and ten controller-loss scenarios per family |
| Extended fixtures | 4,096 sessions matched an independent reference, including 1,024 without an IMU. 1,000 simulated rounds and USB interruption checks passed |
| Rendering | [905 simulated ADV frames](entropy-sources.md#verification) matched v0.8 pixels and cumulative transfer counts. Each original view needed zero transfers over 65 settled frames |
| Distribution | Same application in Launcher and standalone packages. Instrumented images rejected by the verifier |

The simulated display comparison used a separate replay of v0.8. The regular suites retain checks for scene behavior, redraws, input and source use. Recheck the slot after every rebuild. A valid image can vary in size or hash with the build environment. Deterministic fixtures verify the software path only. The output length implies no measured physical entropy, independence or certification.

## Physical release checklist

- [ ] Back up the test device. Record model, board revision, power source, installation path, build revision and application checksum. Use disposable data. Keep key bytes, fingerprints, raw sensor readings and printed pads out of the release record.
- [ ] Follow the [ADV benchmark guide](../test/adv_benchmark/README.md). Build isolated instrumented images from v0.8 and the candidate. Use fresh ADV-BENCH-v2 images and collect five alternating baseline/candidate pairs on one ADV with identical conditions. Keep both instrumented images and their metadata alongside the measurements. Run `python3.11 tools/compare_adv.py runs.jsonl` from the matching checkout. Never distribute the instrumented images.
- [ ] Review all ten runs. Compare startup, opening Sources, cancel, generation, 240 active frames, frame and transfer times, transfer counts, minimum heap and largest free block. Require live motion reports, zero transfers during 65 settled still frames, cancellation after seven draws, a complete result after eight and zero output attempts. Review work before the frame delay and the animation rate in both directions. Investigate any gap over 200 ms, any run outside 13.5–16.5 updates per second, persistent losses and adverse median changes beyond the [documented tolerances](../test/adv_benchmark/README.md#deciding-when-to-investigate). Repeat after changes and hold stable while a regression is unresolved.
- [ ] On the normal preview, run the [hands-on checklist](../README.md#try-it-on-the-board). Test actual key latency, cold and warm boot, a clean startup with accessories disconnected, held keys, source toggles, full generation, Back, games and USB confirmation. The timing harness uses scripted key states and cannot establish physical switch behavior.
- [ ] On each available original revision, check the matrix on battery and USB, no phantom confirmations, correct source labels, no motion dependency and a plain key header. On ADV, check live and still modes and the `+IMU` indicator with fresh reports. Log any unavailable revisions explicitly.
- [ ] Check Grove only with a compatible, separately powered printer using the [wiring guide](../README.md#wire-the-printer). Start with a test slip. Check both formats, matching copies, third-copy refusal and cancellation. Identify any untested printer, USB or Launcher combinations in the release notes.

**Decision.** A verified build and automated checks qualify a preview. Stable requires physical ADV evidence for the candidate, review of timing and memory, and no unresolved performance or functional regression. Disclose outstanding original, v1.1 and peripheral checks. Never carry hardware evidence forward after changing firmware inputs without rerunning the relevant checks.

## Installation and rollback

Follow [Install](../README.md#install). Launcher users can switch back to their previous app. Standalone installation replaces Launcher, so preserve a compatible backup and restore its complete image set if needed. The existing v0.8 package is for ADV only. On the original or v1.1 restore firmware known to support that revision. Keep each build's four standalone files together. Retain the last known good package and matching checksums separately from the preview.
