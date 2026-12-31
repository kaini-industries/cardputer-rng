#!/usr/bin/env python3
"""Review five alternating v0.8/candidate ADV measurements. Never publish firmware."""

import argparse
import json
from pathlib import Path
from statistics import median

if __package__:
    from . import verify_firmware as fw
else:
    import verify_firmware as fw


# Source identity embedded in v0.8's app and recorded in its manifest.
BASELINE = "e5e7c5e34da4738cb9adde4b351c923816ec3a62db83cd430c22c97e497f1771"
PAIRS = 5
EXPECTED = {"active_frames": 240, "still_frames": 65, "still_transfers": 0,
            "cancel_draws": 7, "result_draws": 8, "exports": 0}
TIMINGS = ("startup_us", "sources_us", "cancel_us", "generate_us", "active_us",
           "frame_p50_us", "frame_p95_us", "sky_p50_us", "sky_p95_us")
MEMORY = ("free_heap_bytes", "min_heap_bytes", "largest_block_bytes")


def measurements(lines, candidate):
    if candidate == BASELINE:
        raise ValueError("candidate source matches v0.8")
    records = []
    for number, line in enumerate(lines, 1):
        if not line.strip():
            continue
        row = json.loads(line)
        if not isinstance(row, dict) or row.get("schema") != "ADV-BENCH-v1" or row.get("ok") is not True:
            raise ValueError(f"line {number}: failed or missing benchmark")
        image, digest = ("candidate", candidate) if len(records) % 2 else ("baseline", BASELINE)
        if row.get("image") != image or row.get("source_sha256") != digest:
            raise ValueError(f"line {number}: expected {image} with matching source identity")
        for metric, expected in EXPECTED.items():
            value = row.get(metric)
            if type(value) is not int or value != expected:
                raise ValueError(f"line {number}: expected {metric} = {expected}")
        for metric in (*TIMINGS, *MEMORY, "sky_transfers", "sky_total_us"):
            value = row.get(metric)
            if type(value) is not int or value <= 0:
                raise ValueError(f"line {number}: invalid {metric}")
        if (row["sky_transfers"] > row["active_frames"] or row["sky_total_us"] > row["active_us"]
                or row["frame_p95_us"] < row["frame_p50_us"] or row["sky_p95_us"] < row["sky_p50_us"]
                or row["min_heap_bytes"] > row["free_heap_bytes"]
                or row["largest_block_bytes"] > row["free_heap_bytes"]):
            raise ValueError(f"line {number}: inconsistent measurements")
        row["sky_mean_us"] = row["sky_total_us"] / row["sky_transfers"]
        records.append(row)
    if len(records) != 2 * PAIRS:
        raise ValueError(f"expected {PAIRS} complete baseline/candidate pairs")
    return records[::2], records[1::2]


def compare(baseline, candidate):
    """Flag a median outside the baseline range or a consistent paired slowdown."""
    review = []
    print(f"{'Median metric':22} {'v0.8':>12} {'candidate':>12} {'paired delta':>14}")
    for metric in (*TIMINGS, "sky_mean_us", "sky_transfers", *MEMORY):
        old = [row[metric] for row in baseline]
        new = [row[metric] for row in candidate]
        delta = [b - a for a, b in zip(old, new, strict=True)]
        print(f"{metric:22} {median(old):12.1f} {median(new):12.1f} {median(delta):+14.1f}")
        if metric in MEMORY:
            if median(new) < min(old) or max(delta) < 0:
                review.append(metric)
        elif median(new) > max(old) or min(delta) > 0:
            review.append(metric)
    return review


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, help="ten JSON lines, baseline first, one boot per line")
    args = parser.parse_args()
    try:
        with args.runs.open(encoding="utf-8") as records:
            review = compare(*measurements(records, fw.source_sha256(fw.ROOT)))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if review:
        print("Hold for review and repeat the comparison. Check " + ", ".join(review))
        return 1
    print("No regression flagged. Verify the actual release image and record physical checks separately.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
