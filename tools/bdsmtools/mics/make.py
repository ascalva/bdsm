# -- Mics / Make: the two files from which the engine makes a microphone's filters -----------------
# OBJECT:    the file of a board for the microphones, the file of its air for each state of the lid,
#            and the command that makes them.
# INVARIANT: the files hold physics only: nothing in them depends on a sample rate or on where a
#            microphone stands. Both name the live board's table that they belong to by its SHA-256.
#            On one machine equal inputs give equal files.
# ENFORCED:  test: tests/python/test_mics_files.py.
# SEE:       ADR-0007 13 (the method); core's output/mic_builder.hpp (who reads the files);
#            fem/mode_table.py (the container); this package's other modules, one for each part.
"""Makes the microphones' files of a live board.

    uv run python -m bdsmtools.mics.make DIR --shapes FILE --live FILE [--fields FILE ...]
                                         [--again]

    --shapes   the shapes of the board's modes (fem/board_table.py writes them, with --shapes)
    --live     the live board's table, for the points at which it feels its strings
    --fields   the sound around the piano for one state of the lid each (fields.py)

DIR/<live table>-microphones.bdsmt is the board's file and DIR/<live table>-microphones-<lid>.bdsmt
the air's, one for each --fields. A .json beside each says what is in it and what it was made from.
A file that is there already, made from the same inputs, is not made again (--again: it is). For a
board of 7,835 modes the board's file took 40 s on one processor, 3 GB of memory and 590 MB on the
disk, and the air's 6 s, 3 GB and 210 MB (25 December 2026).

What the engine does with them
------------------------------
For a new place of a microphone it needs the response at that place to a unit force on each pattern
of the bridges. It works out the sound field that a source at that place makes, and the files turn
the field into the response (bands.py above 1.7 kHz, air.py below). For one pattern q it is

    T_q(f) = sum over the bands and grids of fade x (what bands.py and air.py say)

in pascal per newton, with the microphone's two curves in it (kinds.py). From there to a table of
filters is the engine's business: how it cuts the board into cells, what it leaves out for a place,
how long the filters are.

The board's file
----------------
    microphones.version    1
    microphones.board      32 bytes: the SHA-256 of the live board's table
    board.size_m           (2)      the board's sides along x and y
    point.arc_m            (P)      copied from the live table, as a check when the two are joined
    run.first              (R + 1)  the points of run r are run.first[r] .. run.first[r + 1] - 1
    pattern.weight         (P, Q)   a point's share in each pattern (patterns.py)
    layer.patterns         (4)      how many patterns each layer of the filters takes
    mode.decay_per_s       (M)      the modes below 3 kHz, which are stepped one by one
    mode.angular_per_s     (M)      damped
    mode.pattern           (M, L)   how far each moves the first L patterns
    band0.*, band1.*, band2.*       bands.py

The air's file
--------------
    microphones.version, microphones.board, board.size_m
    air.sound_m_s, air.absorb_per_m, air.floor_m
    wall.corner            (W, 9)   the case's walls (case.py)
    source0, source1, ...  (n, 6)   the sets of point sources (fields.py)
    air0.*, air1.*                  the two grids (air.py)
    kind.*                 (F, 4)   the microphones' curves (kinds.py), at the frequencies of the
                                    bands 0, 1, 2 and then of the grids 0, 1

Why a layer has its own number of patterns. The engine cuts a response into four layers by the time
since the force: its beginning, and what still sounds from 5, 21 and 160 ms on. A tone dies away by
0.55 dB in each of its periods (the board's loss of 2 % in every radian). So what lies above 5 kHz
has lost 58 dB or more after 21 ms, and the layer that begins there can do with the patterns that
lower sounds need.
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import sys
import time
from collections.abc import Callable
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.fem import mode_table
from bdsmtools.mics import air, bands, case, fields, kinds, patterns, shapes
from bdsmtools.mics.packing import BLOCK, TILE
from bdsmtools.mics.shapes import MicsError

GENERATOR = "bdsmtools.mics.make 1"  # raise the number when the same inputs give other numbers
VERSION = 1.0  # of the two files' contents

# Up to where each layer of the filters takes patterns [Hz]. When the second, third and fourth layer
# begin, what is higher has died away by 29, 58 and 88 dB or more (overview).
LAYERS_TO_HZ = (14000.0, 10000.0, 5000.0, 1000.0)


# What the arrays mean: name, unit, meaning. First those that both files have.
_BOTH = {
    "microphones.version": ("1", "the version of these arrays"),
    "microphones.board": ("1", "SHA-256 of the live board's table that this belongs to"),
    "board.size_m": ("m", "the board's sides, along x (the strings) and y"),
}
_BOARD = _BOTH | {
    "point.arc_m": ("m", "where on its bridge each point lies, as in the live board's table"),
    "run.first": ("1", "first point of each run (one bridge, one direction), and one past the end"),
    "pattern.weight": ("1", "a point's share in each pattern of the bridges, slow patterns first"),
    "layer.patterns": ("1", "how many patterns each layer of the filters takes, the first ones"),
    "mode.decay_per_s": ("1/s", "sigma of the modes that are stepped one by one, below 3 kHz"),
    "mode.angular_per_s": ("rad/s", "their angular frequency, with their loss"),
    "mode.pattern": ("1/sqrt(kg)", "how far each of them moves each pattern; modal mass 1 kg"),
}
_BAND = {
    "window_s": ("s", "the time that its responses cover: frequency i is i / window_s"),
    "edge_hz": ("Hz", "it fades in from the first to the second, out from the third to the fourth"),
    "first": ("1", "the number of its first frequency"),
    "frequencies": ("1", "how many frequencies it has"),
    "patterns": ("1", "it answers for the first so many patterns"),
    "functions": ("1", "how many functions each group of 16 frequencies has"),
    "function": ("1", "their half-waves along x and y, group after group, most important first"),
    "answer": ("Pa/N m^2", "8 bits: [group][frequency][16 patterns][function]{16 re, 16 im}"),
    "step": ("Pa/N m^2", "what a step of the answer is worth: [group][frequency][function]"),
    "power": ("(Pa/N m^2)^2", "sum over the patterns of the answer's squared size, the same order"),
}
_AIR = _BOTH | {
    "air.sound_m_s": ("m/s", "the speed of sound"),
    "air.absorb_per_m": ("1/m", "the pressure's loss for each metre of way above 1.7 kHz"),
    "air.floor_m": ("m", "z of the floor"),
    "wall.corner": ("m", "the walls: a corner and two sides each; the board first, the lid last"),
}
_GRID = {
    "step_hz": ("Hz", "from one frequency to the next"),
    "frequency": ("1", "the frequencies' numbers: number x step_hz"),
    "wave": ("1/m", "wavenumber and the pressure's loss for each metre, at each frequency"),
    "share": ("1", "how much of the sound this grid gives at each frequency"),
    "modes": ("1", "the modes that are stepped one by one: the first, and how many"),
    "set": ("1", "which set of sources each frequency has"),
    "channels": ("1", "how many channels each frequency has"),
    "strength": ("1", "16 bits: the sources' strengths, [8 channels][source]{8 re, 8 im}"),
    "strength_step": ("1", "what a step is worth, for each eight channels"),
    "mode": ("Pa s^2/m", "16 bits: the stepped modes on the channels, [8 modes][channel]{8, 8}"),
    "mode_step": ("Pa s^2/m", "what a step is worth, for each eight modes"),
    "rest": ("Pa/N", "16 bits: all other modes, [8 patterns][channel]{8, 8}"),
    "rest_step": ("Pa/N", "what a step is worth, for each eight patterns"),
}


def _meaning(arrays: dict[str, np.ndarray], fixed: dict[str, tuple[str, str]]) -> dict[str, Any]:
    """What each array means: fixed, or by the last part of its name."""
    out = {}
    for name in arrays:
        group, _, last = name.partition(".")
        if name in fixed:
            out[name] = fixed[name]
        elif group.startswith("band"):
            out[name] = _BAND[last]
        elif group.startswith("source"):
            out[name] = ("m, 1", "point sources: place, and direction of the dipole")
        elif group == "kind":
            out[name] = ("1", "Re A, Im A, Re B, Im B: the signal is A p - B U . u")
        else:
            out[name] = _GRID[last]
    return out


def _both(live_sha256: str, sides_m: tuple[float, float]) -> dict[str, np.ndarray]:
    """The arrays that both files begin with."""
    return {
        "microphones.version": np.array([VERSION]),
        "microphones.board": np.frombuffer(bytes.fromhex(live_sha256), np.uint8),
        "board.size_m": np.array(sides_m),
    }


def board_recipe(body: shapes.Shapes, live_sha256: str) -> dict[str, Any]:
    """What the board's file is made from."""
    return {
        "generator": GENERATOR,
        "live_board_sha256": live_sha256,
        "shapes_sha256": body.sha256,
        "patterns": {"edges_hz": list(patterns.EDGES_HZ), "miss_db": list(patterns.MISS_DB)},
        "layers_to_hz": list(LAYERS_TO_HZ),
        "stepped_to_hz": air.STEPPED_TO_HZ,
        "bands": [dataclasses.asdict(b) for b in bands.BANDS],
        "trial_places_m": bands.trial_places(body.face.sides_m).tolist(),
    }


