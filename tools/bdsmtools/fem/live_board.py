# -- FEM / Live board: a smaller table of the same soundboard, light enough to play live -----------
# OBJECT:    the table of the live soundboard (ADR-0012), made from the full board's: every mode up
#            to a split frequency, reached by way of some 130 points of the bridges that all strings
#            share, and above it a few broad modes for each key; and the command for it.
# INVARIANT: below the split every mode keeps its frequency, its decay and its mass; a string reads
#            at most four points of its own bridge and direction, with weights that add up to one,
#            and every push goes back by the weights that the motion came by; no number depends on a
#            sample rate; what a band leaves out is below the limit that the recipe sets for it.
# ENFORCED:  test: tests/python/test_live_board.py; how close the live board comes to the full one:
#            live_board_check.py, by this file's command before it writes a table.
# SEE:       board_table.py (the full board's table); mode_table.py (the file); ADR-0012 3 (the
#            form), its Appendix A (why power is preserved), its section 9 (how close it must be).
"""Makes the live soundboard's table from the full one.

    uv run python -m bdsmtools.fem.live_board FULL.bdsmt [--split-hz HZ] [--again] [--unchecked]

writes the live board's table beside it, as FULL-live-<hash>.bdsmt, and prints how much work it is.
First it holds the table against the full board, by tests 1 to 4 of ADR-0012's section 9 and by how
well the strings hear each other (live_board_check.py, some ten seconds). A table that misses a
limit is not written.

Why fewer numbers will do
-------------------------
On the full board each of the 236 strings pushes on each of thousands of modes, up and down and
across, and feels them all back, in every sample. That is right, and several times too much for
playing live. But a bridge is a stiff bar. Even at 10 kHz it moves as a smooth wave about 11 cm
long, while neighboring strings of the treble lie 6 mm apart. A smooth wave is known from a few
numbers in each wavelength, so on a treble bridge of 2.1 m some fifty say how all of its 204 strings
move. The live board carries those few. The way from the modes to the strings has four steps, and
each is a small table of weights:

    modes -> a band's own patterns -> the shared rows -> points on the bridge -> strings

It is explained here from the strings' end.

Points: a curve that the strings read
-------------------------------------
Each bridge has, for each of the two directions, a row of points. The motion between them is a
smooth curve, a sum of cubic B-splines:

    u(s) = sum_a N_a(s) U_a

    s     the place on the bridge, from its first string to its last [m]
    N_a   spline number a: a hump four intervals wide between evenly spaced knots
    U_a   what point a stands for: the velocity of the bridge near it [m/s]

At any place at most four splines are not zero, and they add up to one. So string i, which lies at
s_i, reads u_i = sum_a W_ia U_a with W_ia = N_a(s_i): four numbers. The points cost little, so there
are enough of them for the curve to be nearly exact.

Rows: the points that are enough
--------------------------------
The points could move in as many ways as there are points, but no mode of the board ever moves them
in most of those ways: a wave shorter than 11 cm does not occur. So where enough of them are known,
the others have no choice left:

    U_a = sum_r B_ar y_r

    y_r   how fast the r-th of the known points moves [m/s]
    B_ar  how far point a goes with it: 1 at that point itself, 0 at the other known ones, and in
          between whatever suits the modes best

The known points are the *rows*, about two in three. They are all that the board and the strings
tell each other: the engine solves for one force at each of them in every sample, and what that
costs grows with the square of their number. So this is the number to keep small.

Bands: fewer still
------------------
Slow modes have long waves, and fewer points say how those go. So the modes are sorted into bands of
frequency, and each band moves the rows through a few *patterns* of its own:

    y_r = sum_p L_rp z_p,    z_p = sum_n G_np v_n

    v_n   the velocity of mode n's coordinate
    G_np  how far mode n moves the one row that pattern p belongs to
    z_p   so this is how fast all modes of the band together move that row
    L_rp  the pattern: how far row r goes with it. Again 1 at its own row, 0 at the rows of the
          band's other patterns, and in between whatever suits the band's modes best

What a band costs in every sample is its modes times its patterns, once each way. The ones in B and
L cost nothing.

Why this is safe
----------------
In the full table mode n moves string i by g_in times its velocity (`port.weight`); here by

    g_in ~ sum_a W_ia sum_r B_ar sum_p L_rp G_np.

When string i pushes with the force f_i, the push goes back by the same weights, so that mode n gets
sum_i g_in f_i with the same g_in. The power that the strings give is then the power that the modes
take, sum_i f_i u_i = sum_n (sum_i g_in f_i) v_n, whatever the numbers in W, B, L and G are. The
shapes can be inexact, but they can neither make energy nor lose any.

How many, and which
-------------------
Write the motions of one bridge's strings in one direction as a matrix, a row for each string and a
column for each mode, and divide each row by r_i, the size of string i's own motion (the root mean
square of its g_in over the highest band). How fast a string dies away follows from the squares of
its own g_in, so it is the relative error that one hears, and a string near the end of the bridge,
which hardly moves, must be as right as one in the middle.

The singular value decomposition of such a matrix lists the shapes that it is made of in order of
strength, and the first few of them are the best that so few can do: what they leave out is the sum
of the squares of the singular values that follow. It is used twice for each bridge and direction.

    1. For the rows, on all bands at once, side by side, each divided by what may be left out of it.
       As many shapes are kept as bring that sum under `row_share` for all bands together, so no
       single band can lose more. There are as many rows.
    2. For each band on what the rows say of it. As many shapes are kept as bring all that is lost
       on the way, at the points, in the rows and here, under the band's limit. There are as many
       patterns.

So much for what the rows must be able to say. Which points stand for them is still free: r shapes
are known from their values at almost any r points, and the weights at the strings come out the
same. But with a bad choice the points between would follow by large weights of either sign. A good
one exists for which no weight is larger than 1 [1], and `_choose` finds one where none is larger
than 1.05. It is used for the rows among the points and for the patterns' rows among the rows.

The band's limit is a bound on its *misfit*,

    sqrt( sum_in (g_in - fit)^2 / r_i^2  /  sum_in g_in^2 / r_i^2 ),

0.3% for the lowest band and 20% for the highest. Where the modes lie far apart, one of them can be
all that a string hears of the others, and an error in it is heard by itself. Higher up a partial
sees many modes at once, and that forgives more: their errors have either sign and add up like steps
in random directions.

At the end the patterns of each band are filled up to a multiple of twelve and the rows to a
multiple of four, which is what the engine's loops take at a time, with the next strongest.

Above the split: every key's own modes
--------------------------------------
Above 10 kHz a hundred modes answer at any pitch, each of them hundreds of hertz wide. A string
feels their sum, which changes only slowly with frequency, and no longer hears the other keys
through them. So they are replaced, key by key and direction by direction. Their range is cut into
slices, and each slice becomes one broad mode that only the key's own strings feel:

    weight at string i    sqrt( sum_n g_in^2 ), over the slice's modes n: the same mean loss
    frequency             the one at which that weight gives way to a slow push as the slice does
    decay                 0.9 pi times the slice's width: neighbors flow together
                          (or the slice's own median decay, if that is faster)

What gives way at rest
----------------------
Far below the split all that lies above it is a spring: pushed slowly, the bridge gives way by some
millionths of a millimeter per newton, the most under the string itself. That moves the strings of
a key against each other by tenths of a cent and decides how long each of their motions lasts. The
table keeps it whole, as a matrix for each key and direction (`key.give_above`): what the full
board gives at the key's strings (`port.compliance`) less what the modes below the split hold.

What the engine works out by itself
-----------------------------------
All that depends on the sample rate, as with the full table. From `key.give_above` it takes what the
slices' modes hold, as it steps them, and carries the rest by two more modes for each key and
direction near the end of the band (ADR-0012 3.3).

[1] S. A. Goreinov, I. V. Oseledets, D. V. Savostyanov, E. E. Tyrtyshnikov, N. L. Zamarashkin, "How
    to find a good submatrix", in Matrix Methods: Theory, Algorithms and Applications (2010),
    247-256: the rows with the largest determinant, found by exchanging one at a time.
"""

