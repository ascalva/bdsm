# -- Blocks / Design: the full board made small enough for blocks of 32 samples --------------------
# OBJECT:    a BlockBoard, every number that is played for the full board in a block; and how it is
#            made: the points on the bridges, the patterns along them and in time, every mode's own
#            numbers and resistance, the spring, the strings' own springs, and what is known of the
#            board without its modes.
# INVARIANT: every mode of the stepped board is in it, by itself or, from the end of the bands on,
#            as part of the spring; each mode has at least three times the resistance that its
#            patterns miss, and the points have none but the modes' and the spring's, those along
#            the strings excepted; the spring's parts have no negative eigenvalue.
# ENFORCED:  test: tests/python/test_blocks.py (against the engine's steps in time; the parts'
#            eigenvalues); proof.py (the balance of energy); check.py (the limits of ADR-0012 9).
# SEE:       stepped.py (the board that it describes); courses.py (one mode over a block, and the
#            words references, anchors and resistance); points.py; closing.py (what the loop with
#            the strings asks of the resistances); play.py (the numbers at work); table.py (the
#            file).
r"""What is played for the full board in a block of 32 samples.

The board has thousands of modes and 472 rows (a row: one string's end in one direction). Sample by
sample every row pushes every mode and is moved by it, some seven million products a sample. Three
things that are true of every soundboard make far fewer of them. How many points, which bands and up
to where are choices (`Spec`); the numbers in this overview are for the usual ones.

1. Points
---------
The bridges move in smooth curves, so 176 points carry the motion of all rows (points.py): the
matrix S, four numbers in each row.

2. Patterns along the bridges
-----------------------------
The modes are taken in bands of 1.8 kHz. Those of one band have wave lengths that are alike, so that
their motions at the points are made of some 60 to 110 patterns: the weights of the band's modes at
the points are the product

    Q = P M,        P: points x patterns,    M: patterns x modes,

of the strongest patterns that there are. How much of a mode's weights may be lost goes by its
frequency (`Spec.misfit`): a twentieth of a percent in the bass, some percent in the treble, where
the strings die away by themselves and the ear is less sure.

3. Patterns in time
-------------------
Within a block of two thirds of a millisecond the modes of one band run nearly alike too. Twelve
patterns in time serve a band, and six or eight mixtures of them a narrow band of 300 Hz
(courses.py). For each mode there remain 2 x 6 or 2 x 8 numbers for the way in and as many for the
way out.

All in all a mode costs some 120 products in a block instead of 472 in every sample.

Where the bands end, the modes end. Those above, if there are any, become part of the spring before
anything else is done (stepped.py, `below`). No string has a partial above 16 kHz, so bands up to
16.2 kHz leave out nothing that rings and save the work on two modes of five.

What the points cannot carry: the strings' own springs
------------------------------------------------------
Where a string stands, the bridge also gives way locally, under its pin. That is fine in space, and
points that several strings share smear it over the neighbors. It comes from the highest modes and
from the spring for everything above, far over their resonances, so it is itself a spring. Hence a
part of it is given back to the strings directly:

    M = S L S' + D + rest.

M is what the highest modes (from 12.6 kHz up) and the spring give at rest, between all rows, less
what the points carry of those modes; L a spring between the points; D a small matrix for each key
and direction, between its one to three strings. L and D are found in turns, each the best without
negative eigenvalues while the other stands still, a thousand times. On a bridge of solid wood the
strings of a key need this to beat and die away together as they should; a thin plate does with a
number for each row (`springs="row"`).

The resistances
---------------
Every mode has one, on what the references leave of the forces (courses.py): three times what its
patterns miss, and at least `LEAST_RESISTANCE`. Half of it is more than the mode needs for itself.
The other half pays for rounding: over the points, these halves together come to more than ten times
what the rounding of the closed loop can do to the balance of energy in double precision, even with
strings twice as strong as a piano's (closing.py; proof.py counts it for every table). So the points
have no resistance of their own, but for those along the strings. And what the modes have is next to
nothing: by all of it together a point conducts some 3e-8 m/(N s), at most points less than a
ten-thousandth of what the board conducts there.

Along the strings
-----------------
A string also pulls along itself, by its steel: it is a rod too, and the bridge holds its end
(strings.py). A table may have a third row for that, for every string, and points of its own that
carry this motion (`Spec.along`). They are few, for it is not a string's end that moves along it
but the top of the whole bridge, and what they miss is hardly heard: check.py asks how much. The
third direction is put behind the two others, which stay as they are without it:

- its points come after the others, and its rows read them only. On each bridge they stand closer
  together at the low end, where the strings that push along themselves are (`Spec.along_widen`);
- in each band these points move with the patterns that are there as far as those go, and what is
  left of their motion gets some ten patterns more, in which the other points stand still;
- modes from `Spec.along_hz` on stand still in this direction (stepped.py, `still_along`);
- its springs L and D are found for themselves. Of M every mode has a part there and not the highest
  only, because the few points miss some of the give of most of them;
- each of its points has a small resistance of its own (`ALONG_RESISTANCE`). In this direction the
  strings hold the bridge some four hundred times as hard as across, and what the closed loop is off
  by grows with the square of that; what the modes have there would pay for a quarter of it on the
  Steinway B. By this resistance a point conducts at most 1.4e-8 m/(N s) more. On both grands that
  is less than a hundredth of what the board conducts at the strings' ends, from 100 Hz up, and less
  than a ten-thousandth from 1 kHz up.

So the modes tie the third direction to the two others, and nothing else does; and as long as
nothing pulls along the strings, a board that has it does what one without it does.

What is known without the modes
-------------------------------
`finish` puts together what holds for all modes at once, as matrices over the points: `lags`, the
change of speed l = 0 .. 31 samples after a force, resistances included, from the engine's own step
and not from the patterns, so that inside a block the board is exact at the points; and what the
references stand for, `rest`, the place under a steady force, and `swing`, the speed at the block's
start under one that changes its sign from sample to sample.
"""

