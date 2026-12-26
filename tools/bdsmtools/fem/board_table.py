# -- FEM / Board table: the full soundboard as the engine reads it, one place for every string -----
# OBJECT:    the mode table of the soundboard with its bridges: its modes up to a frequency, how
#            each moves the landing point of each of the piano's strings, what it sends to each
#            microphone, and how much the landing points give at rest; and the command for it.
# INVARIANT: nothing in the table depends on a sample rate; its modes are complete up to
#            mode.complete_to_hz; equal recipes give one file name, and a file that is there is not
#            computed again.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_a_table_holds_its_boards_own_numbers and
#            test_a_small_board_table; structural (the file is named by the recipe's hash).
# SEE:       bridged_board.py (the board); near_field.py (the microphones); mode_table.py (the
#            file); bdsmtools.air.fold (the air on the board); ADR-0004 (the decision for this
#            board, its question 1: each string its own place); ADR-0008 (its air).
"""Computes the soundboard with its bridges and writes the engine's table of it.

    uv run python -m bdsmtools.fem.board_table DIR [--plate thick|thin]
                                             [--foot glued|held|sliding]
                                             [--strings FILE] [--treble-from NOTE]
                                             [--bridges BASS TREBLE]
                                             [--cap-hz HZ] [--basis X] [--along] [--again]
                                             [--air FOLDER [--lid open|half|off]] [--shapes]

DIR/board-<plate>-<foot>-<kHz>k-<hash>.bdsmt is the table, and the .json beside it says what is in
it and what it was computed from. For the thick board up to 21.6 kHz, what a sample rate of 48 kHz
can carry, that takes about ten minutes, 13 GB of memory and all of the processor.

Where the strings land
----------------------
A key's landing point is board_standin.py's: x from the length of its strings, y from its number.
There the strings end, each at the front one of its two bridge pins, and the bridge's middle line
runs 9 mm behind (bridged_board.py). A key's two or three strings lie side by side, 4 mm apart in y,
around the landing point; string 0 is the one nearest the bass. Each lies where the bridge's line
has its y. (The bridge is a smooth curve. It passes by as far as the landing points scatter, so the
front pins are 2 to 3 mm off them; bridge_beam.py.) The strings are the engine's own. Another
piano's come from a file (--strings), and with them the first key on its treble bridge
(--treble-from): both bridges then take other lines. --bridges gives the bridges other sizes, width
by height in millimetres; a concert grand's (ADR-0004 4.6) are --bridges 31.5x52 31.5x38.

Each string has a place of its own because a bridge is not one rigid piece. From a few hundred hertz
on, keys that lie some ten apart feel different motions of it. From 4 kHz on neighbors do, and at
the top even the strings of one key, 8 mm from end to end (ADR-0004 4.6).

A place has two rows in the table, and three with --along:

    vertical    the cap's motion along z, away from the strings
    across      its motion in the plane of the board at a right angle to the strings, toward C8
    along       its motion along the strings, away from the agraffe

The rows stand in this order, all strings' vertical motions first. A string that pushes the bridge
with a force f along such a direction drives mode n with (row's weight for n) x f, and the mode
moves the string's end by (the same weight) x (the mode's coordinate). That is the same number both
ways, so a coupling made of these rows can neither make energy nor lose any.

With its air
------------
Without --air the board moves in empty space. With it, the table holds the modes of the board and
the air that hangs on it, for one state of the lid: open on its long stick, half open on the short
one, or taken off. Below 1 kHz they take the place of the board's own modes, a third more of them,
and the higher modes become a little heavier (bdsmtools.air.fold says how, ADR-0008 why). All arrays
stay what they are, so the engine sees no difference in kind. What changes is the number of modes,
mode.freq_hz and mode.decay_per_s, the weights at every row and for the microphones, and two more:

    mode.bridge_share   becomes an estimate (fold.Folded.shares())
    port.compliance     becomes the board's give at rest and a little more: as much more as the new
                        modes hold than those that they replace. What the engine finds when it takes
                        the modes' part away is then the board's own spring, as without air
                        (make_table() looks after that each time)

FOLDER holds what the air answers to a moving board: air-open.bdsmt, which says how much of the
board's measured loss is sound, and the file for the lid. They are computed outside the repository
until its solver comes (with the microphones of ADR-0007), 200 MB each. So a table with air cannot
be made again from the repository alone. Its recipe names both files by their SHA-256, and a table
made with other ones has another name. Nor does the same recipe give the same bytes on every
machine: the folding ends a search at slightly different modes, whose sum is as good. Who means one
table with air names the SHA-256 of the file itself, which the command prints.

The shapes of the modes
-----------------------
The engine's table says how a mode moves the strings' places, and not how it moves the rest of the
board. The live microphones want that too (bdsmtools.mics). With --shapes the command writes a
second file beside the table, NAME-shapes.bdsmt, with the shape of every mode as the air hears it
(mics/shapes.py). It is 400 MB large, and no engine reads it. If the table is there already and its
shapes are not, the board is computed again for the shapes alone and the table stays as it is.

What the engine works out by itself
-----------------------------------
All that depends on the sample rate: which modes it carries, how it steps them, the corrections for
its stepping, and the spring that stands for the modes above its limit, from port.compliance less
what the carried modes hold of it (ADR-0004 3.3).
"""

