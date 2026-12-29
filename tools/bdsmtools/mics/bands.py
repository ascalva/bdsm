# -- Mics / Bands: what the board answers to the sound field, where sound goes straight -----------
# OBJECT:    for the bands of frequencies between 1.7 and 14 kHz: which functions of the board's
#            face a microphone can hear, and how each pattern of the bridges moves them.
# INVARIANT: the numbers depend on the body and on the air's density alone: not on the lid, the
#            microphone or a sample rate. In every group of 16 frequencies the functions that are
#            left out bring less of the sound than the band's leave_out_db, as a mean over the
#            trial places that counts the neediest ones most.
# ENFORCED:  test: tests/python/test_mics_bands.py.
# SEE:       ADR-0007 3.2 (image sources) and 13 (the method, and how far it is off); patterns.py;
#            packing.py (the bytes); air.py (the same below); core's output/mic_builder.hpp, which
#            works out the field and multiplies.
"""The board's half of a microphone's filters, high up.

What a microphone hears of a force on the bridges is an integral over the board. The board's face
moves up and down with the acceleration A(x, y), and every piece of it sends sound to the
microphone. By reciprocity one can ask the other way round: put a source where the microphone is,
and let p(x, y) be the pressure that it makes on the board, on the upper face less on the lower one.
Then the microphone hears

    integral over the board of rho A(x, y) p(x, y) dx dy        (A counted towards the strings)

rho the density of the air [kg/m^3]. High enough p is easy to find for any place: sound runs
straight and is reflected at the lid, the rim and the floor as in mirrors, so p is the sum of a few
image sources. A microphone that also hears the air's motion (kinds.py) hears each of them with the
factor A - B cos(angle between the sound's way and its aim). The engine works all that out for each
new place, some 60 times a second while somebody drags a microphone. The board's half does not
change with the place, and is worked out here.

The two halves
--------------
A is a sum of the modes' shapes, and those are sums of sines (shapes.py). So the integral splits:

    F_n(f)  = integral of p(x, y) sin(i_n pi x / a) sin(j_n pi y / b) dx dy       the place's half
    T_q(f)  = sum over the functions n of B_qn(f) F_n(f)                    [Pa per N on pattern q]
    B_qn(f) = -rho sum over the modes m of g_qm R_m(f) X_nm                       the board's half

g_qm how far mode m moves pattern q (patterns.py), R_m the acceleration that mode m answers a unit
force with, X_nm how much of function n it holds. The minus: X counts away from the strings, A
towards them.

Which functions
---------------
The board has some 9,000 functions, and at one pitch not all of them matter: 1,900 at 3 kHz, 5,700
at 6 kHz. It moves mostly in those whose waves are about as long as its own at that pitch, and the
sound field holds mostly those whose waves are not shorter than the air's. What function n brings to
the sound is the size of F_n times that of column n of B. It is looked at for twenty places over,
around and under the board (trial_places()), and each group of 16 neighboring frequencies keeps the
functions that bring most, until the rest together brings less than leave_out_db of the whole.

For these trials the field is the direct sound alone, as if the board lay in an endless flat wall.
The mirrors would add more sources, farther off and from other directions. But those are directions
that some of the twenty places have too, so the same functions serve them.

A place needs only a part of a group's functions, and which ones the engine sees from F_n: the
column's size is in the file for that (power). The functions stand in the order of what they brought
at the trial places, so that a place needs most of the first ones and few of the last.

The patterns along the strings (patterns.py) get an answer of their own for each band, with
functions of their own: a bridge that tips moves the board in other ways than one that goes up and
down. The engine works out the field once and takes both from it.

The three bands
---------------
Each is worked out with a time window of its own, long enough for the last reflection to arrive and
for the board to die away: 43, 32 and 21 ms. Frequency number i lies at i / window. The bands go
over into each other between their edges, where the engine lets one fade out as the next fades in,
over half a cosine of the logarithm of the frequency. The numbers here are without that.

    band   from ... to [Hz]                window   may leave out
    0      1,706-2,100 ... 3,700-4,200     43 ms    -36 dB
    1      3,700-4,200 ... 7,400-8,200     32 ms    -30 dB
    2      7,400-8,200 ... 12,880-14,000   21 ms    -32 dB

A board with an outline of its own does without band 0, and band 1 comes in later, between 4,200 and
4,700 Hz. Its waves are as short as the air's or shorter, so most of it cancels, and what is left
comes from where the sound field changes fast: from the edges of the shadows that lid and rim throw.
A mirror's shadow has a sharp edge, a real one has not. From 2 to 4 kHz the straight ways are off by
nearly as much as the sound itself for such a board (ADR-0007 13.10), so there the air's own
solution goes on until band 1 takes over (air.py): beyond 4,186 Hz, the tone of the highest string.

The top band keeps nearly all functions, 7,900 to 9,100 of 9,359 for ADR-0007's board. Its waves are
so short that the sound at a place far away comes from a few functions only, and from others in each
direction. Twenty places do not find them all. With -28 dB instead of -32 the band would be 4 %
smaller, and at ten places that are not among the twenty the error of the choice would be 3 to 5 dB
larger (25 December 2026).
"""

