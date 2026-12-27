# -- Blocks / Points: the few places on the bridges that all strings read their motion from --------
# OBJECT:    where the shared points of both bridges stand, evenly or at places that are given,
#            which four of them each string's end reads, and with what weights.
# INVARIANT: a row reads four points of its own bridge and direction and no others; a force goes
#            into the points by the weights that the motion is read with, so that no work is made or
#            lost between a string and its points.
# ENFORCED:  test: tests/python/test_blocks.py (the four points, what a smooth curve loses);
#            structural (one matrix for both ways).
# SEE:       design.py (who asks for them, and what may be lost); ADR-0012 2 (how long the waves on
#            a bridge are); bdsmtools.fem.live_board (the small live board's points, which are found
#            otherwise).
"""The points on the bridges.

The modes move a bridge in waves. The shortest that matter are some centimeters long, while the
strings of the treble stand every few millimeters. So the motion of all strings' places is a smooth
curve along each bridge, and 160 to 200 numbers say what 472 rows do (a row: one string's end in
one direction).

Each bridge has its points for the motion up and down and others for the one across. Row r reads
four neighboring points of its own group,

    motion of row r  =  sum over its four points  S[r, p] (motion of point p),

and a string's force goes to the same four points by the same four numbers.

The numbers begin as the weights of cubic splines, one for each point (`spline_weights`). Then they
are improved in turns, by least squares: what the points themselves should do, given the weights,
and the best four weights for each row, given the points. What is to be fitted comes in as a matrix
over the rows, X X' of the modes' weights X, each mode counted by how little of it may be lost
(design.py). After some forty turns nothing changes any more.

Where a point stands
--------------------
A spline is a hill, and its middle is the place of its point (`middles`). With an even spread they
stand at equal distances, but for the two at each end of a bridge, which stand closer. Whoever wants
more of them in one part of a bridge gives the places himself. Then the bridge's length is stretched
and squeezed, piece by piece in straight lines, until these places lie where the middles of the even
splines are, and the rest is as before. The improved weights leave the splines behind; what the
places decide for good is which four points a row reads.
"""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np

from bdsmtools.fem.live_board import AXES

READS = 4  # the points that a row reads
TURNS = 40  # of the least squares
# Beside the largest numbers of a system of equations: keeps it solvable where points say the same.
FLOOR = 1e-13

# The points of one bridge in one direction: how many, spread evenly, or where each stands [m].
Group = int | Sequence[float]


@dataclass(frozen=True)
class Places:
    """Where the points stand, one entry each."""

    bridge: np.ndarray  # 0 the bass bridge, 1 the treble bridge
    direction: np.ndarray  # of the motion that it carries: 0 up and down, 1 across
    arc_m: np.ndarray  # its place along its bridge, measured as the strings' are


def how_many(groups: Sequence[Group]) -> int:
    """The points of all groups."""
    return sum(g if isinstance(g, int) else len(g) for g in groups)


def _knots(count: int) -> np.ndarray:
    """Between which places the pieces of `count` cubic splines over 0 to 1 lie: at equal distances,
    and four times at each end."""
    return np.concatenate([np.zeros(3), np.linspace(0.0, 1.0, count - 2), np.ones(3)])


def middles(count: int) -> np.ndarray:
    """The middles of the splines: x itself is the sum of the splines, each times its middle."""
    knots = _knots(count)
    return (knots[1 : count + 1] + knots[2 : count + 2] + knots[3 : count + 3]) / 3.0


def spline_weights(x: float, count: int) -> tuple[int, np.ndarray]:
    """The first of the four cubic splines that are not zero at x, among `count` spread over 0 to 1,
    and the values of the four."""
    knots = _knots(count)
    k = min(max(int(np.searchsorted(knots, x, side="right")) - 1, 3), count - 1)
    # De Boor's recursion, from the constant spline of one piece up to the cubic ones.
    weights = np.zeros(4)
    weights[0] = 1.0
    left, right = np.zeros(4), np.zeros(4)
    for degree in range(1, 4):
        left[degree] = x - knots[k + 1 - degree]
        right[degree] = knots[k + degree] - x
        carry = 0.0
        for q in range(degree):
            share = weights[q] / (right[q + 1] + left[degree - q])
            weights[q] = carry + right[q + 1] * share
            carry = left[degree - q] * share
        weights[degree] = carry
    return k - 3, weights


