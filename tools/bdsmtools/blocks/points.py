# -- Blocks / Points: the few places on the bridges that all strings read their motion from --------
# OBJECT:    where the shared points of both bridges stand, evenly or at places that are given,
#            which four of them each string's end reads, and with what weights.
# INVARIANT: a row reads four points of its own bridge and direction and no others; a force goes
#            into the points by the weights that the motion is read with, so that no work is made or
#            lost between a string and its points; the strings can tell all points apart.
# ENFORCED:  test: tests/python/test_blocks.py (the four points, what a smooth curve loses, points
#            that are too close for the strings); structural (one matrix for both ways).
# SEE:       design.py (who asks for them, and what may be lost); ADR-0012 2 (how long the waves on
#            a bridge are); bdsmtools.fem.live_board (the small live board's points, which are found
#            otherwise).
"""The points on the bridges.

The modes move a bridge in waves. The shortest that matter are some centimeters long, while the
strings of the treble stand every few millimeters. So the motion of all strings' places is a smooth
curve along each bridge, and 160 to 200 numbers say what 472 rows do (a row: one string's end in
one direction).

Each bridge has its points for the motion up and down and others for the one across, and more for
the one along the strings if a table has it (design.py, "Along the strings"). Row r reads four
neighboring points of its own group,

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
stand at equal distances, but for the two at each end of a bridge, which stand closer. The points
along the strings are few, and most of what they have to carry comes from the bass strings, whose
places on the treble bridge are at its low end: there they may stand closer, and from distance to
distance farther apart (`widen`). And whoever wants more points in one part of a bridge gives the
places himself. In both cases the bridge's length is stretched and squeezed, piece by piece in
straight lines, until these places lie where the middles of the even splines are, and the rest is as
before. The improved weights leave the splines behind; what the places decide for good is which four
points a row reads.

Where the strings stand
-----------------------
A point is known only by what strings do that read it. At the low end of a long treble bridge the
three strings of a key stand close together and far from the next key's: on the concert grand's the
keys are up to 88 mm apart there, with 63 mm of bare wood between them, and points every 26 mm are
already too close. Then three points and more fall to every key, their weights may be nearly
anything, and the closed loop makes far too much of the rounding. `told_apart` refuses such points.

Up in the treble, where the waves are shortest, the same points would be welcome. So a stretch of
bare bridge can be made to count for less than it is long, `gap_m` at most: the points are spread
evenly over the bridge that is left when the longer ones are cut to that. Then fewer of them stand
where the strings are far apart, and more where they are close.
"""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np

from bdsmtools.fem.live_board import AXES

ALONG = AXES  # the direction that comes behind up and down (0) and across (1): along the strings
READS = 4  # the points that a row reads
TURNS = 40  # of the least squares
# Beside the largest numbers of a system of equations: keeps it solvable where points say the same.
FLOOR = 1e-13
# How little the rows may do, as a mean square beside the most that they do, when the points move by
# as much as ever in their least felt way. Points that suit their strings have 3e-4 and more.
TOLD_APART = 1e-6

# The points of one bridge in one direction: how many, spread evenly, or where each stands [m].
Group = int | Sequence[float]


@dataclass(frozen=True)
class Places:
    """Where the points stand, one entry each."""

    bridge: np.ndarray  # 0 the bass bridge, 1 the treble bridge
    direction: np.ndarray  # of the motion that it carries: 0 up and down, 1 across, 2 along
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


