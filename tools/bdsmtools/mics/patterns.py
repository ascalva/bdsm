# -- Mics / Patterns: the few ways in which the bridges move, the slow ones first ------------------
# OBJECT:    the patterns: motions of the points on the bridges at which the live board feels its
#            strings, so ordered that the first few are enough for all that sounds low.
# INVARIANT: over the strings' ends the patterns are orthonormal. A pattern moves the points of one
#            run only (one bridge in one direction) and is exactly zero at all others. Up to each
#            edge of EDGES_HZ the patterns that upto() names leave out no more of the modes there
#            than MISS_DB says, of what the points can show at all (along the strings:
#            ALONG_MISS_DB).
# ENFORCED:  test: tests/python/test_mics_patterns.py.
# SEE:       ADR-0007 13 (why patterns, and what it saves); fem's live board table (where the points
#            come from); core's output/mic_filters.hpp (which gathers the forces onto the patterns);
#            bands.py and air.py (which work out what each pattern sounds like).
"""From the strings' forces to a few patterns of the bridges.

A piano has 236 strings, and each pushes its bridge up and down and across: 472 forces. The live
board feels them at 184 points along its bridges, where each string's force is shared among the four
points beside it. A filter from every point to every microphone would be 184 filters for each. But
the bridges cannot move in 184 independent ways at every pitch. At 300 Hz the board's waves are so
long that they move in some 26 ways, seen with an error of 40 dB; at 1 kHz in 43, at 4 kHz in 88. So
the forces are gathered onto patterns first, and whatever sounds low is filtered for the first few
of them only.

What a pattern is
-----------------
A pattern is a column w_q over the strings' ends: how far each of them moves in it. The columns are
orthonormal. By reciprocity a set of forces f_r pushes the pattern with

    F_q = sum_r w_rq f_r = sum_a W_aq f_a

where f_a are the forces at the points and W the same column in terms of the points (weight). Mode m
moves the pattern by g_mq = sum_r w_rq V_rm (motion), and what a microphone hears of the force is

    p = sum_q F_q sum_m g_mq R_m G_m

with R_m the mode's response and G_m its sound at the microphone. If the columns spanned everything
that the points can show there would be no error at all. A prefix of them leaves something out, and
how much is up to the order in which they come.

How they are found
------------------
Run by run: the bass bridge up and down, the treble bridge up and down, then both across. In a run,
band after band from below (EDGES_HZ):

    1. take the motions of the band's modes at the strings' ends, as far as the points show them;
    2. take away what the patterns found so far hold of them;
    3. of the rest, take the strongest directions (singular vectors), as many as it needs until what
       is still left out is smaller than MISS_DB.

So the patterns of the lowest band come first, and those of the next band add what is new there. All
runs' patterns are then put into one order: by band, and in a band the strongest first. That keeps
each run's own order.

Why more may be missing higher up. A sound at 10 kHz comes from hundreds of modes at once, and what
the filters leave out of one is hidden under all others. Lower down a single mode can be all there
is.

Why their number is filled up. The engine multiplies 16 patterns at a time. A pattern of zeros that
fills up the last sixteen costs nothing to add here and spares it a special case.

Along the strings
-----------------
A string that is struck hard gets longer and shorter, and so it pulls its bridge along itself too.
The small live board does not know that pull, but the full one does, and its microphones have to
hear it. These are 236 forces more, and they have patterns of their own, found in the same way (the
second call of find(), with Points.along() and ALONG_MISS_DB). A pattern of the pulls along does not
mix with the others, so whoever has no such forces leaves these patterns out and changes nothing.

Where they act: at the places of the pulls up and down, with the same weights. What a set of places
can show depends on how finely the bridges bend and tip, and that is the same for all directions.
For the Steinway B's board these places lose as little of the sound of a pull along as of one up or
across: 41 dB below it up to 3 kHz, 36 at 4, 31 at 6. A set of 24 places, which is enough for what
the strings feel, would miss it by 15 dB at 1.5 kHz and by 6 at 4 (29 December 2026).

How much these patterns may leave out. At one newton a pull along is heard more softly than a pull
up: by some 28 dB below 300 Hz, by 8 to 17 up to 1 kHz, and by 2 to 8 above. So ALONG_MISS_DB is
looser than MISS_DB, by 20 dB at the lowest pitches and by 8 to 15 above, and 48 patterns do instead
of 80. What they leave out, beside the sound of an equal pull up and beside what the others leave
out of that one [dB]:

    up to         300 Hz    1 kHz    2.1    3.0    4.7    7    9    14
    a pull along     -47      -42    -35    -32    -30  -26  -26   -16
    a pull up        -47      -43    -42    -40    -35  -31  -28   -17
"""

