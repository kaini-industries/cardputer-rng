#!/usr/bin/env python3
"""Review five alternating v0.8/candidate ADV measurements. Never publish firmware."""

import argparse
import hashlib
import json
from math import isclose
from pathlib import Path
import re
from statistics import median

if __package__:
    from . import verify_firmware as fw
else:
    import verify_firmware as fw


# Source identity embedded in v0.8's app and recorded in its manifest.
BASELINE = "e5e7c5e34da4738cb9adde4b351c923816ec3a62db83cd430c22c97e497f1771"
BUILDS = fw.ROOT / "release/adv-benchmark"
PAIRS = 5
FRAME_BUDGET_US = 33_000  # CardGFX::FRAME_TIME_MS in the measurement harness.
TIMEOUT_US = 30_000_000  # Bench::advance, including startup.
EXPECTED = {"active_frames": 240, "still_frames": 65, "still_transfers": 0,
            "cancel_draws": 7, "result_draws": 8, "exports": 0}
TIMINGS = ("startup_us", "sources_us", "cancel_us", "generate_us", "active_us",
           "frame_p50_us", "frame_p95_us", "work_total_us", "work_p95_us",
           "sky_p50_us", "sky_p95_us", "sky_max_gap_us")
MEMORY = ("free_heap_bytes", "min_heap_bytes", "largest_block_bytes")


def build_identity(directory, image, source):
    """Tie a serial record to the retained instrumented image and to the unmodified source."""
    metadata = json.loads((directory / image / "BENCHMARK.json").read_bytes())
    app = (directory / image / "firmware.bin").read_bytes()
    expected = dict(schema=fw.BENCHMARK_SCHEMA, image=image, source_sha256=source,
                    firmware_sha256=hashlib.sha256(app).hexdigest(), firmware_bytes=len(app))
    if not isinstance(metadata, dict) or any(metadata.get(k) != v for k, v in expected.items()):
        raise ValueError(f"{image}: stale or inconsistent benchmark metadata")
    digest = metadata.get("instrumented_source_sha256")
    if (not isinstance(digest, str) or not re.fullmatch("[0-9a-f]{64}", digest) or digest == source
            or fw.SOURCE_TAG + digest.encode() + b"\0" not in app
            or fw.BENCHMARK_SCHEMA.encode() not in app or source.encode() not in app):
        raise ValueError(f"{image}: wrong instrumented firmware")
    return digest