from __future__ import annotations

import argparse
import csv
import dataclasses
import math
import sys
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np
from numpy.polynomial.legendre import leggauss

from bdsmtools.air import answers, fold
from bdsmtools.fem import mode_table
from bdsmtools.fem.board_standin import (
    AIR_DENSITY_KG_M3,
    DEFAULT_MICS,
    LOWEST_NOTE,
    NUM_NOTES,
    SOUND_SPEED_M_S,
    MicSpec,
    default_lengths,
    default_unisons,
    landing_points,
    segments,
)
from bdsmtools.fem.bridge_beam import BridgeCurve, Section
from bdsmtools.fem.bridged_board import BridgedBoard, BridgedBoardSpec, Pins, bridge_curves
from bdsmtools.fem.near_field import mic_weights
from bdsmtools.fem.plate_functions import PlateFunctions
from bdsmtools.mics import shapes

GENERATOR = (
    "bdsmtools.fem.board_table 1"  # raise the number when the same recipe gives other numbers
)

# How the air is folded into this board's modes. The plate stands for a real board with its ribs and
# is much stiffer than its wood (ADR-0012, Appendix D), hence the limit on what it radiates.
PLATE_FOLD = fold.FoldSpec(limit=fold.RadiationLimit())


@dataclass(frozen=True)
class AirSpec:
    """The air in a table, as its recipe has it: which answers of the air were used, and how."""

    lid: str  # the state of the lid that the table is for (answers.OPEN_LIDS)
    answers_sha256: str  # of that lid's file
    open_sha256: str  # of the file for the lid on its long stick, in which the loss was measured
    folding: fold.FoldSpec = PLATE_FOLD
    generator: str = fold.GENERATOR


@dataclass(frozen=True)
class AirAnswers:
    """The two files behind an AirSpec, read."""

    lid: answers.Answers  # for the lid that the table is for
    in_the_open: answers.Answers  # for the open lid; the same object if that is the one

    @classmethod
    def read(cls, folder: Path, lid: str) -> AirAnswers:
        """Both from a folder; raises answers.AirError, which says what is missing."""
        in_the_open = answers.read(folder, "open")
        return cls(in_the_open if lid == "open" else answers.read(folder, lid), in_the_open)

    def spec(self) -> AirSpec:
        """What a recipe says of them."""
        return AirSpec(self.lid.lid, self.lid.sha256, self.in_the_open.sha256, folding=PLATE_FOLD)


@dataclass(frozen=True)
class BoardTableSpec:
    """The recipe of a table: the board, the strings on it, and the microphones."""

    board: BridgedBoardSpec = field(default_factory=BridgedBoardSpec)
    length_m: tuple[float, ...] = field(default_factory=lambda: tuple(default_lengths().tolist()))
    strings: tuple[int, ...] = field(default_factory=lambda: tuple(default_unisons().tolist()))
    spacing_m: float = 0.004  # between the strings of a key, in y (an estimate)
    mics: tuple[MicSpec, ...] = DEFAULT_MICS
    air_density_kg_m3: float = AIR_DENSITY_KG_M3
    sound_speed_m_s: float = SOUND_SPEED_M_S
    along: bool = False  # the third row of each string too
    air: AirSpec | None = None  # None: the board in empty space

    def recipe(self) -> dict[str, Any]:
        """Every value above, and those inside, as JSON can hold them. A table without air does not
        mention it, so that it keeps the name that it had before there was any."""
        out = {"generator": GENERATOR, **dataclasses.asdict(self)}
        if self.air is None:
            del out["air"]
        return out

    def file_name(self) -> str:
        """The table's name: what it is, for people, and the start of its recipe's hash."""
        plate = "thin" if self.board.shear is None else "thick"
        air = "" if self.air is None else f"-air-{self.air.lid}"
        digest = mode_table.recipe_hash(self.recipe())[:12]
        name = f"{plate}-{self.board.foot}{air}-{self.board.cap_hz / 1000.0:g}k"
        return f"board-{name}-{digest}.bdsmt"