from __future__ import annotations

import dataclasses
import itertools
import math
from dataclasses import dataclass, field
from typing import Any

import numpy as np
import scipy.linalg

from bdsmtools.blocks.courses import RESISTOR_LAGS, Courses, K, courses, missing_resistance
from bdsmtools.blocks.points import (
    ALONG,
    Group,
    Places,
    first_points,
    fit_points,
    how_many,
    told_apart,
)
from bdsmtools.blocks.stepped import MODES_END, SteppedBoard, below, still_along
from bdsmtools.fem.live_board import AXES, BRIDGES

TIME_PATTERNS = 12  # of a band
# How much of a mode's weights may be lost, from each frequency on [Hz]: root of a mean square.
MISFIT = (
    *((0.0, 0.0005), (300.0, 0.002), (1800.0, 0.007), (3600.0, 0.015), (5400.0, 0.03)),
    *((7200.0, 0.06), (9000.0, 0.08), (10800.0, 0.12), (14400.0, 0.2), (18000.0, 0.25)),
    (19800.0, 0.3),
)
OWN_FROM_HZ = 12600.0  # modes from here on lend their missing give to the strings' own springs
ALONG_FROM_HZ = 0.0  # and along the strings from here on
LEAST_RESISTANCE = 5e-8  # of every mode and of the spring [T]: for all that is rounded in double
# And of each point along the strings by itself, beside half of what it answers at once.
ALONG_RESISTANCE = 2e-7
SPARE = 3.0  # by how much a mode's resistance exceeds what its patterns miss
SPRING_TURNS = 1000  # of L and D


def narrow_patterns(low_hz: float) -> int:
    """How many patterns in time a narrow band has that begins at this frequency. The balance of
    energy needs eight from 600 to 1200 Hz only. But the loudest partials lie low, and what six
    leave of them would be a hiss at the microphones above 16 kHz."""
    return 8 if low_hz < 3600.0 else 6


def strongest(products: np.ndarray, count: int) -> np.ndarray:
    """The `count` strongest directions of a symmetric matrix, as columns, the strongest first."""
    return np.linalg.eigh(products)[1][:, ::-1][:, :count]


def mirrored(a: np.ndarray) -> np.ndarray:
    """a, whose two halves differ at most by the rounding of the product that made it, with two
    halves that are the same to the bit."""
    return 0.5 * (a + a.swapaxes(-1, -2))


def not_negative(a: np.ndarray) -> np.ndarray:
    """The nearest symmetric matrix without negative eigenvalues."""
    values, vectors = np.linalg.eigh(mirrored(a))
    return mirrored((vectors * np.maximum(values, 0.0)) @ vectors.T)


# ==================================================================================================
# What is played
# ==================================================================================================


