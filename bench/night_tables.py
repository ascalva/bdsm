# -- Bench / night_tables: the tables of a measurement night --------------------------------------
# OBJECT:    the Markdown tables of docs/PROGRESS.md's entry on a night, from the files that
#            bench/night.sh left: pm_bench's JSON (the suites, the pairs) and pm_threads' lines.
# INVARIANT: every number stands with its median, the range of its rounds, the load they ran under
#            and, for a threaded one, where its threads ran and at what clock; what is missing,
#            refused or cut short is named at the top and stands as a dash, never as a zero; a
#            number whose halves disagree or whose range is wide is marked, never dropped.
# ENFORCED:  test: tests/python/test_night_tables.py, on lines made for it; review: report only.
# SEE:       bench/night.sh (the session), bench/pm_threads/main.cpp (what a line holds),
#            bench/compare.py (the baseline's comparison); ADR-0003 7.5.
"""The tables of a measurement night, in Markdown.

    uv run python bench/night_tables.py DIR/out > DIR/tables.md

The rounds of a night are its samples: a run's own number is already a median (over its jobs) or a
quantile (over its blocks), and two runs of one configuration differ by where the system put their
threads and by what else the machine did. So a cell gives the median of the rounds and, in brackets,
the lowest and the highest of them (ADR-0003 7.5), and two marks:

    *   the rounds' range is 5% of the median or more: 7.5 keeps such a threaded number out of the
        strict comparison with the baseline
    !   the two halves of the night disagree: their medians lie further apart than either half's own
        rounds do
"""

from __future__ import annotations

import contextlib
import io
import json
import statistics
import sys
from collections import defaultdict
from collections.abc import Callable, Iterable
from pathlib import Path

from compare import _load as medians_of  # real time [ns] per entry, the median repetition

PERIOD_US = 128 / 48000 * 1e6
GATE = 0.05
KINDS = ("steady", "strike", "contact", "block", "attack")  # what a job held; whole blocks
PARTS = ("piano", "piano-worst", "piano-t19", "piano-phases")
PARTS += ("scaling", "float", "worst", "joins", "phases", "costs")
PAIRS = (("9256e23", "8cb1ff7"), ("06640ca", "178a588"), ("9f85faa", "c70fbf5"))
WITH, WITHOUT = PAIRS[-1]  # the night's tree and the same without P2, in pm_threads too
TITLES = {
    WITH: f"{WITH}, the night's tree, where hammers at rest leave the step (P2),",
    WITHOUT: f"the same without P2 ({WITHOUT})",
}
# Which piano the numbers of a night are of: the tree's own data, as it was then.
DATA = (
    "The piano's data are those of 7 to 22 December: the plate before it was made seven times as "
    "stiff in bending, the strings' loss as b1 and b2, unisons at +1, 0 and -1 cent, the strike "
    "point at 1/8 on every key. New data came on 2026-12-23 (m3/piano-data), not into this night."
)
ARM = {
    "own": "the pool's own workgroup",
    "host": "the caller's workgroup",
    "none": "no workgroup",
}

# --------------------------------------------------------------------------- what the night left


def lines(out: Path, part: str, faults: list[str]) -> list[dict]:
    """The runs of one of pm_threads' parts in both halves, each with its half (1 or 2). What cannot
    be read, and a half that is not there, goes to faults."""
    rows = []
    for half in (1, 2):
        path = out / f"{half}-{part}.jsonl"
        if not path.exists():
            faults.append(f"{path.name}: not there")
            continue
        for number, line in enumerate(path.read_text().splitlines(), start=1):
            try:
                rows.append({**json.loads(line), "half": half})
            except json.JSONDecodeError:
                faults.append(f"{path.name}: line {number} cannot be read, and is left out")
    return [r for r in rows if r["what"] != "machine"]


