# -- Bench / night_tables: the tables of a measurement night --------------------------------------
# OBJECT:    the Markdown tables of docs/PROGRESS.md's entry on a night, from the files that
#            bench/night.sh left: pm_bench's JSON (the suites, the pairs) and pm_threads' lines.
# INVARIANT: every number is a median over the rounds of both halves of the night (a worst block is
#            the worst of them), with the spread of those rounds; a number whose halves disagree by
#            more than the rounds of one half do is marked, never dropped.
# ENFORCED:  review: report only. bench/night.sh's dry run writes every file this reads.
# SEE:       bench/night.sh (the session), bench/pm_threads/main.cpp (what a line holds),
#            bench/compare.py (the baseline's comparison); ADR-0003 7.5.
"""The tables of a measurement night, in Markdown.

    uv run python bench/night_tables.py DIR/out > DIR/tables.md

The rounds of a night are its samples: a run's own number is already a median (over its jobs) or a
quantile (over its blocks), and two runs of one configuration differ by where the system put their
threads and by what else the machine did. So a table gives the median of the rounds and, where it
says "spread", the width of the middle 80% of them as a share of it. ADR-0003 7.5 lets a threaded
number into the baseline only at a spread below 5%.
"""

from __future__ import annotations

import json
import statistics
import sys
from collections import defaultdict
from collections.abc import Callable, Iterable
from pathlib import Path

from compare import _load as medians_of  # real time [ns] per entry, the median repetition

PERIOD_US = 128 / 48000 * 1e6
KINDS = ("steady", "strike", "contact", "block")
ARM = {
    "own": "the pool's own workgroup",
    "host": "the caller's workgroup",
    "none": "no workgroup",
}


def lines(out: Path, part: str) -> list[dict]:
    """The runs of one of pm_threads' parts in both halves, each with its half (1 or 2)."""
    rows = []
    for half in (1, 2):
        path = out / f"{half}-{part}.jsonl"
        if path.exists():
            rows += [{**json.loads(line), "half": half} for line in path.read_text().splitlines()]
    return [r for r in rows if r["what"] != "machine"]


def spread(values: list[float]) -> float:
    """The width of the middle 80% of the values over their median."""
    if len(values) < 2:
        return 0.0
    v = sorted(values)
    lo, hi = v[int(0.1 * (len(v) - 1))], v[round(0.9 * (len(v) - 1))]
    return (hi - lo) / statistics.median(v)


class Cell:
    """One configuration's rounds: (half, value)."""

    def __init__(self) -> None:
        self.rounds: list[tuple[int, float]] = []

    def add(self, half: int, value: float) -> None:
        self.rounds.append((half, value))

    @property
    def values(self) -> list[float]:
        return [v for _, v in self.rounds]

    def text(self, digits: int = 2) -> str:
        """The median; "!" where the halves' medians differ by more than either half's spread."""
        halves = [[v for h, v in self.rounds if h == half] for half in (1, 2)]
        mark = ""
        if all(halves):
            a, b = (statistics.median(h) for h in halves)
            mid = statistics.median(self.values)
            if abs(a - b) / mid > max(0.02, *(spread(h) for h in halves)):
                mark = "!"
        return f"{statistics.median(self.values):.{digits}f}{mark}"


def table(
    title: str,
    head: str,
    columns: Iterable[object],
    names: Iterable[str],
    cell: Callable[[str, object], str | None],
) -> None:
    """A Markdown table of cell(row, column), "" where there is none."""
    columns = list(columns)
    print(f"\n{title}\n\n| {head} | {' | '.join(str(c) for c in columns)} |")
    print(f"| --- |{' --- |' * len(columns)}")
    for name in names:
        print(f"| {name} | {' | '.join(cell(name, c) or '' for c in columns)} |")


def heading(p: object) -> str:
    return "serial" if p == 0 else f"P = {p}"


