# -- Mics / Air: what the board sounds like around the piano, as far up as sound bends -------------
# OBJECT:    for two or three grids of frequencies, up to 2.1 or 4.7 kHz: the point sources that
#            stand for the piano, and what each mode of the board and each pattern of its bridges
#            gives to them.
# INVARIANT: at every frequency of a grid the sources' sound for a force on a pattern is that of all
#            the board's modes, to the rounding of 16 bits: those that are stepped one by one and
#            all others together. The shares of the grids and of the bands above add up to 1.
# ENFORCED:  test: tests/python/test_mics_air.py.
# SEE:       fields.py (the sources, from the solver of the air); shapes.py; patterns.py;
#            packing.py (the bytes); bands.py (what takes over above); ADR-0007 13; core's
#            output/mic_builder.hpp, which makes the filters of it.
"""A board and the air around it, joined for the microphones.

The solver of the air says how the sources around the piano sound when the board moves in one of its
functions (fields.py). The board's modes say how it moves when a pattern of its bridges is pushed.
Both together: a force F_q on pattern q makes at the place x the pressure

    p(x) = sum_c a_c(x) sum_m Z_cm R_m g_qm F_q        a_c(x) = sum_s K_s(x) U_sc

    K_s, U_sc   source s at the place, and its strength for channel c (fields.py)
    Z_cm        what mode m gives to channel c when it swings with a unit acceleration:
                -sum over the functions n of V_cn X_nm. The minus: the shapes count away from the
                strings, the channels towards them
    R_m         the acceleration of mode m for a unit force (shapes.py)
    g_qm        how far mode m moves pattern q (patterns.py)

Only a_c depends on the place, some hundred numbers for each frequency. The engine works them out
anew when a microphone moves.

Some modes one by one, the others together
------------------------------------------
Low modes ring for a second or longer, and the time that belongs to a grid of frequencies is short:
1 / 6.25 Hz is 160 ms. So the engine does not multiply R_m in here. It lets each low mode ring by
itself, stepped sample by sample, and drives it with a_c Z_cm, which is short. For that the file has
Z for those modes, without R.

What all other modes do at that frequency is smooth and short. They are too high or too low to be in
resonance there, and answer like a mass or like a spring. Theirs is one matrix, `rest`, with R in
it: a row for each pattern and a column for each channel.

The grids
---------
For a board that fills its rectangle:

    grid     frequencies                 modes that it steps   its share of the sound
    fine     6.25 Hz apart, to 594 Hz    all below 750 Hz      1 up to 500 Hz, none from 600 Hz on
    wide     12.5 Hz apart, to 2,088 Hz  350 to 3,000 Hz       the rest, up to where the bands begin

Below 500 Hz the air in the case rings longest, and there are few modes and channels, so finer steps
cost little. A grid steps the modes that can ring in its stretch or close to it. The shares go over
into each other as the bands' do (bands.fade_in()): from the fine to the wide grid between 500 and
600 Hz, and to the first band between 1,706 and 2,100 Hz. They are listed in the file, but are not
in its matrices.

For a board with an outline of its own the grids reach up to 4.7 kHz, because straight ways are not
good enough for it below that (bands.py says why):

    fine     6.25 Hz apart, to 594 Hz    all below 750 Hz      as above
    wide     12.5 Hz apart, to 1,688 Hz  350 to 2,400 Hz       none from 1,700 Hz on
    high     12.5 Hz apart, to 4,688 Hz  none                  the rest, up to where band 1 begins

Folding the high grid
---------------------
Steps of 12.5 Hz give a response 80 ms, of which 60 lie behind the first sound. The air needs that
up here too, since it rings between lid, board and floor: after 30 ms about a hundredth of the
energy is still to come, and from there on it loses some 6 dB in every 10 ms. The board's modes have
rung out by then, so none has to be stepped by itself. Then nothing stands between the sources'
strengths and the patterns, and both matrices become one before they are written:

    sum_c U_sc rest_qc = sum over the few d of U'_sd rest'_qd

A place can tell some 450 channels apart at 4 kHz, but the board has only 104 patterns there, so
104 channels are enough. Some fewer are taken: the singular value decomposition finds the strongest
combinations of sources and patterns, and what lies 60 dB below them together is left out. That
saves four fifths of the file and of the engine's work.

The patterns along the strings
------------------------------
The channels hold every motion of the board that a place can hear. So the pulls along the strings,
which move the same board in other ways, need no solution of the air of their own. In the fine and
the wide grid their patterns get a second `rest` on the same channels, and the stepped modes serve
both. In the high grid the few channels are those that a set of patterns needs, so there they have
their own: a second pair of matrices, U' and rest'.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from bdsmtools.air.fold import Face
from bdsmtools.mics.bands import BANDS, OUTLINED_BANDS, fade_in
from bdsmtools.mics.fields import Fields, Solution
from bdsmtools.mics.packing import BLOCK, blocks
from bdsmtools.mics.patterns import Patterns
from bdsmtools.mics.shapes import MicsError, Shapes

FOLDED_DB = -60.0  # what the few channels of a folded grid may leave out
SAME_M = 1e-5  # two outlines whose corners lie no farther apart than this are one


@dataclass(frozen=True)
class Grid:
    """One grid of frequencies (overview)."""

    name: str
    step_hz: float
    # It fades in from the first to the second frequency and out from the third to the fourth, as a
    # band does; (0, 0, ...) for the lowest, which has all from 0 Hz on.
    edge_hz: tuple[float, float, float, float]
    stepped_hz: tuple[float, float] | None  # the modes between these are stepped one by one

    def share(self, freq_hz: np.ndarray) -> np.ndarray:
        """How much of the sound it gives at each frequency."""
        low, full, falls, end = self.edge_hz
        rise = fade_in(freq_hz, low, full) if full > 0.0 else 1.0
        return rise * (1.0 - fade_in(freq_hz, falls, end))

    @property
    def numbers(self) -> np.ndarray:
        """The numbers of its frequencies, which lie at number x step_hz: all above zero that have
        a share."""
        n = np.arange(1, round(self.edge_hz[3] / self.step_hz) + 1)
        return n[self.share(n * self.step_hz) > 1e-9]


_FINE = Grid("fine", 6.25, (0.0, 0.0, 500.0, 600.0), (0.0, 750.0))
# For a board that fills its rectangle, and for one with an outline of its own.
GRIDS = (_FINE, Grid("wide", 12.5, (500.0, 600.0, *BANDS[0].edge_hz[:2]), (350.0, 3000.0)))
OUTLINED_GRIDS = (
    _FINE,
    Grid("wide", 12.5, (500.0, 600.0, 1500.0, 1700.0), (350.0, 2400.0)),
    Grid("high", 12.5, (1500.0, 1700.0, *OUTLINED_BANDS[0].edge_hz[:2]), None),
)


def grids_of(shapes: Shapes) -> tuple[Grid, ...]:
    """The grids that a board needs."""
    return GRIDS if shapes.outline_m is None else OUTLINED_GRIDS


def stepped_to_hz(grids: tuple[Grid, ...]) -> float:
    """The modes below this are in the board's file, to be stepped one by one."""
    return max(grid.stepped_hz[1] for grid in grids if grid.stepped_hz is not None)