def odd_runs(part: str, rows: list[dict]) -> list[str]:
    """What the runs of a part say was not as planned."""
    out = []
    ordinary = sum(not r["realtime"] for r in rows if "realtime" in r)
    if ordinary:
        out.append(f"{part}: {ordinary} runs on ordinary threads, not real-time ones")
    absent = [r for r in rows if r.get("missing", 0) > 0]
    if absent:
        blocks = sum(r["missing"] for r in absent)
        out.append(f"{part}: a worker missed {blocks} blocks, in {len(absent)} runs")
    rounds: dict[tuple, int] = defaultdict(int)
    for r in rows:
        if "round" in r:
            rounds[r["load"], r["p"], r["arm"], r["half"]] += 1
    if rounds and min(rounds.values()) < max(rounds.values()):
        most = max(rounds.values())
        short = [
            f"{load} at P = {p} ({arm}), half {half}: {n} of {most}"
            for (load, p, arm, half), n in sorted(rounds.items())
            if n < most
        ]
        out.append(f"{part}: rounds missing: {'; '.join(short)}")
    return out


# --------------------------------------------------------------------------- cells and tables


class Cell:
    """One configuration's rounds."""

    def __init__(self) -> None:
        self.rounds: list[tuple[int, float]] = []  # (half, value)

    def add(self, half: int, value: float) -> None:
        self.rounds.append((half, value))

    @property
    def values(self) -> list[float]:
        return [v for _, v in self.rounds]

    @property
    def median(self) -> float:
        return statistics.median(self.values)

    @property
    def spread(self) -> float | None:
        """The rounds' range over their median; None of a single round, which has none."""
        v = self.values
        return (max(v) - min(v)) / statistics.median(v) if len(v) > 1 and min(v) > 0 else None

    @property
    def wide(self) -> bool:
        """The gate keeps it out."""
        return self.spread is not None and self.spread >= GATE

    @property
    def halves_disagree(self) -> bool:
        halves = [[v for h, v in self.rounds if h == half] for half in (1, 2)]
        if not all(halves):
            return False
        a, b = (statistics.median(h) for h in halves)
        return abs(a - b) > max(0.02 * self.median, *(max(h) - min(h) for h in halves))

    def text(self, digits: int = 2, marks: bool = True) -> str:
        """The median, its rounds' range, the marks (the module's docstring)."""
        v = self.values
        text = f"{self.median:.{digits}f}"
        if len(v) > 1:
            text += f" ({min(v):.{digits}f}-{max(v):.{digits}f})"
        if marks and self.wide:
            text += " \\*"
        return text + (" !" if marks and self.halves_disagree else "")


def heading(p: object) -> str:
    return "serial" if p == 0 else f"P = {p}"


def loads_of(rows: Iterable[dict]) -> str:
    """The 1-minute loads the runs began at, lowest to highest."""
    v = [r["load_1m"] for r in rows]
    return f"{min(v):.1f}-{max(v):.1f}" if v else "-"


def text_of(cell: Cell | None, digits: int, marks: bool = False) -> str | None:
    return cell.text(digits, marks) if cell is not None else None


def table(
    title: str,
    head: str,
    columns: dict[int, str],
    names: Iterable[str],
    cell: Callable[[str, int], str | None],
    load: Callable[[str], str] | None = None,
) -> None:
    """A Markdown table of cell(row, column), a dash where there is none; the columns by key, with
    their headings; load(row), the 1-minute load of a row's runs, in a last column where given."""
    heads = [head, *columns.values(), *(["1-minute load"] if load else [])]
    print(f"\n{title}\n\n| {' | '.join(heads)} |\n|{' --- |' * len(heads)}")
    for name in names:
        cells = [cell(name, c) or "-" for c in columns] + ([load(name)] if load else [])
        print(f"| {' | '.join([name, *cells])} |")


# --------------------------------------------------------------------------- pm_threads' parts


def cells(
    of: dict[tuple, Cell], arm: str, digits: int, marks: bool = False
) -> Callable[[str, int], str | None]:
    """The cells of one of scaling's tables by row and participants: `arm`'s, where there is a
    worker to be in it."""
    return lambda row, p: text_of(of.get((arm if p > 1 else "", row, p)), digits, marks)