@dataclass(frozen=True)
class Landings:
    """Where the strings land: one entry per string, from A0's first to C8's last."""

    note: np.ndarray  # MIDI, 21 to 108
    unison: np.ndarray  # which of its key's strings, from the bass side
    bridge: np.ndarray  # 0 bass, 1 treble
    arc_m: np.ndarray  # along its bridge, where it crosses the middle line
    place_m: np.ndarray  # (strings, 2): x and y on the board, of its front pin


def landings(spec: BoardTableSpec, curves: list[BridgeCurve]) -> Landings:
    """The strings' places on the two bridges, whose lines the curves are (overview)."""
    layout = spec.board.layout
    keys = landing_points(spec.board.plate, layout, np.array(spec.length_m))
    rows = []
    for k in range(NUM_NOTES):
        bridge = 0 if LOWEST_NOTE + k < layout.first_treble_note else 1
        curve = curves[bridge]
        for u in range(spec.strings[k]):
            y = keys[k, 1] + spec.spacing_m * (u - 0.5 * (spec.strings[k] - 1))
            arc = float(curve.arc_at(y))
            x_on, y_on = curve.place(np.array([arc]))
            rows.append((LOWEST_NOTE + k, u, bridge, arc, float(x_on[0]), float(y_on[0])))
    note, unison, bridge, arc, x, y = (np.array(c) for c in zip(*rows, strict=True))
    front = np.stack([x, y], axis=1) - spec.board.pins.ahead_m * np.array(layout.string_dir)
    return Landings(note, unison, bridge, arc, front)


def _pins(spec: BoardTableSpec, at: Landings) -> list[Pins]:
    """The bridge pins, bass bridge first: two for each string, before the middle and behind it."""
    ahead = spec.board.pins.ahead_m
    out = []
    for bridge in range(2):
        arc = at.arc_m[at.bridge == bridge]
        out.append(
            Pins(
                arc_m=np.concatenate([arc, arc]),
                ahead_m=np.repeat([ahead, -ahead], len(arc)),
                mass_kg=np.full(2 * len(arc), spec.board.pins.mass_kg(bridge, spec.board.wood)),
            )
        )
    return out


def _rows_of_strings(spec: BoardTableSpec, board: BridgedBoard, at: Landings) -> np.ndarray:
    """The strings' rows on the board's coordinates: every string's vertical one, then every
    string's across, then along if it is wanted."""
    axes = 3 if spec.along else 2
    count = len(at.note)
    out = np.empty((axes * count, board.coordinates))
    for bridge in range(2):
        here = np.flatnonzero(at.bridge == bridge)
        rows = board.cap_rows(bridge, at.arc_m[here], spec.board.pins.ahead_m)
        for axis in range(axes):
            out[axis * count + here] = rows[axis]
    return out


def board_of(spec: BoardTableSpec) -> tuple[BridgedBoard, Landings, np.ndarray]:
    """The board of spec with its bridge pins, the strings' places on it, and their rows on its
    coordinates as the table has them. For make_table(), and for whoever wants to ask the very same
    board something else."""
    lengths = np.array(spec.length_m)
    at = landings(spec, bridge_curves(spec.board, lengths))
    board = BridgedBoard(spec.board, lengths, pins=_pins(spec, at))
    return board, at, _rows_of_strings(spec, board, at)