def _along(
    arc_m: np.ndarray, group: Group, count: int, gap_m: float | None, widen: float | None
) -> tuple[np.ndarray, np.ndarray]:
    """For the strings of a bridge at these places and the points of one direction there: where each
    string stands among the even splines, 0 to 1, and where each point stands on the bridge [m].
    gap_m, widen: as `first_points` has them.

    Raises ValueError for places that do not rise, or do not reach from the first string to the
    last."""
    first, length = arc_m.min(), np.ptp(arc_m)
    if isinstance(group, int):
        # 1. The strings on a bridge of length 1, and the way from there back to the real one.
        if gap_m is None:
            among = (arc_m - first) / length

            def back(x: np.ndarray) -> np.ndarray:
                return first + length * x
        else:
            # In order, on the bridge as it is and on the one whose gaps are cut.
            stand = np.unique(arc_m)
            cut = np.concatenate([[0.0], np.cumsum(np.minimum(np.diff(stand), gap_m))])
            among = np.interp(arc_m, stand, cut / cut[-1])

            def back(x: np.ndarray) -> np.ndarray:
                return np.interp(cut[-1] * x, cut, stand)

        # 2. The points there.
        if widen is None:
            return among, back(middles(count))
        apart = np.geomspace(1.0, widen, count - 1)
        spread = np.append(0.0, np.cumsum(apart)) / apart.sum()
        return np.interp(among, spread, middles(count)), back(spread)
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
    arc_m: np.ndarray,
    bridge: np.ndarray,
    groups: Sequence[Group],
    gap_m: float | None = None,
    directions: Sequence[int] = tuple(range(AXES)),
    widen: float | None = None,
) -> tuple[np.ndarray, np.ndarray, Places]:
    """(rows, points) which four points each row may read, and the splines' weights to begin with;
    and where the points stand. The rows are the strings in the first of the directions, then in the
    next.

    arc_m, bridge: each string's place along its bridge, and which bridge. groups: the points of the
    first bridge in each of the directions, then of the second bridge, and so on; 0 for a bridge
    without strings. For the groups that are spread: gap_m, what a stretch without strings counts
    for at most; None: for as much as it is long. widen: how many times as far apart the last two
    points of a bridge stand as the first two, the distances between growing evenly; None: the even
    spread.

    Raises ValueError for fewer points than a row reads, or more than there are strings on the
    bridge: these could not be found; for places that do not suit the strings; and for a point that
    no string would read."""
    strings, points, axes = len(arc_m), how_many(groups), len(directions)
    allowed = np.zeros((axes * strings, points), dtype=bool)
    weight = np.zeros((axes * strings, points))
    of_bridge, of_direction, place = [], [], []
    first = 0
    for number, group in enumerate(groups):
        on, axis = divmod(number, axes)
        here, count = np.flatnonzero(bridge == on), how_many([group])
        if count == len(here) == 0:
            continue
        if not READS <= count <= len(here):
            raise ValueError(f"{count} points for the {len(here)} strings of a bridge")
        x, stands = _along(arc_m[here], group, count, gap_m, widen)
        of_bridge += [on] * count
        of_direction += [directions[axis]] * count
        place.append(stands)
        for row, at in zip(here + axis * strings, x, strict=True):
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
    lost = np.trace(products) - np.trace(S @ _solve(S.T @ S, S.T @ products))
    return S, float(np.sqrt(max(lost, 0.0) / np.trace(products)))


def told_apart(S: np.ndarray, places: Places) -> None:
    """Raises ValueError if some of the points could move against each other and the strings, which
    read them by the weights S, would hardly notice."""
    # What a unit of a point is does not matter: each counts by what all rows make of it.
    each = S / np.maximum(np.sqrt((S**2).sum(axis=0)), np.finfo(float).tiny)
    felt, ways = np.linalg.eigh(each.T @ each)
    if felt[0] >= TOLD_APART * felt[-1]:
        return
    way = np.abs(ways[:, 0])
    which = np.flatnonzero(way > 0.5 * way.max())  # those that move most in the way least felt
    low, high = places.arc_m[which].min(), places.arc_m[which].max()
    raise ValueError(
        f"the strings cannot tell the points at {low:.2f} to {high:.2f} m of the "
        f"{('bass', 'treble')[int(places.bridge[which[0]])]} bridge apart: take fewer points, or "
        "let bare bridge count for less (gap_m)"
    )