def per_sample(run: dict, blocks: str) -> list[float] | None:
    """The median of a run's blocks ("block") or of those of its attacks, the one with a strike and
    the two behind it ("attack"; None for a run without one), over their 128 samples."""
    q = run.get(f"{blocks}_us")
    return [q[0] / 128] if q is not None else None


def scaling(rows: list[dict], part: str) -> None:
    """A sample's time by load, what the job held and P; every thread's CPU; the clock; where the
    threads ran; what the gate would refuse."""
    us: dict[tuple, Cell] = defaultdict(Cell)  # by arm, row and P; no arm where there is no worker
    cpu, mhz, together, slow = (defaultdict(Cell) for _ in range(4))
    for r in rows:
        arm = r["arm"] if r["p"] > 1 else ""
        for kind in KINDS:
            q = r.get(kind) if kind not in ("block", "attack") else per_sample(r, kind)
            if q is not None:
                us[arm, f"{r['load']}, {kind}", r["p"]].add(r["half"], q[0])
        at = arm, r["load"], r["p"]
        cpu[at].add(r["half"], r["cpu_s"] / (r["blocks"] * 128) * 48000)
        mhz[at].add(r["half"], r["mhz"])
        together[at].add(r["half"], 100 * r["together"])
        slow[at].add(r["half"], 100 * r["efficiency"])
    columns = {p: heading(p) for p in sorted({r["p"] for r in rows})}
    workers = {p: text for p, text in columns.items() if p > 1}
    loads = sorted({r["load"] for r in rows})
    print(f"\n### {part}: {len(rows)} runs, 1-minute load {loads_of(rows)}")

    def load(name: str) -> str:
        return loads_of(r for r in rows if r["load"] == name.split(",")[0])

    for arm in (a for a in ARM if any(r["arm"] == a and r["p"] > 1 for r in rows)):
        where = f"The workers in {ARM[arm]}"
        names = sorted({n for _, n, _ in us})
        title = f"{where}: microseconds a sample."
        table(title, "load, what the job held", columns, names, cells(us, arm, 2, True), load)
        title = f"{where}: every thread's CPU at 48 kHz, in cores."
        table(title, "load", columns, loads, cells(cpu, arm, 2))
        table(
            f"{where}: the clock of the caller's core, MHz.",
            "load",
            columns,
            loads,
            cells(mhz, arm, 0),
        )
        title = f"{where}: blocks with every thread in one group of performance cores, %."
        table(title, "load", workers, loads, cells(together, arm, 0))
        title = f"{where}: the threads' blocks on efficiency cores, %."
        table(title, "load", workers, loads, cells(slow, arm, 1))
        gate({(n, p): c for (a, n, p), c in us.items() if a == (arm if p > 1 else "")})


def gate(cells: dict[tuple[str, int], Cell]) -> None:
    """How many of the numbers 7.5 would let into the strict comparison, and which it would not."""
    single = sum(c.spread is None for c in cells.values())
    wide = [(c.spread, f"{n} at {heading(p)}") for (n, p), c in cells.items() if c.wide]
    print(
        f"\nThe gate (7.5: a range under {GATE:.0%}): {len(cells) - len(wide) - single} of "
        f"{len(cells)} pass{f', {single} have one round' if single else ''}."
    )
    if wide:
        named = [f"{name} {s:.0%}" for s, name in sorted(wide, reverse=True)]
        print(f"\nThey do not: {'; '.join(named)}.")