def even_bands(width_hz: float, top_hz: float) -> tuple[float, ...]:
    """The edges of bands of one width from 0 to top_hz; the last one may be narrower. Raises
    ValueError if there can be none."""
    if not (0.0 < width_hz < math.inf and 0.0 < top_hz < math.inf):
        raise ValueError(f"bands of {width_hz:g} Hz up to {top_hz:g} Hz")
    return (*np.arange(0.0, top_hz * (1.0 - 1e-9), width_hz).tolist(), float(top_hz))


@dataclass(frozen=True)
class Spec:
    """What may be chosen. The usual numbers are those with which the Steinway B's board of record
    holds every limit at 48 and at 44.1 kHz (27 December 2026). The concert grand's bridges are
    longer, by 40 percent in the bass and by 20 in the treble; it holds them all with as many
    points, if these are 16, 24, 64 and 72 and gap_m is 0.025."""

    # Points of the bass bridge up and down, across, of the treble bridge up and down, across: how
    # many, spread evenly, or the place of each along the bridge [m]. Across, the short bass bridge
    # needs more of them than its motion up and down: with 16 it lacks some of the give that a
    # string feels in its own place at 60 Hz, and misses the limit for that.
    points: tuple[Group, ...] = (16, 20, 66, 74)
    # Points of the bass bridge and of the treble bridge for the motion along the strings: how many,
    # or the place of each [m]; none at all: the table has no rows for that direction.
    along: tuple[Group, ...] = ()
    # Where only their number is said, the last two of a bridge stand so many times as far apart as
    # its first two (points.py).
    along_widen: float = 2.5
    # The modes from here on stand still along the strings [Hz]. As rods they have no partials that
    # matter above it.
    along_hz: float = 9000.0
    # What a stretch of bridge without strings counts for at most when points are spread [m]; None:
    # for as much as it is long. For a long bridge, whose keys stand far apart at one end
    # (points.py).
    gap_m: float | None = None
    # Where the bands begin and end, from 0 on [Hz]. The modes from the last edge on are made part
    # of the spring, and so are those from 0.45 of the sample rate on, wherever the bands end. No
    # string has a partial above 16 kHz.
    bands_hz: tuple[float, ...] = even_bands(1800.0, 16200.0)
    narrow_hz: float = 300.0  # the width of the narrow bands in them
    # The share of a mode's weights that may be lost, from each frequency on [Hz]. It says how many
    # patterns a band gets.
    misfit: tuple[tuple[float, float], ...] = MISFIT
    # The strings' own springs: one matrix for each "key", as bridges of solid wood need it, or one
    # number per "row", for the glued plate of ADR-0004.
    springs: str = "key"

    @property
    def axes(self) -> int:
        """How many directions of the strings' ends the table has rows for."""
        return AXES + bool(self.along)

    @property
    def all_points(self) -> int:
        """The points of all directions."""
        return how_many(self.points) + how_many(self.along)

    def recipe(self) -> dict[str, Any]:
        """The same as plain values that JSON can hold, and the same ones for the same choices: 300
        and 300.0 are written alike, for a table's name depends on it. Gaps that count for as much
        as they are long are not spoken of, nor is a third direction that is not there."""

        def plain(groups: tuple[Group, ...]) -> list[Any]:
            return [g if isinstance(g, int) else [float(x) for x in g] for g in groups]

        said = dataclasses.asdict(self) | {
            "points": plain(self.points),
            "bands_hz": [float(x) for x in self.bands_hz],
            "narrow_hz": float(self.narrow_hz),
            "misfit": [[float(x) for x in pair] for pair in self.misfit],
        }
        for optional in ("gap_m", "along", "along_widen", "along_hz"):
            del said[optional]
        if self.gap_m is not None:
            said["gap_m"] = float(self.gap_m)
        if self.along:
            said["along"] = plain(self.along)
            said |= {k: float(getattr(self, k)) for k in ("along_widen", "along_hz")}
        return said

    @classmethod
    def from_recipe(cls, said: dict[str, Any]) -> Spec:
        """The way back from `recipe`; what is not said is as usual. Raises ValueError for a name
        that is none of its settings."""
        unknown = set(said) - {f.name for f in dataclasses.fields(cls)}
        if unknown:
            raise ValueError(f"no such setting: {', '.join(sorted(unknown))}")
        names = ("points", "along", "bands_hz", "misfit")
        lists = {k: tuple(said[k]) for k in names if k in said}
        for k in {"points", "along", "misfit"} & set(lists):
            lists[k] = tuple(g if isinstance(g, int) else tuple(g) for g in said[k])
        return cls(**(said | lists))

    def check(self) -> None:
        """Raises ValueError for what cannot be, whatever the board is."""
        if self.springs not in ("key", "row"):
            raise ValueError(f'springs: "key" or "row", not {self.springs!r}')
        if len(self.points) != BRIDGES * AXES or len(self.along) not in (0, BRIDGES):
            raise ValueError(
                f"the points are said for {BRIDGES * AXES} groups, those along the strings for "
                f"{BRIDGES}, not for {len(self.points)} and {len(self.along)}"
            )
        if not self.along_hz > 0.0:
            raise ValueError(f"modes that stand still along the strings from {self.along_hz:g} Hz")
        if not 0.0 < self.along_widen < math.inf:
            raise ValueError(f"distances that grow {self.along_widen:g} times along a bridge")
        if self.gap_m is not None and not self.gap_m > 0.0:
            raise ValueError(f"bare bridge that counts for {self.gap_m:g} m")
        edges = self.bands_hz
        if len(edges) < 2 or edges[0] != 0.0 or not (np.diff(edges) > 0.0).all():
            raise ValueError(f"the edges of the bands have to rise from 0 Hz, not {edges}")
        if not self.narrow_hz > 0.0:
            raise ValueError(f"narrow bands of {self.narrow_hz:g} Hz")
        rises = [f for f, _ in self.misfit]
        if rises[:1] != [0.0] or rises != sorted(set(rises)):
            raise ValueError(
                f"the shares that may be lost have to be said from 0 Hz on, not {rises}"
            )
        if not all(0.0 < share < 1.0 for _, share in self.misfit):
            raise ValueError("a share that may be lost lies between 0 and 1")

    def may_lose(self, freq_hz: np.ndarray) -> np.ndarray:
        """`misfit` at these frequencies."""
        from_hz, share = np.array(self.misfit).T
        return share[np.searchsorted(from_hz, freq_hz, side="right") - 1]