def ranked_bounds(count, maximum, p95, *, p50=None, overruns=None):
    """Bounds on each sorted timing from the harness's nearest-rank percentiles."""
    ranks = [((95 * count + 99) // 100, p95)]
    if p50 is not None:
        ranks.append(((count + 1) // 2, p50))
    for index in range(1, count + 1):
        low, high = 1, maximum
        for rank, value in ranks:
            if index >= rank:
                low = max(low, value)
            if index <= rank:
                high = min(high, value)
        if overruns is not None:
            if index > count - overruns:
                low = max(low, FRAME_BUDGET_US + 1)
            else:
                high = min(high, FRAME_BUDGET_US)
        yield low, high


def check_timings(row, number):
    frames, transfers = row["active_frames"], row["sky_transfers"]
    active, gap = row["active_us"], row["sky_max_gap_us"]
    overruns = row.get("overruns")
    if transfers > frames or type(overruns) is not int or not 0 <= overruns <= frames:
        raise ValueError(f"line {number}: inconsistent frame counts")
    # N transfer completions partition the window into N+1 gaps. Each transfer
    # must fit in the gap ending at its completion.
    if (gap * (transfers + 1) < active or gap * transfers < row["sky_total_us"]
            or not row["sky_p95_us"] <= gap <= active):
        raise ValueError(f"line {number}: inconsistent sky gap")

    # A frame contains at most one transfer completion, so it can span at
    # most two adjacent gaps. A frame without a transfer fits in one gap.
    longest = min(active, 2 * gap)
    frame = ranked_bounds(frames, longest, row["frame_p95_us"], p50=row["frame_p50_us"])
    work = ranked_bounds(frames, longest, row["work_p95_us"], overruns=overruns)
    sky = [(0, 0)] * (frames - transfers)
    sky.extend(ranked_bounds(transfers, gap, row["sky_p95_us"], p50=row["sky_p50_us"]))
    min_sky = max_sky = min_work = max_work = 0
    min_frame = min_other = min_wait = 0
    # Frame >= work >= transfer still holds after independently sorting the
    # samples and padding the transfer series with zeros.
    work_bounds = []
    for (f_min, f_max), (w_min, w_max), (s_min, s_max) in zip(frame, work, sky, strict=True):
        w_max = min(w_max, f_max)
        s_max = min(s_max, w_max)
        w_min = max(w_min, s_min)
        f_min = max(f_min, w_min)
        if s_min > s_max or w_min > w_max or f_min > f_max:
            raise ValueError(f"line {number}: inconsistent percentiles or overruns")
        min_sky += s_min
        max_sky += s_max
        min_work += w_min
        max_work += w_max
        work_bounds.append((w_min, w_max))
        min_frame += f_min
        min_other += max(0, w_min - s_max)
        min_wait += max(0, f_min - w_max)
    if not min_sky <= row["sky_total_us"] <= max_sky:
        raise ValueError(f"line {number}: inconsistent sky total")
    row["work_nontransfer_us"] = row["work_total_us"] - row["sky_total_us"]
    if (row["work_nontransfer_us"] < min_other
            or not min_work <= row["work_total_us"] <= min(max_work, active)):
        raise ValueError(f"line {number}: inconsistent work total")
    # The full window also includes the gaps between successive loops.
    if min_frame > active or row["work_total_us"] + min_wait > active:
        raise ValueError(f"line {number}: inconsistent active window")
    # The work of any k frames is bounded by the k shortest and k longest.
    # Both subtotals must be feasible, including the zero non-push case.
    push_work = row.get("push_work_us")
    if type(push_work) is not int or push_work < row["sky_total_us"]:
        raise ValueError(f"line {number}: invalid push work")
    for count, total, bound in ((transfers, push_work, longest),
                                (frames - transfers, row["work_total_us"] - push_work, gap)):
        minimum = sum(low for low, _ in work_bounds[:count])
        maximum = sum(min(high, bound) for _, high in work_bounds[frames - count:])
        if not minimum <= total <= maximum:
            raise ValueError(f"line {number}: inconsistent push work")


def measurements(lines, candidate, builds=BUILDS):
    if candidate == BASELINE:
        raise ValueError("candidate source matches v0.8")
    sources = {"baseline": BASELINE, "candidate": candidate}
    identities = {image: build_identity(builds, image, src) for image, src in sources.items()}
    records, seen = [], set()
    for number, line in enumerate(lines, 1):
        if not line.strip():
            continue
        row = json.loads(line)
        if not isinstance(row, dict) or row.get("schema") != fw.BENCHMARK_SCHEMA or row.get("ok") is not True:
            raise ValueError(f"line {number}: failed or missing benchmark")
        image = "candidate" if len(records) % 2 else "baseline"
        if (row.get("image") != image or row.get("source_sha256") != sources[image]
                or row.get("instrumented_source_sha256") != identities[image]):
            raise ValueError(f"line {number}: expected {image} with matching source and instrumentation")
        run = row.get("run_id")
        if not isinstance(run, str) or not re.fullmatch("[0-9a-f]{16}", run) or run in seen:
            raise ValueError(f"line {number}: invalid or duplicate run ID")
        seen.add(run)
        for metric, expected in EXPECTED.items():
            value = row.get(metric)
            if type(value) is not int or value != expected:
                raise ValueError(f"line {number}: expected {metric} = {expected}")
        for metric in (*TIMINGS, *MEMORY, "sky_transfers", "sky_total_us"):
            value = row.get(metric)
            if type(value) is not int or value <= 0:
                raise ValueError(f"line {number}: invalid {metric}")
        # These intervals do not overlap. Warm-up, still and exit frames
        # also consume time, so even this partial sum must fit the timeout.
        if sum(row[k] for k in ("startup_us", "sources_us", "active_us",
                                "cancel_us", "generate_us")) > TIMEOUT_US:
            raise ValueError(f"line {number}: timings exceed the harness timeout")
        check_timings(row, number)
        if (row["min_heap_bytes"] > row["free_heap_bytes"] or row["largest_block_bytes"] > row["free_heap_bytes"]):
            raise ValueError(f"line {number}: inconsistent measurements")
        row["sky_mean_us"] = row["sky_total_us"] / row["sky_transfers"]
        row["sky_hz"] = row["sky_transfers"] * 1_000_000 / row["active_us"]
        records.append(row)
    if len(records) != 2 * PAIRS:
        raise ValueError(f"expected {PAIRS} complete baseline/candidate pairs")
    return records[::2], records[1::2]


def tolerance(metric, old, baseline):
    # Limit the influence of any single slow boot. Allow boundary rounding for
    # two sky updates over the measurement window and no extra median overrun.
    if metric == "overruns":
        return 0
    center = median(old)
    mad = median(abs(x - center) for x in old)
    floor = 2_000_000 / median(row["active_us"] for row in baseline) if metric == "sky_hz" else center * 0.005
    return max(floor, min(3 * mad, center * 0.02))


def work_at_count(row, count, *, include_transfer):
    """Price the baseline's mix of redraw and quiet frames at this run's means."""
    pushed = row["sky_transfers"]
    quiet = row["active_frames"] - pushed
    quiet_work = row["work_total_us"] - row["push_work_us"]
    push_work = row["push_work_us"] - (0 if include_transfer else row["sky_total_us"])
    if count == pushed or not quiet:
        return push_work + quiet_work
    # A redraw replaces a quiet frame in a fixed-size observation window.
    # Form the difference of means before dividing to preserve exact ties.
    change = (count - pushed) * (push_work * quiet - quiet_work * pushed)
    return push_work + quiet_work + change / (pushed * quiet)


def compare(baseline, candidate):
    """Report median differences and paired changes, with explicit animation limits."""
    review = []
    print(f"{'Median metric':22} {'v0.8':>12} {'candidate':>12} {'paired delta':>14} {'tolerance':>12}")
    # Compare combined work in every pair. Keep raw totals visible when
    # an extra redraw changes both the rendering and transfer workloads.
    count_delta = [b["sky_transfers"] - a["sky_transfers"]
                   for a, b in zip(baseline, candidate, strict=True)]
    reported = {"sky_transfers", "sky_total_us"}
    timings = TIMINGS
    if any(count_delta):
        reported.update(("work_total_us", "push_work_us", "work_nontransfer_raw"))
        timings = (*TIMINGS, "push_work_us", "work_nontransfer_raw", "work_adjusted_us")
        # A run with no quiet frames offers no measured price for one.
        if any(delta and row["sky_transfers"] == row["active_frames"]
               for delta, row in zip(count_delta, candidate, strict=True)):
            review.append("missing quiet frames")
    for metric in (*timings, "work_nontransfer_us", "overruns", "sky_transfers", "sky_total_us",
                   "sky_mean_us", "sky_hz", *MEMORY):
        if metric in ("work_adjusted_us", "work_nontransfer_us"):
            combined = metric == "work_adjusted_us"
            old = [row["work_total_us" if combined else "work_nontransfer_us"] for row in baseline]
            new = [work_at_count(b, a["sky_transfers"], include_transfer=combined)
                   for a, b in zip(baseline, candidate, strict=True)]
        else:
            key = "work_nontransfer_us" if metric == "work_nontransfer_raw" else metric
            old = [row[key] for row in baseline]
            new = [row[key] for row in candidate]
        delta = [b - a for a, b in zip(old, new, strict=True)]
        summary = f"{metric:22} {median(old):12.2f} {median(new):12.2f} {median(delta):+14.2f}"
        if metric in reported:
            print(f"{summary} {'reported':>12}")
            continue
        limit = tolerance(metric, old, baseline)
        change = median(new) - median(old)
        print(f"{summary} {limit:12.2f}")
        if metric == "sky_hz":
            # Three updates per 200 ms with continuous live reports. Both
            # skipped frames and excessive redraws can compromise the result.
            difference = max(abs(change), median(map(abs, delta)))
            if (any(abs(rate - 15) > 1.5 for rate in old + new)
                    or (difference > limit and not isclose(difference, limit))):
                review.append(metric)
            continue
        if metric in MEMORY:
            change, delta = -change, [-d for d in delta]
        # Extra timestamp reads can add two ticks to the active window.
        # The measured redraw cost already includes all pre-delay work.
        ticks = 2 if metric == "active_us" else 0
        persistent = all(d > (ticks * n if 0 < n <= 2 else 0)
                         for d, n in zip(delta, count_delta, strict=True))
        if (change > limit or median(delta) > limit or persistent
                or (metric == "sky_max_gap_us" and max(old + new) > 200_000)):
            review.append(metric)
    return review


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, help="ten JSON lines, baseline first, one boot per line")
    parser.add_argument("--builds", type=Path, default=BUILDS,
                        help="directory containing baseline and candidate builds (default: release/adv-benchmark)")
    args = parser.parse_args()
    try:
        with args.runs.open(encoding="utf-8") as records:
            review = compare(*measurements(records, fw.source_sha256(fw.ROOT), args.builds))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if review:
        print("Hold for review and repeat the comparison. Check " + ", ".join(review))
        return 1
    print("No regression flagged. Verify the actual release image and record physical checks separately.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