from __future__ import annotations

import math
from dataclasses import dataclass, replace

import numpy as np

from bdsmtools.fem.board_standin import SOUND_SPEED_M_S
from bdsmtools.mics.outline import inside
from bdsmtools.mics.packing import TILE, tiles
from bdsmtools.mics.patterns import Patterns
from bdsmtools.mics.shapes import MicsError, Shapes

GROUP = 16  # neighboring frequencies that share one choice of functions


@dataclass(frozen=True)
class Band:
    """One band of frequencies and how it is worked out (overview)."""

    window_s: float  # the time that its responses cover; its frequencies lie 1 / window_s apart
    edge_hz: tuple[float, float, float, float]  # fades in from the first to the second, out later
    cells: tuple[int, int]  # into how many pieces the trials cut the board, along x and y
    leave_out_db: float  # what the functions left out may bring together, below the whole

    @property
    def first(self) -> int:
        """The number of its first frequency: even, so that every second one is a frequency of a
        window half as long."""
        return 2 * math.floor(self.edge_hz[0] * self.window_s / 2.0)

    @property
    def count(self) -> int:
        """How many frequencies it has."""
        return math.floor(self.edge_hz[3] * self.window_s) + 1 - self.first

    @property
    def freq_hz(self) -> np.ndarray:
        """Its frequencies."""
        return (self.first + np.arange(self.count)) / self.window_s


# The windows are 1,024, 1,536 and 1,024 samples at 24, 48 and 48 kHz: lengths that the engine's
# transforms like. The cells are the engine's too: two for the shortest wave of the air, or more.
BANDS = (
    Band(1024 / 24000, (1706.0, 2100.0, 3700.0, 4200.0), (96, 64), 36.0),
    Band(1536 / 48000, (3700.0, 4200.0, 7400.0, 8200.0), (128, 96), 30.0),
    Band(1024 / 48000, (7400.0, 8200.0, 12880.0, 14000.0), (192, 128), 32.0),
)
# Bands 1 and 2 for a board with an outline of its own.
OUTLINED_BANDS = (replace(BANDS[1], edge_hz=(4200.0, 4700.0, *BANDS[1].edge_hz[2:])), BANDS[2])


def bands_of(shapes: Shapes) -> dict[int, Band]:
    """The bands that a board needs, by their numbers (overview)."""
    if shapes.outline_m is None:
        return dict(enumerate(BANDS))
    return dict(enumerate(OUTLINED_BANDS, start=1))


