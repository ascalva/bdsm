# -- Body / Board mesh: a soundboard cut into triangles along its ribs and bridges ----------------
# OBJECT:    the triangles of a soundboard, given its outline, its ribs and its bridges as seen from
#            above, with the rib and the bridge that each triangle belongs to.
# INVARIANT: every edge of a rib and of a bridge is an edge of triangles, so a triangle has the same
#            layers all over; two triangles that touch share a whole edge; together they fill the
#            outline.
# ENFORCED:  structural (points only on the lines, triangles only between two rails: overview);
#            runtime check (rails that cross are refused); test: tests/python/test_body_board.py.
# SEE:       mesh.py (what becomes of the triangles); soundboard.py (the only user); ADR-0010 9.
"""A soundboard's triangles, without a meshing program.

A soundboard's thickness jumps where a rib or a bridge begins. A polynomial cannot follow a jump, so
the edges of all ribs and bridges have to be edges of triangles. Programs that do this for any shape
exist, but a soundboard doesn't need one: its ribs are straight and parallel, and that nearly gives
the mesh. Here x runs along the panel's grain and y along the ribs.

    y  |        line    line            1. Lines x = const: along both edges of every rib, through
       |  -------+-------+-----  rail      every corner of the outline and every end of a bridge,
       |  \\      |  \\    |                 and more between them, none farther from the next than
       |    \\    |    \\  |                 asked for. Between two of them the board is either all
       |  -------+-------+-----  rail      rib or all space between ribs.
       |                                2. Rails, from each line to the next: both sides of the
       +----------------------- x          outline and both edges of every bridge. They divide the
                                           space between two lines into fields, each of them all
    bridge or all beside it.
 3. Points on every line: where a rail ends, and more between them, again none farther from the next
    than asked for. Two spaces that share a line share its points.
 4. Triangles in every field, between the points of its left side and those of its right side. One
    begins at the lower rail and climbs, always on the side whose next point is lower, and closes a
    triangle with each step.

Where the outline runs steeply, a rail would climb far from one line to the next and the triangles
would become long and thin, so there more lines are put in.
"""

from __future__ import annotations

import itertools
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Protocol

import numpy as np

CORNER_DEG = 20.0  # an outline that turns by more than this at a point has a corner there
STEEPEST = 2.5  # how far a side of the outline may climb between two lines, in distances of points
FINEST = 8  # and how many times closer the lines may get for that than asked for
SAME_M = 1.0e-7  # two points on a line that are closer than this are one


class Strip(Protocol):
    """A bridge as seen from above: a strip of the board between two curves over x."""

    @property
    def ends_m(self) -> tuple[float, float]:
        """Where it begins and ends along x."""

    def edges_m(self, x_m: float) -> tuple[float, float]:
        """Its lower and its upper edge at a place between the two ends: y."""

    def grain_rad(self, x_m: float) -> float:
        """The direction of its grain there: the angle to the x axis."""


@dataclass(frozen=True)
class BoardMesh:
    """The triangles of a soundboard."""

    points_m: np.ndarray  # (points, 2)
    triangles: np.ndarray  # (triangles, 3), numbers of points
    rib: np.ndarray  # the number of each triangle's rib, or -1
    bridge: np.ndarray  # the number of each triangle's bridge, or -1


@dataclass(frozen=True)
class _Rail:
    """A straight line across the space between two neighboring lines."""

    left_m: float  # y on the left line
    right_m: float  # and on the right one
    bridge: int = -1  # which bridge begins above it, or -1

    @property
    def middle_m(self) -> float:
        """y halfway."""
        return 0.5 * (self.left_m + self.right_m)


def sides_m(outline_m: np.ndarray, x_m: float) -> tuple[float, float]:
    """The lowest and the highest y at which the line at x meets a closed polygon (n, 2)."""
    found = []
    for (x0, y0), (x1, y1) in zip(outline_m, np.roll(outline_m, -1, axis=0), strict=True):
        # The polygon's own corners lie on lines, so rounding must not lose them.
        if not min(x0, x1) - 2e-9 <= x_m <= max(x0, x1) + 2e-9:
            continue
        if abs(x1 - x0) < 1e-12:
            found += [y0, y1]
        else:
            found.append(y0 + (y1 - y0) * np.clip((x_m - x0) / (x1 - x0), 0.0, 1.0))
    return min(found), max(found)


def _lines_m(
    outline_m: np.ndarray,
    ribs_m: Sequence[tuple[float, float]],
    bridges: Sequence[Strip],
    along_m: float,
    across_m: float,
) -> np.ndarray:
    """Where the lines lie: x, rising (overview, 1)."""
    before, after = outline_m - np.roll(outline_m, 1, 0), np.roll(outline_m, -1, 0) - outline_m
    turns = (after @ [1.0, 1.0j]) / (before @ [1.0, 1.0j])  # by which angle, as a complex number
    corners = outline_m[np.abs(np.degrees(np.angle(turns))) > CORNER_DEG, 0]
    lowest, highest = outline_m[:, 0].min(), outline_m[:, 0].max()

    fixed = [x for middle, width in ribs_m for x in (middle - 0.5 * width, middle + 0.5 * width)]
    for x in [lowest, highest, *corners, *(end for bridge in bridges for end in bridge.ends_m)]:
        # A corner or an end that is close to another line moves there: no needles.
        if not fixed or min(abs(x - other) for other in fixed) > along_m / 3.0:
            fixed.append(x)
    fixed = np.unique(np.round([x for x in fixed if lowest - 1e-9 <= x <= highest + 1e-9], 9))
    lines = _divided(fixed, along_m)

    def on_a_rib(x: float) -> bool:
        """Whether a place lies on a rib."""
        return any(abs(x - middle) < 0.5 * width for middle, width in ribs_m)

    while True:  # more lines where the outline runs steeply, but a rib stays one triangle wide
        ends = np.array([sides_m(outline_m, x) for x in lines])
        climb = np.abs(np.diff(ends, axis=0)).max(axis=1)
        middles = 0.5 * (lines[1:] + lines[:-1])
        more = (climb > STEEPEST * across_m) & (np.diff(lines) > along_m / FINEST)
        more &= [not on_a_rib(x) for x in middles]
        if not more.any():
            return lines
        lines = np.sort(np.concatenate([lines, middles[more]]))


