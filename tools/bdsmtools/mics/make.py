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

    uv run python -m bdsmtools.mics.make DIR (--shapes FILE | --body FILE) --live FILE
                                         [--fields FILE ...] [--again]

    --shapes   the shapes of a plate's modes (fem/board_table.py writes them, with --shapes)
    --body     or the table of a computed board, with the motion of its panel beside it
               (body/table.py writes both, with --face; body.py here reads them)
    --live     the live board's table, for the points at which it feels its strings
    --fields   the sound around the piano for one state of the lid each (fields.py)

DIR/<live table>-microphones.bdsmt is the board's file and DIR/<live table>-microphones-<lid>.bdsmt
the air's, one for each --fields. A .json beside each says what is in it and what it was made from.
A file that is there already, made from the same inputs, is not made again (--again: it is). For the
plate of 7,835 modes the board's file took 40 s on one processor, 3 GB of memory and 590 MB on the
disk, and the air's 6 s, 3 GB and 210 MB (25 December 2026).

What the engine does with them
------------------------------
For a new place of a microphone it needs the response at that place to a unit force on each pattern
of the bridges. It works out the sound field that a source at that place makes, and the files turn
the field into the response (bands.py where sound goes straight, air.py below). For one pattern q it
is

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
    string.point           (2 S, 4) the four points that a string's end pushes, and
    string.point_weight    (2 S, 4) how much of its force each of them gets: copied from the live
                                    table, all strings down and then all across. So a board that
                                    has other points, or none, can drive the filters too
    layer.patterns         (4)      how many patterns each layer of the filters takes
    mode.decay_per_s       (M)      the modes that are stepped one by one: those below 3 kHz, or
                                    below 2.4 for a board with an outline
    mode.angular_per_s     (M)      damped
    mode.pattern           (M, L)   how far each moves the first L patterns
    band0.*, band1.*, band2.*       bands.py; no band 0 for a board with an outline
    board.outline_m        (C, 2)   that outline, as it is