def worst(rows: list[dict], part: str) -> None:
    """The blocks' share of their period, and below a load's blocks those of its attacks."""
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["load"], r["p"], r["arm"]].append(r)
    print(
        f"\n### {part}: {len(rows)} runs; a block of 128 samples as a share of its 2.67 ms, %\n\n"
        "p50 and p99: each run's own, the median of the rounds and their range. p99.9: the worst "
        "run's. longest and over: of every block of every run. An attack: the block with a strike "
        "and the two behind it.\n"
    )
    head = ["load", "P", "workgroup", "blocks", "p50", "p99", "p99.9", "longest", "over the period"]
    head += ["cores", "MHz", "in one group, %", "on efficiency cores, %", "1-minute load"]
    print(f"| {' | '.join(head)} |\n|{' --- |' * len(head)}")

    def shares(rs: list[dict], blocks: str) -> list[str]:
        """The four columns behind "blocks", of a run's `blocks`."""
        quantiles = [Cell() for _ in range(4)]
        for r in rs:
            for cell, q in zip(quantiles, r[blocks][:4], strict=True):
                cell.add(r["half"], 100 * q / PERIOD_US)
        return [q.text(1) for q in quantiles[:2]] + [f"{max(q.values):.0f}" for q in quantiles[2:]]

    for (load, p, arm), rs in sorted(runs.items()):
        cores, mhz, together, slow = Cell(), Cell(), Cell(), Cell()
        for r in rs:
            cores.add(r["half"], r["cpu_s"] / (r["blocks"] * 128) * 48000)
            mhz.add(r["half"], r["mhz"])
            together.add(r["half"], 100 * r["together"])
            slow.add(r["half"], 100 * r["efficiency"])
        where = [str(p), arm if p > 1 else "-"]
        row = [load, *where, str(sum(r["blocks"] for r in rs)), *shares(rs, "block_us")]
        row += [str(sum(r["over"] for r in rs)), cores.text(marks=False), mhz.text(0, marks=False)]
        row += [together.text(0, marks=False), slow.text(1, marks=False)] if p > 1 else ["-", "-"]
        print(f"| {' | '.join([*row, loads_of(rs)])} |")
        struck = [r for r in rs if "attack_us" in r]
        attacks = sum(r["attack_us"][5] for r in struck)
        if 0 < attacks < sum(r["blocks"] for r in struck):  # not where every block is one
            row = [f"{load}, attacks", *where, str(attacks), *shares(struck, "attack_us")]
            print(f"| {' | '.join([*row, *['-'] * 6])} |")


def joins(rows: list[dict], part: str) -> None:
    """A sample of next to no work, begin_block and the last worker's arrival."""
    print(
        f"\n### {part}: {len(rows)} runs, microseconds\n\n"
        "Each run's own quantile, the median of the rounds and their range: a sample with next to "
        "no work (three joins), begin_block, the last worker's arrival after the block's start.\n"
    )
    fields = [("sample_us", 0, 3), ("sample_us", 2, 3), ("begin_us", 0, 2), ("begin_us", 1, 2)]
    fields += [("last_join_us", 0, 1), ("last_join_us", 1, 1)]
    head = ["P", "workgroup", "rounds", "sample p50", "p99.9", "begin p50", "p99"]
    head += ["last worker p50", "p99", "MHz", "in one group, %", "1-minute load"]
    print(f"| {' | '.join(head)} |\n|{' --- |' * len(head)}")
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["p"], r["arm"]].append(r)
    for (p, arm), rs in sorted(runs.items()):
        row = [str(p), arm if p > 1 else "-", str(len(rs))]
        for field, i, digits in fields:
            cell = Cell()
            for r in rs:
                if field in r:
                    cell.add(r["half"], r[field][i])
            row.append(cell.text(digits) if cell.rounds else "-")
        mhz, together = Cell(), Cell()
        for r in rs:
            mhz.add(r["half"], r["mhz"])
            together.add(r["half"], 100 * r["together"])
        row += [mhz.text(0, marks=False), together.text(0, marks=False) if p > 1 else "-"]
        print(f"| {' | '.join([*row, loads_of(rs)])} |")


def work(run: dict) -> float:
    """The units' times of every participant, all phases together."""
    return sum(times[0] for times in run["phases"].values())


def phase_cell(runs: list[dict] | None, alone: float | None, name: str) -> str | None:
    """One cell of phases' tables: `name`, a phase or one of the sums, the medians of the rounds;
    alone, the work of all at one participant."""
    if not runs:
        return None
    if name == "e(P)":
        return f"{alone / statistics.median(work(r) for r in runs):.2f}" if alone else None
    if name == "MHz":
        return f"{statistics.median(r['mhz'] for r in runs):.0f}"
    if name in ("rest", "idle", "sample"):
        cell = Cell()
        for r in runs:
            cell.add(r["half"], r[name])
        return cell.text()
    times = [r["phases"].get(name, [0.0, 0.0, 0.0]) for r in runs]
    done, waited = (statistics.median(t[i] for t in times) for i in (0, 2))
    return f"{done:.2f}, waits {waited:.2f}"