def fade_in(freq_hz: np.ndarray, low_hz: float, high_hz: float) -> np.ndarray:
    """0 up to low_hz, 1 from high_hz on, and between them half a cosine over the logarithm. What
    fades out over the same stretch has 1 less this."""
    along = np.log(np.maximum(freq_hz, 1e-9) / low_hz) / math.log(high_hz / low_hz)
    return 0.5 - 0.5 * np.cos(math.pi * np.clip(along, 0.0, 1.0))


# ==================================================================================================
# The place's half, for the trials
# ==================================================================================================


def trial_places(sides_m: tuple[float, float]) -> np.ndarray:
    """(20, 3) places for a board of these sides [m]: six over it, two under it, and twelve all
    round, 0.35 to 3.5 m from its edges and up to 1.6 m over it. Scattered by chance, once; they are
    written out here so that everybody has the same ones."""
    a, b = sides_m
    over = [(0.11, 0.25, 1.05), (0.58, 0.12, 0.68), (0.48, 0.18, 0.99)]
    over += [(0.13, 0.39, 0.77), (0.43, 0.56, 0.99), (0.93, 0.29, 0.90)]
    under = [(0.48, 0.48, -0.40), (0.14, 0.76, -0.60)]
    places = [(a * x, b * y, z) for x, y, z in over + under]
    heights = (1.11, 0.47, 0.02, 1.56, 0.48, 0.50, 1.43, 0.94, 0.75, 1.24, 0.05, 1.13)
    for k, z in enumerate(heights):
        turn = 2.0 * math.pi * (k + 0.5) / len(heights)
        away = 1.5 * (k % 3)  # [m]
        x = 0.5 * a + (0.5 * a + 0.350 + away) * math.cos(turn)
        y = 0.5 * b + (0.5 * b + 0.475 + away) * math.sin(turn)
        places.append((x, y, z))
    return np.array(places)


@dataclass(frozen=True)
class Cells:
    """The board cut into cells, and the functions' values at their middles."""

    x_m: np.ndarray  # (nx) the cells' middles
    y_m: np.ndarray  # (ny)
    along: np.ndarray  # (I, nx): sin(i pi x / a) times the cell's length, i = 1 .. I
    across: np.ndarray  # (J, ny): sin(j pi y / b) times the cell's width
    board: np.ndarray  # (nx, ny): how much of each cell is board, 0 to 1

    @classmethod
    def cut(
        cls,
        cells: tuple[int, int],
        sides_m: tuple[float, float],
        most: np.ndarray,
        outline_m: np.ndarray | None = None,
    ) -> Cells:
        """most: the largest i and the largest j that are wanted. outline_m: the board's corners, or
        None if it fills the rectangle."""
        (nx, ny), (a, b) = cells, sides_m
        x, y = (np.arange(nx) + 0.5) * a / nx, (np.arange(ny) + 0.5) * b / ny
        i, j = np.arange(1, most[0] + 1), np.arange(1, most[1] + 1)
        along = np.sin(np.outer(i, x) * math.pi / a) * (a / nx)
        across = np.sin(np.outer(j, y) * math.pi / b) * (b / ny)
        return cls(x, y, along, across, _share_inside(cells, sides_m, outline_m))

    def on_functions(self, pressure: np.ndarray, half_waves: np.ndarray) -> np.ndarray:
        """F (frequencies, functions) of a pressure difference (frequencies, nx, ny)."""
        whole = self.along @ (self.board * pressure) @ self.across.T
        return whole[:, half_waves[:, 0] - 1, half_waves[:, 1] - 1]


def _share_inside(
    cells: tuple[int, int], sides_m: tuple[float, float], outline_m: np.ndarray | None
) -> np.ndarray:
    """How much of each cell lies inside the outline, from 4 x 4 points in each."""
    if outline_m is None:
        return np.ones(cells)
    (nx, ny), (a, b), fine = cells, sides_m, 4
    x = (np.arange(fine * nx) + 0.5) * a / (fine * nx)
    y = (np.arange(fine * ny) + 0.5) * b / (fine * ny)
    points = inside(outline_m, x[:, None], y[None]).astype(float)
    return points.reshape(nx, fine, ny, fine).mean(axis=(1, 3))