and for a body whose table has the strings' third direction, for the pulls along the strings
(patterns.py, "Along the strings"):

    along.arc_m            (A)      where on its bridge each of their points lies
    along.first            (R' + 1) their runs, as run.first has the others': one for each bridge
    along.point            (S, 4)   the four of these points that a string pulls along itself, and
    along.point_weight     (S, 4)   how much of its pull each of them gets
    along.weight           (A, Q')  a point's share in each pattern along the strings
    along.layers           (4)      how many of these patterns each layer takes, multiples of 8
    mode.along             (M, L')  how far each stepped mode moves the first L' of them
    band1.along_*, band2.along_*    the bands' answers for them: _patterns, _functions, _function,
                                    _answer, _step and _power, as the bands' own arrays

The air's file
--------------
    microphones.version, microphones.board, board.size_m
    air.sound_m_s, air.absorb_per_m, air.floor_m
    wall.corner            (W, 9)   the case's walls (case.py)
    source0, source1, ...  (n, 6)   the sets of point sources (fields.py)
    air0.*, air1.*, air2.*          the grids (air.py); air2 only for a board with an outline. With
                                    the pulls along the strings each has an along_rest and its
                                    steps too, and air2 along_channels, along_strength and steps
    kind.*                 (F, 4)   the microphones' curves (kinds.py), at the frequencies of the
                                    bands in their order and then of the grids

and for a board with an outline, drawn with few corners, in the frame of the board's rectangle:

    wall.cut               (W)      1 for a wall that has the outline's form: board and lid. Theirs
                                    is wall.corner's rectangle, side for side
    outline.corner         (., 2)   convex polygons one after the other: the outline's hull, then
                                    the bites that it has and the board has not, then the pieces
                                    that make up the board (outline.py)
    outline.corners        (.)      how many corners each has
    outline.bites          (1)      how many bites there are

Why a layer has its own number of patterns. The engine cuts a response into four layers by the time
since the force: its beginning, and what still sounds from 5, 21 and 160 ms on. A tone dies away by
0.55 dB in each of its periods (the board's loss of 2 % in every radian). So what lies above 5 kHz
has lost 58 dB or more after 21 ms, and the layer that begins there can do with the patterns that
lower sounds need.

One pair of files for two kinds of boards. The small live board knows the pulls up and down and
across only, the full one those along the strings as well. What belongs to the third direction
stands in arrays of its own, whose names have `along` in them, and all others are the same, bit for
bit, as in a file without them. So one pair serves both boards, and whoever knows two directions
need not know that there is a third.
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
from bdsmtools.mics import air, bands, body, case, fields, kinds, patterns, shapes
from bdsmtools.mics.packing import BLOCK, TILE
from bdsmtools.mics.shapes import MicsError

GENERATOR = "bdsmtools.mics.make 1"  # raise the number when the same inputs give other numbers
VERSION = 1.0  # of the two files' contents

# Up to where each layer of the filters takes patterns [Hz]. When the second, third and fourth layer
# begin, what is higher has died away by 29, 58 and 88 dB or more (overview).
LAYERS_TO_HZ = (14000.0, 10000.0, 5000.0, 1000.0)
# And of the patterns along the strings. Above 4.2 kHz a sound has lost 49 dB when the third layer
# begins, and one from a pull along is 4 dB softer to begin with.
ALONG_LAYERS_TO_HZ = (14000.0, 10000.0, 4200.0, 1000.0)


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
    "string.point": ("1", "the four points that a string's end pushes: vertical rows, then across"),
    "string.point_weight": ("1", "and how much of its force each of them gets"),
    "layer.patterns": ("1", "how many patterns each layer of the filters takes, the first ones"),
    "mode.decay_per_s": ("1/s", "sigma of the modes that are stepped one by one, the lowest ones"),
    "mode.angular_per_s": ("rad/s", "their angular frequency, with their loss"),
    "mode.pattern": ("1/sqrt(kg)", "how far each of them moves each pattern; modal mass 1 kg"),
    "board.outline_m": ("m", "the corners of the board's outline, counterclockwise"),
    "along.arc_m": ("m", "where on its bridge each point lies that is pulled along the strings"),
    "along.first": ("1", "first point of each run of these (one bridge), and one past the end"),
    "along.point": ("1", "the four of these points that a string pulls along itself"),
    "along.point_weight": ("1", "and how much of its pull each of them gets"),
    "along.weight": ("1", "a point's share in each pattern along the strings, slow patterns first"),
    "along.layers": ("1", "how many patterns along the strings each layer takes, the first ones"),
    "mode.along": ("1/sqrt(kg)", "how far each stepped mode moves each pattern along the strings"),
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
    "air.absorb_per_m": ("1/m", "the pressure's loss for each metre of a straight way"),
    "air.floor_m": ("m", "z of the floor"),
    "wall.corner": ("m", "the walls: a corner and two sides each; the board first, the lid last"),
    "wall.cut": ("1", "1: the wall has the outline's form, not the whole rectangle's"),
    "outline.corner": ("m", "convex polygons in the board's rectangle: hull, bites, pieces"),
    "outline.corners": ("1", "how many corners each of them has"),
    "outline.bites": ("1", "how many bites there are"),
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
_ALONG = "along_"  # so begin a band's and a grid's names for the pulls along the strings


def _meaning(arrays: dict[str, np.ndarray], fixed: dict[str, tuple[str, str]]) -> dict[str, Any]:
    """What each array means: fixed, or by the last part of its name."""
    out = {}
    for name in arrays:
        group, _, last = name.partition(".")
        if name in fixed:
            out[name] = fixed[name]
        elif group.startswith("source"):
            out[name] = ("m, 1", "point sources: place, and direction of the dipole")
        elif group == "kind":
            out[name] = ("1", "Re A, Im A, Re B, Im B: the signal is A p - B U . u")
        else:
            known = _BAND if group.startswith("band") else _GRID
            unit, meaning = known[last.removeprefix(_ALONG)]
            out[name] = (unit, "along the strings: " * last.startswith(_ALONG) + meaning)
    return out


def _both(live_sha256: str, sides_m: tuple[float, float]) -> dict[str, np.ndarray]:
    """The arrays that both files begin with."""
    return {
        "microphones.version": np.array([VERSION]),
        "microphones.board": np.frombuffer(bytes.fromhex(live_sha256), np.uint8),
        "board.size_m": np.array(sides_m),
    }


@dataclasses.dataclass(frozen=True)
class Along:
    """The pulls along the strings, for a body whose table has them: where they act, and the
    patterns there."""

    points: patterns.Points  # S rows
    found: patterns.Patterns

    @classmethod
    def of(cls, board: shapes.Shapes, points: patterns.Points) -> Along | None:
        """points: the live board's. None for a body whose table does not have that direction."""
        if board.along is None:
            return None
        there = points.along()
        limits = patterns.ALONG_MISS_DB
        return cls(there, patterns.find(there, board.along, board.freq_hz, limits))

    def recipe(self) -> dict[str, Any]:
        """What the choice of its patterns goes by."""
        return {
            "miss_db": list(patterns.ALONG_MISS_DB),
            "layers_to_hz": list(ALONG_LAYERS_TO_HZ),
        }


def board_recipe(
    board: shapes.Shapes, live_sha256: str, along: Along | None = None
) -> dict[str, Any]:
    """What the board's file is made from."""
    third = {} if along is None else {"along": along.recipe()}
    return third | {
        "generator": GENERATOR,
        "live_board_sha256": live_sha256,
        "shapes_sha256": board.sha256,
        "patterns": {"edges_hz": list(patterns.EDGES_HZ), "miss_db": list(patterns.MISS_DB)},
        "layers_to_hz": list(LAYERS_TO_HZ),
        "stepped_to_hz": air.stepped_to_hz(air.grids_of(board)),
        "bands": [dataclasses.asdict(b) for b in bands.bands_of(board).values()],
        "trial_places_m": bands.trial_places(board.face.sides_m).tolist(),
    }


def _along_strings(
    board: shapes.Shapes, along: Along, stepped: int, to_hz: float
) -> dict[str, np.ndarray]:
    """The board's file's arrays for the pulls along the strings (overview). stepped: how many modes
    are stepped one by one. to_hz: up to where their patterns have a row for each of these modes."""
    points, found = along.points, along.found
    arrays = {
        "along.arc_m": points.arc_m,
        "along.first": points.first.astype(float),
        "along.point": points.four.astype(float),
        "along.point_weight": points.share,
        "along.weight": found.weight,
        "along.layers": np.array([float(found.upto(f, BLOCK)) for f in ALONG_LAYERS_TO_HZ]),
        "mode.along": found.motion[: found.upto(to_hz, BLOCK), :stepped].T,
    }
    for number, band in bands.bands_of(board).items():
        arrays |= bands.work_out(board, found, band).of_patterns(f"band{number}.{_ALONG}")
    return arrays


def board_file(
    board: shapes.Shapes,
    points: patterns.Points,
    found: patterns.Patterns,
    live_sha256: str,
    along: Along | None = None,
) -> mode_table.ModeTable:
    """The board's file (overview). found: the points' patterns (patterns.find()). along: the pulls
    along the strings, if the file is to have them.

    Raises MicsError if the board's modes do not reach 14 kHz."""
    grids = air.grids_of(board)
    stepped = int(np.searchsorted(board.freq_hz, air.stepped_to_hz(grids)))
    low = found.upto(air.patterns_to_hz(grids), BLOCK)
    arrays = _both(live_sha256, board.face.sides_m) | {
        "point.arc_m": points.arc_m,
        "run.first": points.first.astype(float),
        "pattern.weight": found.weight,
        "string.point": points.four.astype(float),
        "string.point_weight": points.share,
        "layer.patterns": np.array([float(found.upto(f, TILE)) for f in LAYERS_TO_HZ]),
        "mode.decay_per_s": board.decay_per_s[:stepped],
        "mode.angular_per_s": board.damped_per_s[:stepped],
        "mode.pattern": found.motion[:low, :stepped].T,
    }
    if board.outline_m is not None:
        arrays["board.outline_m"] = board.outline_m
    for number, band in bands.bands_of(board).items():
        arrays |= bands.work_out(board, found, band).arrays(number)
    if along is not None:
        arrays |= _along_strings(board, along, stepped, air.patterns_to_hz(grids))
    recipe = board_recipe(board, live_sha256, along)
    return mode_table.ModeTable(arrays, _meaning(arrays, _BOARD), recipe)


def air_recipe(
    board: shapes.Shapes, around: fields.Fields, live_sha256: str, along: Along | None = None
) -> dict[str, Any]:
    """What the air's file is made from."""
    third = {} if along is None else {"along": along.recipe()}
    return third | {
        "generator": GENERATOR,
        "live_board_sha256": live_sha256,
        "shapes_sha256": board.sha256,
        "fields_sha256": around.sha256,
        "lid": around.lid,
        "patterns": {"edges_hz": list(patterns.EDGES_HZ), "miss_db": list(patterns.MISS_DB)},
        "grids": [dataclasses.asdict(g) for g in air.grids_of(board)],
        "outline_within_m": case.WITHIN_M if board.outline_m is not None else None,
    }


def air_file(
    board: shapes.Shapes,
    found: patterns.Patterns,
    around: fields.Fields,
    live_sha256: str,
    along: Along | None = None,
) -> mode_table.ModeTable:
    """The air's file for one state of the lid (overview). found and along: as board_file()'s.

    Raises MicsError if the sound around the piano was worked out for another board's outline or
    another floor, or not at every frequency."""
    if around.floor_m != case.FLOOR_M:
        raise MicsError(f"the air's floor lies at {around.floor_m} m, the case's at {case.FLOOR_M}")
    sets, grids = air.SourceSets(), air.grids_of(board)
    third = None if along is None else along.found
    answers = [air.work_out(board, found, around, grid, sets, third) for grid in grids]
    freq = [band.freq_hz for band in bands.bands_of(board).values()]
    freq += [grid.numbers * grid.step_hz for grid in grids]
    arrays = _both(live_sha256, board.face.sides_m) | {
        "air.sound_m_s": np.array([around.sound_m_s]),
        # The loss does not change with the frequency from 300 Hz on: the last one is that of all
        # that lies above.
        "air.absorb_per_m": np.array([around.solutions[-1].loss_per_m]),
        "air.floor_m": np.array([around.floor_m]),
    }
    arrays |= case.case_of(around.lid, board.face.sides_m, board.outline_m).arrays()
    arrays |= {f"source{number}": source for number, source in enumerate(sets.sets)}
    for number, answer in enumerate(answers):
        arrays |= answer.arrays(number)
    arrays |= kinds.table(np.concatenate(freq))
    recipe = air_recipe(board, around, live_sha256, along)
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


def read_live_table(path: Path, board: shapes.Shapes) -> tuple[patterns.Points, str]:
    """The points of a live board's table, and its SHA-256.

    Raises MicsError if it is no such table, or one of another board than the shapes."""
    try:
        live = mode_table.read(path)
        points = patterns.Points.of_live_table(live.arrays)
    except (mode_table.TableError, KeyError, OSError) as e:
        raise MicsError(f"{path}: {e}") from e
    if not same_board(live.recipe.get("full_board"), board.about):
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

    board = body.read(a.body) if a.shapes is None else shapes.read(a.shapes)
    points, sha256 = read_live_table(a.live, board)
    found = patterns.find(points, board.strings, board.freq_hz)
    along = Along.of(board, points)
    say(
        f"{len(board.freq_hz)} modes, {len(points.arc_m)} points, {found.count} patterns"
        + ("" if along is None else f"; along the strings {along.found.count} more")
    )
    # Each file is written before the next is made: they are hundreds of megabytes.
    make_once(
        "",
        board_recipe(board, sha256, along),
        lambda: board_file(board, points, found, sha256, along),
    )
    for path in a.fields:
        around = fields.read(path)
        make_once(
            f"-{around.lid}",
            air_recipe(board, around, sha256, along),
            lambda around=around: air_file(board, found, around, sha256, along),
        )


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir", type=Path, help="where the files go")
    of_board = ap.add_mutually_exclusive_group(required=True)
    of_board.add_argument("--shapes", type=Path, help="the shapes of a plate's modes")
    of_board.add_argument("--body", type=Path, help="the table of a computed board")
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
