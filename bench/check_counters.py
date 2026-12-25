"""Check bdsm_bench's derived counters against the time each benchmark measured.

    python bench/check_counters.py path/to/bdsm_bench

Registered with ctest as bench_counters. Runs one benchmark of each family with derived
counters and requires, for each (rate counters use the CPU time):

    core_share_48k        = 48000 * cpu_time / samples per iteration
    core_share_96k        = 96000 * cpu_time / samples per iteration
    modes_per_sample_48k  = modes / (48000 * cpu_time)          (one iteration = one sample)
    items_per_second      = items per iteration / cpu_time

to 1e-6, so a counter that depends on the iteration count, or is inverted, fails. Each
benchmark runs for at least 50 ms of CPU time, which a coarse thread-time clock (about
15.6 ms ticks on Windows) still measures. BM_JunctionCluster's modes counter must also be
the mode count its name gives: <rigid rows>/<board modes>/<modes per bridge bank>, with
four bridge banks.

BM_ContactFallback must also still time the fallback: its fallback_share (steps that
failed and took the multi-contact fallback, per step) must lie in [FALLBACK_SHARE_MIN, 1].
A benchmark that errored or was skipped fails the check.
"""

from __future__ import annotations

import json
import subprocess
import sys

FILTER = (
    r"^BM_(PianoScaleCluster<bdsm::sample_t>/230/48|StringKey/1/0|ModalBank<bdsm::sample_t>/96/2"
    r"|JunctionCluster<bdsm::sample_t>/16/300/48|ContactFallback<bdsm::sample_t>)$"
)
FAMILIES = {
    "BM_PianoScaleCluster",
    "BM_StringKey",
    "BM_ModalBank",
    "BM_JunctionCluster",
    "BM_ContactFallback",
}
FS = 48000.0
UNIT_S = {"ns": 1e-9, "us": 1e-6, "ms": 1e-3, "s": 1.0}
REL_TOL = 1e-6
# Measured fallback_share of BM_ContactFallback (2026-12-07). Every 2000-step episode fails as
# many steps: in double, the default audio path, 1903 (0.9515) with Apple clang 21 (arm64, dev
# and release), g++-16 (arm64, dev) and on x86_64 without FMA (release, under Rosetta); in float
# (BDSM_FLOAT), 1899 (0.9495) with Apple clang 21 and g++-16 on arm64 and 1491 (0.7455) on x86_64
# without FMA. An episode's first steps fail less often (in double 4 of the first 100; in
# float on x86_64 12 of the first 300), so this check's 50 ms runs (about one episode) read a
# little lower: 0.92-0.95 in double, 0.93 in float on arm64 and 0.67 on x86_64. The floor sits
# below all of these and still says the benchmark times the fallback: the scene with a 10 mg
# body, which the joint Newton solves, gives 0.004.
FALLBACK_SHARE_MIN = 0.5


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
    if family == "BM_JunctionCluster":  # one iteration = one sample; .../<rigid>/<board>/<piece>
        _, board, piece = (float(x) for x in run["name"].split("/")[1:])
        modes = board + 4.0 * piece
        return {"core_share_48k": FS * t, "items_per_second": modes / t, "modes": modes}
    if family == "BM_StringKey":  # one iteration = one 48-sample block
        return {"core_share_48k": FS * t / 48.0, "items_per_second": 48.0 / t}
    if family == "BM_ModalBank":  # one iteration = one sample; name .../<modes>/<ports>
        modes = float(run["name"].split("/")[1])
        return {"modes_per_sample_48k": modes / (FS * t), "items_per_second": modes / t}
    if family == "BM_ContactFallback":  # one iteration = one step at 96 kHz
        return {"core_share_96k": 96000.0 * t}
    raise KeyError(f"no expected counters for {run['name']}")


def _bounds(run: dict) -> dict[str, tuple[float, float]]:
    """Closed ranges a run's counters must lie in."""
    if _family(run["name"]) == "BM_ContactFallback":
        return {"fallback_share": (FALLBACK_SHARE_MIN, 1.0)}  # a share of the steps
    return {}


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
        if run.get("error_occurred") or run.get("skipped"):
            print(f"FAIL {run['name']}: {run.get('error_message') or run.get('skip_message')}")
            failures += 1
            continue
        ran.add(_family(run["name"]))
        for counter, expect in _expected(run).items():
            got = run[counter]
            ok = abs(got - expect) <= REL_TOL * abs(expect)
            failures += not ok
            print(
                f"{'ok  ' if ok else 'FAIL'} {run['name']:36s} {run['iterations']:8d} iterations "
                f"{counter:22s} {got:.6g} (expected {expect:.6g})"
            )
        for counter, (low, high) in _bounds(run).items():
            got = run[counter]
            ok = low <= got <= high
            failures += not ok
            print(
                f"{'ok  ' if ok else 'FAIL'} {run['name']:36s} {run['iterations']:8d} iterations "
                f"{counter:22s} {got:.6g} (in [{low:.6g}, {high:.6g}])"
            )
    if FAMILIES - ran:
        print(f"FAIL: benchmarks did not run: {sorted(FAMILIES - ran)}")
        failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
