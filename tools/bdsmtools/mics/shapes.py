# -- Mics / Shapes: how a body's modes move its face and its bridges -------------------------------
# OBJECT:    the modes of a vibrating body as a microphone needs them: frequency, loss, how each
#            moves the ends of the strings, and how it moves the face that the air touches; and the
#            file that holds them.
# INVARIANT: every mode has a modal mass of 1 kg, so force in and motion out go by the same numbers.
#            What is read is what was written, bit for bit; a file that cannot be a body's modes is
#            refused with a sentence that says why.
# ENFORCED:  test: tests/python/test_mics_files.py.
# SEE:       fem/board_table.py (which writes the file, with --shapes); air/fold.py (Face, and what
#            "as the air hears it" means); ADR-0007 13 (what is made of it); make.py (who reads it).
"""A body's modes with their shapes, for the microphones.

The engine's table of a soundboard says how far each mode moves the places where the strings end.
For the strings that is all there is to know. A microphone wants more: the sound comes from the
whole face of the board. So this file holds each mode's shape as well, as a sum of sines over the
board's rectangle,

    w_m(x, y) = sum_n X_nm sin(i_n pi x / a) sin(j_n pi y / b)

    X_nm       how much of function n mode m holds [1/sqrt(kg)]
    i_n, j_n   the function's half-waves along x (the strings' direction) and along y
    a, b       the sides of the board [m]

The motion counts away from the strings, which is downwards in a piano: as the table counts it.

A mode answers a force of 1 N, as its shape passes it on, with the acceleration

    R_m(w) = -w^2 / (w_m^2 - w^2 + 2 i sigma_m w)      for a force e^(+i w t)

w_m its angular frequency without loss, sigma_m its decay rate. So a force f at a string's end r
moves mode m by V_rm R_m f, and the board's face there accelerates by X_nm V_rm R_m f in function n.

"As the air hears it"
---------------------
Two things differ from the bare board if the table has the air folded in (air/fold.py). The modes
are those of board and air together. And the plate stands for a board with ribs, which radiates less
than a flat plate that is as stiff; so what the air hears of the higher modes is a little weaker
than their motion. The shapes in the file have both in them (fold.Folded.heard()). The strings' ends
move as they do, unweakened.

The file
--------
A mode table's format (fem/mode_table.py):

    mode.freq_hz        (M)        ascending
    mode.decay_per_s    (M)
    port.weight         (2 S, M)   how far each mode moves each string's end: all strings up and
                                   down, then all across
    face.half_waves     (N, 2)     i_n and j_n
    face.sides_m        (2)        a and b
    face.amount         (N, 4 M)   X, as 32-bit floating point numbers kept as bytes
    air.density_kg_m3   (1)
    board.outline_m     (C, 2)     the board's outline, if it is not the rectangle itself
    port.along          (S, M)     how far each mode moves each string's end along the string, away
                                   from the hammers, if the body's table says so

A board with a bent side does not fill its rectangle. Then the functions are still those of the
rectangle, but they describe the motion inside the outline only: outside there is no board, and the
sum of the sines means nothing there, though it is small. (body.py makes the shapes of such a board
from its table, without a file of this kind.)

The amounts have 32 bits because there are so many: 9,359 functions by 10,143 modes for the full
soundboard, 380 MB. A 32-bit number is good to seven digits, and a microphone's response to three.
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.air.fold import Face
from bdsmtools.fem import mode_table

BASS_SIDE_M = 1e-3  # so near to y = 0 a corner counts as one of the straight bass side


class MicsError(ValueError):
    """What the microphones' files are to be made from is not there, not usable, or does not belong
    together."""


@dataclass(frozen=True)
class Shapes:
    """A body's modes with their shapes (overview), by ascending frequency, each of 1 kg."""

    freq_hz: np.ndarray  # (M) without loss
    decay_per_s: np.ndarray  # (M) sigma
    strings: np.ndarray  # (2 S, M) V: up and down, then across [1/sqrt(kg)]
    face: Face  # X, counted away from the strings; its amount may be in 32 bits
    air_density_kg_m3: float  # of the air that the face moves
    about: dict[str, Any] = field(default_factory=dict)  # the recipe of the body, for the record
    sha256: str = ""  # of the file it came from; empty if it came from none
    outline_m: np.ndarray | None = None  # (C, 2) the board's corners, counterclockwise, in the
    # frame of the rectangle; None if it fills the rectangle
    along: np.ndarray | None = None  # (S, M) V along the strings, away from the hammers
    # [1/sqrt(kg)]; None for a body whose table does not have that direction, such as a plate

    @property
    def damped_per_s(self) -> np.ndarray:
        """The angular frequency with which each mode really swings while it dies away [rad/s]."""
        return np.sqrt((2.0 * math.pi * self.freq_hz) ** 2 - self.decay_per_s**2)

    def response(self, freq_hz: np.ndarray) -> np.ndarray:
        """R (frequencies, modes): each mode's acceleration for a unit force on it (overview)."""
        w = 2.0 * math.pi * np.atleast_1d(freq_hz)[:, None]
        own = 2.0 * math.pi * self.freq_hz[None]
        return -w * w / (own**2 - w * w + 2j * self.decay_per_s[None] * w)


