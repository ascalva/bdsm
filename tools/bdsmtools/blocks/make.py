# -- Blocks / Make: the command that makes a block table from a whole board's ----------------------
# OBJECT:    one call, and one command, that go the whole way from a soundboard's table to the file
#            with which the engine plays all of it live at one sample rate.
# INVARIANT: a table that misses one of the limits, or from which energy could be drawn, is not
#            written unless that is asked for, and then its recipe and its name are others; the same
#            whole table, rate, choices and strings give the same file under the same name.
# ENFORCED:  test: tests/python/test_blocks.py (what is refused, the name, and a broken file under
#            it).
# SEE:       __init__.py (the way of a table through the package); table.py (the file); check.py
#            and proof.py (what is asked of it).
"""Makes the table with which the engine can play a full soundboard live.

    uv run python -m bdsmtools.blocks.make WHOLE.bdsmt [--fs 48000] [--springs key]
        [--points 20,20,76,84] [--scene SCENE.json] [--processes 1] [--unchecked]

It works two minutes on the numbers and two on the limits, and then proves every mode, which takes a
quarter of an hour on one core; `--processes` spreads the proof over several. The table is written
beside the whole board's. `--unchecked` leaves out the limits and the proof, for a trial. A table
that is there already, whole and made from the same things, is not made again, but for `--again`.

A board is stepped differently at every sample rate, so there is one table for each. `--springs row`
is for the glued plate of ADR-0004, whose bridges do not give way under a single string; a board
with bridges of solid wood needs `key` (design.py). The number of points must be a multiple of 8.
The strings of the piano count in two places: how much resistance the closed loop asks for, and
whether the limits are kept. For a piano that is not the engine's default one, name its scene.
"""

from __future__ import annotations

import argparse
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.blocks import check
from bdsmtools.blocks.closing import answers_of_strings, finished, piano_of
from bdsmtools.blocks.design import BlockBoard, Spec, make_draft
from bdsmtools.blocks.proof import Proof, prove
from bdsmtools.blocks.stepped import SteppedBoard, stepped_board
from bdsmtools.blocks.table import (
    MOST_POINTS,
    from_table,
    is_there,
    path_beside,
    recipe_of,
    to_table,
)
from bdsmtools.fem import mode_table
from bdsmtools.fem.mode_table import ModeTable

LANES = 8  # the points are taken eight at a time by the engine


@dataclass(frozen=True)
class Made:
    """A block table, and what its check and its proof need besides."""

    table: ModeTable
    board: BlockBoard
    stepped: SteppedBoard
    strings: np.ndarray  # (rows, K) how the strings answer (closing.py)
    said: dict[str, Any]  # what came out on the way (design.py, closing.py)

    def __str__(self) -> str:
        """A few words on it."""
        b, s = self.board, self.said
        patterns = " ".join(str(q.point_weight.shape[1]) for q in b.bands)
        return (
            f"{b.modes} modes at {b.rate_hz:g} Hz on {b.row_weight.shape[1]} points; patterns by "
            f"band: {patterns}\n"
            f"the points lose {100.0 * s['points_lose']:.2g}% of the modes' weights; the loop asks "
            f"for {s['loop_asks']:.2g} of resistance, it has {s['share']:.2g}"
        )


def make(
    whole: ModeTable,
    rate_hz: float = 48000.0,
    spec: Spec | None = None,
    piano: Any = None,
    checked: bool = False,
) -> Made:
    """The block table of a whole board's for one sample rate, for the strings of a piano (a
    `bdsmcore.PianoSpec`; the engine's default one if none is given). checked: what its recipe says
    of that; whoever says True asks for the limits and the proof before he writes it.

    Raises ValueError if the number of points does not suit the engine, if the table does not go up
    far enough for the rate or has modes above the bands, or if its strings are not the piano's."""
    spec = spec or Spec()
    if sum(spec.points) % LANES or sum(spec.points) > MOST_POINTS:
        raise ValueError(
            f"{sum(spec.points)} points: the engine takes a multiple of {LANES}, {MOST_POINTS} at "
            "most"
        )
    piano = piano or piano_of(None, rate_hz)
    note = whole["string.note"]
    stepped = stepped_board(whole, rate_hz)
    draft = make_draft(stepped, note, whole["string.bridge"], whole["string.arc_m"], spec)
    z = answers_of_strings(piano, note, whole["string.unison"], rate_hz)
    board = finished(draft, note, z, spec.resistance)
    recipe = recipe_of(whole, rate_hz, spec, z, checked)
    return Made(to_table(board, stepped, whole, recipe), board, stepped, z, draft.said)


def proved(made: Made, every: int = 1, processes: int = 1) -> Proof:
    """The proof of energy (proof.py) for a table that was just made. It takes the numbers from the
    table and not from the board that this was made of: what is written is what is proved."""
    note, board = made.table["string.note"], from_table(made.table)
    return prove(board, made.stepped, note, made.strings, every, processes=processes)


def _points(text: str) -> tuple[int, ...]:
    """The four numbers of --points."""
    out = tuple(int(x) for x in text.split(","))
    if len(out) != 4:
        raise argparse.ArgumentTypeError("four numbers, as in 20,20,76,84")
    return out


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("--fs", type=float, default=48000.0, help="the sample rate [Hz]")
    ap.add_argument("--springs", choices=("key", "row"), default=Spec.springs, help="see overview")
    ap.add_argument("--points", type=_points, default=Spec.points, help="see overview")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    ap.add_argument("--processes", type=int, default=1, help="how many cores the proof may use")
    ap.add_argument("--unchecked", action="store_true", help="write it without check and proof")
    ap.add_argument("--again", action="store_true", help="make it even if it is there")
    a = ap.parse_args(argv)
    start = time.monotonic()

    def say(what: object) -> None:
        print(f"[{time.monotonic() - start:.0f} s] {what}", flush=True)

    whole, spec = mode_table.read(a.whole), Spec(points=a.points, springs=a.springs)
    piano, checked = piano_of(a.scene, a.fs), not a.unchecked
    z = answers_of_strings(piano, whole["string.note"], whole["string.unison"], a.fs)
    recipe = recipe_of(whole, a.fs, spec, z, checked)
    path = path_beside(a.whole, recipe)
    if not a.again and is_there(path, recipe):
        print(f"{path} is there already")
        return 0
    made = make(whole, a.fs, spec, piano, checked)
    say(made)
    if checked:
        steps, table = check.compare(whole, made.table, piano)
        say(check.as_text(steps, table))
        proof = proved(made, processes=a.processes)
        say(proof)
        faults = [str(v) for v in steps if not v.passed] + proof.faults
        if faults:
            say("\n".join([f"{path} not written:", *faults]))
            return 1
    mode_table.write(path, made.table)
    say(f"wrote {path}, {path.stat().st_size / 1e6:.1f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