from __future__ import annotations

from dataclasses import dataclass
from itertools import pairwise

import numpy as np

from bdsmtools.mics.packing import TILE, rounded_up
from bdsmtools.mics.shapes import MicsError

# The bands in which the patterns are looked for [Hz], and what each may leave out of its modes'
# motions [dB], relative to all of that motion. Chosen by what the filters then miss of the sound
# (ADR-0007 13).
EDGES_HZ = (0, 300, 600, 1000, 1500, 2100, 3000, 4200, 6000, 8200, 10000, 12000, 14000)
MISS_DB = (-40, -40, -40, -40, -40, -40, -36, -32, -28, -24, -18, -18)
ALONG_MISS_DB = (-20, -25, -28, -28, -28, -28, -27, -24, -20, -10, -5, -3)  # along the strings

_NOTHING = 1e-6  # a direction that the points show so much weaker than the strongest is rounding


@dataclass(frozen=True)
class Points:
    """The points on the bridges at which a live board feels its strings (its table's point.* and
    string.point* arrays)."""

    read: np.ndarray  # (2 S, P): how far a string's end moves when a point moves by 1
    arc_m: np.ndarray  # (P) where on its bridge each point lies
    first: np.ndarray  # (R + 1) int: the points of run r are first[r] .. first[r + 1] - 1
    four: np.ndarray  # (2 S, 4) int: the points of read's row that are not 0, as the table has them
    share: np.ndarray  # (2 S, 4): their numbers in read; so much of an end's force each one gets

    @classmethod
    def of_live_table(cls, arrays: dict[str, np.ndarray]) -> Points:
        """The points of a live board's table. Raises MicsError if a run's points do not lie side
        by side, or a string reads a point that is not there."""
        arc = arrays["point.arc_m"]
        which = arrays["string.point"].astype(int)  # (2 S, 4)
        if which.max() >= len(arc):
            raise MicsError("a string reads a point that the live board's table does not have")
        read = np.zeros((len(which), len(arc)))
        np.add.at(read, (np.arange(len(which))[:, None], which), arrays["string.point_weight"])
        run = 2 * arrays["point.axis"].astype(int) + arrays["point.bridge"].astype(int)
        new = np.flatnonzero(np.diff(run)) + 1
        if len(new) + 1 != len(np.unique(run)):
            raise MicsError("the points of one bridge and direction do not lie side by side")
        return cls(read, arc, np.r_[0, new, len(arc)], which, arrays["string.point_weight"])

    def runs(self) -> list[tuple[np.ndarray, np.ndarray]]:
        """For each run its strings' ends and its points, as indices. An end that reads no point
        belongs to none."""
        out = []
        for low, high in pairwise(self.first):
            points = np.arange(low, high)
            out.append((np.flatnonzero(np.abs(self.read[:, points]).sum(axis=1) > 0.0), points))
        return out

    def along(self) -> Points:
        """The points of the pulls along the strings: those of the pulls up and down once more, at
        the same places and with the same weights (overview). Its rows are the S strings."""
        strings = len(self.four) // 2
        first, read, arc = [0], [], []
        number = np.zeros(len(self.arc_m), dtype=int)  # of each point among the new ones
        for ends, points in self.runs():
            if ends[0] >= strings:  # a run of the pulls across
                continue
            number[points] = first[-1] + np.arange(len(points))
            first.append(first[-1] + len(points))
            read.append(self.read[:strings, points])
            arc.append(self.arc_m[points])
        return Points(
            np.hstack(read),
            np.concatenate(arc),
            np.array(first),
            number[self.four[:strings]],
            self.share[:strings],
        )


@dataclass(frozen=True)
class Patterns:
    """The patterns of the bridges, the slow ones first (overview), filled up with zeros to a
    multiple of 16."""

    weight: np.ndarray  # (P, Q): a point's share in each pattern
    motion: np.ndarray  # (Q, M): g, how far each mode moves each pattern [1/sqrt(kg)]
    band: np.ndarray  # (Q) int: the band of EDGES_HZ that asked for it; the zeros have the last

    @property
    def count(self) -> int:
        """How many there are, the zeros included."""
        return len(self.band)

    def upto(self, freq_hz: float, multiple: int) -> int:
        """How many patterns a sound up to freq_hz needs, rounded up to a multiple: the first so
        many."""
        band = np.searchsorted(EDGES_HZ, freq_hz) - 1  # the band that freq_hz lies in, or ends
        return min(rounded_up(int((self.band <= band).sum()), multiple), self.count)