from __future__ import annotations

import argparse
import dataclasses
import itertools
import math
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
from scipy.interpolate import BSpline
from scipy.linalg import qr

from bdsmtools.fem import mode_table
from bdsmtools.fem.mode_table import ModeTable

# Raise the number when the same recipe gives other numbers.
GENERATOR = "bdsmtools.fem.live_board 3"

KEYS = 88
LOWEST_NOTE = 21  # A0
BRIDGES = 2  # bass, treble
AXES = 2  # vertical, across: the order of the rows in the full table
DEGREE = 3  # of the splines: cubic, so at most four are not zero at any place
LARGEST_WEIGHT = 1.05  # by which a point or a row may follow a chosen one (the overview's B and L)
# One bridge in one direction is a *run*. Points, rows and patterns all stand in this order of runs,
# (direction, bridge): vertical bass, vertical treble, across bass, across treble.
RUNS = tuple((axis, b) for axis in range(AXES) for b in range(BRIDGES))


@dataclass(frozen=True)
class LiveBoardSpec:
    """The recipe: where the modes are split, and how closely the few patterns must follow them.

    Split, bands and slices are those of ADR-0012 3, chosen there on four boards. The misfits and
    the shares were chosen on the full board's table of 25 December 2026: as few rows as will do,
    because the strings' processors pay for those, and patterns enough that the strings hear each
    other at least as well as with the points of ADR-0012 3.2 (test x of live_board_check.py) and
    that a fifth of every limit of its section 9 is to spare."""

    split_hz: float = 10000.0  # below: the board's modes; above: each key's own
    top_hz: float = 16500.0  # the slices end here, just above the highest partial of any string
    band_edges_hz: tuple[float, ...] = (0.0, 700.0, 1400.0, 2300.0, 3500.0, 5000.0, 6500.0, 8000.0)
    # The largest misfit of each band (overview), one for each interval above and one for the last
    # band, which ends at the split.
    misfit: tuple[float, ...] = (0.003, 0.005, 0.008, 0.012, 0.025, 0.05, 0.10, 0.20)
    # How much of its misfit a band may lose in the shared rows, and the last band at the points.
    # Losses add up by their squares, so these two together stay just under the whole.
    row_share: float = 0.95
    point_share: float = 0.3
    rows_multiple: int = 4  # the rows are filled up to a multiple of this
    patterns_multiple: int = 12  # and each band's patterns to a multiple of this
    unseen: float = 1.0e-3  # a combination of points weaker than this, relative, is left at zero
    # Where the slices end, as parts of the way from the split to top_hz: narrow at first, so that
    # the first ones reach little below the split.
    slice_ends: tuple[float, ...] = tuple(
        x / 6500.0
        for x in (150, 320, 520, 760, 1050, 1400, 1800, 2280, 2850, 3500, 4200, 4950, 5700, 6500)
    )
    broad: float = 0.9  # half the width of a slice's mode, as a part of the slice's width

    def recipe(self) -> dict[str, Any]:
        """Every value above, as JSON can hold them."""
        return {"generator": GENERATOR, **dataclasses.asdict(self)}

    def edges_hz(self) -> list[float]:
        """The bands' edges: those given below the split, and the split."""
        return [e for e in self.band_edges_hz if e < self.split_hz] + [self.split_hz]