# What each array of the file means: name, unit, meaning.
_MEANING = {
    "mode.freq_hz": ("Hz", "a mode's frequency without its loss, ascending"),
    "mode.decay_per_s": ("1/s", "sigma: the mode dies away as exp(-sigma t)"),
    "port.weight": ("1/sqrt(kg)", "motion of the strings' ends per mode's coordinate, 1 kg each"),
    "face.half_waves": ("1", "each function's half-waves along x and along y"),
    "face.sides_m": ("m", "the rectangle of the functions, along x and along y"),
    "face.amount": ("1/sqrt(kg)", "32-bit numbers: how much of each function each mode holds"),
    "air.density_kg_m3": ("kg/m^3", "one number: the density of the air that the face moves"),
}
# What only some bodies have: the outline of a board that does not fill the rectangle, and the third
# direction of the strings' ends.
_OUTLINE = "board.outline_m"
_ALONG = "port.along"
_MORE_MEANING = {
    _OUTLINE: ("m", "the corners of the board's outline in the rectangle, counterclockwise"),
    _ALONG: ("1/sqrt(kg)", "motion of the strings' ends along the strings, away from the hammers"),
}


def write(path: Path, shapes: Shapes) -> str:
    """Writes the file; returns its SHA-256."""
    amount = np.ascontiguousarray(shapes.face.amount, dtype="<f4")
    arrays = {
        "mode.freq_hz": np.asarray(shapes.freq_hz, dtype=float),
        "mode.decay_per_s": np.asarray(shapes.decay_per_s, dtype=float),
        "port.weight": np.asarray(shapes.strings, dtype=float),
        "face.half_waves": np.asarray(shapes.face.half_waves, dtype=float),
        "face.sides_m": np.array(shapes.face.sides_m, dtype=float),
        "face.amount": amount.view(np.uint8),
        "air.density_kg_m3": np.array([shapes.air_density_kg_m3]),
    }
    meaning = dict(_MEANING)
    for name, more in ((_OUTLINE, shapes.outline_m), (_ALONG, shapes.along)):
        if more is not None:
            arrays[name], meaning[name] = np.asarray(more, float), _MORE_MEANING[name]
    return mode_table.write(path, mode_table.ModeTable(arrays, meaning, shapes.about))