def direct_sound(place_m: np.ndarray, freq_hz: np.ndarray, cells: Cells) -> np.ndarray:
    """(frequencies, nx, ny): the pressure difference, upper face less lower one, that a unit source
    at a place makes on a board that is part of an endless wall: e^(-i k L) / (2 pi L) on the face
    that it sees, twice what it would be without the wall. L is the way to the cell."""
    dx, dy = cells.x_m - place_m[0], cells.y_m - place_m[1]
    way = np.sqrt(dx[:, None] ** 2 + dy[None] ** 2 + place_m[2] ** 2)
    k = 2.0 * math.pi * np.asarray(freq_hz)[:, None, None] / SOUND_SPEED_M_S
    side = 1.0 if place_m[2] > 0.0 else -1.0
    return side * np.exp(-1j * k * way[None]) / (2.0 * math.pi * way[None])


# ==================================================================================================
# The board's half
# ==================================================================================================


def board_answer(
    shapes: Shapes, motion: np.ndarray, freq_hz: np.ndarray, functions: np.ndarray
) -> np.ndarray:
    """B (frequencies, patterns, functions) complex: what each function of the face brings to the
    sound, for a force of 1 N on each pattern (overview).

    motion: g (patterns, modes). functions: indices into the shapes' functions."""
    amount = shapes.face.amount[functions].T  # (modes, functions)
    out = np.empty((len(freq_hz), len(motion), len(functions)), np.complex64)
    for f, response in enumerate(shapes.response(freq_hz)):
        moved = -shapes.air_density_kg_m3 * motion * response
        out[f].real = moved.real.astype(amount.dtype) @ amount
        out[f].imag = moved.imag.astype(amount.dtype) @ amount
    return out


def candidates(shapes: Shapes, band: Band) -> np.ndarray:
    """The functions that could matter in a band, as indices into the shapes' functions: those whose
    waves are up to 2.2 times as short as any that the board's modes at the band's top are made of,
    and not so short that the engine's cells would miss them.

    Raises MicsError if the body has no modes there."""
    amount, half_waves = shapes.face.amount, shapes.face.half_waves
    top = np.abs(shapes.freq_hz / band.edge_hz[3] - 1.0) < 0.04  # the modes around the band's end
    if not top.any():
        raise MicsError(f"the body has no modes around {band.edge_hz[3]:.0f} Hz")
    size = np.abs(amount[:, top]).max(axis=1)
    strong = size > 0.15 * size.max()  # functions that such a mode is mostly made of
    most = 2.2 * half_waves[strong].max(axis=0)
    long_enough = ((half_waves / most) ** 2).sum(axis=1) <= 1.0
    seen = (half_waves < np.array(band.cells)).all(axis=1)
    return np.flatnonzero(long_enough & seen)


def _brought(answer: np.ndarray, fields: np.ndarray) -> np.ndarray:
    """(frequencies, functions): the energy that each function brings to the sound, relative to all
    of the sound at a place, over the trial places.

    answer: B (frequencies, patterns, functions); fields: F (places, frequencies, functions). The
    fourth power counts most the places that need a function most."""
    share = []
    for field in fields:
        sound = np.linalg.norm(answer @ field[:, :, None], axis=(1, 2))  # over all patterns
        share.append((np.abs(field) / sound[:, None]) ** 4)
    power = (np.abs(answer) ** 2).sum(axis=1)
    return power * np.sqrt(np.mean(share, axis=0))