@dataclass(frozen=True)
class NarrowBand:
    """300 Hz of modes with their patterns in time, t of them."""

    low_hz: float  # its modes lie from here
    high_hz: float  # to just below here
    first: int  # their numbers on the board: from first to last - 1
    last: int
    mix_in: np.ndarray  # (TIME_PATTERNS, t) its patterns, made of the band's
    mix_out: np.ndarray  # (TIME_PATTERNS, t)


@dataclass(frozen=True)
class Band:
    """1.8 kHz of modes, r patterns along the bridges."""

    low_hz: float
    high_hz: float
    first: int
    last: int
    point_weight: np.ndarray  # (points, r) P
    mode_weight: np.ndarray  # (modes of the band, r) M'
    time_in: np.ndarray  # (K, TIME_PATTERNS) patterns of a block's 32 forces
    time_out: np.ndarray  # (K + 2, TIME_PATTERNS) of the 33 speeds and the place over K T
    into: np.ndarray  # (modes, 2, 8) how the narrow band's patterns push the state; behind the
    out: np.ndarray  # (modes, 2, 8)  first t numbers zeros; which of them show each state
    narrow: tuple[NarrowBand, ...]

    def courses(self) -> tuple[np.ndarray, np.ndarray]:
        """(modes, 2, K) and (modes, K + 2, 2): `Courses.into` and `.out` as the patterns have
        them."""
        into = np.empty((len(self.into), 2, K))
        out = np.empty((len(self.out), K + 2, 2))
        for q in self.narrow:
            at, t = slice(q.first - self.first, q.last - self.first), q.mix_in.shape[1]
            into[at] = self.into[at, :, :t] @ (self.time_in @ q.mix_in).T
            out[at] = ((self.time_out @ q.mix_out) @ self.out[at, :, :t].transpose(0, 2, 1))[:]
        return into, out


@dataclass(frozen=True)
class SpringPart:
    """The one step of all the spring's modes, for 1 kg, with the two patterns that say it
    exactly."""

    time_in: np.ndarray  # (K, 2)
    time_out: np.ndarray  # (K + 2, 2)
    into: np.ndarray  # (2, 2) state x pattern
    out: np.ndarray  # (2, 2) state x pattern
    block_step: np.ndarray  # (2, 2)
    turn_per_s: float
    resistance: float  # [T]
    lags: np.ndarray  # (K,) its change of speed after 1 N, its resistance included
    rest: float  # [m] and [m/s] under the references, its resistance included
    swing: float