def phases(rows: list[dict], part: str) -> None:
    """The work of all participants and the driver's waits by phase, e(P), the driver's rest."""
    runs: dict[tuple, list[dict]] = defaultdict(list)
    for r in rows:
        runs[r["load"], r["arm"] if r["p"] > 1 else "", r["p"]].append(r)
    columns = {p: heading(p) for p in sorted({r["p"] for r in rows})}
    arms = [a for a in ARM if any(r["arm"] == a and r["p"] > 1 for r in rows)]
    print(
        f"\n### {part}: {len(rows)} runs, microseconds a sample, probed; 1-minute load "
        f"{loads_of(rows)}\n\n"
        "A phase: the work of all participants, and the driver's wait for the others. e(P): the "
        "work at one participant over the work at P. rest: what the driver does alone. idle: the "
        "others without a unit, summed."
    )
    for load in sorted({r["load"] for r in rows}):
        serial = runs.get((load, "", 1))
        alone = statistics.median(work(r) for r in serial) if serial else None
        for arm in arms:
            at = {p: runs.get((load, arm if p > 1 else "", p)) for p in columns}
            seen = dict.fromkeys(k for rs in at.values() if rs for r in rs for k in r["phases"])
            table(
                f"{load}, the workers in {ARM[arm]}.",
                "phase",
                columns,
                [*seen, "e(P)", "rest", "idle", "sample", "MHz"],
                lambda name, p, at=at, alone=alone: phase_cell(at[p], alone, name),
            )


def costs(rows: list[dict], part: str) -> None:
    """The plan's cost estimates against the units' measured times, by scene."""
    print(
        f"\n### {part}: the plan's estimates against the units' times, one participant\n\n"
        "The longest participant's time a sample, every phase added up, if the units were shared "
        "out by the plan's estimates and by their measured times, microseconds.\n"
    )
    of: dict[str, list[dict]] = defaultdict(list)
    for r in rows:
        of[r["load"]].append(r)
    caps = sorted({int(p) for r in rows for p in r["shared"]})
    head = ["load", "a sample", "one unit off by up to"]
    head += [f"P = {p}: estimates / times" for p in caps]
    print(f"| {' | '.join(head)} |\n|{' --- |' * len(head)}")
    for load, rs in of.items():
        halves = len({r["half"] for r in rs})
        row = [load, f"{sum(r['us_per_sample'] for r in rs) / halves:.2f}"]
        worst_of = max(rs, key=lambda r: r["worst"])
        row.append(f"{worst_of['worst']:.0%} ({worst_of['phase']})")
        for p in caps:
            est, meas = (sum(r["shared"][str(p)][i] for r in rs) / halves for i in (0, 1))
            row.append(f"{est:.2f} / {meas:.2f} ({est / meas - 1:+.1%})")
        print(f"| {' | '.join(row)} |")


# --------------------------------------------------------------------------- pm_bench's parts


def errors_in(path: Path) -> list[str]:
    """The entries of a pm_bench file that errored or were skipped."""
    rows = json.loads(path.read_text()).get("benchmarks", [])
    return sorted({b["name"] for b in rows if b.get("error_occurred") or b.get("skipped")})


def bench_file(path: Path, faults: list[str]) -> dict[str, float]:
    """A pm_bench file's medians [ns]; none, and a fault, where it is not there or was cut short."""
    if not path.exists():
        faults.append(f"{path.name}: not there")
        return {}
    try:
        bad = errors_in(path)
        if bad:
            faults.append(f"{path.name}: errored: {', '.join(bad)}")
        return medians_of(path)
    except json.JSONDecodeError:
        faults.append(f"{path.name}: cannot be read (cut short?)")
        return {}