# ==================================================================================================
# The curve through the points
# ==================================================================================================


def _knots(first: float, last: float, count: int) -> np.ndarray:
    """The knots of `count` cubic splines from first to last: evenly spaced, the ends repeated, so
    that the curve reaches both ends."""
    inner = np.linspace(first, last, count - DEGREE + 1)
    return np.concatenate([np.full(DEGREE, first), inner, np.full(DEGREE, last)])


def spline_weights(place: np.ndarray, first: float, last: float, count: int) -> np.ndarray:
    """What each place reads from `count` points between first and last [m]: one row per place, with
    at most four entries that are not zero, all of them positive, that add up to one."""
    # The last place lies on the last knot, where the splines are defined from the left only.
    inside = np.clip(place, first, last - 1.0e-12 * (last - first))
    return BSpline.design_matrix(inside, _knots(first, last, count), DEGREE).toarray()


def point_places(first: float, last: float, count: int) -> np.ndarray:
    """Where each of `count` points lies [m]: the mean of its spline's inner knots (the Greville
    abscissae). A curve whose point values are the places themselves is the straight line u = s."""
    t = _knots(first, last, count)
    return np.array([t[a + 1 : a + 1 + DEGREE].mean() for a in range(count)])


# ==================================================================================================
# The rows and the patterns
# ==================================================================================================


def _left_out(singular: np.ndarray, whole: float) -> np.ndarray:
    """What the first k shapes leave out, for k = 0, 1, ...: the root of the sum of squares of all
    that follow, out of `whole`, the root of the sum of squares of the matrix that they describe
    (which may hold more than the singular values do)."""
    kept = np.concatenate([[0.0], np.cumsum(singular**2)])
    return np.sqrt(np.maximum(0.0, whole**2 - kept))


def _fewest(left_out: np.ndarray, limit: float) -> int:
    """The smallest number of shapes that leave out no more than the limit; all of them if none
    does."""
    enough = np.flatnonzero(left_out <= limit)
    return int(enough[0]) if len(enough) else len(left_out) - 1


def _fill(count: list[int], left_out: list[np.ndarray], multiple: int) -> None:
    """Raises the four runs' counts until their sum is a multiple, each time where the most is left
    out. Stops early when a sum of all there is does not reach one."""
    while sum(count) % multiple:
        free = [j for j in range(len(count)) if count[j] < len(left_out[j]) - 1]
        if not free:
            return
        count[max(free, key=lambda j: left_out[j][count[j]])] += 1