def patterns_to_hz(grids: tuple[Grid, ...]) -> float:
    """All patterns that a sound up to this needs have a row in every grid."""
    return max(stepped_to_hz(grids), grids[-1].edge_hz[3])


class SourceSets:
    """The sets of sources of all frequencies, each once: neighboring frequencies share theirs."""

    def __init__(self) -> None:
        self.sets: list[np.ndarray] = []  # (sources, 6) each
        self._number: dict[bytes, int] = {}

    def number_of(self, source: np.ndarray) -> int:
        """The number of a set; a new one if it was not there yet."""
        key = np.ascontiguousarray(source, dtype=float).tobytes()
        if key not in self._number:
            self._number[key] = len(self.sets)
            self.sets.append(source)
        return self._number[key]


def _amounts(face: Face, half_waves: np.ndarray) -> np.ndarray:
    """The rows of the face's amounts (functions, modes) for these functions, zeros for those in
    which the body does not move."""
    size = np.maximum(face.half_waves.max(axis=0), half_waves.max(axis=0)) + 1
    where = np.full(size, -1)
    where[tuple(face.half_waves.T)] = np.arange(len(face.half_waves))
    row = where[tuple(half_waves.T)]
    return np.where(row[:, None] >= 0, face.amount[row], 0.0)


def mode_sounds(shapes: Shapes, solution: Solution) -> np.ndarray:
    """Z (channels, modes) complex: what each mode gives to each channel for a unit acceleration."""
    amount = _amounts(shapes.face, solution.half_waves).astype(np.float32)
    v = solution.channel
    return -((v.real @ amount) + 1j * (v.imag @ amount))


def _joined(parts: list[tuple[np.ndarray, np.ndarray]]) -> tuple[np.ndarray, np.ndarray]:
    """Packed matrices one after the other."""
    raw, step = zip(*parts, strict=True)
    return np.concatenate(raw), np.concatenate(step)


@dataclass(frozen=True)
class AlongAnswer:
    """What the file holds of one grid for the patterns along the strings, frequency after
    frequency, as GridAnswer has it for the others."""

    rest: tuple[np.ndarray, np.ndarray]  # [eight patterns][channel]
    # In a folded grid these patterns have channels of their own, otherwise None: how many, and the
    # sources' strengths for them.
    channels: list[int] | None
    strength: tuple[np.ndarray, np.ndarray] | None

    def arrays(self, name: str) -> dict[str, np.ndarray]:
        """Its arrays, under names that begin with `name`."""
        out = {name + "rest": self.rest[0], name + "rest_step": self.rest[1]}
        if self.channels is not None and self.strength is not None:
            out[name + "channels"] = np.array(self.channels, dtype=float)
            out[name + "strength"], out[name + "strength_step"] = self.strength
        return out


