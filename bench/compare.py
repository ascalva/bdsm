"""Compare two Google Benchmark JSON files and flag regressions.

    python bench/compare.py baseline.json current.json --threshold 0.15

Compares real_time per benchmark, in nanoseconds whatever each file's time_unit. A
benchmark's time is the median of its iteration rows (one row per repetition). A benchmark
with no iteration rows (--benchmark_report_aggregates_only) uses its median aggregate
instead. Rows that errored or were skipped are not compared.

bdsm_bench's names give the audio path's type as bdsm::sample_t, not as float or double, so two
files whose contexts name different sample types (bdsm_sample_type: a float-configuration run,
BDSM_FLOAT, against the default double build) are not compared: that is an empty comparison.

Without BDSM_BENCH_STRICT=1 it only reports. With BDSM_BENCH_STRICT=1 (a stable, dedicated
runner) it exits non-zero on a regression above the threshold, and also when nothing could
be compared: no baseline file, no benchmark name in both files, or two sample types.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import statistics
import sys
from pathlib import Path

NS_PER_UNIT = {"ns": 1.0, "us": 1e3, "ms": 1e6, "s": 1e9}


def _real_time_ns(row: dict) -> float:
    return float(row["real_time"]) * NS_PER_UNIT[row.get("time_unit", "ns")]


def _sample_type(path: Path) -> str | None:
    """The audio path's sample type bdsm_bench records in the file's context, if any."""
    return json.loads(path.read_text()).get("context", {}).get("bdsm_sample_type")


def _load(path: Path) -> dict[str, float]:
    """Real time [ns] per benchmark (its run_name)."""
    iterations: dict[str, list[float]] = {}
    medians: dict[str, list[float]] = {}
    for b in json.loads(path.read_text()).get("benchmarks", []):
        if b.get("error_occurred") or b.get("skipped"):
            continue
        name = b.get("run_name", b["name"])
        if b.get("run_type", "iteration") == "iteration":
            iterations.setdefault(name, []).append(_real_time_ns(b))
        elif b.get("aggregate_name") == "median":
            medians.setdefault(name, []).append(_real_time_ns(b))
    # Per benchmark, not per file: with --benchmark_report_aggregates_only, Google Benchmark
    # still writes the iteration rows of a benchmark with fewer than two successful
    # repetitions, so one file can hold both kinds.
    times = {**medians, **iterations}
    out = {name: statistics.median(t) for name, t in times.items()}
    return {name: t for name, t in out.items() if math.isfinite(t) and t > 0.0}


def _warn(message: str) -> None:
    print(f"::warning::{message}")  # a GitHub Actions annotation; plain text elsewhere


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("baseline", type=Path)
    p.add_argument("current", type=Path)
    p.add_argument("--threshold", type=float, default=0.15)
    args = p.parse_args(argv)
    strict = os.environ.get("BDSM_BENCH_STRICT") == "1"
    nothing_compared = 1 if strict else 0

    if not args.baseline.exists():
        _warn(f"no baseline at {args.baseline}: nothing compared")
        return nothing_compared
    types = (_sample_type(args.baseline), _sample_type(args.current))
    if None not in types and types[0] != types[1]:
        _warn(
            f"{args.baseline} is a {types[0]} build and {args.current} a {types[1]} one: "
            "nothing compared"
        )
        return nothing_compared
    base = _load(args.baseline)
    cur = _load(args.current)
    regressions = []
    print(f"{'benchmark':60s} {'baseline ns':>12s} {'current ns':>12s} {'change':>8s}")
    for name in sorted(base.keys() | cur.keys()):
        if name not in base:
            print(f"{name:60s} {'-':>12s} {cur[name]:12.1f}      new")
            continue
        if name not in cur:
            print(f"{name:60s} {base[name]:12.1f} {'-':>12s}  missing")
            continue
        change = cur[name] / base[name] - 1.0
        flag = "  REGRESSION" if change > args.threshold else ""
        print(f"{name:60s} {base[name]:12.1f} {cur[name]:12.1f} {change:+7.1%}{flag}")
        if change > args.threshold:
            regressions.append(name)
    compared = len(base.keys() & cur.keys())
    if compared == 0:
        _warn(
            f"no benchmark is in both {args.baseline} ({len(base)}) and "
            f"{args.current} ({len(cur)}): nothing compared"
        )
        return nothing_compared
    print(f"{compared} benchmark(s) compared")
    if regressions:
        print(
            f"{len(regressions)} regression(s) above {args.threshold:.0%}"
            + ("" if strict else " (report only: BDSM_BENCH_STRICT is not set)")
        )
        return 1 if strict else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