def _divided(places_m: Sequence[float], step_m: float) -> np.ndarray:
    """Some places, rising, with more evenly between them, so that no step is longer than this."""
    out = [places_m[0]]
    for a, b in itertools.pairwise(places_m):
        steps = max(1, int(np.ceil((b - a) / step_m - 1e-6)))
        out += list(a + (b - a) * np.arange(1, steps + 1) / steps)
    return np.array(out)


def _rails(
    left_m: float, right_m: float, outline_m: np.ndarray, bridges: Sequence[Strip]
) -> list[_Rail]:
    """The rails between the lines at two x, from the lowest up (overview, 2)."""
    low, high = zip(*(sides_m(outline_m, x) for x in (left_m, right_m)), strict=True)
    rails = [_Rail(*low), _Rail(*high)]
    for number, bridge in enumerate(bridges):
        start, end = bridge.ends_m
        if start - 1e-6 < 0.5 * (left_m + right_m) < end + 1e-6:
            # Its end may have moved to a line a little further out; it is as wide there.
            at = [bridge.edges_m(min(max(x, start), end)) for x in (left_m, right_m)]
            lower, upper = zip(*at, strict=True)
            rails += [_Rail(*lower, bridge=number), _Rail(*upper)]
    rails.sort(key=lambda rail: rail.middle_m)
    for a, b in itertools.pairwise(rails):
        if b.left_m < a.left_m - SAME_M or b.right_m < a.right_m - SAME_M:
            where = f"between x = {left_m:.3f} and {right_m:.3f} m"
            raise ValueError(f"{where} two bridges cross, or one crosses the outline")
    return rails


def board_mesh(
    outline_m: np.ndarray,
    ribs_m: Sequence[tuple[float, float]],
    bridges: Sequence[Strip],
    along_m: float,
    across_m: float,
) -> BoardMesh:
    """The triangles of a soundboard.

    outline_m: a closed polygon (n, 2) that every line x = const between its ends meets twice.
    ribs_m: the middle and the width of every rib along x. along_m, across_m: how far apart lines,
    and points on a line, may be."""
    outline_m = np.asarray(outline_m, float)
    lines = _lines_m(outline_m, ribs_m, bridges, along_m, across_m)
    spaces = [_rails(a, b, outline_m, bridges) for a, b in itertools.pairwise(lines)]

    # Points: of each line those where rails from either side end, and more between them.
    points: list[tuple[float, float]] = []
    first, heights = [], []  # of each line: the number of its first point, and all its points' y
    for k, x in enumerate(lines):
        ends = [rail.right_m for rail in spaces[k - 1]] if k > 0 else []
        ends += [rail.left_m for rail in spaces[k]] if k < len(spaces) else []
        ends = np.unique(np.round(ends, 9))
        apart = np.append(True, np.diff(ends) > SAME_M)
        first.append(len(points))
        heights.append(_divided(ends[apart], across_m))
        points += [(x, y) for y in heights[-1]]

    triangles, rib, bridge = [], [], []
    for k, rails in enumerate(spaces):
        middle = 0.5 * (lines[k] + lines[k + 1])
        on = next((i for i, (at, width) in enumerate(ribs_m) if abs(middle - at) < width / 2), -1)
        inside = -1  # the bridge that the field above the last rail belongs to
        for below, above in itertools.pairwise(rails):
            inside = below.bridge
            on_left, on_right = (below.left_m, above.left_m), (below.right_m, above.right_m)
            new = _climb(heights[k], heights[k + 1], on_left, on_right)
            for left, right, upper_is_left in new:
                a, b = first[k] + left, first[k + 1] + right
                triangles.append((a, b, a + 1) if upper_is_left else (a, b, b + 1))
            rib += [on] * len(new)
            bridge += [inside] * len(new)

    return BoardMesh(np.array(points), np.array(triangles), np.array(rib), np.array(bridge))


def _climb(
    left: np.ndarray, right: np.ndarray, on_left: tuple[float, float], on_right: tuple[float, float]
) -> list[tuple[int, int, bool]]:
    """The triangles of one field (overview, 4), given the y of all points of its two lines, and
    those between which the field lies on each. Each triangle as the numbers of its lower points on
    the left and on the right line, and on which of them its third point follows."""
    i, last_i = (int(np.argmin(np.abs(left - y))) for y in on_left)
    j, last_j = (int(np.argmin(np.abs(right - y))) for y in on_right)

    def share(points: np.ndarray, number: int, ends: tuple[float, float]) -> float:
        """How far up in the field a point lies: 0 at the lower rail, 1 at the upper one."""
        return (points[number] - ends[0]) / max(ends[1] - ends[0], 1e-12)

    out = []
    while i < last_i or j < last_j:
        climb_left = j == last_j or (
            i < last_i and share(left, i + 1, on_left) <= share(right, j + 1, on_right)
        )
        out.append((i, j, climb_left))
        i, j = i + climb_left, j + (not climb_left)
    return out
