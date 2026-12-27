# -- Mics / Fields: the sound around the piano where it bends, for every place at once -------------
# OBJECT:    what the solver of the air leaves for the microphones: at each of some 220 frequencies
#            up to 2.1 kHz, or 420 up to 4.7 kHz, the sound outside of every motion of the board, as
#            the field of some hundred to some thousand point sources; and the file that holds it.
# INVARIANT: it is the sound of the case, the lid, the floor and the air; of a board it holds the
#            outline, and how closely each of its functions is drawn. So one file serves all boards
#            of one outline that are about as stiff. A file that cannot be such a field is refused
#            with a sentence that says why.
# ENFORCED:  test: tests/python/test_mics_files.py.
# SEE:       ADR-0007 3.2 and 13 (the method, and how well the sources stand for the solver's own
#            field); air.py (which joins it with a board); air/answers.py (what the same solver says
#            of the air's push on the board); case.py (the box).
"""The sound outside the piano, in a form that is quick to evaluate anywhere.

Sound bends round the lid and the rim, and up to some kilohertz no mirror describes it. So far the
air is solved with boundary elements, for one state of the lid. How far that has to be depends on
the board (bands.py): to 2.1 kHz or to 4.7. One solution gives the pressure everywhere
for every motion of the board, but asking it for a new place takes far too long to follow a hand. So
the solution is put into another form:

    p(x) = sum over the sources s of K_s(x) sum over the channels c of U_sc sum over the functions n
           of V_cn A_n

    A_n     the acceleration of the board in function n, sin(i_n pi x / a) sin(j_n pi y / b),
            counted towards the strings [m/s^2]
    V_cn    the channels: the few combinations of the functions that a place outside can tell apart,
            21 at 300 Hz and 340 at 2 kHz
    U_sc    how strongly source s sounds for channel c
    K_s(x)  the pressure that source s makes at x: a dipole on the board, on the rim or on the lid,
            across its surface, with its mirror image under the floor

All that depends on the place is in K_s, which is a formula:

    K_s(x) = e^(-i q r) / (4 pi r) (i q + 1 / r) cos(angle between r and the dipole),  q = k - i mu

r is the way from the source to x, k the wavenumber of the air, and mu a small loss for each metre:
the solver's surfaces are perfectly hard, and a real rim, lid and its felt are not. Along the
straight way from the board to x there is nothing to lose it at, so for the engine the loss begins
beyond that. A mirror image has the vertical part of its direction turned round.

The channels are found by how strongly a real board moves each function when its strings push it:
what is weak there is drawn less closely. They leave out 42 dB below the whole. The strengths are
fitted to the solver's field at 1,500 places or more in and around the piano, none of them nearer
than 8 cm to a surface. Nearer than that the point sources show.

The file
--------
A mode table's format (fem/mode_table.py), one file for each state of the lid, field-<lid>.bdsmt. F
frequencies, one after the other in every array:

    field.freq_hz     (F)      ascending
    field.wave        (F, 2)   k [rad/m] and mu [1/m]
    field.sources     (F)      how many sources
    field.channels    (F)      how many channels
    field.functions   (F)      how many functions
    field.source      (., 6)   each source's place [m] and the direction of its dipole
    field.function    (., 2)   i_n and j_n
    field.strength    bytes    U, [source][channel], real and imaginary part, 32 bits each
    field.channel     bytes    V, [channel][function], the same way
    field.sides_m     (2)      a and b
    field.floor_m     (1)      z of the floor
    field.outline_m   (., 2)   the board's outline, if it is not the rectangle itself

The frame is the microphones': x along the strings from the board's front edge, y from the bass
side, z up from the board.

The solver itself is not in the repository yet, as for air/answers.py. Its files are 500 MB for each
state of the lid.
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.air.answers import OPEN_LIDS
from bdsmtools.fem import mode_table
from bdsmtools.mics.shapes import MicsError, check_outline


@dataclass(frozen=True)
class Solution:
    """The sound outside at one frequency (overview)."""

    freq_hz: float
    wave_per_m: float  # k [rad/m]
    loss_per_m: float  # mu
    source: np.ndarray  # (S, 6): place and direction
    strength: np.ndarray  # (S, C) complex: U
    half_waves: np.ndarray  # (N, 2) int: the functions of the board that it knows
    channel: np.ndarray  # (C, N) complex: V [Pa s^2/m, with U in it]


@dataclass(frozen=True)
class Fields:
    """The sound outside for one state of the lid, by ascending frequency."""

    lid: str  # one of air.answers.OPEN_LIDS
    sides_m: tuple[float, float]  # the board's, a and b
    floor_m: float
    solutions: list[Solution]
    about: dict[str, Any] = field(default_factory=dict)  # how it was computed, for the record
    sha256: str = ""  # of the file it came from; empty if it came from none
    outline_m: np.ndarray | None = None  # as Shapes has it: the board around which it was solved

    @property
    def sound_m_s(self) -> float:
        """The speed of sound that the solver had."""
        last = self.solutions[-1]
        return 2.0 * math.pi * last.freq_hz / last.wave_per_m

    def at(self, freq_hz: float) -> Solution:
        """The solution at a frequency. Raises MicsError if there is none."""
        for s in self.solutions:
            if math.isclose(s.freq_hz, freq_hz, rel_tol=1e-4):
                return s
        raise MicsError(f"the sound around the piano was not worked out at {freq_hz:g} Hz")


# What each array of the file means: name, unit, meaning.
_MEANING = {
    "field.freq_hz": ("Hz", "the frequencies at which the air was solved, ascending"),
    "field.wave": ("1/m", "the wavenumber, and the pressure's loss for each metre"),
    "field.sources": ("1", "how many sources each frequency has"),
    "field.channels": ("1", "how many channels each frequency has"),
    "field.functions": ("1", "how many functions of the board each frequency knows"),
    "field.source": ("m, 1", "each source's place and the direction of its dipole"),
    "field.function": ("1", "each function's half-waves along x and along y"),
    "field.strength": ("1", "32-bit numbers: of each source for each channel, real and imaginary"),
    "field.channel": ("Pa s^2/m", "32-bit numbers: of each channel for each function, the same"),
    "field.sides_m": ("m", "the board's sides, along x and along y"),
    "field.floor_m": ("m", "one number: the floor's height over the board, negative"),
}
_OUTLINE = "field.outline_m"  # only for a board that does not fill the rectangle
_ITS_MEANING = ("m", "the corners of the board's outline in the rectangle, counterclockwise")


def file_name(lid: str) -> str:
    """The name of a lid state's file in a folder of them."""
    return f"field-{lid}.bdsmt"


