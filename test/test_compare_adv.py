"""Synthetic records exercise the comparison tool, never certify a device."""

from contextlib import redirect_stdout
import io
import json
import unittest

from tools import compare_adv as bench


class CompareAdvTests(unittest.TestCase):
    def setUp(self):
        self.candidate = "a" * 64
        self.rows = []
        for i in range(5):
            for image, digest in (("baseline", bench.BASELINE), ("candidate", self.candidate)):
                self.rows.append(dict(
                    schema="ADV-BENCH-v1", ok=True, image=image, source_sha256=digest,
                    active_frames=240, active_us=8160000, frame_p50_us=34000, frame_p95_us=34500,
                    sky_transfers=122, sky_total_us=678320, sky_p50_us=5560, sky_p95_us=5600,
                    startup_us=2200000 + i * 100, sources_us=14000, cancel_us=15000, generate_us=280000,
                    free_heap_bytes=60000, min_heap_bytes=56000, largest_block_bytes=50000,
                    still_frames=65, still_transfers=0, result_draws=8, cancel_draws=7, exports=0))

    def review(self):
        groups = bench.measurements(map(json.dumps, self.rows), self.candidate)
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
        self.assertEqual(self.review(), ["frame_p95_us", "sky_transfers"])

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
                           ("result_draws", 7), ("exports", 1), ("startup_us", True), ("sky_transfers", 0),
                           ("frame_p95_us", 1), ("sky_transfers", 241), ("sky_total_us", 9000000)):
            with self.subTest(key=key, value=value):
                previous = self.rows[3][key]
                self.rows[3][key] = value
                with self.assertRaises(ValueError):
                    self.review()
                self.rows[3][key] = previous