def _choose(shapes: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The places that stand for some shapes, given by their values: one row for each place, one
    column for each shape, no more columns than rows. As many places are chosen as there are shapes,
    in ascending order, with the weights by which every place follows them:
    shapes = weights @ shapes[chosen]. In a chosen place's row these are a one and zeros.

    A QR factorization with pivoting takes the places that say the most that the ones before do not.
    That is nearly right. Then, as long as some place follows a chosen one by a weight w above
    LARGEST_WEIGHT, it takes that one's place, which makes the determinant of shapes[chosen] larger
    by the factor |w|. So no choice comes twice, and it ends."""
    _, order = qr(shapes.T, mode="r", pivoting=True)
    chosen = order[: shapes.shape[1]]
    while True:
        weights = np.linalg.solve(shapes[chosen].T, shapes.T).T
        place, instead_of = np.unravel_index(np.abs(weights).argmax(), weights.shape)
        if abs(weights[place, instead_of]) <= LARGEST_WEIGHT:
            break
        chosen[instead_of] = place
    order = np.argsort(chosen)
    chosen, weights = chosen[order], weights[:, order]
    weights[chosen] = np.eye(len(chosen))  # they are that to rounding; now exactly
    return chosen, weights


class _Run:
    """One bridge in one direction: its strings, its points, and the full board's modes on it in the
    units in which errors count (the overview's division by r_i)."""

    def __init__(self, arc_m: np.ndarray, weight: np.ndarray, size: np.ndarray):
        self.arc_m = arc_m  # where its strings land
        self.size = size  # r_i
        self.relative = weight / size[:, None]  # (strings, modes)
        self.first, self.last = float(arc_m.min()), float(arc_m.max())

    def set_points(self, points: int, unseen: float) -> None:
        """Gives the bridge that many points, or one for each string if there are fewer strings."""
        if points >= len(self.arc_m):
            self.place, self.string_map = self.arc_m, np.eye(len(self.arc_m))
        else:
            self.place = point_places(self.first, self.last, points)
            self.string_map = spline_weights(self.arc_m, self.first, self.last, points)
        # What the points can say: an orthonormal basis of the strings' relative motions that some
        # setting of the points makes (`says`), and that setting for each of them (`by_points`).
        u, x, vt = np.linalg.svd(self.string_map / self.size[:, None], full_matrices=False)
        seen = x > unseen * x[0]
        self.says, self.by_points = u[:, seen], vt[seen].T / x[seen]

    def lost_at_points(self, begin: int, end: int) -> float:
        """The misfit of the modes begin to end-1 if nothing but the points stood in the way."""
        band = self.relative[:, begin:end]
        whole = float((band**2).sum())
        return math.sqrt(max(0.0, 1.0 - float(((self.says.T @ band) ** 2).sum()) / whole))


@dataclass(frozen=True)
class Band:
    """One band of modes and its own patterns, in the order of their rows."""

    begin: int  # its first mode
    end: int  # one past its last
    counts: tuple[int, ...]  # patterns in each of the four runs
    row_of: np.ndarray  # the row that each pattern belongs to, ascending
    row_map: np.ndarray  # L: (rows, patterns), zero outside a pattern's run
    weight: np.ndarray  # G: (modes, patterns)
    misfit: float  # the largest of the four runs'


@dataclass(frozen=True)
class SharedRows:
    """All of the board below the split: the overview's W, B, and for each band L and G."""

    point_run: np.ndarray  # of each point: its run, as an index of RUNS
    point_arc_m: np.ndarray  # and where on its bridge it lies
    row_run: np.ndarray  # of each row: its run
    row_point: np.ndarray  # and the point that it stands for
    string_map: np.ndarray  # W: (rows of the full table, points)
    point_map: np.ndarray  # B: (points, rows), zero outside a row's run
    bands: list[Band]

    def strings(self) -> np.ndarray:
        """The weights at the strings that all this stands for (rows of the full table, modes)."""
        rows = self.string_map @ self.point_map
        return np.concatenate([rows @ b.row_map @ b.weight.T for b in self.bands], axis=1)


def _full_rows(full: ModeTable) -> tuple[np.ndarray, np.ndarray]:
    """The strings' vertical and across weights of a full table, whose masses are all one."""
    strings = len(full["string.note"])
    scale = 1.0 / np.sqrt(full["mode.mass_kg"])
    rows = full["port.weight"][: AXES * strings] * scale
    return rows[:strings], rows[strings:]


def share_rows(full: ModeTable, spec: LiveBoardSpec) -> SharedRows:
    """Chooses the points, the shared rows among them and every band's patterns, and with them the
    weights of every mode below the split (overview)."""
    edges = spec.edges_hz()
    begins = [int(n) for n in np.searchsorted(full["mode.freq_hz"], edges)]
    limits = (*spec.misfit[: len(edges) - 2], spec.misfit[-1])
    # (first mode, one past the last, limit) of every band that has a mode.
    bands = [
        (begin, end, limit)
        for (begin, end), limit in zip(itertools.pairwise(begins), limits, strict=True)
        if begin < end
    ]
    kept, last = begins[-1], bands[-1]

    # 1. The four runs, with the size of each string's motion in the highest band.
    weight = _full_rows(full)
    of_bridge = [np.flatnonzero(full["string.bridge"] == b) for b in range(BRIDGES)]
    runs = []
    for axis, b in RUNS:
        mine = of_bridge[b]
        here = weight[axis][mine, :kept]
        size = np.sqrt((here[:, last[0] : last[1]] ** 2).mean(axis=1))
        runs.append(_Run(full["string.arc_m"][mine], here, size))

    # 2. The points: as few as lose no more than their share of the last band, the same number for
    #    both directions of a bridge. More points lose less, so halving the interval finds it.
    for b in range(BRIDGES):
        pair = [run for run, (_, bridge) in zip(runs, RUNS, strict=True) if bridge == b]
        low, high = DEGREE + 1, len(of_bridge[b])
        while low < high:
            middle = (low + high) // 2
            for run in pair:
                run.set_points(middle, spec.unseen)
            lost = max(run.lost_at_points(last[0], last[1]) for run in pair)
            low, high = (low, middle) if lost <= spec.point_share * last[2] else (middle + 1, high)
        for run in pair:
            run.set_points(low, spec.unseen)

    # 3. How many rows: the shapes of all bands side by side, each band divided by what the rows may
    #    lose of it, so that a sum of one is the limit for all together.
    shapes, left_out = [], []  # of each run: its shapes, strongest first; what they leave out
    for run in runs:
        parts = []
        for begin, end, limit in bands:
            band = run.relative[:, begin:end]
            may_lose = spec.row_share * limit * np.linalg.norm(band)
            parts.append(run.says.T @ band / may_lose)
        u, s, _ = np.linalg.svd(np.concatenate(parts, axis=1), full_matrices=False)
        shapes.append(u)
        left_out.append(_left_out(s, float(np.linalg.norm(s))))
    count = [_fewest(e, 1.0) for e in left_out]
    _fill(count, left_out, spec.rows_multiple)
    shapes = [u[:, :r] for u, r in zip(shapes, count, strict=True)]

    # 4. Which points they are, and with that W and B, put together from the four runs.
    points = [run.string_map.shape[1] for run in runs]
    at_point, at_row = np.cumsum([0, *points]), np.cumsum([0, *count])
    strings = len(full["string.note"])
    string_map = np.zeros((AXES * strings, at_point[-1]))
    point_map = np.zeros((at_point[-1], at_row[-1]))
    row_point, shapes_at_rows = [], []  # of each run: its rows' points, and the shapes there
    for j, (axis, b) in enumerate(RUNS):
        p, r = slice(*at_point[j : j + 2]), slice(*at_row[j : j + 2])
        string_map[axis * strings + of_bridge[b], p] = runs[j].string_map
        at_points = runs[j].by_points @ shapes[j]
        chosen, point_map[p, r] = _choose(at_points)
        row_point.append(at_point[j] + chosen)
        shapes_at_rows.append(at_points[chosen])

    # 5. Every band's own patterns, from what the rows say of it.
    made = []
    for begin, end, limit in bands:
        found, lost = [], []  # of each run: the shapes and the modes' shares of them; what is lost
        for run, shape in zip(runs, shapes, strict=True):
            band = run.relative[:, begin:end]
            whole = float(np.linalg.norm(band))
            u, s, vt = np.linalg.svd(shape.T @ (run.says.T @ band), full_matrices=False)
            found.append((u, s[:, None] * vt))
            lost.append(_left_out(s, whole) / whole)
        many = [_fewest(e, limit) for e in lost]
        _fill(many, [e / limit for e in lost], spec.patterns_multiple)
        at = np.cumsum([0, *many])
        row_of, row_map = [], np.zeros((at_row[-1], at[-1]))
        weight = np.zeros((end - begin, at[-1]))
        for j, ((u, modes), m) in enumerate(zip(found, many, strict=True)):
            r, p = slice(*at_row[j : j + 2]), slice(*at[j : j + 2])
            at_rows = shapes_at_rows[j] @ u[:, :m]
            chosen, row_map[r, p] = _choose(at_rows)
            row_of.append(at_row[j] + chosen)
            weight[:, p] = (at_rows[chosen] @ modes[:m]).T
        misfit = max(float(e[m]) for e, m in zip(lost, many, strict=True))
        made.append(Band(begin, end, tuple(many), np.concatenate(row_of), row_map, weight, misfit))
    return SharedRows(
        np.repeat(np.arange(len(RUNS)), points),
        np.concatenate([run.place for run in runs]),
        np.repeat(np.arange(len(RUNS)), count),
        np.concatenate(row_point),
        string_map,
        point_map,
        made,
    )


# ==================================================================================================
# Above the split: every key's own modes
# ==================================================================================================


@dataclass(frozen=True)
class OwnModes:
    """One broad mode for each slice; the same frequencies and decays for every key."""

    edges_hz: np.ndarray  # of the slices
    freq_hz: np.ndarray
    decay_per_s: np.ndarray
    weight: np.ndarray  # (rows of the full table, slices): how each string moves with its key's


def own_modes(full: ModeTable, spec: LiveBoardSpec) -> OwnModes:
    """Cuts what lies above the split into slices and makes a mode of each (overview)."""
    ends = np.array((0.0, *spec.slice_ends))
    edges = spec.split_hz + ends * (spec.top_hz - spec.split_hz)
    freq, decay = full["mode.freq_hz"], full["mode.decay_per_s"]
    rows = np.concatenate(_full_rows(full))
    omega = 2.0 * math.pi * freq
    own_freq, own_decay, weight = [], [], []
    for low, high in itertools.pairwise(edges):
        n = slice(*np.searchsorted(freq, (low, high)))
        if n.start == n.stop:
            raise ValueError(f"the table has no mode from {low:.0f} to {high:.0f} Hz")
        loss = (rows[:, n] ** 2).sum(axis=1)  # each string's, over the slice
        rest = ((rows[:, n] / omega[n]) ** 2).sum()  # how far they give way at rest, all together
        own_freq.append(math.sqrt(loss.sum() / rest) / (2.0 * math.pi))
        own_decay.append(max(float(np.median(decay[n])), spec.broad * math.pi * (high - low)))
        weight.append(np.sqrt(loss))
    return OwnModes(edges, np.array(own_freq), np.array(own_decay), np.array(weight).T)


def give_above(full: ModeTable, spec: LiveBoardSpec) -> np.ndarray:
    """What the full board gives at each key's strings at rest, less what its modes below the split
    hold [m/N]: (directions x keys, 9), a 3 x 3 matrix in each row, zero where a key has fewer than
    three strings. Vertical first."""
    below = full["mode.freq_hz"] < spec.split_hz
    omega = 2.0 * math.pi * full["mode.freq_hz"][below]
    rows = np.concatenate(_full_rows(full))[:, below] / omega
    strings = len(full["string.note"])
    out = np.zeros((AXES * KEYS, 3, 3))
    for k in range(KEYS):
        mine = np.flatnonzero(full["string.note"] == LOWEST_NOTE + k)
        for axis in range(AXES):
            r = axis * strings + mine
            held = rows[r] @ rows[r].T
            u = len(mine)
            out[axis * KEYS + k, :u, :u] = full["port.compliance"][np.ix_(r, r)] - held
    return out.reshape(AXES * KEYS, 9)


def own_mic_weights(full: ModeTable, own: OwnModes, points_per_slice: int = 8) -> np.ndarray:
    """What each key's own modes send to each microphone, as weights on their acceleration
    [Pa s^2/m]: (mics x directions x keys, slices).

    They are chosen so that a push at the key's strings is as loud in every slice as through the
    full board's modes, on average over the slice and the strings. The modes of neighboring slices
    overlap, so their weights are found together: start with one loudness for all, compare slice by
    slice, correct, and repeat. The signs alternate: two neighbors that swing against each other
    between their resonances then add up there instead of canceling."""
    freq = full["mode.freq_hz"]
    n = slice(*np.searchsorted(freq, (own.edges_hz[0], own.edges_hz[-1])))
    omega_n, decay_n = 2.0 * math.pi * freq[n], full["mode.decay_per_s"][n]
    scale = 1.0 / np.sqrt(full["mode.mass_kg"][n])
    accel, vel = full["mic.acceleration"][:, n] * scale, full["mic.velocity"][:, n] * scale
    rows = np.concatenate(_full_rows(full))[:, n]
    slices = len(own.freq_hz)
    steps = np.arange(points_per_slice) / points_per_slice
    f = (own.edges_hz[:-1, None] + np.diff(own.edges_hz)[:, None] * steps).ravel()
    slice_of = np.repeat(np.arange(slices), points_per_slice)
    w = 2.0 * math.pi * f[:, None]

    # A mode's velocity for a unit force: j w / (w_n^2 - w^2 + 2 j sigma w). The pressure takes the
    # full modes' acceleration and velocity weights, the own modes' acceleration only.
    answer = 1j * w / (omega_n**2 - w**2 + 2j * decay_n * w)
    omega_o = 2.0 * math.pi * own.freq_hz
    own_answer = 1j * w / (omega_o**2 - w**2 + 2j * own.decay_per_s * w) * 1j * w
    sign = (-1.0) ** np.arange(slices)

    def by_slice(power: np.ndarray) -> np.ndarray:
        """The mean over each slice's frequencies."""
        return np.bincount(slice_of, power, minlength=slices) / points_per_slice

    strings = len(full["string.note"])
    out = np.zeros((len(accel) * AXES * KEYS, slices))
    for m in range(len(accel)):
        sent = answer * (1j * w * accel[m] + vel[m])
        for axis in range(AXES):
            for k in range(KEYS):
                r = axis * strings + np.flatnonzero(full["string.note"] == LOWEST_NOTE + k)
                wanted = by_slice((np.abs(sent @ rows[r].T) ** 2).mean(axis=1))
                weight = np.sqrt((own.weight[r] ** 2).mean(axis=0))
                heard = own_answer * weight
                mic = sign * math.sqrt(wanted.mean() / (np.abs(heard @ sign) ** 2).mean())
                for _ in range(40):
                    # The exponent 0.35 instead of 0.5: small steps, because the slices overlap.
                    mic = mic * (wanted / by_slice(np.abs(heard @ mic) ** 2)) ** 0.35
                out[(m * AXES + axis) * KEYS + k] = mic
    return out


# ==================================================================================================
# The table and the command
# ==================================================================================================


def _four_of(rows: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """A matrix whose rows have at most four entries that are not zero, as their columns (bytes) and
    their values: (rows, 4) each. Unused places hold column 0 and the value 0."""
    which = np.zeros((len(rows), DEGREE + 1), dtype=np.uint8)
    value = np.zeros((len(rows), DEGREE + 1))
    for r, row in enumerate(rows):
        c = np.flatnonzero(row)
        if len(c) > DEGREE + 1 or (len(c) and c[-1] > 255):
            raise ValueError(f"row {r} reads {len(c)} points up to number {c[-1]}")
        which[r, : len(c)], value[r, : len(c)] = c, row[c]
    return which, value


# What the arrays of the live table mean: name, unit, meaning. Those of each band have its number in
# place of <b>, from 0.
_MEANING = {
    "mode.complete_to_hz": ("Hz", "one number, the split: every mode below it is here"),
    "mode.freq_hz": ("Hz", "a mode's frequency without its loss, ascending"),
    "mode.decay_per_s": ("1/s", "sigma: the mode dies away as exp(-sigma t)"),
    "mode.mass_kg": ("kg", "modal mass; the weights below belong to it"),
    "mode.role": ("1", "how the engine steps the mode (ADR-0005): 0, as given"),
    "string.note": ("MIDI", "the key of each string, from A0 = 21"),
    "string.unison": ("1", "which of its key's strings it is, 0 nearest the bass"),
    "string.bridge": ("1", "0 the bass bridge, 1 the treble bridge"),
    "string.arc_m": ("m", "how far along its bridge it lands, from the bass end"),
    "string.point": ("1", "the four points each string reads: vertical rows, then across"),
    "string.point_weight": ("1", "and with which weights; the same weights carry its force back"),
    "point.bridge": ("1", "the bridge of each point: 0 bass, 1 treble"),
    "point.axis": ("1", "its direction: 0 vertical, 1 across the strings"),
    "point.arc_m": ("m", "where on its bridge it lies"),
    "point.row_weight": ("1", "motion of the points per motion of the shared rows: points by rows"),
    "row.point": ("1", "the point that each shared row stands for: in its line above, 1 and zeros"),
    "row.bridge": ("1", "the bridge it lies on: 0 bass, 1 treble"),
    "row.axis": ("1", "its direction: 0 vertical, 1 across the strings"),
    "band.first_mode": ("1", "the first mode of each band, and one past the last band's last"),
    "band.patterns": ("1", "patterns of each band: vertical bass, treble, across bass, treble"),
    "band.misfit": ("1", "what the strings' motions miss of the band's modes, relative"),
    "band<b>.pattern_row": ("1", "the row that each pattern belongs to: in its line, 1 and zeros"),
    "band<b>.row_weight": ("1", "motion of the rows per motion of the patterns: rows by patterns"),
    "band<b>.weight": ("1", "motion of the patterns per mode's coordinate: modes by patterns"),
    "own.freq_hz": ("Hz", "above the split: every key's own modes, one for each slice"),
    "own.decay_per_s": ("1/s", "their sigma"),
    "own.weight": ("1", "motion of each string per coordinate of its key's modes, 1 kg each"),
    "own.mic_acceleration": ("Pa s^2/m", "pressure per acceleration: mics by directions by keys"),
    "key.give_above": ("m/N", "give at rest from all above the split, between a key's strings"),
    "mic.place_m": ("m", "each microphone: x, y from the board's centre, z along its normal"),
    "mic.distance_m": ("m", "its distance from the centre: divided by the speed of sound, a delay"),
    "mic.acceleration": ("Pa s^2/m", "pressure per acceleration of the mode's coordinate"),
    "mic.velocity": ("Pa s/m", "pressure per velocity of the mode's coordinate"),
}


def make_live_table(full: ModeTable, spec: LiveBoardSpec | None = None) -> ModeTable:
    """The live board's table of the full board `full`, which must hold every mode up to top_hz.

    Raises ValueError for a table that ends below that."""
    spec = spec or LiveBoardSpec()
    reach = float(full["mode.complete_to_hz"][0])
    if reach < spec.top_hz:
        raise ValueError(f"the table ends at {reach:.0f} Hz, below {spec.top_hz:.0f} Hz")
    shared = share_rows(full, spec)
    own = own_modes(full, spec)
    kept = shared.bands[-1].end
    string_point, string_weight = _four_of(shared.string_map)
    first = [float(b.begin) for b in shared.bands] + [float(kept)]
    # The direction and the bridge of every run, for the points and the rows to look theirs up.
    run_axis, run_bridge = (np.array(x, dtype=np.uint8) for x in zip(*RUNS, strict=True))
    arrays = {
        "mode.complete_to_hz": np.array([spec.split_hz]),
        **{n: full[n][:kept] for n in ("mode.freq_hz", "mode.decay_per_s", "mode.mass_kg")},
        "mode.role": full["mode.role"][:kept],
        **{f"string.{n}": full[f"string.{n}"] for n in ("note", "unison", "bridge", "arc_m")},
        "string.point": string_point,
        "string.point_weight": string_weight,
        "point.bridge": run_bridge[shared.point_run],
        "point.axis": run_axis[shared.point_run],
        "point.arc_m": shared.point_arc_m,
        "point.row_weight": shared.point_map,
        "row.point": shared.row_point.astype(np.uint8),
        "row.bridge": run_bridge[shared.row_run],
        "row.axis": run_axis[shared.row_run],
        "band.first_mode": np.array(first),
        "band.patterns": np.array([b.counts for b in shared.bands], dtype=np.uint8),
        "band.misfit": np.array([b.misfit for b in shared.bands]),
        "own.freq_hz": own.freq_hz,
        "own.decay_per_s": own.decay_per_s,
        "own.weight": own.weight,
        "own.mic_acceleration": own_mic_weights(full, own),
        "key.give_above": give_above(full, spec),
        **{f"mic.{n}": full[f"mic.{n}"] for n in ("place_m", "distance_m")},
        **{f"mic.{n}": full[f"mic.{n}"][:, :kept] for n in ("acceleration", "velocity")},
    }
    meaning = {n: m for n, m in _MEANING.items() if "<b>" not in n}
    # The patterns were found for modes of 1 kg; the weights belong to the masses of the table.
    mass = np.sqrt(full["mode.mass_kg"])
    for b, band in enumerate(shared.bands):
        arrays[f"band{b}.pattern_row"] = band.row_of.astype(np.uint8)
        arrays[f"band{b}.row_weight"] = band.row_map
        arrays[f"band{b}.weight"] = band.weight * mass[band.begin : band.end, None]
        meaning.update({n.replace("<b>", str(b)): m for n, m in _MEANING.items() if "<b>" in n})
    recipe = {**spec.recipe(), "full_board": full.recipe}
    return ModeTable(arrays=arrays, meaning=meaning, recipe=recipe)


def products(live: ModeTable) -> tuple[int, int]:
    """Multiply-adds of one way through the board for one sample: between the modes and the bands'
    patterns, and between those and the shared rows (inside a pattern's run, and at the rows that
    have no pattern of their own in that band; elsewhere stand zeros and ones)."""
    patterns = live["band.patterns"].astype(int)
    modes = sum(live[f"band{b}.weight"].size for b in range(len(patterns)))
    in_run = [
        ((live["row.axis"] == axis) & (live["row.bridge"] == bridge)).sum() for axis, bridge in RUNS
    ]
    return modes, int((patterns * (in_run - patterns)).sum())


class TooFar(ValueError):
    """A live table misses limits of ADR-0012, section 9: the message has a line for each."""

    def __init__(self, missed: list[str], table: ModeTable):
        super().__init__("\n".join(missed))
        self.table = table  # the one that misses them


def checked_table(
    full: ModeTable, spec: LiveBoardSpec | None = None, piano: Any = None
) -> ModeTable:
    """make_live_table(), and its table held against the full board (live_board_check.py) for the
    strings of a piano: a `bdsmcore.PianoSpec`, or the engine's default one. Raises TooFar for a
    table that misses a limit."""
    from bdsmtools.analysis import live_board_check  # it imports this module

    live = make_live_table(full, spec)
    missed = [str(v) for v in live_board_check.compare(full, live, piano=piano) if not v.passed]
    if missed:
        raise TooFar(missed, live)
    return live


def path_beside(full_path: Path, full: ModeTable, spec: LiveBoardSpec | None = None) -> Path:
    """Where the live table of the full one at full_path belongs: beside it, under its name and the
    start of the hash of both recipes."""
    recipe = {**(spec or LiveBoardSpec()).recipe(), "full_board": full.recipe}
    return full_path.with_name(f"{full_path.stem}-live-{mode_table.recipe_hash(recipe)[:12]}.bdsmt")


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("full", type=Path, help="the full board's table")
    ap.add_argument("--split-hz", type=float, default=LiveBoardSpec.split_hz, help="see overview")
    ap.add_argument("--again", action="store_true", help="make it even if it is there")
    ap.add_argument("--unchecked", action="store_true", help="write it even if it misses a limit")
    a = ap.parse_args(argv)
    spec = LiveBoardSpec(split_hz=a.split_hz)
    full = mode_table.read(a.full)
    path = path_beside(a.full, full, spec)
    if path.exists() and path.with_suffix(".json").exists() and not a.again:
        print(f"{path} is there already")
        return 0
    start = time.monotonic()
    try:
        live = make_live_table(full, spec) if a.unchecked else checked_table(full, spec)
    except TooFar as missed:
        print(missed)
        print(f"{path} not written: too far from the full board (ADR-0012, section 9)")
        return 1
    mode_table.write(path, live)
    # The same work on the full board: every mode at every string, vertically and across.
    whole = AXES * len(full["string.note"]) * len(full["mode.freq_hz"])
    work = sum(products(live))
    print(
        f"wrote {path} in {time.monotonic() - start:.0f} s: {len(live['mode.freq_hz'])} modes on "
        f"{len(live['row.bridge'])} shared rows, {work / 1e3:.0f} thousand products each way"
        f" ({100.0 * work / whole:.1f}% of the full board's)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