@dataclass(frozen=True)
class BlockBoard:
    """Every number that is played for the board (the overview). P points, N modes."""

    rate_hz: float
    top_hz: float  # the modes end here; what the whole board has above is in the spring
    along_hz: float  # from here on they stand still along the strings; 0 without that direction
    places: Places  # where the points stand
    row_weight: np.ndarray  # (rows, P) S: four numbers in each row
    bands: tuple[Band, ...]
    block_step: np.ndarray  # (N, 2, 2) each mode's 32 steps at once
    turn_per_s: np.ndarray  # (N,) Omega
    resistance: np.ndarray  # (N,) of each mode [T]
    course: np.ndarray  # (N, K + 1) for the microphones: Courses.lags, .swing behind
    spring: SpringPart
    spring_points: np.ndarray  # (P, P) L: what the points weigh for the spring's modes
    spring_own: np.ndarray  # (rows, rows) D: the same for the strings' own, 0 but within the keys
    # (P, P) the modes' and the spring's, as the points have them, and what those along the strings
    # have of their own.
    point_resistance: np.ndarray
    lags: np.ndarray  # (K, P, P)
    rest: np.ndarray  # (P, P)
    swing: np.ndarray  # (P, P)

    @property
    def modes(self) -> int:
        """N."""
        return len(self.block_step)

    def weights(self) -> np.ndarray:
        """(P, N) Q = P M: the modes' weights at the points."""
        return np.concatenate([b.point_weight @ b.mode_weight.T for b in self.bands], axis=1)


# ==================================================================================================
# How it is made
# ==================================================================================================


@dataclass
class Draft:
    """Everything of a BlockBoard but what is known of it without its modes (`finish`)."""

    stepped: SteppedBoard  # without the modes above the bands
    courses: Courses  # of the modes
    spring_courses: Courses  # of the spring's one step
    top_hz: float
    along_hz: float
    places: Places
    row_weight: np.ndarray
    bands: tuple[Band, ...]
    resistance: np.ndarray
    spring_points: np.ndarray
    spring_own: np.ndarray
    said: dict[str, Any] = field(default_factory=dict)  # what came out, for the report

    def weights(self) -> np.ndarray:
        """(P, N) as BlockBoard's."""
        return np.concatenate([b.point_weight @ b.mode_weight.T for b in self.bands], axis=1)

    def finish(self) -> BlockBoard:
        """The board, with the matrices over its points."""
        T = 1.0 / self.stepped.rate_hz
        Q, c, s, L = self.weights(), self.courses, self.spring_courses, self.spring_points
        # 1. Lag by lag what the points answer: the modes, exactly as they are stepped, the spring.
        lags = np.stack([(Q * c.lags[k]) @ Q.T + s.lags[k, 0] * L for k in range(K)])
        # 2. The resistances of both, and those of the points along the strings.
        resistance = mirrored(T * ((Q * self.resistance) @ Q.T + LEAST_RESISTANCE * L))
        along = np.flatnonzero(self.places.direction == ALONG)
        resistance[along, along] += ALONG_RESISTANCE * 0.5 * lags[0, along, along]
        lags += RESISTOR_LAGS[:, None, None] * resistance
        # 3. What the references stand for: a steady force moves the points once and for all, a
        #    swinging one leaves them swinging, and each resistance has its part in both.
        rest = (Q * c.rest) @ Q.T + s.rest[0] * L + K * T * resistance
        swing = (Q * c.swing) @ Q.T + s.swing[0] * L - 2 * K * resistance
        # 4. The spring's own step: two patterns say it all.
        time_in, time_out = np.linalg.qr(s.into[0].T)[0], np.linalg.qr(s.out[0])[0]
        least = LEAST_RESISTANCE * T
        return BlockBoard(
            rate_hz=self.stepped.rate_hz,
            top_hz=self.top_hz,
            along_hz=self.along_hz,
            places=self.places,
            row_weight=self.row_weight,
            bands=self.bands,
            block_step=c.block_step,
            turn_per_s=self.stepped.modes.turn_per_s,
            resistance=self.resistance,
            course=np.column_stack([c.lags.T, c.swing]),
            spring=SpringPart(
                time_in=time_in,
                time_out=time_out,
                into=s.into[0] @ time_in,
                out=(time_out.T @ s.out[0]).T,
                block_step=s.block_step[0],
                turn_per_s=float(self.stepped.spring_step.turn_per_s[0]),
                resistance=LEAST_RESISTANCE,
                lags=s.lags[:, 0] + RESISTOR_LAGS * least,
                rest=float(s.rest[0] + K * T * least),
                swing=float(s.swing[0] - 2 * K * least),
            ),
            spring_points=L,
            spring_own=self.spring_own,
            point_resistance=resistance,
            lags=mirrored(lags),
            rest=mirrored(rest),
            swing=mirrored(swing),
        )