def _rows_of_segments(spec: BoardTableSpec, board: BridgedBoard) -> np.ndarray:
    """The rows of the simplified board's 16 segments on these bridges: the mean motion of the cap
    where strings press on it, over each segment's stretch, all vertical ones first, then all
    across."""
    segs, _ = segments(
        spec.board.plate, spec.board.layout, np.array(spec.length_m), np.array(spec.strings)
    )
    g, w = leggauss(64)
    out = np.empty((2 * len(segs), board.coordinates))
    for k, seg in enumerate(segs):
        bridge = 0 if seg.bridge == "bass" else 1
        # A segment is a piece of the polyline through the landing points; the bridge's line has the
        # piece between the same two y.
        s0, s1 = board.curves[bridge].arc_at(seg.polyline[[0, -1], 1])
        points = 0.5 * (s0 + s1) + 0.5 * (s1 - s0) * g
        vertical, across, _ = board.cap_rows(bridge, points, spec.board.pins.ahead_m)
        out[k] = 0.5 * w @ vertical
        out[len(segs) + k] = 0.5 * w @ across
    return out


def face_of(plate: PlateFunctions, shapes: np.ndarray) -> fold.Face:
    """The modes' motion up and down as sums of the air's patterns, sin(i pi x / a) sin(j pi y / b):
    the plate's functions are these, each with its share W of deflection. Two functions with the
    same i and j (a thick plate has a bending and two shearing ones of each) become one pattern."""
    moving = np.flatnonzero(plate.amp_w)
    pairs = np.stack([plate.i[moving], plate.j[moving]], axis=1)
    pairs, at = np.unique(pairs, axis=0, return_inverse=True)
    amount = np.zeros((len(pairs), shapes.shape[1]))
    np.add.at(amount, at.ravel(), plate.amp_w[moving, None] * shapes[moving])
    return fold.Face(pairs, (plate.length_x_m, plate.width_y_m), amount)


def spring_below(compliance: np.ndarray, weight: np.ndarray, freq_hz: np.ndarray) -> np.ndarray:
    """What the modes leave of the rows' give at rest [m/N], for modes of 1 kg: the spring that the
    engine puts in the place of the modes above the table (ADR-0004 3.3)."""
    held = weight / (2.0 * math.pi * freq_hz)
    return compliance - held @ held.T


# What each array of the table means: name, unit, meaning.
_MEANING = {
    "mode.complete_to_hz": ("Hz", "one number: every mode below it is in the table"),
    "mode.freq_hz": ("Hz", "a mode's frequency without its loss, ascending"),
    "mode.decay_per_s": ("1/s", "sigma: the mode dies away as exp(-sigma t)"),
    "mode.mass_kg": ("kg", "modal mass; the weights below belong to it"),
    "mode.role": ("1", "0: its level is exact at resonance, above 16 kHz at rest; 1: at rest"),
    "mode.bridge_share": ("1", "the bridges' part of the mode's strain energy"),
    "string.note": ("MIDI", "the key of each string, from A0 = 21"),
    "string.unison": ("1", "which of its key's strings it is, 0 nearest the bass"),
    "string.bridge": ("1", "0 the bass bridge, 1 the treble bridge"),
    "string.arc_m": ("m", "where it crosses its bridge's middle line, from the bass end"),
    "string.place_m": ("m", "where it ends, at its front pin: x along the strings, y toward C8"),
    "port.weight": ("1", "motion of a string's place per mode's coordinate: vertical rows, across"),
    "port.compliance": ("m/N", "how far a row's place moves at rest when a row is pushed with 1 N"),
    "segment.weight": ("1", "the same weights for the simplified board's segments, line averages"),
    "mic.place_m": ("m", "each microphone: x, y from the board's centre, z along its normal"),
    "mic.distance_m": ("m", "its distance from the centre: divided by the speed of sound, a delay"),
    "mic.acceleration": ("Pa s^2/m", "pressure per acceleration of the mode's coordinate"),
    "mic.velocity": ("Pa s/m", "pressure per velocity of the mode's coordinate"),
}