def board_file(
    body: shapes.Shapes, points: patterns.Points, found: patterns.Patterns, live_sha256: str
) -> mode_table.ModeTable:
    """The board's file (overview). found: the points' patterns (patterns.find()).

    Raises MicsError if the board's modes do not reach 14 kHz."""
    stepped = int(np.searchsorted(body.freq_hz, air.STEPPED_TO_HZ))
    low = found.upto(air.STEPPED_TO_HZ, BLOCK)
    arrays = _both(live_sha256, body.face.sides_m) | {
        "point.arc_m": points.arc_m,
        "run.first": points.first.astype(float),
        "pattern.weight": found.weight,
        "layer.patterns": np.array([float(found.upto(f, TILE)) for f in LAYERS_TO_HZ]),
        "mode.decay_per_s": body.decay_per_s[:stepped],
        "mode.angular_per_s": body.damped_per_s[:stepped],
        "mode.pattern": found.motion[:low, :stepped].T,
    }
    for number, band in enumerate(bands.BANDS):
        arrays |= bands.work_out(body, found, band).arrays(number)
    recipe = board_recipe(body, live_sha256)
    return mode_table.ModeTable(arrays, _meaning(arrays, _BOARD), recipe)


def air_recipe(body: shapes.Shapes, around: fields.Fields, live_sha256: str) -> dict[str, Any]:
    """What the air's file is made from."""
    return {
        "generator": GENERATOR,
        "live_board_sha256": live_sha256,
        "shapes_sha256": body.sha256,
        "fields_sha256": around.sha256,
        "lid": around.lid,
        "patterns": {"edges_hz": list(patterns.EDGES_HZ), "miss_db": list(patterns.MISS_DB)},
        "grids": [dataclasses.asdict(g) for g in air.GRIDS],
    }