@dataclass(frozen=True)
class _Carried:
    """Some of the rows, the points that carry them and nothing else, and what the modes do
    there."""

    rows: np.ndarray  # (rows, modes) W, the modes' weights at these rows
    places: Places
    reads: np.ndarray  # (rows, points) S: four numbers in each row
    # The modes' weights at the points in coordinates of these in which each counts by what the rows
    # have of it: S = V R with V'V = 1, and this is V'W. (points, modes)
    even: np.ndarray
    from_even: np.ndarray  # (points, points) R^-1, the way back from there
    to_points: np.ndarray  # (points, rows) what the rows do as what the points do, by least squares
    lost: float  # the part of the modes' weights that the points cannot follow

    @classmethod
    def by(
        cls, W: np.ndarray, first: tuple[np.ndarray, np.ndarray, Places], against: np.ndarray
    ) -> _Carried:
        """first: `first_points` for these rows; against: (modes,) what a mode's weights are held
        against when all modes are fitted together."""
        X = W / against
        S, lost = fit_points(X @ X.T, *first[:2])
        told_apart(S, first[2])
        R = np.linalg.cholesky(S.T @ S).T
        back, from_even = np.linalg.solve(R.T, S.T), np.linalg.inv(R)
        return cls(W, first[2], S, back @ W, from_even, from_even @ back, lost)

    def patterns(self, n: slice, left: np.ndarray, may_lose: np.ndarray) -> np.ndarray:
        """(points, r) as many of the strongest patterns of `left`, in even coordinates, as leave of
        it, all in all, no more than these modes n may lose of their weights at the rows."""
        weighted = left / may_lose[n]
        values, vectors = np.linalg.eigh(weighted @ weighted.T)
        room = (self.rows[:, n] ** 2).sum()
        left_out = np.searchsorted(np.cumsum(np.maximum(values, 0.0)), room, side="right")
        return vectors[:, ::-1][:, : len(values) - int(left_out)]


def make_draft(
    stepped: SteppedBoard, note: np.ndarray, bridge: np.ndarray, arc_m: np.ndarray, spec: Spec
) -> Draft:
    """The overview's three steps and the springs, for strings of these keys on these bridges at
    these places. stepped: with rows for as many directions as the choices ask for."""
    spec.check()
    assert len(stepped.weight) == spec.axes * len(note)
    edges = np.array(spec.bands_hz)
    stepped = below(stepped, spec.bands_hz[-1])
    if spec.along:
        stepped = still_along(stepped, spec.along_hz)
    if not len(stepped.freq_hz):
        raise ValueError(f"the board has no mode below {edges[-1]:g} Hz")
    # Two modes that nearly meet may stand in the other order once their losses are counted.
    freq = np.maximum.accumulate(stepped.freq_hz)
    # 1. The points. Every band counts alike, whatever its size, less what it may lose.
    band = np.searchsorted(edges, freq, side="right") - 1
    may_lose, bounds = spec.may_lose(freq), (0, AXES * len(note), len(stepped.weight))
    carried = []
    kinds = ((spec.points, range(AXES), None), (spec.along, (ALONG,), spec.along_widen))
    for (a, b), (groups, directions, widen) in zip(itertools.pairwise(bounds), kinds, strict=True):
        if not groups:
            continue
        W = stepped.weight[a:b]
        size = np.sqrt(np.bincount(band, (W**2).sum(axis=0), len(edges) - 1))
        size[size == 0.0] = 1.0  # a band in which nothing moves this way
        first_ones = first_points(arc_m, bridge, groups, spec.gap_m, tuple(directions), widen)
        carried.append(_Carried.by(W, first_ones, may_lose * size[band]))
    # 2. The bands with their patterns.
    c = courses(stepped.modes, stepped.rate_hz)
    missing = np.zeros(len(freq))
    bands = []
    for low, high in itertools.pairwise(spec.bands_hz):
        first, last = np.searchsorted(freq, [low, high])
        if last > first:
            inner = (*np.arange(low, high * (1.0 - 1e-9), spec.narrow_hz).tolist(), high)
            bands.append(_band(c, freq, carried, may_lose, inner, first, last, missing))
    # 3. The springs.
    draft = Draft(
        stepped=stepped,
        courses=c,
        spring_courses=courses(stepped.spring_step, stepped.rate_hz),
        top_hz=min(float(edges[-1]), MODES_END * stepped.rate_hz),
        along_hz=spec.along_hz if spec.along else 0.0,
        places=Places(
            *(
                np.concatenate([getattr(x.places, name.name) for x in carried])
                for name in dataclasses.fields(Places)
            )
        ),
        row_weight=scipy.linalg.block_diag(*(x.reads for x in carried)),
        bands=tuple(bands),
        resistance=np.maximum(LEAST_RESISTANCE, SPARE * missing),
        spring_points=np.zeros((0, 0)),
        spring_own=np.zeros((0, 0)),
    )
    _springs(draft, freq, carried, note, spec.springs)
    draft.said |= {"points_lose": [x.lost for x in carried], "missing": missing}
    return draft


