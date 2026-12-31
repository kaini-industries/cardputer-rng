# Compare the ADV with v0.8

Use the same physical Cardputer ADV for the whole run. Keep the USB supply, cable, port, installation method, and board position fixed. Leave Grove disconnected. The test briefly displays a disposable result. Keep the display private and never use a result from these images.

## Build both images

From the repository root, use Python 3.11 with current patch updates, Git with the original `v0.8` tag, and PlatformIO Core 6.1.18.

```sh
python3.11 test/adv_benchmark/build.py
(cd release/adv-benchmark/baseline && shasum -a 256 -c SHA256SUMS)
(cd release/adv-benchmark/candidate && shasum -a 256 -c SHA256SUMS)
```

Pass `--pio /path/to/pio` to select another PlatformIO installation. The script prefers `~/.platformio/penv/bin/pio`, then `pio` on PATH. Linux users can use `sha256sum -c SHA256SUMS`. Stop if a checksum fails.

The script takes the baseline from `git archive` of v0.8 at `508e133` and the candidate from the current firmware files, including local edits. It applies the same hooks to temporary copies and runs the pinned build separately in each. It never flashes hardware or opens a serial port.

Each output directory has four flash images, `SHA256SUMS` and `BENCHMARK.json`. The metadata records both the unmodified source digest and the digest after instrumentation. A rebuild replaces those six generated files in each directory. Save prior measurements elsewhere. These images contain the marker `ADV-BENCH-v1`, which the release verifier rejects. **Never distribute them with the preview or a stable release.**

## Collect five pairs

1. Back up the ADV and note its current firmware. Choose one installation method from the [installation guide](../../README.md#install). With Launcher, copy each directory’s `firmware.bin` to the SD card under a distinct name such as `ADV-bench-baseline.bin` or `ADV-bench-candidate.bin`. Use a slot of at least 768 KiB. For standalone installation, use all four images from the chosen directory together. Standalone flashing replaces Launcher.
2. Run **baseline, candidate** in that order five times for ten separate boots. Use the same boot method each time. Release all keys before the app starts. Keep the board still, leave all keys untouched and open the USB serial monitor at 115200 baud. For example, run `pio device monitor --port PORT --baud 115200` with the ADV’s port in place of `PORT`.
3. Allow about 16 seconds per run. The test returns to the menu, then sends one JSON line when a serial monitor is connected. Copy just the line starting with `{"schema":"ADV-BENCH-v1"` into a fresh `runs.jsonl` at the repository root, one record per line in boot order. Keep the monitor and its connection timing consistent. Close it before the next installation.
4. Treat an error, a missing line or an incomplete run as a failed attempt. Save that evidence separately, resolve the cause and start a new series. Keep all ten valid observations together, including slow ones. Restore the original firmware when finished.
5. Run the comparison from the same working tree used for the build.

```sh
python3.11 tools/compare_adv.py runs.jsonl
```

Keep the ten records, comparison result, both metadata files, both checksum files, test date, board revision, power and boot method with the release evidence. Rebuild and repeat if firmware inputs change. A successful build or simulation cannot establish physical performance.

## What the timings cover

- **Startup** runs from the start of Arduino `setup()` through the first complete menu transfer, including the normal 1.8 second introduction. It excludes the bootloader and Launcher.
- **Input** uses the real keyboard initialization and interrupt handler. After each real keyboard update, the harness substitutes a scripted key state. Times start at that substitution and end when the last corresponding display transfer returns. They exclude physical switch travel, scan latency and LCD response.
- **Animation** measures 240 loops after 45 warmup frames. Each loop includes the real controller check, IMU poll, input, rendering, transfers and frame delay. The total is the sum of measured loop durations. Sky transfer times cover the 240 × 56 pixel `pushImage` calls for rows 20–75. Percentiles use nearest rank. Both motion indicators must stay live.
- **Still mode** follows Space and 45 settling frames. It counts all display transfers over the next 65 frames. A settled view should need zero transfers.
- **Cancellation and generation** start with Enter from Sources. Backtick after seven hardware draws must restore the menu before an eighth draw. After a release frame, Enter on Generate Key starts a fresh eight-draw result with motion input. Backtick closes the result on the next frame. The two response times measure Backtick to menu and the second Enter to displayed result.
- **Memory and output** report available internal byte-addressable heap, its minimum and largest free block, plus counts of draw and output attempts. The test blocks USB key export and printer operations. It fails on an output attempt, unexpected input, missing ADV hardware, lost controller or missing IMU. The serial record contains no key material, fingerprint or sensor readings.
