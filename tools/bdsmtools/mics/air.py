# -- Mics / Air: what the board sounds like around the piano, below 2.1 kHz ------------------------
# OBJECT:    for two grids of frequencies up to 2.1 kHz: the point sources that stand for the piano,
#            and what each mode of the board and each pattern of its bridges gives to them.
# INVARIANT: at every frequency of a grid the sources' sound for a force on a pattern is that of all
#            the board's modes, to the rounding of 16 bits: those that are stepped one by one and
#            all others together. The shares of the two grids and of the bands above add up to 1.
# ENFORCED:  test: tests/python/test_mics_air.py.
# SEE:       fields.py (the sources, from the solver of the air); shapes.py; patterns.py;
#            packing.py (the bytes); bands.py (what takes over above 1.7 kHz); ADR-0007 13; core's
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

The two grids
-------------
    grid     frequencies                 modes that it steps   its share of the sound
    fine     6.25 Hz apart, to 594 Hz    all below 750 Hz      1 up to 500 Hz, none from 600 Hz on
    wide     12.5 Hz apart, to 2,088 Hz  350 to 3,000 Hz       the rest, up to where the bands begin

Below 500 Hz the air in the case rings longest, and there are few modes and channels, so finer steps
cost little. A grid steps the modes that can ring in its stretch or close to it. The shares go over
into each other as the bands' do (bands.fade_in()): from the fine to the wide grid between 500 and
600 Hz, and to the first band between 1,706 and 2,100 Hz. They are listed in the file, but are not
in its matrices.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from bdsmtools.air.fold import Face
from bdsmtools.mics.bands import BANDS, fade_in
from bdsmtools.mics.fields import Fields, Solution
from bdsmtools.mics.packing import BLOCK, blocks
from bdsmtools.mics.patterns import Patterns
from bdsmtools.mics.shapes import MicsError, Shapes

STEPPED_TO_HZ = 3000.0  # the modes below it are in the board's file, to be stepped one by one
_FINE_TO_WIDE_HZ = (500.0, 600.0)
_WIDE_TO_BANDS_HZ = BANDS[0].edge_hz[:2]


@dataclass(frozen=True)
class Grid:
    """One grid of frequencies (overview)."""

    name: str
    step_hz: float
    stepped_hz: tuple[float, float]  # the modes between these are stepped one by one

    def share(self, freq_hz: np.ndarray) -> np.ndarray:
        """How much of the sound it gives at each frequency."""
        wide = fade_in(freq_hz, *_FINE_TO_WIDE_HZ)
        if self.name == "fine":
            return 1.0 - wide
        return wide * (1.0 - fade_in(freq_hz, *_WIDE_TO_BANDS_HZ))

    @property
    def numbers(self) -> np.ndarray:
        """The numbers of its frequencies, which lie at number x step_hz: all above zero that have
        a share."""
        n = np.arange(1, round(_WIDE_TO_BANDS_HZ[1] / self.step_hz) + 1)
        return n[self.share(n * self.step_hz) > 1e-9]


GRIDS = (Grid("fine", 6.25, (0.0, 750.0)), Grid("wide", 12.5, (350.0, STEPPED_TO_HZ)))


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


@dataclass(frozen=True)
class GridAnswer:
    """What the file holds of one grid."""

    grid: Grid
    wave: np.ndarray  # (F, 2): k and mu at each frequency
    modes: tuple[int, int]  # the stepped ones: the first, and how many
    sources: list[int]  # which set of sources each frequency has
    channels: list[int]  # how many channels
    # Each a list of bytes and one of steps, frequency after frequency (packing.blocks()):
    strength: tuple[np.ndarray, np.ndarray]  # U: [eight channels][source]
    mode: tuple[np.ndarray, np.ndarray]  # Z: [eight stepped modes][channel]
    rest: tuple[np.ndarray, np.ndarray]  # all other modes: [eight patterns][channel]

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
            raw, step = getattr(self, what)
            out |= {name + what: raw, f"{name}{what}_step": step}
        return out


def _joined(parts: list[tuple[np.ndarray, np.ndarray]]) -> tuple[np.ndarray, np.ndarray]:
    """Packed matrices one after the other."""
    raw, step = zip(*parts, strict=True)
    return np.concatenate(raw), np.concatenate(step)


def work_out(
    shapes: Shapes, patterns: Patterns, fields: Fields, grid: Grid, sets: SourceSets
) -> GridAnswer:
    """One grid's part of the file (overview). sets gets the sources that are new.

    Raises MicsError if the fields are another board's or lack a frequency of the grid."""
    if not np.allclose(shapes.face.sides_m, fields.sides_m):
        raise MicsError(
            f"the air was solved around a board of {fields.sides_m} m, this one has "
            f"{shapes.face.sides_m}"
        )
    motion = patterns.motion[: patterns.upto(STEPPED_TO_HZ, BLOCK)]
    low, high = np.searchsorted(shapes.freq_hz, grid.stepped_hz)
    others = np.r_[0:low, high : len(shapes.freq_hz)]
    wave, which, channels, strength, mode, rest = [], [], [], [], [], []
    for number in grid.numbers:
        freq = number * grid.step_hz
        solution = fields.at(freq)
        sounds = mode_sounds(shapes, solution)
        moved = motion[:, others] * shapes.response(freq)[0, others]
        wave.append((solution.wave_per_m, solution.loss_per_m))
        which.append(sets.number_of(solution.source))
        channels.append(len(solution.channel))
        strength.append(blocks(solution.strength.T))
        mode.append(blocks(sounds[:, low:high].T))
        rest.append(blocks(moved @ sounds[:, others].T))
    return GridAnswer(
        grid,
        np.array(wave),
        (int(low), int(high - low)),
        which,
        channels,
        _joined(strength),
        _joined(mode),
        _joined(rest),
    )