def scaling(out: Path, part: str) -> None:
    """A sample's time by load, what the job held and P; every thread's CPU; the spreads."""
    rows = lines(out, part)
    if not rows:
        return
    us: dict[tuple, Cell] = defaultdict(Cell)
    cpu: dict[tuple, Cell] = defaultdict(Cell)
    together: dict[tuple, list[float]] = defaultdict(list)
    names: list[str] = []
    for r in rows:
        for kind in KINDS:
            q = r.get(kind) if kind != "block" else [r["block_us"][0] / 128]
            if q is None:
                continue
            name = f"{r['load']}, {kind}"
            if name not in names:
                names.append(name)
            us[r["arm"] if r["p"] > 1 else "", name, r["p"]].add(r["half"], q[0])
        cpu[r["arm"] if r["p"] > 1 else "", r["load"], r["p"]].add(
            r["half"], r["cpu_s"] / (r["blocks"] * 128) * 48000
        )
        if r["p"] > 1:
            together[r["arm"], r["p"]].append(r["together"])
    names.sort()
    participants = sorted({r["p"] for r in rows})
    arms = [a for a in ARM if any(r["arm"] == a and r["p"] > 1 for r in rows)]
    load = [r["load_1m"] for r in rows]
    print(f"\n### {part}: {len(rows)} runs, 1-minute load {min(load):.1f} to {max(load):.1f}")
    for arm in arms:
        # A configuration without workers stands in every arm's table.
        times = {(n, heading(p)): c for (a, n, p), c in us.items() if a in ("", arm)}
        cores = {(n, heading(p)): c for (a, n, p), c in cpu.items() if a in ("", arm)}
        columns = [heading(p) for p in participants]
        table(
            f"The workers in {ARM[arm]}: microseconds a sample.",
            "load",
            columns,
            names,
            lambda name, c, cells=times: cells[name, c].text() if (name, c) in cells else None,
        )
        spreads = [spread(c.values) for c in times.values()]
        print(
            f"\nSpread of the rounds: median {statistics.median(spreads):.1%}, worst "
            f"{max(spreads):.1%}; {sum(s < 0.05 for s in spreads)} of {len(spreads)} below 5%."
        )
        table(
            f"The workers in {ARM[arm]}: every thread's CPU, in cores.",
            "load",
            columns,
            sorted({r["load"] for r in rows}),
            lambda name, c, cells=cores: cells[name, c].text() if (name, c) in cells else None,
        )
        shares = [
            f"P = {p}: {statistics.mean(together[arm, p]):.0%}" for p in participants if p > 1
        ]
        print(f"\nBlocks with every thread in one group of cores: {', '.join(shares)}.")


def worst(out: Path) -> None:
    """The blocks' share of their period."""
    rows = lines(out, "worst")
    if not rows:
        return
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["load"], r["p"], r["arm"]].append(r)
    blocks = sum(r["blocks"] for r in rows) // len(runs)
    print(f"\n### worst: {len(rows)} runs; {blocks} blocks of 128 samples a line, share of 2.67 ms")
    print("\n| load | P | workgroup | p50 | p99 | p99.9 | longest | cores |")
    print("| --- |" + " --- |" * 7)
    for (load, p, arm), rs in sorted(runs.items()):
        q = [[r["block_us"][i] / PERIOD_US for r in rs] for i in range(4)]
        p50, p99 = (statistics.median(x) for x in q[:2])
        cores = statistics.median(r["cpu_s"] / (r["blocks"] * 128) * 48000 for r in rs)
        print(
            f"| {load} | {p} | {arm} | {p50:.0%} | {p99:.0%} | {max(q[2]):.0%} | {max(q[3]):.0%}"
            f" | {cores:.2f} |"
        )


def joins(out: Path) -> None:
    """A sample of next to no work, begin_block and the last worker's arrival."""
    rows = lines(out, "joins")
    if not rows:
        return
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["p"], r["arm"]].append(r)
    print("\n### joins: microseconds, medians over the rounds of each run's quantile")
    print("\n| P | workgroup | sample p50 | p99.9 | begin p50 | p99 | last worker p50 | p99 |")
    print("| --- |" + " --- |" * 7)
    columns = [("sample_us", 0, 3), ("sample_us", 2, 3), ("begin_us", 0, 2), ("begin_us", 1, 2)]
    columns += [("last_join_us", 0, 1), ("last_join_us", 1, 1)]
    for (p, arm), rs in sorted(runs.items()):
        cells = [f"{statistics.median(r[f][i] for r in rs):.{d}f}" for f, i, d in columns]
        print(f"| {p} | {arm if p > 1 else ''} | {' | '.join(cells)} |")