def make_table(
    spec: BoardTableSpec,
    say: Callable[[str], None] = lambda _: None,
    air: AirAnswers | None = None,
    keep_shapes: Callable[[shapes.Shapes], None] | None = None,
) -> mode_table.ModeTable:
    """Computes the board of spec and puts its table together. say gets a line before each part.

    air: the answers that spec.air names; needed if it names any. keep_shapes gets the same modes
    with their shapes, for the microphones. Raises answers.AirError when the answers are not those,
    or not for this board, and fold.FoldError when the modes with air do not come out right."""
    named = None if spec.air is None else (spec.air.answers_sha256, spec.air.open_sha256)
    given = None if air is None else (air.lid.sha256, air.in_the_open.sha256)
    if named != given:
        raise answers.AirError("the air's answers are not the ones that the recipe names")
    say("adding up the energies of plate and bridges")
    board, at, rows = board_of(spec)
    seg_rows = _rows_of_segments(spec, board)
    say(f"static compliance at {len(rows)} rows, {board.coordinates} coordinates")
    compliance = board.static_compliance(rows)
    say("solving for the modes")
    modes = board.modes()
    freq, decay, share = modes.freq_hz, modes.decay_per_s, modes.bridge_share
    weight, seg_weight = rows @ modes.shapes, seg_rows @ modes.shapes
    on_plate = modes.shapes[: board.plate.count]
    if air is not None:
        say(f"{modes.count} modes; folding the air into them")
        folded = fold.fold(
            fold.Body(freq, decay, face_of(board.plate, on_plate), weight),
            air.lid,
            spec.air.folding,
            in_the_open=air.in_the_open,
            say=lambda line: say(f"    {line}"),
        )
        spring = spring_below(compliance, weight, freq)
        # The compliance first: it needs the rows of the bare modes.
        compliance = folded.compliance(compliance, weight)
        weight, seg_weight = folded.rows(weight), folded.rows(seg_weight)
        on_plate, share = folded.heard(on_plate), folded.shares(share)
        freq, decay = folded.freq_hz, folded.decay_per_s
        # The engine will find the spring of the board without its air, or there is no table.
        change = np.abs(spring_below(compliance, weight, freq) - spring).max()
        if not change < 1e-9 * np.abs(spring).max():
            raise fold.FoldError(f"the spring below the modes has changed by {change:.1e} m/N")
    if keep_shapes is not None:
        say(f"{len(freq)} modes; their shapes")
        up_and_across = weight[: 2 * len(at.note)]
        face = face_of(board.plate, on_plate)
        density = spec.air_density_kg_m3
        keep_shapes(shapes.Shapes(freq, decay, up_and_across, face, density, spec.recipe()))
    say(f"{len(freq)} modes; the microphones")
    accel, vel = mic_weights(
        board.plate,
        on_plate,
        freq,
        spec.mics,
        spec.air_density_kg_m3,
        spec.sound_speed_m_s,
    )
    mics = np.array([[m.dx_m, m.dy_m, m.z_m] for m in spec.mics])
    arrays = {
        "mode.complete_to_hz": np.array([spec.board.cap_hz]),
        "mode.freq_hz": freq,
        "mode.decay_per_s": decay,
        "mode.mass_kg": np.ones(len(freq)),
        "mode.role": np.zeros(len(freq), dtype=np.uint8),
        "mode.bridge_share": share,
        "string.note": at.note.astype(np.uint8),
        "string.unison": at.unison.astype(np.uint8),
        "string.bridge": at.bridge.astype(np.uint8),
        "string.arc_m": at.arc_m,
        "string.place_m": at.place_m,
        "port.weight": weight,
        "port.compliance": compliance,
        "segment.weight": seg_weight,
        "mic.place_m": mics,
        "mic.distance_m": np.sqrt((mics**2).sum(axis=1)),
        "mic.acceleration": accel,
        "mic.velocity": vel,
    }
    return mode_table.ModeTable(arrays=arrays, meaning=dict(_MEANING), recipe=spec.recipe())


# ==================================================================================================
# The command
# ==================================================================================================