def _along_the_bridges(
    carried: list[_Carried], n: slice, may_lose: np.ndarray
) -> tuple[np.ndarray, np.ndarray]:
    """The patterns along the bridges of these modes: (points, r) P and (modes, r) M'."""
    two, *third = carried
    # 1. Up and down and across: the strongest.
    U = two.patterns(n, two.even[:, n], may_lose)
    point_weight, mode_weight = two.from_even @ U, two.even[:, n].T @ U
    for x in third:
        # 2. Along the strings: with the patterns that are there as far as these go, by least
        #    squares over the modes, and then the strongest of what is left.
        goes = np.linalg.lstsq(mode_weight / may_lose[n, None], (x.even[:, n] / may_lose[n]).T)[0].T
        left = x.even[:, n] - goes @ mode_weight.T
        U = x.patterns(n, left, may_lose)
        point_weight = np.block(
            [
                [point_weight, np.zeros((len(point_weight), U.shape[1]))],
                [x.from_even @ goes, x.from_even @ U],
            ]
        )
        mode_weight = np.hstack([mode_weight, left.T @ U])
    return point_weight, mode_weight


def _band(
    c: Courses,
    freq: np.ndarray,
    carried: list[_Carried],
    may_lose: np.ndarray,
    inner_hz: tuple[float, ...],
    first: int,
    last: int,
    missing: np.ndarray,
) -> Band:
    """The band of the modes first to last - 1, whose narrow bands have these edges; writes into
    `missing` what each mode misses of resistance."""
    n = slice(first, last)
    # 1. Along the bridges.
    point_weight, mode_weight = _along_the_bridges(carried, n, may_lose)
    # 2. In time: the band's patterns, each mode's courses counted by their shape and not by their
    #    size.
    mine = c.take(n)
    into = mine.into / np.sqrt((mine.into**2).sum(axis=(1, 2), keepdims=True))
    out = mine.out / np.sqrt((mine.out**2).sum(axis=(1, 2), keepdims=True))
    time_in = strongest(np.einsum("nik,nil->kl", into, into), TIME_PATTERNS)
    time_out = strongest(np.einsum("nki,nli->kl", out, out), TIME_PATTERNS)
    # 3. The narrow bands: their patterns, their modes' numbers, and what is missing then.
    in_numbers, out_numbers = np.zeros((2, last - first, 2, 8))
    narrow = []
    for low, high in itertools.pairwise(inner_hz):
        a, b = np.searchsorted(freq[n], [low, high])
        if a == b:
            continue
        m, t = slice(a, b), narrow_patterns(low)
        y = np.einsum("nik,kl->nil", into[m], time_in)
        mix_in = strongest(np.einsum("nik,nil->kl", y, y), t)
        y = np.einsum("kl,nki->nil", time_out, out[m])
        mix_out = strongest(np.einsum("nik,nil->kl", y, y), t)
        in_numbers[m, :, :t] = mine.into[m] @ (time_in @ mix_in)
        out_numbers[m, :, :t] = np.einsum("kt,nki->nit", time_out @ mix_out, mine.out[m])
        narrow.append(NarrowBand(low, high, first + int(a), first + int(b), mix_in, mix_out))
    band = Band(
        low_hz=inner_hz[0],
        high_hz=inner_hz[-1],
        first=int(first),
        last=int(last),
        point_weight=point_weight,
        mode_weight=mode_weight,
        time_in=time_in,
        time_out=time_out,
        into=in_numbers,
        out=out_numbers,
        narrow=tuple(narrow),
    )
    as_played = band.courses()
    for q in narrow:
        m = slice(q.first - first, q.last - first)
        missing[q.first : q.last] = missing_resistance(
            mine.take(m), as_played[0][m], as_played[1][m]
        )
    return band