def _as_bytes(matrices: list[np.ndarray]) -> np.ndarray:
    """Complex matrices one after the other as bytes, 32 bits for each part."""
    flat = [np.ascontiguousarray(m, dtype="<c8").reshape(-1) for m in matrices]
    return np.concatenate(flat).view(np.uint8)


def write(folder: Path, fields: Fields) -> Path:
    """Writes the fields into folder and returns the file's path. For the solver, and for tests."""
    s = fields.solutions
    arrays = {
        "field.freq_hz": np.array([x.freq_hz for x in s]),
        "field.wave": np.array([[x.wave_per_m, x.loss_per_m] for x in s]),
        "field.sources": np.array([float(len(x.source)) for x in s]),
        "field.channels": np.array([float(len(x.channel)) for x in s]),
        "field.functions": np.array([float(len(x.half_waves)) for x in s]),
        "field.source": np.concatenate([x.source for x in s]).astype(float),
        "field.function": np.concatenate([x.half_waves for x in s]).astype(float),
        "field.strength": _as_bytes([x.strength for x in s]),
        "field.channel": _as_bytes([x.channel for x in s]),
        "field.sides_m": np.array(fields.sides_m),
        "field.floor_m": np.array([fields.floor_m]),
    }
    meaning = dict(_MEANING)
    if fields.outline_m is not None:
        arrays[_OUTLINE], meaning[_OUTLINE] = np.asarray(fields.outline_m, float), _ITS_MEANING
    path = folder / file_name(fields.lid)
    recipe = {"lid": fields.lid, "about": fields.about}
    mode_table.write(path, mode_table.ModeTable(arrays, meaning, recipe))
    return path