def suites(a: dict[str, float], b: dict[str, float]) -> None:
    """The two halves' suites against each other, and the entries the baseline gains."""
    print(f"\n### suite: {len(a)} entries in the first half, {len(b)} in the second")
    ratios = {n: b[n] / a[n] - 1 for n in sorted(a.keys() & b.keys())}
    if ratios:
        far = [f"{n} {r:+.0%}" for n, r in ratios.items() if abs(r) > GATE]
        low, middle, high = (f(ratios.values()) for f in (min, statistics.median, max))
        print(
            f"\nThe second half against the first: median {middle:+.1%}, from {low:+.1%} to "
            f"{high:+.1%}. More than {GATE:.0%} apart: {'; '.join(far) if far else 'none'}."
        )
    print("\n| entry | first half, us | second half |\n| --- | --- | --- |")
    for name in sorted(n for n in a.keys() | b.keys() if n.startswith("BM_Proxy")):
        cells = [f"{d[name] / 1e3:.2f}" if name in d else "-" for d in (a, b)]
        print(f"| {name} | {' | '.join(cells)} |")


Rounds = dict[tuple[str, str], dict[str, float]]  # by half and round, an entry's time [ns]


def pair_rounds(out: Path, faults: list[str]) -> dict[str, Rounds]:
    """The pairs' files by commit."""
    of: dict[str, Rounds] = defaultdict(dict)
    for path in sorted(out.glob("*-pair-*.json")):
        half, _, commit, r = path.stem.split("-")
        of[commit][half, r] = bench_file(path, faults)
    for commit, parent in PAIRS:
        ours, theirs = (len(of.get(c, {})) for c in (commit, parent))
        if ours != theirs or not ours:
            faults.append(f"{commit} has {ours} rounds, its parent {parent} {theirs}")
    return of


def pairs(of: dict[str, Rounds]) -> None:
    """Each pair's entries: the commit over its parent in every round that has both."""
    for commit, parent in PAIRS:
        ours, theirs = of.get(commit, {}), of.get(parent, {})
        ratios: dict[str, list[float]] = defaultdict(list)
        times: dict[str, list[tuple[float, float]]] = defaultdict(list)
        for key in ours.keys() & theirs.keys():
            for name in ours[key].keys() & theirs[key].keys():
                ratios[name].append(ours[key][name] / theirs[key][name] - 1)
                times[name].append((theirs[key][name], ours[key][name]))
        if not ratios:
            continue
        parents = TITLES.get(parent, f"its parent {parent}")
        print(f"\n### {TITLES.get(commit, commit)} against {parents}")
        print("\n| entry | rounds | parent, us | commit | median change | the rounds' range |")
        print("| --- |" + " --- |" * 5)
        for name, r in sorted(ratios.items()):
            before, after = (statistics.median(t[i] for t in times[name]) / 1e3 for i in (0, 1))
            print(
                f"| {name} | {len(r)} | {before:.2f} | {after:.2f} | {statistics.median(r):+.1%} | "
                f"{min(r):+.1%} to {max(r):+.1%} |"
            )


# --------------------------------------------------------------------------- with P2 and without

Runs = dict[tuple[int, str], list[dict]]  # by half and round, one program's lines


def live_set_runs(out: Path, stem: str, faults: list[str]) -> dict[str, Runs]:
    """pm_threads' lines of the two trees, by commit; what is missing or cut short is a fault."""
    of: dict[str, Runs] = {WITH: {}, WITHOUT: {}}
    for path in sorted(out.glob(f"*-{stem}-*.jsonl")):
        half, _, commit, r = path.stem.split("-")
        rows = []
        for number, line in enumerate(path.read_text().splitlines(), start=1):
            try:
                rows.append(json.loads(line))
            except json.JSONDecodeError:
                faults.append(f"{path.name}: line {number} cannot be read, and is left out")
        of[commit][int(half), r] = [row for row in rows if row["what"] != "machine"]
    if of[WITH].keys() != of[WITHOUT].keys() or not of[WITH]:
        faults.append(f"{stem}: {len(of[WITH])} rounds with P2, {len(of[WITHOUT])} without")
    return of