def read(path: Path) -> Shapes:
    """The file's modes. Raises MicsError if it is not there, broken, or no body's modes."""
    if not path.exists():
        raise MicsError(
            f"{path} is not there. It holds the shapes of the board's modes, and board_table.py "
            "writes it beside its table with --shapes"
        )
    try:
        table = mode_table.read(path)
        a = {name: table[name] for name in _MEANING}
        amount = np.ascontiguousarray(a["face.amount"]).view("<f4")
        sides = (float(a["face.sides_m"][0]), float(a["face.sides_m"][1]))
        out = Shapes(
            freq_hz=a["mode.freq_hz"],
            decay_per_s=a["mode.decay_per_s"],
            strings=a["port.weight"],
            face=Face(a["face.half_waves"].astype(int), sides, amount),
            air_density_kg_m3=float(a["air.density_kg_m3"][0]),
            about=table.recipe,
            sha256=json.loads(path.with_suffix(".json").read_text())["sha256"],
            outline_m=table.arrays.get(_OUTLINE),
            along=table.arrays.get(_ALONG),
        )
    except (mode_table.TableError, KeyError, ValueError, OSError) as e:
        raise MicsError(f"{path}: {e}") from e
    check(out, str(path))
    return out


def check(shapes: Shapes, name: str) -> None:
    """Raises MicsError unless these can be a body's modes; name: what to call them in it."""
    modes = len(shapes.freq_hz)
    columns = {shapes.strings.shape[1], shapes.face.amount.shape[1], len(shapes.decay_per_s)}
    if columns != {modes}:
        raise MicsError(f"{name}: not one shape, one row and one loss for each of {modes} modes")
    if shapes.strings.shape[0] % 2 != 0:
        raise MicsError(f"{name}: the strings' ends do not have two directions each")
    if shapes.along is not None and shapes.along.shape != (len(shapes.strings) // 2, modes):
        raise MicsError(f"{name}: not one motion along itself for each string and mode")
    if len(shapes.face.half_waves) != len(shapes.face.amount) or shapes.face.half_waves.min() < 1:
        raise MicsError(f"{name}: its functions and their amounts do not belong together")
    if not (np.diff(shapes.freq_hz) >= 0.0).all() or shapes.freq_hz[0] <= 0.0:
        raise MicsError(f"{name}: its modes do not ascend from above 0 Hz")
    # A mode that dies away before it has swung once has no frequency of its own to be stepped at.
    swings = shapes.decay_per_s < 2.0 * math.pi * shapes.freq_hz
    if not swings.all() or not (shapes.decay_per_s > 0.0).all():
        raise MicsError(f"{name}: a mode without loss, or one that does not swing")
    every = (shapes.freq_hz, shapes.decay_per_s, shapes.strings, shapes.face.amount, shapes.along)
    if not all(np.isfinite(a).all() for a in every if a is not None):
        raise MicsError(f"{name}: a number in it is not finite")
    if shapes.outline_m is not None:
        check_outline(shapes.outline_m, shapes.face.sides_m, name)


def check_outline(outline_m: np.ndarray, sides_m: tuple[float, float], name: str) -> None:
    """Raises MicsError unless a board can have this outline: it must touch all four sides of the
    rectangle, run counterclockwise, and have its bass side on y = 0, where the lid is hinged."""
    corner = np.asarray(outline_m, float)
    if corner.ndim != 2 or corner.shape[1] != 2 or len(corner) < 3:
        raise MicsError(f"{name}: the board's outline needs three corners or more")
    low, high = corner.min(axis=0), corner.max(axis=0)
    if not (np.allclose(low, 0.0, atol=1e-6) and np.allclose(high, sides_m, atol=1e-6)):
        raise MicsError(f"{name}: the rectangle of {sides_m} m is not the one around its outline")
    x, y = corner.T
    if float((x * np.roll(y, -1) - y * np.roll(x, -1)).sum()) <= 0.0:
        raise MicsError(f"{name}: its outline does not run counterclockwise")
    if (np.abs(y) < BASS_SIDE_M).sum() < 2:
        raise MicsError(f"{name}: no side of its outline lies on the bass side of the rectangle")
