# -- Bench / render_threads: what threads= costs and gives a render of one key, report only -------
# OBJECT:    a table per scene: a sample's wall time and the CPU time of all threads, at 1, 2, 4
#            and 8 threads, and what the threads did (blocks joined, context switches, the caller's
#            share of the work).
# INVARIANT: every round renders every configuration once, in an order drawn anew, on a key of its
#            own, and the table gives the rounds' lowest and median; it judges nothing and exits 0.
# ENFORCED:  review: its numbers are report only (PROGRESS.md's P6.6 entry holds the first).
# SEE:       bindings/python/key_pool.hpp (a key's pool), pools/include/bdsm/pools/park_wait.hpp
#            (ParkWait); bench/bdsm_threads (the plug-in's real-time pool, whole scenes); ADR-0003
#            5.3 and 5.7.
"""What `threads=` costs and gives a render of one key, report only.

    uv run python bench/render_threads.py [--rounds 5] [--seconds 5] [--threads 1,2,4,8]

A render through bdsmcore runs on an offline pool, whose threads spin for a while on each wait and
then park (ParkWait): the cost of a wait that parks, and of a wake, is what a real-time pool never
pays. One string key has half a microsecond to two of work per sample, about what the joins of a
sample cost, so its render gets slower with more threads. The table says by how much, and the key on
the two-axis bridge, with the board's modes beside its own (about 2 microseconds), how far a larger
load gets. A whole piano is measured once bdsmrender has one (ADR-0002 step A7).

The scenes: the string-key scenes' three keys (A0, C4, C7, one string each as in `scenes/`), a
three-string C4 at the host rate and with 4 sub-steps, and the same key on the bridge with its board
of 81 modes. Each is struck once and rendered for --seconds.

The columns: `us`, a sample's wall time, and `cpu`, the CPU time of every thread for it, spinning
included; `joins`, the threads beside the caller that came to a block, per block of 1,024 samples;
`switches`, how often a thread of the process gave its core up or was taken off it, per block: the
parks inside the engine's jobs are among them (macOS counts both kinds in one); `caller`, the share
of the units of work that the calling thread did itself.
"""

from __future__ import annotations

import argparse
import os
import random
import resource
import statistics
import time
from collections.abc import Callable
from typing import Any

import bdsmcore

FS = 48000.0


def _string_key(note: int, unison: int, substeps: int = 0) -> Callable[[int], Any]:
    """A maker of string keys by their threads."""

    def make(threads: int) -> Any:
        spec = bdsmcore.default_piano_key(note, FS)
        spec.unison = unison
        spec.substeps = substeps
        return bdsmcore.StringKey(spec, threads=threads)

    return make


def _bridge_key(note: int, substeps: int = 0) -> Callable[[int], Any]:
    """A maker of keys on the two-axis bridge by their threads."""

    def make(threads: int) -> Any:
        spec = bdsmcore.default_bridge_key(note, FS)
        spec.substeps = substeps
        return bdsmcore.BridgeKey(spec, threads=threads)

    return make


SCENES: dict[str, Callable[[int], Any]] = {
    "string key A0": _string_key(21, 1),
    "string key C4": _string_key(60, 1),
    "string key C7": _string_key(96, 1),
    "string key C4, 3 strings": _string_key(60, 3),
    "string key C4, 3 strings, 4 sub-steps": _string_key(60, 3, substeps=4),
    "bridge key C4": _bridge_key(60),
    "bridge key C4, 4 sub-steps": _bridge_key(60, substeps=4),
}


def _measure(make: Callable[[int], Any], threads: int, samples: int) -> dict[str, float]:
    """One render of `samples` samples on a new key: the table's columns."""
    key = make(threads)
    key.strike_velocity(100)
    key.render(4096)  # its data in the caches, its threads on their cores
    before, stats = resource.getrusage(resource.RUSAGE_SELF), key.pool_stats
    start = time.perf_counter()
    key.render(samples)
    wall = time.perf_counter() - start
    after, done = resource.getrusage(resource.RUSAGE_SELF), key.pool_stats
    cpu = after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime
    switches = after.ru_nvcsw + after.ru_nivcsw - before.ru_nvcsw - before.ru_nivcsw
    blocks = max(samples / 1024, 1.0)
    units = [b - a for a, b in zip(stats["units"], done["units"], strict=True)]
    return {
        "us": 1e6 * wall / samples,
        "cpu": 1e6 * cpu / samples,
        "joins": (done["joins"] - stats["joins"]) / blocks,
        "switches": switches / blocks,
        "caller": units[0] / sum(units) if sum(units) else 1.0,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--seconds", type=float, default=5.0, help="audio per render")
    parser.add_argument("--threads", default="1,2,4,8", help="the counts, comma-separated")
    args = parser.parse_args()
    counts = [int(n) for n in args.threads.split(",")]
    runs = [(name, n) for name in SCENES for n in counts]
    results: dict[tuple[str, int], list[dict[str, float]]] = {run: [] for run in runs}
    order = random.Random(1)
    load = [os.getloadavg()[0]]
    for _ in range(args.rounds):
        order.shuffle(runs)
        for name, n in runs:
            results[name, n].append(_measure(SCENES[name], n, int(args.seconds * FS)))
        load.append(os.getloadavg()[0])
    print(
        f"{args.rounds} rounds of {args.seconds:g} s of audio, {bdsmcore.sample_type()}; "
        f"1-minute load {min(load):.1f} to {max(load):.1f}; the lowest round / the median round\n"
    )
    print(
        f"{'':38} {'threads':>7} {'us':>13} {'cpu':>13} {'joins':>6} {'switches':>9} {'caller':>7}"
    )
    for name in SCENES:
        for n in counts:
            rows = results[name, n]

            def column(field: str, rows: list = rows) -> tuple[float, float]:
                values = [r[field] for r in rows]
                return min(values), statistics.median(values)

            us, cpu = column("us"), column("cpu")
            print(
                f"{name:38} {n:7} {us[0]:6.2f}/{us[1]:6.2f} {cpu[0]:6.2f}/{cpu[1]:6.2f} "
                f"{column('joins')[1]:6.2f} {column('switches')[1]:9.2f} {column('caller')[1]:7.0%}"
            )


if __name__ == "__main__":
    main()