def change(pairs: list[tuple[float, float]], digits: int) -> str | None:
    """Without, with, and the change: the medians of the rounds, and the median and the range of the
    rounds' own ratios."""
    if not pairs:
        return None
    before, after = (statistics.median(p[i] for p in pairs) for i in (0, 1))
    r = [p[1] / p[0] - 1 for p in pairs if p[0] > 0]
    if not r:
        return f"{before:.{digits}f}, {after:.{digits}f}"
    return (
        f"{before:.{digits}f}, {after:.{digits}f}: {statistics.median(r):+.1%} "
        f"({min(r):+.1%} to {max(r):+.1%})"
    )


def live_set(out: Path, faults: list[str]) -> None:
    """The piano in pm_threads without P2 and with it, round against round."""
    of = live_set_runs(out, "liveset", faults)
    us: dict[tuple[str, int], list[tuple[float, float]]] = defaultdict(list)
    for key in of[WITH].keys() & of[WITHOUT].keys():
        a, b = ({(r["load"], r["p"]): r for r in of[c][key]} for c in (WITHOUT, WITH))
        for load, p in a.keys() & b.keys():
            for kind in KINDS:
                q = [
                    r.get(kind) if kind not in ("block", "attack") else per_sample(r, kind)
                    for r in (a[load, p], b[load, p])
                ]
                if q[0] is not None and q[1] is not None:
                    us[f"{load}, {kind}", p].append((q[0][0], q[1][0]))
    if us:
        table(
            "### the piano without P2 and with it, microseconds a sample\n\n"
            "In a cell: without, with (medians of the rounds): the change (the rounds' range).",
            "load, what the job held",
            {p: heading(p) for p in sorted({p for _, p in us})},
            sorted({name for name, _ in us}),
            lambda name, p: change(us.get((name, p), []), 2),
        )
    of = live_set_runs(out, "livet19", faults)
    share: dict[tuple[str, int], list[tuple[float, float]]] = defaultdict(list)
    for key in of[WITH].keys() & of[WITHOUT].keys():
        a, b = ({(r["load"], r["p"]): r for r in of[c][key]} for c in (WITHOUT, WITH))
        for load, p in a.keys() & b.keys():
            pair = a[load, p]["block_us"], b[load, p]["block_us"]
            for i, name in enumerate(("p50", "p99", "p99.9", "longest")):
                x, y = (100 * q[i] / PERIOD_US for q in pair)
                share[f"{load}, {name}", p].append((x, y))
    if share:
        table(
            "### ten seconds of T19's typical performance without P2 and with it\n\n"
            "A block of 128 samples as a share of its 2.67 ms, %, in a cell as above.",
            "load, of its blocks",
            {p: heading(p) for p in sorted({p for _, p in share})},
            sorted({name for name, _ in share}),
            lambda name, p: change(share.get((name, p), []), 1),
        )


# --------------------------------------------------------------------------- the whole


def main(argv: list[str] | None = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    if len(args) != 1 or not Path(args[0]).is_dir():
        print(f"usage: {Path(__file__).name} DIR/out", file=sys.stderr)
        return 2
    out = Path(args[0])
    faults: list[str] = []
    halves = [bench_file(out / f"{half}-suite.json", faults) for half in (1, 2)]
    commits = pair_rounds(out, faults)
    parts = {part: lines(out, part, faults) for part in PARTS}
    for part, rows in parts.items():
        faults += odd_runs(part, rows)
    with contextlib.redirect_stdout(io.StringIO()) as before_after:
        live_set(out, faults)
    print(f"{DATA}\n")
    print("### what this night did not give, or gave otherwise than planned\n")
    print("\n".join(f"- {f}" for f in faults) if faults else "Nothing.")
    suites(*halves)
    pairs(commits)
    print(before_after.getvalue(), end="")
    # A line names the measurement it is of; the piano's parts are three of these on other loads.
    of_kind = {"scaling": scaling, "worst": worst, "joins": joins, "phases": phases, "costs": costs}
    for part, rows in parts.items():
        if rows:
            of_kind[rows[0]["what"]](rows, part)
    return 0


if __name__ == "__main__":
    sys.exit(main())