def air_file(
    body: shapes.Shapes, found: patterns.Patterns, around: fields.Fields, live_sha256: str
) -> mode_table.ModeTable:
    """The air's file for one state of the lid (overview).

    Raises MicsError if the sound around the piano was worked out for another board's outline or
    another floor, or not at every frequency."""
    if around.floor_m != case.FLOOR_M:
        raise MicsError(f"the air's floor lies at {around.floor_m} m, the case's at {case.FLOOR_M}")
    sets = air.SourceSets()
    grids = [air.work_out(body, found, around, grid, sets) for grid in air.GRIDS]
    freq = [b.freq_hz for b in bands.BANDS] + [g.numbers * g.step_hz for g in air.GRIDS]
    arrays = _both(live_sha256, body.face.sides_m) | {
        "air.sound_m_s": np.array([around.sound_m_s]),
        # The loss does not change with the frequency from 300 Hz on: the last one is that of all
        # that lies above.
        "air.absorb_per_m": np.array([around.solutions[-1].loss_per_m]),
        "air.floor_m": np.array([around.floor_m]),
        "wall.corner": case.walls(around.lid, body.face.sides_m),
    }
    arrays |= {f"source{number}": source for number, source in enumerate(sets.sets)}
    for number, grid in enumerate(grids):
        arrays |= grid.arrays(number)
    arrays |= kinds.table(np.concatenate(freq))
    recipe = air_recipe(body, around, live_sha256)
    return mode_table.ModeTable(arrays, _meaning(arrays, _AIR), recipe)