def _pieces(raw: np.ndarray, rows: np.ndarray, columns: np.ndarray) -> list[np.ndarray]:
    """The complex matrices that lie one after the other in raw, with these sizes."""
    ends = np.cumsum(rows * columns)
    whole = raw.view("<c8")
    if ends[-1] != len(whole):
        raise MicsError(f"{len(whole)} complex numbers where its counts ask for {ends[-1]}")
    parts = np.split(whole, ends[:-1])
    return [p.reshape(r, c) for p, r, c in zip(parts, rows, columns, strict=True)]


def read(path: Path) -> Fields:
    """The fields in a file. Raises MicsError if it is not there, broken, or no such field."""
    if not path.exists():
        raise MicsError(
            f"{path} is not there. It holds the sound around the piano for one state of the lid. "
            "It is computed outside the repository for now (bdsmtools.mics.fields)"
        )
    try:
        table = mode_table.read(path)
        a = {name: table[name] for name in _MEANING}
        sources, channels, functions = (
            a[f"field.{n}"].astype(int) for n in ("sources", "channels", "functions")
        )
        source = np.split(a["field.source"], np.cumsum(sources)[:-1])
        half_waves = np.split(a["field.function"].astype(int), np.cumsum(functions)[:-1])
        strength = _pieces(a["field.strength"], sources, channels)
        channel = _pieces(a["field.channel"], channels, functions)
        wave = a["field.wave"].tolist()
        parts = zip(
            a["field.freq_hz"].tolist(), wave, source, strength, half_waves, channel, strict=True
        )
        out = Fields(
            lid=table.recipe["lid"],
            sides_m=(float(a["field.sides_m"][0]), float(a["field.sides_m"][1])),
            floor_m=float(a["field.floor_m"][0]),
            solutions=[Solution(f, w[0], w[1], *rest) for f, w, *rest in parts],
            about=table.recipe["about"],
            sha256=json.loads(path.with_suffix(".json").read_text())["sha256"],
            outline_m=table.arrays.get(_OUTLINE),
        )
    except (mode_table.TableError, KeyError, ValueError, OSError) as e:
        raise MicsError(f"{path}: {e}") from e
    check(out, str(path))
    return out


def check(fields: Fields, name: str) -> None:
    """Raises MicsError unless this can be the sound around a piano; name: what to call it."""
    if fields.lid not in OPEN_LIDS:
        raise MicsError(f"{name}: the lid {fields.lid!r} is not one of {', '.join(OPEN_LIDS)}")
    freq = np.array([s.freq_hz for s in fields.solutions])
    if len(freq) == 0 or freq[0] <= 0.0 or not (np.diff(freq) > 0.0).all():
        raise MicsError(f"{name}: its frequencies do not ascend from above 0 Hz")
    for s in fields.solutions:
        inside = s.strength.shape == (len(s.source), len(s.channel))
        if not inside or s.channel.shape[1] != len(s.half_waves):
            raise MicsError(f"{name}: at {s.freq_hz:g} Hz its matrices do not belong together")
        numbers = ([s.freq_hz, s.wave_per_m, s.loss_per_m], s.source, s.strength, s.channel)
        if not all(np.isfinite(x).all() for x in numbers):
            raise MicsError(f"{name}: at {s.freq_hz:g} Hz a number in it is not finite")
        if not s.wave_per_m > 0.0 or not math.isclose(
            2.0 * math.pi * s.freq_hz / s.wave_per_m, fields.sound_m_s
        ):
            raise MicsError(f"{name}: at {s.freq_hz:g} Hz it has another speed of sound")
    if fields.outline_m is not None:
        check_outline(fields.outline_m, fields.sides_m, name)
