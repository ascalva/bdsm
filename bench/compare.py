"""Compare two Google Benchmark JSON files and flag regressions.

    python bench/compare.py baseline.json current.json --threshold 0.15

Compares real_time per benchmark name. Exits non-zero on a regression above the
threshold only when PM_BENCH_STRICT=1 (a stable, dedicated runner); otherwise it reports.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path


def _load(path: Path) -> dict[str, float]:
    data = json.loads(path.read_text())
    out: dict[str, float] = {}
    for b in data.get("benchmarks", []):
        if b.get("run_type", "iteration") != "iteration":
            continue
        out[b["name"]] = float(b["real_time"])
    return out


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("baseline", type=Path)
    p.add_argument("current", type=Path)
    p.add_argument("--threshold", type=float, default=0.15)
    args = p.parse_args(argv)

    if not args.baseline.exists():
        print(f"no baseline at {args.baseline}; nothing to compare")
        return 0
    base = _load(args.baseline)
    cur = _load(args.current)
    regressions = []
    print(f"{'benchmark':60s} {'baseline':>12s} {'current':>12s} {'change':>8s}")
    for name in sorted(cur):
        if name not in base:
            print(f"{name:60s} {'-':>12s} {cur[name]:12.1f}      new")
            continue
        change = cur[name] / base[name] - 1.0
        flag = "  REGRESSION" if change > args.threshold else ""
        print(f"{name:60s} {base[name]:12.1f} {cur[name]:12.1f} {change:+7.1%}{flag}")
        if change > args.threshold:
            regressions.append(name)
    strict = os.environ.get("PM_BENCH_STRICT") == "1"
    if regressions:
        print(
            f"{len(regressions)} regression(s) above {args.threshold:.0%}"
            + ("" if strict else " (report only: PM_BENCH_STRICT is not set)")
        )
        return 1 if strict else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