def _choose(brought: np.ndarray, leave_out_db: float) -> np.ndarray:
    """The functions that a group of frequencies keeps, the most important first: as many as it
    takes until all others together bring less than leave_out_db."""
    energy = brought.mean(axis=0)
    order = np.argsort(-energy, kind="stable")
    left_out = np.cumsum(energy[order][::-1])[::-1]  # if one stops before this function
    return order[: max(1, int((left_out > 10.0 ** (-leave_out_db / 10.0)).sum()))]


@dataclass(frozen=True)
class BandAnswer:
    """The board's half for one band, as the file holds it."""

    band: Band
    patterns: int  # it answers for the first so many
    functions: list[np.ndarray]  # for each group (functions, 2) int: i and j, most important first
    answer: np.ndarray  # bytes: [group][frequency][tile of 16 patterns][function]{16, 16}
    step: np.ndarray  # [group][frequency][function]
    power: np.ndarray  # the same order: sum over the patterns of |B|^2

    def arrays(self, number: int) -> dict[str, np.ndarray]:
        """Its arrays under the names that the file of band `number` has."""
        name = f"band{number}."
        return {
            name + "window_s": np.array([self.band.window_s]),
            name + "edge_hz": np.array(self.band.edge_hz),
            name + "first": np.array([float(self.band.first)]),
            name + "frequencies": np.array([float(self.band.count)]),
        } | self.of_patterns(name)

    def of_patterns(self, name: str) -> dict[str, np.ndarray]:
        """Those of its arrays that belong to its patterns, under names that begin with `name`: so a
        band can answer for the patterns along the strings beside the others."""
        return {
            name + "patterns": np.array([float(self.patterns)]),
            name + "functions": np.array([float(len(f)) for f in self.functions]),
            name + "function": np.concatenate(self.functions).astype(np.uint8),
            name + "answer": self.answer,
            name + "step": self.step,
            name + "power": self.power,
        }


def _of_a_group(
    shapes: Shapes, motion: np.ndarray, freq_hz: np.ndarray, wanted: np.ndarray, cells: Cells
) -> tuple[np.ndarray, np.ndarray]:
    """What the functions `wanted` answer at a group's frequencies, (frequencies, patterns,
    functions), and what each brings there, (frequencies, functions)."""
    answer = board_answer(shapes, motion, freq_hz, wanted)
    half_waves = shapes.face.half_waves[wanted]
    sounds = [direct_sound(p, freq_hz, cells) for p in trial_places(shapes.face.sides_m)]
    fields = np.array([cells.on_functions(s, half_waves) for s in sounds], np.complex64)
    return answer, _brought(answer, fields)


def work_out(shapes: Shapes, patterns: Patterns, band: Band) -> BandAnswer:
    """The board's half for a band (overview): group by group, all that could matter, the choice,
    and the bytes. Raises MicsError if the body's modes do not reach the band's top."""
    count = patterns.upto(band.edge_hz[3], TILE)
    wanted = candidates(shapes, band)
    half_waves = shapes.face.half_waves[wanted]
    most = half_waves.max(axis=0)
    cells = Cells.cut(band.cells, shapes.face.sides_m, most, shapes.outline_m)
    functions, steps, powers = [], [], []
    raw = bytearray()  # it grows in place: 400 MB in pieces would need twice the room to be joined
    for start in range(0, band.count, GROUP):
        freq = band.freq_hz[start : start + GROUP]
        answer, brought = _of_a_group(shapes, patterns.motion[:count], freq, wanted, cells)
        chosen = _choose(brought, band.leave_out_db)
        functions.append(half_waves[chosen])
        for at_f in answer:
            packed, step = tiles(at_f[:, chosen])
            raw += packed.tobytes()
            steps.append(step)
            powers.append((np.abs(at_f[:, chosen]) ** 2).sum(axis=0).astype(float))
        del answer, brought  # a group of the top band is 200 MB, and the next one needs the room
    answer = np.frombuffer(raw, np.uint8)
    return BandAnswer(band, count, functions, answer, np.concatenate(steps), np.concatenate(powers))
