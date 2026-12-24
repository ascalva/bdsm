# -- FEM / Board table: the full soundboard as the engine reads it, one place for every string -----
# OBJECT:    the mode table of the soundboard with its bridges: its modes up to a frequency, how
#            each moves the landing point of each of the piano's strings, what it sends to each
#            microphone, and how much the landing points give at rest; and the command for it.
# INVARIANT: nothing in the table depends on a sample rate; its modes are complete up to
#            mode.complete_to_hz; equal recipes give one file name, and a file that is there is not
#            computed again.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_a_small_board_table; structural (the
#            file is named by the recipe's hash).
# SEE:       bridged_board.py (the board); near_field.py (the microphones); mode_table.py (the
#            file); ADR-0004 (the decision for this board, its question 1: each string its own
#            place).
"""Computes the soundboard with its bridges and writes the engine's table of it.

    uv run python -m pmtools.fem.board_table DIR [--plate thick|thin] [--foot held|sliding]
                                             [--cap-hz HZ] [--basis X] [--along] [--again]

DIR/board-<plate>-<foot>-<kHz>k-<hash>.pmt is the table, and the .json beside it says what is in it
and what it was computed from. For the thick board up to 21.6 kHz, what a sample rate of 48 kHz can
carry, that takes about ten minutes, 13 GB of memory and all of the processor.

Where the strings land
----------------------
A key's landing point is board_standin.py's: x from the length of its strings, y from its number.
Its two or three strings lie side by side, 4 mm apart in y, around that point; string 0 is the one
nearest the bass. Each lands where the bridge's line has its y. (The bridge is a smooth curve. It
passes by the landing points as far as they scatter, 2 to 3 mm; bridge_beam.py.)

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

What the engine works out by itself
-----------------------------------
All that depends on the sample rate: which modes it carries, how it steps them, the corrections for
its stepping, and the spring that stands for the modes above its limit, from port.compliance less
what the carried modes hold of it (ADR-0004 3.3).
"""

from __future__ import annotations

import argparse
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

from pmtools.fem import mode_table
from pmtools.fem.board_standin import (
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
from pmtools.fem.bridged_board import BridgedBoard, BridgedBoardSpec
from pmtools.fem.near_field import mic_weights

GENERATOR = "pmtools.fem.board_table 1"  # raise the number when the same recipe gives other numbers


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

    def recipe(self) -> dict[str, Any]:
        """Every value above, and those inside, as JSON can hold them."""
        return {"generator": GENERATOR, **dataclasses.asdict(self)}

    def file_name(self) -> str:
        """The table's name: what it is, for people, and the start of its recipe's hash."""
        plate = "thin" if self.board.shear is None else "thick"
        foot = "held" if self.board.foot_held else "sliding"
        digest = mode_table.recipe_hash(self.recipe())[:12]
        return f"board-{plate}-{foot}-{self.board.cap_hz / 1000.0:g}k-{digest}.pmt"


@dataclass(frozen=True)
class Landings:
    """Where the strings land: one entry per string, from A0's first to C8's last."""

    note: np.ndarray  # MIDI, 21 to 108
    unison: np.ndarray  # which of its key's strings, from the bass side
    bridge: np.ndarray  # 0 bass, 1 treble
    arc_m: np.ndarray  # along its bridge
    place_m: np.ndarray  # (strings, 2): x and y on the board


def landings(spec: BoardTableSpec, board: BridgedBoard) -> Landings:
    """The strings' landing points on that board's bridges (overview)."""
    layout = spec.board.layout
    keys = landing_points(spec.board.plate, layout, np.array(spec.length_m))
    rows = []
    for k in range(NUM_NOTES):
        bridge = 0 if LOWEST_NOTE + k < layout.first_treble_note else 1
        curve = board.curves[bridge]
        for u in range(spec.strings[k]):
            y = keys[k, 1] + spec.spacing_m * (u - 0.5 * (spec.strings[k] - 1))
            arc = float(curve.arc_at(y))
            x_on, y_on = curve.place(np.array([arc]))
            rows.append((LOWEST_NOTE + k, u, bridge, arc, float(x_on[0]), float(y_on[0])))
    note, unison, bridge, arc, x, y = (np.array(c) for c in zip(*rows, strict=True))
    return Landings(note, unison, bridge, arc, np.stack([x, y], axis=1))


def _rows_of_strings(spec: BoardTableSpec, board: BridgedBoard, at: Landings) -> np.ndarray:
    """The strings' rows on the board's coordinates: every string's vertical one, then every
    string's across, then along if it is wanted."""
    axes = 3 if spec.along else 2
    count = len(at.note)
    out = np.empty((axes * count, board.coordinates))
    for bridge in range(2):
        here = np.flatnonzero(at.bridge == bridge)
        for axis, rows in enumerate(board.cap_rows(bridge, at.arc_m[here])[:axes]):
            out[axis * count + here] = rows
    return out


def _rows_of_segments(spec: BoardTableSpec, board: BridgedBoard) -> np.ndarray:
    """The rows of the simplified board's 16 segments on these bridges: the cap's mean motion over
    each segment's stretch, all vertical ones first, then all across."""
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
        vertical, across, _ = board.cap_rows(bridge, 0.5 * (s0 + s1) + 0.5 * (s1 - s0) * g)
        out[k] = 0.5 * w @ vertical
        out[len(segs) + k] = 0.5 * w @ across
    return out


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
    "string.arc_m": ("m", "how far along its bridge it lands, from the bass end"),
    "string.place_m": ("m", "the landing point on the board: x along the strings, y toward C8"),
    "port.weight": ("1", "motion of a string's place per mode's coordinate: vertical rows, across"),
    "port.compliance": ("m/N", "how far a row's place moves at rest when a row is pushed with 1 N"),
    "segment.weight": ("1", "the same weights for the simplified board's segments, line averages"),
    "mic.place_m": ("m", "each microphone: x, y from the board's centre, z along its normal"),
    "mic.distance_m": ("m", "its distance from the centre: divided by the speed of sound, a delay"),
    "mic.acceleration": ("Pa s^2/m", "pressure per acceleration of the mode's coordinate"),
    "mic.velocity": ("Pa s/m", "pressure per velocity of the mode's coordinate"),
}


