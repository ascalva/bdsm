# -- Blocks / Make: the command that makes a block table from a whole board's ----------------------
# OBJECT:    one call, and one command, that go the whole way from a soundboard's table to the file
#            with which the engine plays all of it live at one sample rate.
# INVARIANT: a table that misses one of the limits, or from which energy could be drawn, be it by a
#            felt that hears it late and stays as it is, is not written unless that is asked for,
#            and then its recipe and its name are others; the same whole table, rate, choices and
#            strings give the same file under the same name.
# ENFORCED:  test: tests/python/test_blocks.py (what is refused, the options, the name, and a broken
#            file under it).
# SEE:       __init__.py (the way of a table through the package); table.py (the file); check.py,
#            proof.py and felts.py (what is asked of it).
"""Makes the table with which the engine can play a full soundboard live.

    uv run python -m bdsmtools.blocks.make WHOLE.bdsmt [--fs 48000] [--springs key]
        [--points 16,20,66,74] [--along 8,16] [--gap 0.03] [--band 1800] [--narrow 300]
        [--top 16200] [--settings SETTINGS.json] [--scene SCENE.json] [--processes 1] [--unchecked]

It works a minute or two on the numbers and two on the limits, or eight if there are rows along the
strings; proves every mode, which takes some ten minutes on one core (`--processes` spreads this
over several); and looks for half as long at the felts of the dampers (felts.py). The table is
written beside the whole board's. `--unchecked` leaves out all of this but the numbers, for a trial.
A table that is there already, whole and made from the same things, is not made again, but for
`--again`.

A board is stepped differently at every sample rate, so there is one table for each. `--springs row`
is for the glued plate of ADR-0004, whose bridges do not give way under a single string; a board
with bridges of solid wood needs `key` (design.py). The strings of the piano change no number of the
table, but they are asked about in three places: what the closed loop's rounding takes, whether the
limits are kept, and whether their felts are safe. For a piano that is not the engine's default one,
name its scene.

What the work of playing depends on is chosen here, and the limits and the proof are asked of
whatever was chosen:

- `--points`: those of the bass bridge up and down, across, of the treble bridge up and down,
  across.
- `--along`: for a table with rows along the strings too, by which the piano's strings hold their
  bridges and pull when they are struck hard (design.py, "Along the strings"): the points for this
  of the bass bridge and of the treble bridge, 8 and 16 on both grands. The whole table must have
  such rows. All points together must be a multiple of 8.
- `--gap`: what a stretch of bridge without strings counts for at most when these points are spread
  [m]. Without it, for as much as it is long. A concert grand wants it, whose keys stand up to 88 mm
  apart at the low end of the long bridge (points.py).
- `--band` and `--narrow`: how wide the bands and the narrow bands in them are [Hz].
- `--top`: where the modes end [Hz]. Those above become part of the spring (stepped.py). The whole
  table must go up to 21.6 kHz all the same, for the board that this one is measured by has them.
- `--settings`: a file with any of the choices of design.py's `Spec`, named as there. It can also
  say where each point stands, give bands of unequal widths, and allow more or less to be lost at
  each frequency, which gives the bands fewer or more patterns. What a table was made with stands
  in this form in the JSON file beside it, under "spec". The other options go before the file's; but
  if it has bands of its own, `--band` and `--top` have no meaning and are refused.
"""

from __future__ import annotations

import argparse
import json
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.blocks import check
from bdsmtools.blocks.design import BlockBoard, Spec, even_bands, make_draft
from bdsmtools.blocks.felts import look
from bdsmtools.blocks.proof import Proof, prove
from bdsmtools.blocks.stepped import SteppedBoard, stepped_board
from bdsmtools.blocks.strings import String, answers_of, piano_of, strings_of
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
    stepped: SteppedBoard  # the board that it is made of: without the modes above its bands
    strings: list[String]  # what it is checked with, one for each row
    answers: np.ndarray  # (rows, K) and how they answer (`strings.answers_of`)
    said: dict[str, Any]  # what came out on the way (design.py)

    def __str__(self) -> str:
        """A few words on it."""
        b, s = self.board, self.said
        patterns = " ".join(str(q.point_weight.shape[1]) for q in b.bands)
        return (
            f"{b.modes} modes up to {b.top_hz:g} Hz at {b.rate_hz:g} Hz on "
            f"{b.row_weight.shape[1]} points; patterns by band: {patterns}\n"
            f"the points lose {' and '.join(f'{100.0 * x:.2g}%' for x in s['points_lose'])} "
            f"of the modes' weights"
        )


