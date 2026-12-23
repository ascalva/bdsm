# -- Tests / night_tables: a measurement night's tables say what was measured, and what was not ----
# OBJECT:    bench/night_tables.py, on small files made here in the form bench/night.sh leaves.
# INVARIANT: a cell is the median of a configuration's rounds in both halves with their range and
#            its marks; a run that is missing, cut short or not as planned is named, and stands as
#            a dash; nothing in a file, or its absence, ends the script.
# ENFORCED:  this file, in `uv run pytest`.
# SEE:       bench/night_tables.py; bench/night.sh; bench/pm_threads/main.cpp (the lines' form).
"""The night can be had once, so its tables are tried on made-up lines first: that a number is the
median of its rounds and stands under its own heading, that a wide range and two halves that
disagree are marked, and that what the night did not give is said instead of printed as a zero."""

from __future__ import annotations

import importlib.util
import json
import sys
from pathlib import Path
from typing import Any

import pytest

BENCH = Path(__file__).resolve().parents[2] / "bench"


@pytest.fixture
def tables(monkeypatch) -> Any:
    """The script as a module (it imports compare.py, its neighbor)."""
    monkeypatch.syspath_prepend(str(BENCH))
    spec = importlib.util.spec_from_file_location("night_tables", BENCH / "night_tables.py")
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    monkeypatch.setitem(sys.modules, "night_tables", module)
    spec.loader.exec_module(module)
    return module


def run(what: str, p: int, us: float, **more: Any) -> dict:
    """One line of pm_threads' part `what`: a load at P = p whose samples took `us`."""
    quantiles = [us, us, us, us, us, 10]
    return {
        "what": what,
        "load": "strings",
        "p": p,
        "arm": "own" if p > 1 else "none",
        "round": 0,
        "load_1m": 1.5,
        "realtime": True,
        "blocks": 10,
        "missing": 0,
        "cpu_s": 0.01,
        "together": 1.0,
        "efficiency": 0.0,
        "mhz": 3300.0,
        "over": 0,
        "steady": quantiles,
        "block_us": [128 * us] * 5 + [10],
        "begin_us": quantiles,
        "sample_us": quantiles,
        **({"last_join_us": quantiles} if p > 1 else {}),
        **more,
    }


def write(out: Path, half: int, part: str, rows: list[dict], tail: str = "") -> None:
    out.mkdir(exist_ok=True)
    head = [{"what": "machine", "load_1m": 1.0}]
    text = "".join(json.dumps(r) + "\n" for r in head + rows)
    (out / f"{half}-{part}.jsonl").write_text(text + tail)


def row_of(text: str, name: str, after: str) -> list[str]:
    """The cells of the first table row called `name` below the line that holds `after`."""
    lines = text[text.index(after) :].splitlines()
    return [c.strip() for line in lines if line.startswith(f"| {name} |") for c in line.split("|")][
        2:-1
    ]


def test_a_cell_is_the_rounds_median_with_their_range(tables, tmp_path: Path, capsys) -> None:
    rounds = {1: [10.0, 10.2, 10.1], 2: [10.1, 10.3, 10.2]}
    for half, times in rounds.items():
        rows = [run("scaling", 1, t, round=r) for r, t in enumerate(times)]
        rows += [run("scaling", 4, 0.4 * t, round=r) for r, t in enumerate(times)]
        write(tmp_path / "out", half, "scaling", rows)
    assert tables.main([str(tmp_path / "out")]) == 0
    text = capsys.readouterr().out
    title = "The workers in the pool's own workgroup: microseconds a sample."
    assert "| load, what the job held | P = 1 | P = 4 | 1-minute load |" in text
    assert row_of(text, "strings, steady", title)[:3] == [
        "10.15 (10.00-10.30)",
        "4.06 (4.00-4.12)",
        "1.5-1.5",
    ]
    assert "4 of 4 pass" in text  # steady and block, at one participant and at four


def test_a_wide_range_and_halves_that_disagree_are_marked(tables, tmp_path: Path, capsys) -> None:
    write(
        tmp_path / "out", 1, "scaling", [run("scaling", 4, 5.0), run("scaling", 4, 5.01, round=1)]
    )
    write(
        tmp_path / "out", 2, "scaling", [run("scaling", 4, 6.0), run("scaling", 4, 6.01, round=1)]
    )
    assert tables.main([str(tmp_path / "out")]) == 0
    text = capsys.readouterr().out
    cell = row_of(text, "strings, steady", "microseconds a sample")[0]
    assert cell == "5.50 (5.00-6.01) \\* !"
    assert "They do not: strings, steady at P = 4 18%; strings, block at P = 4 18%." in text