# ==================================================================================================
# The command
# ==================================================================================================


def same_board(one: Any, other: Any) -> bool:
    """Whether two recipes describe one board. The entries `generator` do not count: they say which
    version of a tool worked it out. The shapes of a board may be computed long after its table, and
    from the table the microphones take only where the points lie."""
    if not (isinstance(one, dict) and isinstance(other, dict)):
        return one == other
    names = (one.keys() | other.keys()) - {"generator"}
    return all(k in one and k in other and same_board(one[k], other[k]) for k in names)


def read_live_table(path: Path, body: shapes.Shapes) -> tuple[patterns.Points, str]:
    """The points of a live board's table, and its SHA-256.

    Raises MicsError if it is no such table, or one of another board than the shapes."""
    try:
        live = mode_table.read(path)
        points = patterns.Points.of_live_table(live.arrays)
    except (mode_table.TableError, KeyError, OSError) as e:
        raise MicsError(f"{path}: {e}") from e
    if not same_board(live.recipe.get("full_board"), body.about):
        raise MicsError(f"{path}: the shapes are those of another board than this table's")
    return points, json.loads(path.with_suffix(".json").read_text())["sha256"]


def is_made(path: Path, recipe: dict[str, Any]) -> bool:
    """Whether a file is there already, made from this recipe."""
    about = path.with_suffix(".json")
    if not (path.exists() and about.exists()):
        return False
    return json.loads(about.read_text())["recipe_sha256"] == mode_table.recipe_hash(recipe)


def run(a: argparse.Namespace, say: Callable[[str], None]) -> None:
    """The command's work. Raises MicsError for inputs that are not there or do not fit."""

    def make_once(
        which: str, recipe: dict[str, Any], work: Callable[[], mode_table.ModeTable]
    ) -> None:
        path = a.dir / f"{a.live.stem}-microphones{which}.bdsmt"
        if is_made(path, recipe) and not a.again:
            say(f"{path} is there already")
            return
        digest = mode_table.write(path, work())
        say(f"wrote {path}: {path.stat().st_size / 1e6:.0f} MB, sha256 {digest[:12]}")

    body = shapes.read(a.shapes)
    points, sha256 = read_live_table(a.live, body)
    found = patterns.find(points, body.strings, body.freq_hz)
    say(f"{len(body.freq_hz)} modes, {len(points.arc_m)} points, {found.count} patterns")
    # Each file is written before the next is made: they are hundreds of megabytes.
    make_once("", board_recipe(body, sha256), lambda: board_file(body, points, found, sha256))
    for path in a.fields:
        around = fields.read(path)
        make_once(
            f"-{around.lid}",
            air_recipe(body, around, sha256),
            lambda around=around: air_file(body, found, around, sha256),
        )


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir", type=Path, help="where the files go")
    ap.add_argument("--shapes", type=Path, required=True, help="the shapes of the board's modes")
    ap.add_argument("--live", type=Path, required=True, help="the live board's table")
    ap.add_argument(
        "--fields", type=Path, nargs="*", default=[], help="the sound around the piano, by lid"
    )
    ap.add_argument("--again", action="store_true", help="make a file even if it is there")
    a = ap.parse_args(argv)
    start = time.monotonic()

    def say(line: str) -> None:
        print(f"{time.monotonic() - start:7.1f} s  {line}", flush=True)

    try:
        run(a, say)
    except MicsError as e:
        print(e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