@dataclass(frozen=True)
class GridAnswer:
    """What the file holds of one grid."""

    grid: Grid
    wave: np.ndarray  # (F, 2): k and mu at each frequency
    modes: tuple[int, int]  # the stepped ones: the first, and how many; (0, 0) in a folded grid
    sources: list[int]  # which set of sources each frequency has
    channels: list[int]  # how many channels
    # Each a list of bytes and one of steps, frequency after frequency (packing.blocks()):
    strength: tuple[np.ndarray, np.ndarray]  # U: [eight channels][source]
    mode: tuple[np.ndarray, np.ndarray] | None  # Z: [eight stepped modes][channel]
    rest: tuple[np.ndarray, np.ndarray]  # all other modes: [eight patterns][channel]
    along: AlongAnswer | None = None  # the same for the patterns along the strings

    def arrays(self, number: int) -> dict[str, np.ndarray]:
        """Its arrays under the names that the file of grid `number` has."""
        name = f"air{number}."
        numbers = self.grid.numbers
        out = {
            name + "step_hz": np.array([self.grid.step_hz]),
            name + "frequency": numbers.astype(float),
            name + "wave": self.wave,
            name + "share": self.grid.share(numbers * self.grid.step_hz),
            name + "modes": np.array(self.modes, dtype=float),
            name + "set": np.array(self.sources, dtype=float),
            name + "channels": np.array(self.channels, dtype=float),
        }
        for what in ("strength", "mode", "rest"):
            if (packed := getattr(self, what)) is not None:
                out |= {name + what: packed[0], f"{name}{what}_step": packed[1]}
        return out if self.along is None else out | self.along.arrays(name + "along_")


def check_boards(shapes: Shapes, fields: Fields) -> None:
    """Raises MicsError unless the air was solved around this board: the same rectangle and the same
    outline in it."""
    if not np.allclose(shapes.face.sides_m, fields.sides_m):
        raise MicsError(
            f"the air was solved around a board of {fields.sides_m} m, this one has "
            f"{shapes.face.sides_m}"
        )
    ours, theirs = shapes.outline_m, fields.outline_m
    if ours is None and theirs is None:
        return
    if ours is None or theirs is None or ours.shape != theirs.shape:
        raise MicsError("the air was solved around a board of another outline")
    if not np.allclose(ours, theirs, rtol=0.0, atol=SAME_M):
        raise MicsError("the air was solved around a board of another outline")


def _folded(strength: np.ndarray, rest: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The sources' strengths (sources, channels) and what every pattern gives to the channels
    (patterns, channels) for as few channels as the two together need (overview)."""
    u, s, v = np.linalg.svd(strength @ rest.T, full_matrices=False)
    left_out = np.sqrt(np.cumsum(s[::-1] ** 2)[::-1]) / np.linalg.norm(s)  # if one stops before it
    count = max(1, int((left_out > 10.0 ** (FOLDED_DB / 20.0)).sum()))
    return u[:, :count] * s[:count], v[:count].T


def work_out(
    shapes: Shapes,
    patterns: Patterns,
    fields: Fields,
    grid: Grid,
    sets: SourceSets,
    along: Patterns | None = None,
) -> GridAnswer:
    """One grid's part of the file (overview). sets gets the sources that are new. along: the
    patterns along the strings, if the file is to have them.

    Raises MicsError if the fields are another board's or lack a frequency of the grid, and if there
    are patterns along the strings but no motion of the board for them."""
    check_boards(shapes, fields)
    if along is not None and shapes.along is None:
        raise MicsError("the body's table does not say how its modes move along the strings")
    to_hz = patterns_to_hz(grids_of(shapes))
    motion = [p.motion[: p.upto(to_hz, BLOCK)] for p in (patterns, along) if p is not None]
    folds = grid.stepped_hz is None
    low, high = (0, 0) if folds else np.searchsorted(shapes.freq_hz, grid.stepped_hz)
    others = np.r_[0:low, high : len(shapes.freq_hz)]
    wave, which, mode = [], [], []
    # Of the patterns up and down and across, and of those along the strings:
    channels, strength, rest = ([[] for _ in motion] for _ in range(3))
    for number in grid.numbers:
        freq = number * grid.step_hz
        solution = fields.at(freq)
        sounds = mode_sounds(shapes, solution)
        response, of_others = shapes.response(freq)[0, others], sounds[:, others].T
        wave.append((solution.wave_per_m, solution.loss_per_m))
        which.append(sets.number_of(solution.source))
        mode.append(blocks(sounds[:, low:high].T))
        for k, g in enumerate(motion):
            of_sources, of_patterns = solution.strength, (g[:, others] * response) @ of_others
            if folds:
                of_sources, of_patterns = _folded(of_sources, of_patterns)
            channels[k].append(of_sources.shape[1])
            if folds or k == 0:  # otherwise the channels are the grid's own, and are there already
                strength[k].append(blocks(of_sources.T))
            rest[k].append(blocks(of_patterns))
    return GridAnswer(
        grid,
        np.array(wave),
        (int(low), int(high - low)),
        which,
        channels[0],
        _joined(strength[0]),
        None if folds else _joined(mode),
        _joined(rest[0]),
        None
        if along is None
        else AlongAnswer(
            _joined(rest[1]),
            channels[1] if folds else None,
            _joined(strength[1]) if folds else None,
        ),
    )