def _points_suit(spec: Spec) -> None:
    """Raises ValueError for a number of points that the engine cannot take."""
    points = spec.all_points
    if points % LANES or points > MOST_POINTS:
        raise ValueError(
            f"{points} points: the engine takes a multiple of {LANES}, {MOST_POINTS} at most"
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

    Raises ValueError for choices that cannot be (`Spec.check`, `first_points`), if the number of
    points does not suit the engine, if the table does not go up far enough for the rate, or if its
    strings are not the piano's."""
    spec = spec or Spec()
    spec.check()
    _points_suit(spec)
    note, bridge, arc_m = (whole[f"string.{x}"] for x in ("note", "bridge", "arc_m"))
    draft = make_draft(stepped_board(whole, rate_hz, spec.axes), note, bridge, arc_m, spec)
    board = draft.finish()
    piano = piano or piano_of(None, rate_hz)
    strings = strings_of(piano, note, whole["string.unison"], rate_hz, spec.axes)
    recipe = recipe_of(whole, rate_hz, spec, strings, checked)
    table = to_table(board, draft.stepped, whole, recipe)
    return Made(table, board, draft.stepped, strings, answers_of(strings), draft.said)


def proved(made: Made, every: int = 1, processes: int = 1) -> Proof:
    """The proof of energy (proof.py) for a table that was just made. It takes the numbers from the
    table and not from the board that this was made of: what is written is what is proved."""
    note, board = made.table["string.note"], from_table(made.table)
    return prove(board, made.stepped, note, made.answers, every, processes=processes)


def _points(text: str) -> tuple[int, ...]:
    """The four numbers of --points."""
    out = tuple(int(x) for x in text.split(","))
    if len(out) != 4:
        raise argparse.ArgumentTypeError("four numbers, as in 20,20,76,84")
    return out


def _along(text: str) -> tuple[int, ...]:
    """The two numbers of --along."""
    out = tuple(int(x) for x in text.split(","))
    if len(out) != 2:
        raise argparse.ArgumentTypeError("two numbers, as in 8,16")
    return out


def _spec(a: argparse.Namespace) -> Spec:
    """What the options choose: first what the file says, then the options that were given. Raises
    ValueError for what cannot be, before anything is worked out."""
    said = json.loads(a.settings.read_text()) if a.settings else {}
    given = {
        "points": a.points,
        "along": a.along,
        "gap_m": a.gap,
        "springs": a.springs,
        "narrow_hz": a.narrow,
    }
    if a.band is not None or a.top is not None:
        if "bands_hz" in said:
            raise ValueError(f"--band and --top make even bands, but {a.settings} has its own")
        width, top = Spec.bands_hz[1], Spec.bands_hz[-1]
        given["bands_hz"] = even_bands(
            width if a.band is None else a.band, top if a.top is None else a.top
        )
    spec = Spec.from_recipe(said | {k: v for k, v in given.items() if v is not None})
    spec.check()
    _points_suit(spec)
    return spec


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("--fs", type=float, default=48000.0, help="the sample rate [Hz]")
    ap.add_argument("--springs", choices=("key", "row"), help="see overview")
    ap.add_argument("--points", type=_points, help="see overview")
    ap.add_argument("--along", type=_along, help="points along the strings, see overview")
    ap.add_argument("--gap", type=float, help="what bare bridge counts for at most [m]")
    ap.add_argument("--band", type=float, help="how wide a band is [Hz]")
    ap.add_argument("--narrow", type=float, help="how wide a narrow band is [Hz]")
    ap.add_argument("--top", type=float, help="where the modes end [Hz]")
    ap.add_argument("--settings", type=Path, help="a JSON file with choices, see overview")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    ap.add_argument("--processes", type=int, default=1, help="how many cores the proof may use")
    ap.add_argument("--unchecked", action="store_true", help="write it without check and proof")
    ap.add_argument("--again", action="store_true", help="make it even if it is there")
    a = ap.parse_args(argv)
    start = time.monotonic()

    def say(what: object) -> None:
        print(f"[{time.monotonic() - start:.0f} s] {what}", flush=True)

    try:
        spec = _spec(a)
    except (OSError, ValueError) as why:  # a broken settings file is a ValueError
        ap.error(str(why))
    whole, piano, checked = mode_table.read(a.whole), piano_of(a.scene, a.fs), not a.unchecked
    strings = strings_of(piano, whole["string.note"], whole["string.unison"], a.fs, spec.axes)
    recipe = recipe_of(whole, a.fs, spec, strings, checked)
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
        late = look(made.table, made.stepped, made.strings)
        say(late)
        faults = [str(v) for v in steps if not v.passed] + proof.faults + late.faults
        if faults:
            say("\n".join([f"{path} not written:", *faults]))
            return 1
    mode_table.write(path, made.table)
    say(f"wrote {path}, {path.stat().st_size / 1e6:.1f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