def read_strings(path: Path) -> tuple[tuple[float, ...], tuple[int, ...]]:
    """A piano's strings from a file: the 88 speaking lengths [m], and the keys' numbers of strings.
    The file is a CSV table with a line of names first and then a line for each key, A0 first. Read
    are its columns key (1 to 88), L_mm and strings; others may stand there for people."""
    with path.open(newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    if [row["key"] for row in rows] != [str(k) for k in range(1, NUM_NOTES + 1)]:
        raise ValueError(f"{path}: not one line for each key, 1 to {NUM_NOTES}")
    lengths = tuple(float(row["L_mm"]) / 1000.0 for row in rows)
    counts = tuple(int(row["strings"]) for row in rows)
    if min(lengths) <= 0.0 or not {1, 2, 3}.issuperset(counts):
        raise ValueError(f"{path}: a string without a length, or a key without 1 to 3 strings")
    return lengths, counts


def is_there(path: Path) -> bool:
    """Whether a table and its description are there."""
    return path.exists() and path.with_suffix(".json").exists()


def section_mm(text: str) -> Section:
    """A bridge's section from the command line, its width and height in millimetres: "31.5x38"."""
    width, height = (float(mm) / 1000.0 for mm in text.split("x"))
    if min(width, height) <= 0.0:
        raise ValueError(f"a bridge of {text} mm")
    return Section(width_m=width, height_m=height)


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir", type=Path, help="where the table goes")
    ap.add_argument("--plate", choices=("thick", "thin"), default="thick")
    ap.add_argument(
        "--foot", choices=("glued", "held", "sliding"), default="glued", help="the glue line"
    )
    ap.add_argument("--strings", type=Path, help="another piano's strings, a CSV file")
    ap.add_argument(
        "--treble-from", type=int, metavar="NOTE", help="the first key on the treble bridge, MIDI"
    )
    ap.add_argument(
        "--bridges",
        nargs=2,
        type=section_mm,
        metavar=("BASS", "TREBLE"),
        help="the bridges' sizes, width x height in mm, such as 32x50 28x25 (the default)",
    )
    ap.add_argument(
        "--cap-hz",
        type=float,
        default=21600.0,
        help="the modes go up to here (lower: a stiffer board, only to try things out)",
    )
    ap.add_argument("--basis", type=float, help="the plate's functions go up to this many caps")
    ap.add_argument("--along", action="store_true", help="the strings' own direction as well")
    ap.add_argument("--again", action="store_true", help="compute it even if it is there")
    ap.add_argument("--air", type=Path, metavar="FOLDER", help="with the air: its answers are here")
    ap.add_argument("--lid", choices=answers.OPEN_LIDS, help="the lid's state (default: open)")
    ap.add_argument(
        "--shapes", action="store_true", help="the modes' shapes too, for the microphones"
    )
    a = ap.parse_args(argv)
    if a.lid is not None and a.air is None:
        ap.error("--lid needs --air: without its air the board knows no lid")
    board = BridgedBoardSpec(foot=a.foot, cap_hz=a.cap_hz, basis_over_cap=a.basis)
    if a.plate == "thin":
        board = dataclasses.replace(board, shear=None)
    if a.treble_from is not None:
        layout = dataclasses.replace(board.layout, first_treble_note=a.treble_from)
        board = dataclasses.replace(board, layout=layout)
    if a.bridges is not None:
        board = dataclasses.replace(board, bass=a.bridges[0], treble=a.bridges[1])
    air = None
    if a.air is not None:
        try:
            air = AirAnswers.read(a.air, a.lid or "open")
        except answers.AirError as e:
            print(e, file=sys.stderr)
            return 1
    spec = BoardTableSpec(board=board, along=a.along, air=None if air is None else air.spec())
    if a.strings is not None:
        lengths, counts = read_strings(a.strings)
        spec = dataclasses.replace(spec, length_m=lengths, strings=counts)
    path = a.dir / spec.file_name()
    shapes_path = path.with_name(f"{path.stem}-shapes.bdsmt")
    table_wanted = a.again or not is_there(path)
    shapes_wanted = a.shapes and (a.again or not is_there(shapes_path))
    if not table_wanted and not shapes_wanted:
        print(f"{path} is there already")
        return 0
    start = time.monotonic()

    def say(line: str) -> None:
        print(f"{time.monotonic() - start:7.1f} s  {line}", flush=True)

    def keep_shapes(of_modes: shapes.Shapes) -> None:
        digest = shapes.write(shapes_path, of_modes)
        say(f"wrote {shapes_path}, sha256 {digest[:12]}")

    try:
        table = make_table(spec, say, air, keep_shapes if shapes_wanted else None)
    except (answers.AirError, fold.FoldError) as e:
        print(e, file=sys.stderr)
        return 1
    if not table_wanted:
        # Another machine may have made it, and then its folding ended at modes that differ a little
        # from these (overview). Whoever names it by its SHA-256 means the one that is there.
        say(f"{path} was there already, and stays as it is")
        return 0
    digest = mode_table.write(path, table)
    size = path.stat().st_size / 1e6
    say(f"wrote {path}: {len(table['mode.freq_hz'])} modes, {size:.1f} MB, sha256 {digest[:12]}")
    low = table["mode.freq_hz"][0]
    t60 = 3.0 * math.log(10.0) / table["mode.decay_per_s"][0]
    say(f"the lowest mode: {low:.1f} Hz, 60 dB in {t60:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