def _along(arc_m: np.ndarray, group: Group, count: int) -> tuple[np.ndarray, np.ndarray]:
    """For the strings of a bridge at these places and the points of one direction there: where each
    string stands among the even splines, 0 to 1, and where each point stands on the bridge [m].

    Raises ValueError for places that do not rise, or do not reach from the first string to the
    last."""
    first, length = arc_m.min(), np.ptp(arc_m)
    if isinstance(group, int):
        return (arc_m - first) / length, first + length * middles(count)
    places, slack = np.asarray(group, dtype=float), 1e-9 * length
    if not (np.diff(places) > 0.0).all():
        raise ValueError("the places of the points along a bridge have to rise")
    if places[0] > first + slack or places[-1] < first + length - slack:
        raise ValueError(
            f"points from {places[0]:g} to {places[-1]:g} m; the strings of this bridge stand from "
            f"{first:g} to {first + length:g} m"
        )
    return np.interp(arc_m, places, middles(count)), places


def first_points(
    arc_m: np.ndarray, bridge: np.ndarray, groups: Sequence[Group]
) -> tuple[np.ndarray, np.ndarray, Places]:
    """(rows, points) which four points each row may read, and the splines' weights to begin with;
    and where the points stand.

    arc_m, bridge: each string's place along its bridge, and which bridge. groups: the points of the
    first bridge up and down, of it across, then of the second bridge, and so on; 0 for a bridge
    without strings.

    Raises ValueError for fewer points than a row reads, or more than there are strings on the
    bridge: these could not be found; for places that do not suit the strings; and for a point that
    no string would read."""
    strings, points = len(arc_m), how_many(groups)
    allowed = np.zeros((AXES * strings, points), dtype=bool)
    weight = np.zeros((AXES * strings, points))
    of_bridge, of_direction, place = [], [], []
    first = 0
    for number, group in enumerate(groups):
        here, count = np.flatnonzero(bridge == number // AXES), how_many([group])
        if count == len(here) == 0:
            continue
        if not READS <= count <= len(here):
            raise ValueError(f"{count} points for the {len(here)} strings of a bridge")
        x, stands = _along(arc_m[here], group, count)
        of_bridge += [number // AXES] * count
        of_direction += [number % AXES] * count
        place.append(stands)
        for row, at in zip(here + number % AXES * strings, x, strict=True):
            begin, four = spline_weights(float(at), count)
            weight[row, first + begin : first + begin + READS] = four
            # The four points around the middle of what the splines spread.
            middle = float(four @ np.arange(begin, begin + READS))
            low = int(np.clip(round(middle - 1.5), 0, count - READS))
            allowed[row, first + low : first + low + READS] = True
        unread = np.flatnonzero(~allowed[:, first : first + count].any(axis=0))
        if len(unread):
            raise ValueError(f"no string reads the points at {place[-1][unread].round(4)} m")
        first += count
    places = Places(
        np.array(of_bridge, dtype=np.uint8),
        np.array(of_direction, dtype=np.uint8),
        np.concatenate(place),
    )
    return allowed, weight, places


def _solve(system: np.ndarray, right: np.ndarray) -> np.ndarray:
    """system^-1 right, with FLOOR on the diagonal."""
    n = len(system)
    return np.linalg.solve(system + FLOOR * np.trace(system) / n * np.eye(n), right)


def fit_points(
    products: np.ndarray, allowed: np.ndarray, weight: np.ndarray
) -> tuple[np.ndarray, float]:
    """(rows, points) the weights that lose least of the modes whose products over the rows, X X',
    are given, and the share of them that is lost (a root of a mean square)."""
    S = weight * allowed
    for _ in range(TURNS):
        # What the points do, by least squares from all rows, and its products.
        back = _solve(S.T @ S, S.T)
        cross = products @ back.T
        points = back @ cross
        S = np.zeros_like(S)
        for row, which in enumerate(allowed):
            four = np.flatnonzero(which)
            # The floor here is measured by all points, not by the four.
            floor = FLOOR * np.trace(points) / len(points) * np.eye(READS)
            S[row, four] = np.linalg.solve(points[np.ix_(four, four)] + floor, cross[row, four])
    lost = np.trace(products) - np.trace(S @ np.linalg.solve(S.T @ S, S.T @ products))
    return S, float(np.sqrt(max(lost, 0.0) / np.trace(products)))