def _directions(read: np.ndarray) -> np.ndarray:
    """Orthonormal columns over a run's strings' ends that span all motions which its points can
    make them do."""
    u, s, _ = np.linalg.svd(read, full_matrices=False)
    return u[:, s > _NOTHING * s[0]]


def _new_in(motion: np.ndarray, found: np.ndarray, miss_db: float) -> tuple[np.ndarray, np.ndarray]:
    """The directions that a band's motions add to those found so far, the strongest first, until
    what is left out is below miss_db; and how strong each is, relative to all of the motion."""
    whole = np.linalg.norm(motion)
    if whole == 0.0:
        return np.zeros((len(motion), 0)), np.zeros(0)
    u, s, _ = np.linalg.svd(motion - found @ (found.T @ motion), full_matrices=False)
    left_out = np.sqrt(np.cumsum(s[::-1] ** 2)[::-1]) / whole  # if one stops before this direction
    count = int((left_out > 10.0 ** (miss_db / 20.0)).sum())
    return u[:, :count], s[:count] / whole


def _of_one_run(
    read: np.ndarray, motion: np.ndarray, freq_hz: np.ndarray, miss_db: tuple[float, ...]
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """One run's patterns as orthonormal columns over its strings' ends, the band that asked for
    each, and how strong it is there. miss_db: what each band may leave out."""
    can = _directions(read)
    found, band, strength = np.zeros((len(read), 0)), [], []
    for b, (low, high) in enumerate(pairwise(EDGES_HZ)):
        here = motion[:, (freq_hz >= low) & (freq_hz < high)]
        new, how = _new_in(can @ (can.T @ here), found, miss_db[b])
        room = can.shape[1] - found.shape[1]  # after so many there is nothing left to find
        new, how = new[:, :room], how[:room]
        # Once more orthonormal, because each step leaves a little rounding. Either sign of a
        # pattern would do; it keeps the one that it was found with.
        q, r = np.linalg.qr(np.hstack([found, new]))
        found = q * np.where(np.diag(r) < 0.0, -1.0, 1.0)
        band += [b] * len(how)
        strength += list(how)
    return found, np.array(band, dtype=int), np.array(strength)


def find(
    points: Points,
    strings: np.ndarray,
    freq_hz: np.ndarray,
    miss_db: tuple[float, ...] = MISS_DB,
) -> Patterns:
    """The patterns of a board (overview).

    strings: how far each mode moves the strings' ends, a row for each row of points.read: (2 S, M)
    as Shapes has it, or (S, M) along the strings. miss_db: what each band of EDGES_HZ may leave
    out. Raises MicsError if there are no modes to find any in."""
    if len(strings) != len(points.read):
        raise MicsError(f"{len(strings)} strings' ends in the shapes, {len(points.read)} on points")
    weight, motion, band, strength = [], [], [], []
    for ends, of_run in points.runs():
        read = points.read[np.ix_(ends, of_run)]
        columns, b, how = _of_one_run(read, strings[ends], freq_hz, miss_db)
        # The same motion in terms of the points: read x here = columns. Written into the run's own
        # rows, so that everything else is exactly zero.
        here = np.zeros((points.read.shape[1], len(b)))
        here[of_run] = np.linalg.pinv(read, rcond=_NOTHING) @ columns
        weight.append(here)
        motion.append(columns.T @ strings[ends])
        band.append(b)
        strength.append(how)
    all_bands, all_strengths = np.concatenate(band), np.concatenate(strength)
    if len(all_bands) == 0:
        raise MicsError("no mode of the body moves the bridges")
    order = np.lexsort((-all_strengths, all_bands))  # by band, and in a band the strongest first
    empty = -len(order) % TILE
    return Patterns(
        weight=np.pad(np.hstack(weight)[:, order], ((0, 0), (0, empty))),
        motion=np.pad(np.vstack(motion)[order], ((0, empty), (0, 0))),
        band=np.pad(all_bands[order], (0, empty), constant_values=len(MISS_DB) - 1),
    )