def _springs(
    draft: Draft, freq: np.ndarray, carried: list[_Carried], note: np.ndarray, kind: str
) -> None:
    """The spring at the points and the strings' own (the overview, "What the points cannot
    carry"), into the draft: for the first two directions together, and for the third by itself."""
    weights, of_spring = draft.weights(), draft.stepped.spring_weights
    modes_turn2 = draft.stepped.modes.turn_per_s**2
    spring_turn2 = draft.stepped.spring_step.turn_per_s[0] ** 2
    found, leave, row, point = [], [], 0, 0
    for x, lend_from_hz in zip(carried, (OWN_FROM_HZ, ALONG_FROM_HZ), strict=False):
        rows, points = (slice(a, a + n) for a, n in zip((row, point), x.reads.shape, strict=True))
        row, point = rows.stop, points.stop
        high = freq > lend_from_hz
        L, own, left = _spring(
            x,
            of_spring[rows, rows],
            weights[points][:, high],
            high,
            modes_turn2[high],
            spring_turn2,
            groups_of_rows(note, len(x.rows) // len(note)),
            kind,
        )
        found.append((L, own))
        leave += left
    draft.spring_points, draft.spring_own = (
        scipy.linalg.block_diag(*matrices) for matrices in zip(*found, strict=True)
    )
    if leave:
        draft.said["springs_leave"] = leave


def _spring(
    x: _Carried,
    of_spring: np.ndarray,
    at_points: np.ndarray,
    high: np.ndarray,
    turn2: np.ndarray,
    spring_turn2: float,
    groups: list[np.ndarray],
    kind: str,
) -> tuple[np.ndarray, np.ndarray, list[float]]:
    """L and D for these rows and their points; and what they leave of M, the root of the mean
    square within the keys and between them, where every row counts by its own size.

    of_spring: the board's spring between the rows; at_points: what the points have of the modes
    `high`, those that lend what is missing of them; turn2, spring_turn2: their Omega^2 and that of
    the spring's step; groups: the rows of every key in one direction."""
    S, W = x.reads, x.rows
    made = S @ at_points
    L = mirrored(x.to_points @ of_spring @ x.to_points.T)
    if kind == "row":
        # Each row gets back what it misses itself: one more mode of the spring's step for it.
        give = ((W[:, high] ** 2 - made**2) / turn2).sum(axis=1)
        give += (np.diag(of_spring) - np.einsum("ij,jk,ik->i", S, L, S)) / spring_turn2
        return L, np.diag(np.maximum(give, 0.0) * spring_turn2), []
    M = (W[:, high] / turn2) @ W[:, high].T - (made / turn2) @ made.T
    M = M * spring_turn2 + of_spring
    # Every row counts by its own size: the light strings of the treble beside the bass.
    size = np.sqrt(np.maximum(np.diag(M), 1e-3 * np.diag(M).max()))
    M, A = M / np.outer(size, size), S / size[:, None]
    back = np.linalg.pinv(A)
    keys = [np.ix_(g, g) for g in groups]
    own = np.zeros_like(M)
    for _ in range(SPRING_TURNS):
        rest = M - A @ L @ A.T
        for g in keys:
            own[g] = not_negative(rest[g])
        L = not_negative(back @ (M - own) @ back.T)
    rest = M - A @ L @ A.T
    for g in keys:
        own[g] = not_negative(rest[g])
    inside = own != 0.0
    left = (rest - own) ** 2
    leave = [float(np.sqrt(left[q].mean())) for q in (inside, ~inside)]
    return L, own * np.outer(size, size), leave


def groups_of_rows(note: np.ndarray, axes: int) -> list[np.ndarray]:
    """The rows of every key in one direction: first those up and down, key by key from the bass,
    then those across, and so on for as many directions as there are."""
    return [
        np.flatnonzero(note == key) + axis * len(note)
        for axis in range(axes)
        for key in np.unique(note)
    ]
