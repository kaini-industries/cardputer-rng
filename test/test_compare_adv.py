"""Synthetic records exercise the comparison tool, never certify a device."""

from contextlib import redirect_stdout
import hashlib
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from tools import compare_adv as bench


class CompareAdvTests(unittest.TestCase):
    def setUp(self):
        self.candidate = "a" * 64
        self.builds = Path(self.enterContext(TemporaryDirectory()))
        builds = [("baseline", bench.BASELINE, "b" * 64), ("candidate", self.candidate, "c" * 64)]
        for image, source, digest in builds:
            app = bench.fw.SOURCE_TAG + digest.encode() + b"\0" + bench.fw.BENCHMARK_SCHEMA.encode() + source.encode()
            metadata = dict(schema=bench.fw.BENCHMARK_SCHEMA, image=image, source_sha256=source,
                            instrumented_source_sha256=digest, firmware_bytes=len(app),
                            firmware_sha256=hashlib.sha256(app).hexdigest())
            directory = self.builds / image
            directory.mkdir()
            (directory / "firmware.bin").write_bytes(app)
            (directory / "BENCHMARK.json").write_text(json.dumps(metadata))
        self.rows = []
        for i in range(5):
            for image, source, digest in builds:
                self.rows.append(dict(
                    schema=bench.fw.BENCHMARK_SCHEMA, ok=True, image=image, source_sha256=source,
                    instrumented_source_sha256=digest, run_id=f"{len(self.rows):016x}",
                    active_frames=240, active_us=8160000, frame_p50_us=34000, frame_p95_us=34500,
                    work_total_us=950000, push_work_us=122 * 6692, work_p95_us=6700, overruns=0, sky_max_gap_us=102000,
                    sky_transfers=122, sky_total_us=678320, sky_p50_us=5560, sky_p95_us=5600,
                    startup_us=2200000 + i * 100, sources_us=14000, cancel_us=15000, generate_us=280000,
                    free_heap_bytes=60000, min_heap_bytes=56000, largest_block_bytes=50000,
                    still_frames=65, still_transfers=0, result_draws=8, cancel_draws=7, exports=0))

    def review(self):
        groups = bench.measurements(map(json.dumps, self.rows), self.candidate, self.builds)
        with redirect_stdout(io.StringIO()):
            return bench.compare(*groups)

    def test_single_noisy_run_is_not_a_persistent_regression(self):
        self.rows[1]["sources_us"] += 500
        self.assertEqual(self.review(), [])

    def test_consistent_regression_even_inside_baseline_range(self):
        for row in self.rows[1::2]:
            row["startup_us"] += 10
            row["min_heap_bytes"] -= 2000
        self.assertEqual(self.review(), ["startup_us", "min_heap_bytes"])

    def test_slow_median_and_extra_transfers(self):
        for row in self.rows[1:6:2]:
            row["frame_p95_us"] += 300
            row["sky_transfers"] += 3
            row["sky_total_us"] += 3 * 5560
            row["push_work_us"] += 3 * 6692
        self.assertEqual(self.review(), ["frame_p95_us", "sky_hz"])

    def test_slow_baseline_outlier_does_not_hide_four_paired_losses(self):
        for row in self.rows[::2]:
            row["startup_us"] = 2200000
        self.rows[-2].update(startup_us=2500000, min_heap_bytes=45000)
        for row in self.rows[1::2]:
            row.update(startup_us=2450000, min_heap_bytes=50000)
        self.assertEqual(self.review(), ["startup_us", "min_heap_bytes"])

    def test_paired_changes_can_be_significant_at_equal_medians(self):
        for old, new, scale in zip(self.rows[::2], self.rows[1::2], (3, 3, 4, 4, 7), strict=True):
            old["sources_us"] = 5000 * scale
            new["sources_us"] = 5000 * (scale + 1)
        self.rows[-1]["sources_us"] = 15000
        self.assertEqual(self.review(), ["sources_us"])

    def test_cadence_has_both_relative_and_absolute_guards(self):
        for count in (1, 61, 119, 125, 240):
            with self.subTest(count=count):
                for row in self.rows[1::2]:
                    row.update(sky_transfers=count, sky_total_us=count * 5560, push_work_us=count * 6692,
                               sky_max_gap_us=max(102000, row["active_us"] // count),
                               sky_p95_us=5560 if count == 1 else 5600,
                               work_total_us=271680 + count * 5560)
                self.assertIn("sky_hz", self.review())
        # Even equally slow images must fail when they both skip most updates.
        for row in self.rows:
            row.update(sky_transfers=61, sky_total_us=61 * 5560, push_work_us=61 * 6692, work_total_us=950000,
                       sky_max_gap_us=170000)
        self.assertEqual(self.review(), ["sky_hz"])

    def test_small_boundary_difference_and_normal_timing_jitter_are_accepted(self):
        for row in self.rows[1:8:2]:
            row["startup_us"] += 500
        for count in (120, 121, 122, 123, 124):
            with self.subTest(count=count):
                for row in self.rows[1::2]:
                    row.update(sky_transfers=count, sky_total_us=count * 5560, push_work_us=count * 6692,
                               work_total_us=271680 + count * 5560)
                self.assertEqual(self.review(), [])

    def test_one_extra_redraw_at_the_window_boundary(self):
        # Recorded with the instrumented host harness, differing only by
        # one millisecond of warmup before the 240-frame measurement.
        for row in self.rows:
            row.update(active_us=7921194, frame_p50_us=33002, frame_p95_us=33004,
                       sky_transfers=118, sky_total_us=118 * 5001, sky_p50_us=5001,
                       sky_p95_us=5001, sky_max_gap_us=99014, work_total_us=590476, push_work_us=118 * 5003,
                       work_p95_us=5003)
        for row in self.rows[1:6:2]:
            row.update(active_us=7921196, sky_transfers=119, sky_total_us=119 * 5001,
                       work_total_us=595478, push_work_us=119 * 5003)
        groups = bench.measurements(map(json.dumps, self.rows), self.candidate, self.builds)
        with redirect_stdout(io.StringIO()) as out:
            self.assertEqual(bench.compare(*groups), [])
        for metric in ("work_total_us", "work_adjusted_us", "work_nontransfer_us", "sky_transfers", "sky_total_us"):
            self.assertIn(metric, out.getvalue())
        self.assertIn("+5002.00", out.getvalue())
        # The same phase shift in all five pairs adds 2 µs of active time
        # and 1 µs of work from the extra instrumented transfer.
        for row in self.rows[7::2]:
            row.update(active_us=7921196, sky_transfers=119, sky_total_us=119 * 5001,
                       work_total_us=595478, push_work_us=119 * 5003)
        self.assertEqual(self.review(), [])
        for row in self.rows[1::2]:
            row["active_us"] += 1
            row["work_total_us"] += 1
        self.assertEqual(self.review(), ["active_us", "work_adjusted_us", "work_nontransfer_us"])

    def test_phase_shift_with_real_rendering_work(self):
        # Instrumented host traces with a 1 ms draw before each transfer.
        # A 1 ms warmup shift replaces one 1 µs quiet frame with a 6,003 µs
        # redraw. The two images are otherwise identical.
        def trace(row, count):
            row.update(active_us=7921194 + 2 * (count - 118),
                       frame_p50_us=33002, frame_p95_us=33004, work_p95_us=6003,
                       sky_transfers=count, sky_total_us=count * 5001,
                       sky_p50_us=5001, sky_p95_us=5001, sky_max_gap_us=99014,
                       push_work_us=count * 6003, work_total_us=count * 6003 + 240 - count)

        for shifts in ((0, 0, 0, 0, 0), (1, 1, 1, 0, 0), (-1,) * 5,
                       (-1, 1, -1, 1, 0), (1,) * 5):
            with self.subTest(shifts=shifts):
                for i, shift in enumerate(shifts):
                    trace(self.rows[i * 2], 119 if shift == -1 else 118)
                    trace(self.rows[i * 2 + 1], 119 if shift == 1 else 118)
                self.assertEqual(self.review(), [])

        # With the extra redraw in every candidate, even one additional
        # microsecond in either class of frame must trigger the all-five test.
        for pushed in (False, True):
            for row in self.rows[1::2]:
                trace(row, 119)
                row["work_total_us"] += 1
                row["push_work_us"] += int(pushed)
            self.assertEqual(self.review(), ["work_adjusted_us", "work_nontransfer_us"])

    def test_boundary_in_one_pair_does_not_mask_four_combined_losses(self):
        # First two runs add 500 µs on each of 118 non-transfer frames.
        # Next two add the same cost on transfer frames instead. Neither
        # individual component changes at the median, but combined work does.
        for row in self.rows:
            row.update(active_us=7920000, frame_p50_us=33000, frame_p95_us=33000,
                       sky_transfers=118, sky_total_us=590000, sky_p50_us=5000,
                       sky_p95_us=5000, sky_max_gap_us=99000, work_total_us=830000, push_work_us=118 * 6000,
                       work_p95_us=6000)
        for row in self.rows[1:8:2]:
            row["work_total_us"] += 59000
        for row in self.rows[5:8:2]:
            row.update(sky_total_us=649000, push_work_us=118 * 6500, sky_p50_us=5500, sky_p95_us=5500, work_p95_us=6500)
        self.assertEqual(self.review(), ["work_total_us"])
        # Only the fifth candidate crosses the window boundary.
        self.rows[-1].update(sky_transfers=119, sky_total_us=595000, work_total_us=835000, push_work_us=119 * 6000)
        self.assertEqual(self.review(), ["work_adjusted_us"])

    def test_count_change_cannot_hide_extra_work_or_slower_transfers(self):
        for row in self.rows[1:6:2]:
            row.update(sky_transfers=121, sky_total_us=121 * 5560, push_work_us=121 * 6692)
        # Same total work despite one fewer transfer.
        self.assertEqual(self.review(), ["work_adjusted_us", "work_nontransfer_us"])
        for row in self.rows[1:6:2]:
            row.update(sky_total_us=121 * 5660, work_total_us=271680 + 121 * 5660, push_work_us=121 * 6792,
                       sky_p50_us=5660, sky_p95_us=5700)
        self.assertEqual(self.review(), ["sky_p50_us", "sky_p95_us", "work_adjusted_us", "sky_mean_us"])

    def test_overrun_count_agrees_with_work_ranks_and_sum(self):
        row = self.rows[1]
        row.update(overruns=239, work_total_us=830000, work_p95_us=6000)
        with self.assertRaisesRegex(ValueError, "overruns"):
            self.review()
        # With 240 samples the 228th value is p95. Exactly 12 later
        # samples can exceed the frame budget while p95 still equals it.
        row.update(overruns=12, work_p95_us=33000, work_total_us=1500000)
        self.assertEqual(self.review(), [])
        row["work_p95_us"] = 33001
        with self.assertRaisesRegex(ValueError, "overruns"):
            self.review()
        row["overruns"] = 13
        self.assertEqual(self.review(), [])
        row.update(overruns=239, work_total_us=830000)
        with self.assertRaisesRegex(ValueError, "work total"):
            self.review()

    def test_frames_and_overruns_must_fit_adjacent_gaps(self):
        row = self.rows[1]
        row.update(sky_max_gap_us=99000, frame_p95_us=220000)
        with self.assertRaisesRegex(ValueError, "percentiles"):
            self.review()
        # Of 240 frames, 228 take at most 6,000 µs of work, 11 more take
        # at most 33,000 µs, and the one overrun can span at most 198,000 µs.
        row.update(frame_p95_us=34500, work_p95_us=6000, overruns=1, work_total_us=2500000)
        with self.assertRaisesRegex(ValueError, "work total"):
            self.review()

    def test_disjoint_windows_must_fit_measurement_timeout(self):
        self.rows[1]["startup_us"] = 24_000_000
        with self.assertRaisesRegex(ValueError, "timeout"):
            self.review()
        # Include the three input windows as well as startup and animation.
        self.rows[1]["startup_us"] = 21_800_000
        with self.assertRaisesRegex(ValueError, "timeout"):
            self.review()

    def test_redraw_subtotal_and_schema_must_match_the_harness(self):
        row = self.rows[1]
        for amount in (True, 678319, 949883, 950001):
            with self.subTest(amount=amount), self.assertRaisesRegex(ValueError, "push work"):
                row["push_work_us"] = amount
                self.review()
        del row["push_work_us"]
        with self.assertRaisesRegex(ValueError, "push work"):
            self.review()
        row["push_work_us"] = 122 * 6692
        row["schema"] = "ADV-BENCH-v2"
        with self.assertRaisesRegex(ValueError, "failed or missing benchmark"):
            self.review()
        row["schema"] = bench.fw.BENCHMARK_SCHEMA
        path = self.builds / "baseline/BENCHMARK.json"
        metadata = json.loads(path.read_bytes())
        metadata["schema"] = "ADV-BENCH-v2"
        path.write_text(json.dumps(metadata))
        with self.assertRaisesRegex(ValueError, "stale or inconsistent"):
            self.review()

    def test_impossible_transfer_and_frame_timing_summaries(self):
        row = self.rows[1]
        row.update(sky_transfers=118, sky_p50_us=5000, sky_p95_us=5000, sky_total_us=59000)
        with self.assertRaisesRegex(ValueError, "sky total"):
            self.review()
        # 113 values at most 5 ms and the final five at most 33 ms
        # (zero overruns) leave at most 730 ms across the 118 pushes.
        row["sky_total_us"] = 730001
        with self.assertRaisesRegex(ValueError, "sky total"):
            self.review()
        row.update(sky_transfers=1, sky_p95_us=5001, sky_total_us=5000, sky_max_gap_us=4080000)
        with self.assertRaisesRegex(ValueError, "percentiles"):
            self.review()
        row.update(sky_p95_us=5000, frame_p50_us=71000, frame_p95_us=72000)
        with self.assertRaisesRegex(ValueError, "active window"):
            self.review()
        # At most 33 ms of work per frame, but the last 13 frames must
        # each also include at least 1 ms of pacing.
        row.update(frame_p50_us=33000, frame_p95_us=34000, work_p95_us=33000,
                   work_total_us=7920000, active_us=7932999)
        with self.assertRaisesRegex(ValueError, "active window"):
            self.review()

    def test_gap_accounts_for_both_ends_and_work_includes_nonpush_frames(self):
        row = self.rows[1]
        for gap in (10200, 66341):
            with self.subTest(gap=gap), self.assertRaisesRegex(ValueError, "inconsistent sky gap"):
                row["sky_max_gap_us"] = gap
                self.review()
        row["sky_max_gap_us"] = 66342
        self.assertEqual(self.review(), [])
        for remaining in (0, 117):
            with self.subTest(remaining=remaining), self.assertRaisesRegex(ValueError, "inconsistent work total"):
                row["work_total_us"] = row["sky_total_us"] + remaining
                self.review()

    def test_reported_costs_fit_the_gap_and_work_budgets(self):
        row = self.rows[1]
        # At most 122 * 66,342 microseconds can be inside transfer intervals.
        row.update(sky_max_gap_us=66342, sky_total_us=8100000, work_total_us=8101000)
        with self.assertRaisesRegex(ValueError, "inconsistent sky gap"):
            self.review()
        # The last 13 of 240 frames have work at least as large as p95.
        row.update(work_p95_us=20000, work_total_us=200000, sky_total_us=122000,
                   sky_p50_us=995, sky_p95_us=1005)
        with self.assertRaisesRegex(ValueError, "inconsistent work total"):
            self.review()

    def test_gap_and_work_are_checked_even_at_unchanged_frame_rate(self):
        self.rows[1]["sky_max_gap_us"] = 210000
        self.assertEqual(self.review(), ["sky_max_gap_us"])
        for row in self.rows[1:8:2]:
            row.update(work_total_us=1500000, work_p95_us=10000, overruns=2, sky_max_gap_us=137000)
        self.assertEqual(self.review(), ["work_total_us", "work_p95_us", "sky_max_gap_us",
                                         "work_nontransfer_us", "overruns"])

    def test_duplicate_pairs_or_ids_across_images_are_rejected(self):
        self.rows[1]["run_id"] = self.rows[0]["run_id"]
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.review()
        self.rows = self.rows[2:4] * 5
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.review()

    def test_wrong_instrumentation_and_missing_or_mixed_build_are_rejected(self):
        app = self.builds / "candidate/firmware.bin"
        metadata = self.builds / "candidate/BENCHMARK.json"
        info = json.loads(metadata.read_bytes())
        metadata.write_text(json.dumps(dict(info, instrumented_source_sha256="d" * 64)))
        with self.assertRaisesRegex(ValueError, "wrong instrumented"):
            self.review()
        metadata.write_text(json.dumps(info))
        app.write_bytes((self.builds / "baseline/firmware.bin").read_bytes())
        with self.assertRaisesRegex(ValueError, "stale or inconsistent"):
            self.review()
        app.unlink()
        with self.assertRaises(FileNotFoundError):
            self.review()

    def test_partial_or_unpaired_inputs(self):
        self.rows.pop()
        with self.assertRaisesRegex(ValueError, "pairs"):
            self.review()
        self.rows.reverse()
        self.rows[0]["image"] = "candidate"
        with self.assertRaisesRegex(ValueError, "expected baseline"):
            self.review()

    def test_invalid_measurements_are_never_accepted(self):
        for key, value in (("still_transfers", 1), ("active_frames", 239), ("ok", False),
                           ("source_sha256", bench.BASELINE), ("schema", "unknown"), ("cancel_draws", 8),
                           ("schema", "ADV-BENCH-v1"), ("instrumented_source_sha256", "f" * 64),
                           ("run_id", None), ("run_id", "run"), ("work_total_us", 500000),
                           ("sky_max_gap_us", 0), ("work_p95_us", 56000), ("overruns", -1), ("overruns", 241),
                           ("result_draws", 7), ("exports", 1), ("startup_us", True), ("sky_transfers", 0),
                           ("frame_p95_us", 1), ("sky_transfers", 241), ("sky_total_us", 9000000)):
            with self.subTest(key=key, value=value):
                previous = self.rows[3][key]
                self.rows[3][key] = value
                with self.assertRaises(ValueError):
                    self.review()
                self.rows[3][key] = previous