def phase_cell(runs: list[dict] | None, alone: float, name: str) -> str | None:
    """One cell of phases' tables: `name`, a phase or one of the sums, over the rounds' runs; alone,
    the work of all at one participant."""
    if not runs:
        return None
    if name == "e(P)":
        return f"{alone / statistics.median(work(r) for r in runs):.2f}"
    if name in ("rest", "idle", "sample"):
        return f"{statistics.median(r[name] for r in runs):.2f}"
    times = [r["phases"].get(name, [0.0, 0.0, 0.0]) for r in runs]
    done, waited = (statistics.median(t[i] for t in times) for i in (0, 2))
    return f"{done:.2f}, waits {waited:.2f}"


def work(run: dict) -> float:
    """The units' times of every participant, all phases together."""
    return sum(times[0] for times in run["phases"].values())


def phases(out: Path) -> None:
    """The work of all participants and the driver's waits by phase, e(P), the driver's rest."""
    rows = lines(out, "phases")
    if not rows:
        return
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["load"], r["arm"] if r["p"] > 1 else "", r["p"]].append(r)
    participants = sorted({r["p"] for r in rows})
    arms = [a for a in ARM if any(r["arm"] == a and r["p"] > 1 for r in rows)]
    print("\n### phases: microseconds a sample, probed")
    for load in sorted({r["load"] for r in rows}):
        for arm in arms:
            at = {heading(p): runs.get((load, arm if p > 1 else "", p)) for p in participants}
            seen = dict.fromkeys(k for rs in at.values() if rs for r in rs for k in r["phases"])
            alone = statistics.median(work(r) for r in at[heading(1)] or rows)
            table(
                f"{load}, the workers in {ARM[arm]}: the work of all, the driver's wait.",
                "phase",
                at,
                [*seen, "e(P)", "rest", "idle", "sample"],
                lambda name, p, at=at, alone=alone: phase_cell(at[p], alone, name),
            )


def suites(out: Path) -> None:
    """The two halves' suites against each other, and the entries the baseline gains."""
    paths = [out / f"{half}-suite.json" for half in (1, 2)]
    if not all(p.exists() for p in paths):
        return
    a, b = (medians_of(p) for p in paths)
    ratios = sorted(b[n] / a[n] - 1 for n in a.keys() & b.keys())
    print(f"\n### suite: {len(a)} and {len(b)} entries; the second half against the first")
    print(
        f"\nmedian {statistics.median(ratios):+.1%}, from {ratios[0]:+.1%} to {ratios[-1]:+.1%}; "
        f"{sum(abs(r) > 0.05 for r in ratios)} entries differ by more than 5%"
    )
    print("\n| entry | first half, us | second half |\n| --- | --- | --- |")
    for name in sorted(n for n in a if n.startswith("BM_Proxy")):
        print(f"| {name} | {a[name] / 1e3:.2f} | {b.get(name, float('nan')) / 1e3:.2f} |")


def pairs(out: Path) -> None:
    """Each pair's entries: the commit over its parent, per round, both halves."""
    by_commit: dict[str, dict[tuple, dict[str, float]]] = defaultdict(dict)
    for path in sorted(out.glob("*-pair-*.json")):
        half, _, commit, r = path.stem.split("-")
        by_commit[commit][half, r] = medians_of(path)
    for commit, parent in (("9256e23", "8cb1ff7"), ("06640ca", "178a588")):
        ours, theirs = by_commit.get(commit, {}), by_commit.get(parent, {})
        ratios: dict[str, list[float]] = defaultdict(list)
        times: dict[str, list[tuple[float, float]]] = defaultdict(list)
        for key in ours.keys() & theirs.keys():
            for name in ours[key].keys() & theirs[key].keys():
                ratios[name].append(ours[key][name] / theirs[key][name] - 1)
                times[name].append((theirs[key][name], ours[key][name]))
        if not ratios:
            continue
        rounds = len(next(iter(ratios.values())))
        print(f"\n### {commit} against its parent {parent}: {rounds} rounds")
        print("\n| entry | parent, us | commit | median change | the rounds' range |")
        print("| --- |" + " --- |" * 4)
        for name, r in sorted(ratios.items()):
            before, after = (statistics.median(t[i] for t in times[name]) / 1e3 for i in (0, 1))
            print(
                f"| {name} | {before:.2f} | {after:.2f} | {statistics.median(r):+.1%} | "
                f"{min(r):+.1%} to {max(r):+.1%} |"
            )


def main() -> None:
    out = Path(sys.argv[1])
    suites(out)
    pairs(out)
    scaling(out, "scaling")
    scaling(out, "float")
    worst(out)
    joins(out)
    phases(out)


if __name__ == "__main__":
    main()