def test_what_is_missing_is_named_and_stands_as_a_dash(tables, tmp_path: Path, capsys) -> None:
    out = tmp_path / "out"
    odd = run("joins", 2, 1.2, realtime=False, missing=3)
    write(out, 1, "joins", [run("joins", 1, 0.7), run("joins", 1, 0.7, round=1), odd], '{"what"')
    (out / "1-suite.json").write_text('{"benchmarks": [')
    assert tables.main([str(out)]) == 0
    text = capsys.readouterr().out
    faults = text[: text.index("### suite")]
    for fault in (
        "1-suite.json: cannot be read (cut short?)",
        "2-suite.json: not there",
        "9256e23 has 0 rounds, its parent 8cb1ff7 0",
        "2-joins.jsonl: not there",
        "1-joins.jsonl: line 5 cannot be read, and is left out",
        "joins: 1 runs on ordinary threads, not real-time ones",
        "joins: a worker missed 3 blocks, in 1 runs",
        "joins: rounds missing: strings at P = 2 (own), half 1: 1 of 2",
    ):
        assert f"- {fault}" in faults, fault
    # One participant has no worker to arrive.
    alone, two = row_of(text, "1", "### joins"), row_of(text, "2", "### joins")
    assert alone[6:8] == ["-", "-"] and two[6:8] == ["1.2", "1.2"]


def test_the_pianos_parts_are_tables_of_their_own(tables, tmp_path: Path, capsys) -> None:
    out = tmp_path / "out"
    for half in (1, 2):
        write(out, half, "scaling", [run("scaling", p, 10.0) for p in (1, 4)])
        ringing = [run("scaling", p, 90.0 / p, load="piano:ring") for p in (1, 4)]
        write(out, half, "piano", ringing)
        # Four of its ten blocks are an attack's, and dearer.
        struck = [run("worst", 4, 20.0, load="piano:chord", attack_us=[128 * 30.0] * 5 + [4])]
        write(out, half, "piano-worst", struck)
    assert tables.main([str(out)]) == 0
    text = capsys.readouterr().out
    assert "- 1-piano-phases.jsonl: not there" in text
    assert row_of(text, "piano:ring, steady", "### piano: 4 runs")[0] == "90.00 (90.00-90.00)"
    blocks = row_of(text, "piano:chord", "### piano-worst: 2 runs")
    assert blocks[:4] == ["4", "own", "20", "96.0 (96.0-96.0)"]
    attacks = row_of(text, "piano:chord, attacks", "### piano-worst: 2 runs")
    assert attacks[:4] == ["4", "own", "8", "144.0 (144.0-144.0)"]
    assert row_of(text, "strings, steady", "### scaling: 4 runs")[0] == "10.00 (10.00-10.00)"


def test_the_live_set_stands_beside_the_step_without_it(tables, tmp_path: Path, capsys) -> None:
    out = tmp_path / "out"
    for half in (1, 2):
        for r, without in ((1, 80.0), (2, 82.0)):
            # Without P2, with it: a tenth less in the first round of a half, a fifth in the second.
            for commit, us in ((tables.WITHOUT, without), (tables.WITH, without * (1 - 0.1 * r))):
                rows = [run("scaling", 0, us, load="piano:rest")]
                write(out, half, f"liveset-{commit}-{r}", rows)
        for commit, us in ((tables.WITHOUT, 40.0), (tables.WITH, 30.0)):
            rows = [run("worst", 4, us, load="piano:typical")]
            write(out, half, f"livet19-{commit}-1", rows)
    (out / f"2-livet19-{tables.WITH}-1.jsonl").unlink()
    assert tables.main([str(out)]) == 0
    text = capsys.readouterr().out
    assert "- livet19: 1 rounds with P2, 2 without" in text
    assert text.startswith(tables.DATA)
    rest = row_of(text, "piano:rest, steady", "### the piano without P2 and with it")[0]
    assert rest == "81.00, 68.80: -15.0% (-20.0% to -10.0%)"
    # 40 and 30 us a sample are 192 and 144% of the period.
    block = row_of(text, "piano:typical, longest", "### ten seconds of T19's")[0]
    assert block == "192.0, 144.0: -25.0% (-25.0% to -25.0%)"


def test_the_tables_need_a_folder(tables, tmp_path: Path, capsys) -> None:
    assert tables.main([]) == 2
    assert tables.main([str(tmp_path / "nowhere")]) == 2
    assert "usage" in capsys.readouterr().err
