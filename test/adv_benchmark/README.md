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

Each output directory has four flash images, `SHA256SUMS` and `BENCHMARK.json`. The metadata records the unmodified source digest, the digest after instrumentation and the complete firmware file digest. A rebuild replaces those six generated files in each directory. Save prior measurements elsewhere. These images contain the marker `ADV-BENCH-v3`, which the release verifier rejects along with earlier versions. **Never distribute them with the preview or a stable release.**

## Collect five pairs

1. Back up the ADV and note its current firmware. Choose one installation method from the [installation guide](../../README.md#install). With Launcher, copy each directory’s `firmware.bin` to the SD card under a distinct name such as `ADV-bench-baseline.bin` or `ADV-bench-candidate.bin`. Use a slot of at least 768 KiB. For standalone installation, use all four images from the chosen directory together. Standalone flashing replaces Launcher.
2. Run **baseline, candidate** in that order five times for ten separate boots. Use the same boot method each time. Release all keys before the app starts. Keep the board still, leave all keys untouched and open the USB serial monitor at 115200 baud. For example, run `pio device monitor --port PORT --baud 115200` with the ADV’s port in place of `PORT`.
3. Allow about 16 seconds per run. The test returns to the menu, then sends one JSON line when a serial monitor is connected. Copy just the line starting with `{"schema":"ADV-BENCH-v3"` into a fresh `runs.jsonl` at the repository root, one record per line in boot order. Keep the monitor and its connection timing consistent. Close it before the next installation.
4. Treat an error, a missing line or an incomplete run as a failed attempt. Save that evidence separately, resolve the cause and start a new series. Keep all ten valid observations together, including slow ones. Restore the original firmware when finished.
5. Run the comparison from the same working tree used for the build.

```sh
python3.11 tools/compare_adv.py runs.jsonl
```

The comparison needs both `BENCHMARK.json` files and both `firmware.bin` files in `release/adv-benchmark/{baseline,candidate}/`. Pass `--builds DIR` if you saved those two directories elsewhere. It checks the firmware files against their metadata, matches each record to the correct original and instrumented source digests and rejects duplicate run IDs. A separate 64-bit identifier comes from two fresh RNG words after measurement and result clearing. It can catch an accidental repeat of a line. You still need to verify the board and the boot order. Rebuild both images and collect all ten runs again for v3. Earlier records lack the measured work on frames with transfers. The tool rejects mixed schemas and missing subtotals.

The tool checks whether the times can fit the observation window. With 122 completed transfers in 8,160,000 µs, the 123 gaps including both boundaries must have a maximum of at least 66,342 µs. Each transfer must fit its gap, the work of its frame and the full frame time. The harness permits at most one transfer per active frame. A frame without a transfer fits in one gap, and a frame with a transfer spans at most two adjacent gaps. A 99 ms maximum gap therefore rules out any frame longer than 198 ms. Startup, Sources entry, the active window, cancellation and generation are disjoint and together must fit the 30-second harness timeout.

The tool also checks the totals against the nearest-rank percentiles and the number of frames over budget. With 240 frames, the 228th shortest work time is the 95th percentile. If it is 33,000 µs or less, at most 12 frames can overrun. Similarly, a median of 5,000 µs across 118 transfers requires at least 60 transfers lasting 5,000 µs or longer. A total of 59,000 µs would be inconsistent.

Keep the ten records, comparison result, both benchmark directories, test date, board revision, power and boot method with the release evidence. Rebuild and repeat if firmware inputs change. A successful build or simulation cannot establish physical performance.

## What the timings cover

- **Startup** runs from the start of Arduino `setup()` through the first complete menu transfer, including the normal 1.8 second introduction. It excludes the bootloader and Launcher.
- **Input** uses the real keyboard initialization and interrupt handler. After each real keyboard update, the harness substitutes a scripted key state. Times start at that substitution and end when the last corresponding display transfer returns. They exclude physical switch travel, scan latency and LCD response.
- **Animation** measures 240 loops after 45 warmup frames. Each loop includes the real controller check, IMU poll, input, rendering, transfers and frame delay. The active interval runs from the start of the first measured loop through the end of the last. The work timer stops immediately after scene processing, before the frame delay. It records total work, 95th percentile work per frame and the number of frames whose work alone exceeded the 33 ms budget. The new `push_work_us` subtotal covers all pre-delay work on frames that transfer a sky update, including polling, rendering and the transfer. Subtract it from `work_total_us` to obtain work on frames without a transfer. Sky transfer times cover the 240 × 56 pixel `pushImage` calls for rows 20–75. Percentiles use nearest rank. Both motion indicators must stay live. The longest gap includes the start and end of the observation window as well as intervals between completed sky transfers.
- **Still mode** follows Space and 45 settling frames. It counts all display transfers over the next 65 frames. A settled view should need zero transfers.
- **Cancellation and generation** start with Enter from Sources. Backtick after seven hardware draws must restore the menu before an eighth draw. After a release frame, Enter on Generate Key starts a fresh eight-draw result with motion input. Backtick closes the result on the next frame. The two response times measure Backtick to menu and the second Enter to displayed result.
- **Memory and output** report available internal byte-addressable heap, its minimum and largest free block, plus counts of draw and output attempts. The test blocks USB key export and printer operations. It fails on an output attempt, unexpected input, missing ADV hardware, lost controller or missing IMU. The serial record contains no key material, fingerprint or sensor readings.

## Deciding when to investigate

A successful comparison is one part of the release review. A nonzero exit holds the candidate. Exit 1 indicates a performance flag. Exit 2 indicates unusable input, missing evidence or an incorrect build. Preserve the data, investigate the cause and repeat the comparison before promotion.

- Compare combined work in all five pairs. When counts match, score the exact `work_total_us`. Otherwise display raw totals and score `work_adjusted_us` using the candidate’s measured mean work for each kind of frame and the baseline’s count of each kind. In a fixed window of 240 frames, a redraw takes the place of a frame without a transfer. For example, if those two means are 6,003 µs and 1 µs, respectively, one extra redraw explains 6,002 µs. A candidate missing a required frame type triggers a hold.
- Score `work_nontransfer_us` the same way after removing only the time inside the transfers from the redraw subtotal. The table shows the original non-transfer total as `work_nontransfer_raw` when counts differ. Check mean and percentile transfer times, 95th percentile work per frame, overruns and cadence separately. The combined check still catches a rise in total work when different costs rise in different runs.
- For timing and memory metrics with a tolerance, compare both the change in medians and the median of the five paired changes. Flag either adverse change beyond the tolerance, or any adverse change repeated in all five pairs. More elapsed time or fewer available bytes is adverse. Additional median work overruns have zero tolerance.
- Only for the all-five check, a candidate with one or two extra transfers gets a timestamp allowance of 2 µs per extra transfer for the active window. The measured frame costs already include timestamp overhead in pre-delay work. The host replay observed these differences when shifting the observation window by 1 ms on otherwise identical runs. The original median checks still apply.
- The tolerance uses three times the median absolute deviation of the five baseline observations, bounded between 0.5% and 2% of their median. The lower bound filters small fluctuations and the upper bound keeps a noisy baseline from masking a material change. These are review thresholds. Keep the raw measurements and assess the spread on the actual board.
- The live animation schedules three updates per 200 ms. Check the rate in **both** directions, comparing the change in medians and the median absolute paired difference. The lower tolerance bound here allows two boundary updates over the median baseline window. Flag any run outside 13.5–16.5 updates per second or any sky gap over 200 ms, even when a baseline run is also affected. Inspect the live animation on the shipping image as well.
