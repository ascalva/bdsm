"""Check pm_bench's derived counters against the time each benchmark measured.

    python bench/check_counters.py path/to/pm_bench

Registered with ctest as bench_counters. Runs three benchmarks and requires, for each
(rate counters use the CPU time):

    core_share_48k        = 48000 * cpu_time / samples per iteration
    modes_per_sample_48k  = modes / (48000 * cpu_time)          (one iteration = one sample)
    items_per_second      = items per iteration / cpu_time

to 1e-6, so a counter that depends on the iteration count, or is inverted, fails. Each
benchmark runs for at least 50 ms of CPU time, which a coarse thread-time clock (about
15.6 ms ticks on Windows) still measures.
"""

from __future__ import annotations

import json
import subprocess
import sys

FILTER = r"^BM_(PianoScaleCluster<float>/230/48|StringKey/1/0|ModalBank<float>/96/2)$"
FAMILIES = {"BM_PianoScaleCluster", "BM_StringKey", "BM_ModalBank"}
FS = 48000.0
UNIT_S = {"ns": 1e-9, "us": 1e-6, "ms": 1e-3, "s": 1.0}
REL_TOL = 1e-6


def _family(name: str) -> str:
    return name.split("<")[0].split("/")[0]


def _expected(run: dict) -> dict[str, float]:
    """Expected counter values for one benchmark run."""
    t = run["cpu_time"] * UNIT_S[run["time_unit"]]  # CPU seconds per iteration
    if not t > 0.0:
        raise ValueError(f"{run['name']}: no measurable CPU time ({run['cpu_time']})")
    family = _family(run["name"])
    if family == "BM_PianoScaleCluster":  # one iteration = one sample of the whole cluster
        return {"core_share_48k": FS * t, "items_per_second": run["modes"] / t}
    if family == "BM_StringKey":  # one iteration = one 48-sample block
        return {"core_share_48k": FS * t / 48.0, "items_per_second": 48.0 / t}
    if family == "BM_ModalBank":  # one iteration = one sample; name .../<modes>/<ports>
        modes = float(run["name"].split("/")[1])
        return {"modes_per_sample_48k": modes / (FS * t), "items_per_second": modes / t}
    raise KeyError(f"no expected counters for {run['name']}")


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__)
        return 2
    out = subprocess.run(
        [
            argv[1],
            f"--benchmark_filter={FILTER}",
            "--benchmark_min_time=0.05s",
            "--benchmark_format=json",
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    failures = 0
    ran: set[str] = set()
    for run in json.loads(out)["benchmarks"]:
        ran.add(_family(run["name"]))
        for counter, expect in _expected(run).items():
            got = run[counter]
            ok = abs(got - expect) <= REL_TOL * abs(expect)
            failures += not ok
            print(
                f"{'ok  ' if ok else 'FAIL'} {run['name']:36s} {run['iterations']:8d} iterations "
                f"{counter:22s} {got:.6g} (expected {expect:.6g})"
            )
    if FAMILIES - ran:
        print(f"FAIL: benchmarks did not run: {sorted(FAMILIES - ran)}")
        failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