def make_table(
    spec: BoardTableSpec, say: Callable[[str], None] = lambda _: None
) -> mode_table.ModeTable:
    """Computes the board of spec and puts its table together. say gets a line before each part."""
    say("adding up the energies of plate and bridges")
    board = BridgedBoard(spec.board, np.array(spec.length_m))
    at = landings(spec, board)
    rows = _rows_of_strings(spec, board, at)
    seg_rows = _rows_of_segments(spec, board)
    say(f"static compliance at {len(rows)} rows, {board.coordinates} coordinates")
    compliance = board.static_compliance(rows)
    say("solving for the modes")
    modes = board.modes()
    say(f"{modes.count} modes; the microphones")
    accel, vel = mic_weights(
        board.plate,
        modes.shapes[: board.plate.count],
        modes.freq_hz,
        spec.mics,
        spec.air_density_kg_m3,
        spec.sound_speed_m_s,
    )
    mics = np.array([[m.dx_m, m.dy_m, m.z_m] for m in spec.mics])
    arrays = {
        "mode.complete_to_hz": np.array([spec.board.cap_hz]),
        "mode.freq_hz": modes.freq_hz,
        "mode.decay_per_s": modes.decay_per_s,
        "mode.mass_kg": np.ones(modes.count),
        "mode.role": np.zeros(modes.count, dtype=np.uint8),
        "mode.bridge_share": modes.bridge_share,
        "string.note": at.note.astype(np.uint8),
        "string.unison": at.unison.astype(np.uint8),
        "string.bridge": at.bridge.astype(np.uint8),
        "string.arc_m": at.arc_m,
        "string.place_m": at.place_m,
        "port.weight": rows @ modes.shapes,
        "port.compliance": compliance,
        "segment.weight": seg_rows @ modes.shapes,
        "mic.place_m": mics,
        "mic.distance_m": np.sqrt((mics**2).sum(axis=1)),
        "mic.acceleration": accel,
        "mic.velocity": vel,
    }
    return mode_table.ModeTable(arrays=arrays, meaning=dict(_MEANING), recipe=spec.recipe())


# ==================================================================================================
# The command
# ==================================================================================================


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir", type=Path, help="where the table goes")
    ap.add_argument("--plate", choices=("thick", "thin"), default="thick")
    ap.add_argument("--foot", choices=("held", "sliding"), default="held", help="the glue line")
    ap.add_argument(
        "--cap-hz",
        type=float,
        default=21600.0,
        help="the modes go up to here (lower: a stiffer board, only to try things out)",
    )
    ap.add_argument("--basis", type=float, help="the plate's functions go up to this many caps")
    ap.add_argument("--along", action="store_true", help="the strings' own direction as well")
    ap.add_argument("--again", action="store_true", help="compute it even if it is there")
    a = ap.parse_args(argv)
    board = BridgedBoardSpec(foot_held=a.foot == "held", cap_hz=a.cap_hz, basis_over_cap=a.basis)
    if a.plate == "thin":
        board = dataclasses.replace(board, shear=None)
    spec = BoardTableSpec(board=board, along=a.along)
    path = a.dir / spec.file_name()
    if path.exists() and path.with_suffix(".json").exists() and not a.again:
        print(f"{path} is there already")
        return 0
    start = time.monotonic()

    def say(line: str) -> None:
        print(f"{time.monotonic() - start:7.1f} s  {line}", flush=True)

    table = make_table(spec, say)
    digest = mode_table.write(path, table)
    size = path.stat().st_size / 1e6
    say(f"wrote {path}: {len(table['mode.freq_hz'])} modes, {size:.1f} MB, sha256 {digest[:12]}")
    low = table["mode.freq_hz"][0]
    t60 = 3.0 * math.log(10.0) / table["mode.decay_per_s"][0]
    say(f"the lowest mode: {low:.1f} Hz, 60 dB in {t60:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
