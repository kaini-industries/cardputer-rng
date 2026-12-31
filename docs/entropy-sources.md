# Entropy Sources

From any menu choice, tap **E** to open **Entropy Sources**. Release **E** before pressing **Enter** to generate a key. Backtick returns to the same menu choice. You can generate immediately from either view on any supported model.

## Original Cardputer and v1.1

Tap **E** for a brief sunrise. Hold **Shift** while pressing **E** to start on the still skyline. The sun moves on a timer for 0.8 seconds, then stops. It shows neither entropy nor generation progress. You can use **Space**, **Enter** or **Back** from the first frame.

The skyline identifies the ESP32-S3 hardware random number generator (RNG). **BLUETOOTH ENABLED** means the Bluetooth controller is running. The [main loop](../src/main.cpp) checks it before each frame. If the controller stops, the app clears the result and halts with an error. No pairing or network connection is needed.

![The skyline shows the ESP32-S3 hardware RNG, Bluetooth enabled and no motion sensor on this model.](images/original-sources-sunrise.gif)

Press **Space** to see the source, radio, motion sensor availability and key size. Each request draws eight 32-byte blocks from the hardware RNG. The original and v1.1 have no onboard motion sensor, so the plain key header is expected. The screen shows operating conditions and makes no estimate of entropy.

![Technical details show the hardware RNG, Bluetooth enabled, no motion sensor and eight blocks of 32 bytes.](images/original-sources-details.png)

Press **Space** again to return to the settled skyline. The sunrise plays only when you open Sources from the menu. Neither view draws random bytes. These images are 3× captures from this firmware’s simulated display.

## Night Relay on the ADV

Press **Space** to alternate between animation and a still view with live status labels. Reopening Sources starts with an empty sky and animation enabled. The ADV keeps this screen even if the motion sensor stops reporting.

![The two streams meet at the sun, separate, pause in still mode, fade during a quiet interval and resume.](images/entropy-sources.gif)

This loop shows the CardGFX framebuffer at 3× with simulated inputs. The [original motion study](images/entropy-sources-concept.gif) shows the design before implementation.

### Reading the sky

| What you see | What happened |
| --- | --- |
| A mint slash from the left tower | The accelerometer reported at least once in the interval. |
| Two pink dots from the right tower | The gyroscope reported at least once in the interval. |
| A white line joining the two halves of a stripe | Both sources reported in the same 200 ms interval. The reports can arrive on different polls. |
| A gap on one side | That source supplied no fresh report in that interval. Earlier marks finish their flight and fade. |

Each mark reaches the sun in 600 ms. The receiving stripe steps down every 200 ms and wraps after eleven stripes. The newest arrival leaves two fading echoes. A source shows **LIVE** if it reported in any of the last six completed intervals. Otherwise it shows **IDLE**. Failed reads can also lead to IDLE because the driver may stay enabled without returning fresh data. **OFF** means the inertial measurement unit (IMU) is disabled or failed to initialize. That clears both trails immediately. Neither label diagnoses a hardware fault.

A stationary board can supply fresh reports. The lights show report activity without estimating entropy or key strength. There is no need to wait for a particular pattern. The [key generator](../src/key_session.h) draws eight 32-byte hardware blocks on request. The existing generation screen counts completed bytes and the result’s `+IMU` label indicates whether any sensor input contributed.

## Firmware

- [SourcesScene](../src/sources_scene.h) selects the display by board family at startup. Both board families use a separate sky widget so the city stays fixed. The original and v1.1 advance the sun in 50 ms steps, skipping elapsed steps on a slow frame. Opening Details ends the transition.
- [The main loop](../src/main.cpp) polls the ADV’s IMU once per enabled frame. Only three [flags](../src/imu_report.h) reach the active Sources scene. The renderer never receives readings, digest data, key bytes or fingerprints. Animation makes no random draws.
- [RelayHistory](../src/sources_scene.h) combines the fresh flags within each 200 ms window. It stores six completed windows, ages skipped intervals as empty and handles millisecond clock wrap. Leaving clears only the display history. Pending IMU input remains available to the next key request.
- [The artwork](../src/relay_art.h) uses fixed paths, the existing skyline and one RGB565 framebuffer. Each animated update repaints rows 20–75 in one 26,880-byte transfer. The ADV displays up to three steps per 200 ms window. Once trails expire or still mode settles, the screen only needs updates when status or controls change.
- [The menu](../src/menu_scene.h) retains all three original choices. Enter from Sources replaces that scene with generation, so cancelling and leaving the result both return directly to the menu. Release E before pressing Enter. The ADV delivers one switch event per frame, so Enter arriving first selects the highlighted menu item immediately.

## Verification

The [automated tests](../test/README) cover timing, skipped intervals, all report combinations, menu restoration, cancellation, still mode, shutdown and deterministic generation. Replaying the same timing and report flags with different sensor readings produces identical display frames. Across 132 frames of the original motion study, the renderer matched all 4,276,800 RGB565 pixels at the corresponding animation phases.

**Original and v1.1 simulation.** Host checks cover the sunrise across clock wrap, Shift + E, interruption with Space and 65 settled frames in each view. Both had zero display transfers, motion reads, hardware RNG draws and USB or printer output. Toggling back and reopening the scene reproduced the settled skyline pixel for pixel.

**ADV simulation.** A temporary host test replayed 905 frames against v0.8 and the universal firmware. It covered active animation, still mode, single and paired reports, quiet intervals, disabling and restoring the IMU, and reopening Sources. Every frame matched v0.8 in both pixel values and cumulative display transfer count. The simulated clock cannot measure hardware speed.

**Historical ADV baseline.** A temporary v0.8 test build on a USB-powered Cardputer ADV passed 61 checks. It injected switch events into the ADV keyboard driver, used the real IMU and display, and checked framebuffer pixels on the board. Both labels stayed live across 240 measured frames in 8.16 seconds. There were 122 sky transfers, averaging 5.56 ms each. The following 65 steady frames in still mode required zero transfers. The test also covered repeated entry and exit, cancellation and a disposable key. No key data was sent to the host.

The universal firmware still needs a comparison with v0.8 on the same physical ADV before a stable release. See the [board checklist](../README.md#try-it-on-the-board) for hands-on checks.
