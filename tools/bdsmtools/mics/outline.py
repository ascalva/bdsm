# -- Mics / Outline: a board that is no rectangle, drawn with few straight sides -------------------
# OBJECT:    the outline of a soundboard inside the rectangle around it: with as few corners as keep
#            to the real line, and cut into convex polygons.
# INVARIANT: corners run counterclockwise, in the frame of the rectangle, whose corner is the
#            origin. The convex hull less the bites is the board, and so are the pieces together.
# ENFORCED:  test: tests/python/test_mics_outline.py.
# SEE:       case.py (the walls that stand on it); body.py (where the real line comes from); core's
#            output/mic_ways.hpp, which follows the sound between these walls.
r"""A soundboard's outline for the straight ways of the sound.

A grand piano's board is no rectangle. Its long side lies under the bass strings, and from the tail
a bent side runs back to the short strings of the treble. The rim stands on this line, and the lid
has the same form.

Few corners
-----------
High up the engine follows the sound along straight lines from wall to wall, and a wall is flat. So
a bent side becomes a row of flat ones, and each of them costs time. few() finds the corners in two
steps. The first is Douglas and Peucker's rule: draw a straight line from one corner to the next,
look for the point of the real line that is farthest away from it, make it a corner too if it is
farther than wanted, and go on with both halves. All these corners lie on the real line, so along a
bulge every straight side runs inside it. The second step moves each side to where it is right on
average (the line with the least squares through the points of its stretch). The corners are where
neighboring sides then meet.

Convex polygons
---------------
The engine cuts convex polygons by planes with a few multiplications, and what is left is convex
again. The board is not convex: a part of the bent side curves inwards. So it is described in two
ways, for two questions.

    What does a wall show of itself?    Its convex hull, less the bites: that which the hull has and
                                        the wall has not. The engine treats a bite as a shadow.
    What does a wall hide?              Its pieces: convex polygons that cover it together.

Seen from above, the keyboard on the left and the bass side below:

        .-----.
         \     \   .
          \     `.     .                  The dots are the rest of the hull. Between
           \      `-._     .              them and the bent side lies a bite.
            \         `--.__  .
             \               `-.
              \                 |
               '---------------'
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from bdsmtools.mics.shapes import MicsError

_NOTHING_M = 1e-9  # shorter than this is no side
_TOUCH_M = 1e-6  # a corner so near to a side touches it


def area_m2(corner_m: np.ndarray) -> float:
    """The area of a polygon; positive if its corners run counterclockwise."""
    x, y = corner_m.T
    return 0.5 * float((x * np.roll(y, -1) - y * np.roll(x, -1)).sum())


def inside(corner_m: np.ndarray, x_m: np.ndarray, y_m: np.ndarray) -> np.ndarray:
    """Which points lie in a polygon: those from which a line toward larger x crosses an odd number
    of its sides."""
    out = np.zeros(np.broadcast(x_m, y_m).shape, bool)
    for (x0, y0), (x1, y1) in zip(corner_m, np.roll(corner_m, -1, 0), strict=True):
        if y0 != y1:
            crosses = (y0 > y_m) != (y1 > y_m)
            out ^= crosses & (x_m < (x1 - x0) * (y_m - y0) / (y1 - y0) + x0)
    return out


def turns(corner_m: np.ndarray) -> np.ndarray:
    """At each corner the sine of the turn to the left times the two sides' lengths [m^2]: positive
    where a polygon that runs counterclockwise is convex."""
    before, after = corner_m - np.roll(corner_m, 1, 0), np.roll(corner_m, -1, 0) - corner_m
    return before[:, 0] * after[:, 1] - before[:, 1] * after[:, 0]


# ==================================================================================================
# Few corners
# ==================================================================================================


def _off_line(points: np.ndarray, start: np.ndarray, end: np.ndarray) -> np.ndarray:
    """How far points lie from the straight line between two others [m]."""
    along = end - start
    size = np.hypot(*along)
    x, y = (points - start).T
    if size < _NOTHING_M:
        return np.hypot(x, y)
    return np.abs(x * along[1] - y * along[0]) / size


def _corners_of(line: np.ndarray, within_m: float) -> list[int]:
    """Douglas and Peucker's rule for a line of points: which of them to keep. The ends are kept."""
    kept, open_ = {0, len(line) - 1}, [(0, len(line) - 1)]
    while open_:
        a, b = open_.pop()
        if b - a < 2:
            continue
        off = _off_line(line[a + 1 : b], line[a], line[b])
        if off.max() > within_m:
            middle = a + 1 + int(np.argmax(off))
            kept.add(middle)
            open_ += [(a, middle), (middle, b)]
    return sorted(kept)


def _through(points: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The straight line with the least squares of distance to points: a point of it, and its
    direction."""
    middle = points.mean(0)
    _, _, axes = np.linalg.svd(points - middle, full_matrices=False)
    return middle, axes[0]


def few(outline_m: np.ndarray, within_m: float) -> np.ndarray:
    """The outline with few corners (overview), counterclockwise. within_m: how far the first step
    lets a side run from the real line. The second one mostly brings it nearer: with 16 mm the board
    of the Steinway B's size is off by 11 mm at most, the concert grand's by 8. But that is no
    promise: of 3,000 outlines made up at random the worst was off by 18 mm."""
    line = np.asarray(outline_m, float)
    if area_m2(line) < 0.0:
        line = line[::-1]
    step = np.hypot(*(np.roll(line, -1, 0) - line).T)
    line = line[step > _NOTHING_M]
    # Two corners to begin with: the sharpest one, and the point farthest from it.
    before, after = line - np.roll(line, 1, 0), np.roll(line, -1, 0) - line
    sharp = turns(line) / (np.hypot(*before.T) * np.hypot(*after.T))
    line = np.roll(line, -int(np.argmax(sharp)), 0)
    line = np.vstack([line, line[:1]])
    far = int(np.argmax(np.hypot(*(line - line[0]).T)))
    first, second = _corners_of(line[: far + 1], within_m), _corners_of(line[far:], within_m)
    kept = first[:-1] + [far + k for k in second[:-1]]
    corner = line[kept]
    # Each side to where it is right on average, taking points of it at equal distances.
    sides = []
    for a, b in zip(kept, [*kept[1:], len(line) - 1], strict=True):
        part = line[a : b + 1]
        arc = np.concatenate([[0.0], np.cumsum(np.hypot(*np.diff(part, axis=0).T))])
        even = np.linspace(0.0, arc[-1], 65)
        sides.append(_through(np.stack([np.interp(even, arc, part[:, c]) for c in (0, 1)], 1)))
    out = corner.copy()
    for k in range(len(corner)):
        (p, u), (q, v) = sides[k - 1], sides[k]
        cross = u[0] * v[1] - u[1] * v[0]
        if abs(cross) < 1e-3:
            continue  # the two sides are as good as one
        meet = p + u * (((q - p)[0] * v[1] - (q - p)[1] * v[0]) / cross)
        if np.hypot(*(meet - corner[k])) < 4.0 * within_m:
            out[k] = meet
    return out


# ==================================================================================================
# Convex polygons
# ==================================================================================================


def _crosses_itself(corner: np.ndarray) -> bool:
    """Whether two sides of a polygon cross: the ends of each lie on different sides of the other's
    line. Neighbors share an end, which lies on that line, so they never do."""

    def left_of(start: np.ndarray, end: np.ndarray, point: np.ndarray) -> np.ndarray:
        along, to = end - start, point - start
        return along[..., 0] * to[..., 1] - along[..., 1] * to[..., 0]

    a, b = corner[:, None], np.roll(corner, -1, 0)[:, None]
    c, d = corner[None], np.roll(corner, -1, 0)[None]
    apart = left_of(a, b, c) * left_of(a, b, d) < 0.0
    return bool((apart & (left_of(c, d, a) * left_of(c, d, b) < 0.0)).any())


def _touches_itself(corner: np.ndarray) -> bool:
    """Whether a corner of a polygon lies on a side other than the two that meet there."""
    count, along = len(corner), np.roll(corner, -1, 0) - corner
    to = corner[:, None] - corner[None]  # from where each side begins to each corner
    size = np.maximum((along**2).sum(1), _NOTHING_M**2)
    part = np.clip((to * along).sum(2) / size, 0.0, 1.0)
    away = to - part[..., None] * along
    far = np.hypot(away[..., 0], away[..., 1])  # (corner, side)
    k = np.arange(count)
    far[k, k] = far[k, k - 1] = np.inf
    return bool((far < _TOUCH_M).any())


def _is_convex(corner: np.ndarray) -> bool:
    """Whether a counterclockwise polygon turns left at every corner, or goes straight on."""
    return bool((turns(corner) > -1e-12).all())


def _holds(triangle: np.ndarray, points: np.ndarray) -> np.ndarray:
    """Which points lie in a counterclockwise triangle or on its edge."""
    out = np.ones(len(points), bool)
    for a, b in zip(triangle, np.roll(triangle, -1, 0), strict=True):
        side = b - a
        x, y = (points - a).T
        out &= side[0] * y - side[1] * x >= -1e-15
    return out


def _triangles(corner: np.ndarray) -> list[list[int]]:
    """A counterclockwise polygon cut into triangles, as indices of its corners: one corner after
    the other is cut off where no other lies in the way. A polygon whose sides do not meet always
    has such a corner. Raises MicsError if there is none."""
    left, out = list(range(len(corner))), []
    while len(left) > 3:
        for k in range(len(left)):
            ear = [left[k - 1], left[k], left[(k + 1) % len(left)]]
            if area_m2(corner[ear]) <= 0.0:
                continue
            rest = [i for i in left if i not in ear]
            if not _holds(corner[ear], corner[rest]).any():
                out.append(ear)
                del left[k]
                break
        else:
            raise MicsError("the outline touches itself")
    return [*out, left]


def convex_parts(corner: np.ndarray) -> list[np.ndarray]:
    """A counterclockwise polygon as convex ones side by side (Hertel and Mehlhorn's way): triangles
    first, then every line between two parts goes that can go."""
    parts = _triangles(corner)
    merged = True
    while merged:
        merged = False
        for i, one in enumerate(parts):
            for j in range(i + 1, len(parts)):
                whole = _join(one, parts[j])
                if whole is not None and _is_convex(corner[whole]):
                    parts[i], merged = whole, True
                    del parts[j]
                    break
            if merged:
                break
    return [corner[p] for p in parts]


def _join(one: list[int], other: list[int]) -> list[int] | None:
    """Two parts that share a side as one, or None if they do not."""
    for k, a in enumerate(one):
        b = one[(k + 1) % len(one)]
        if b in other and other[(other.index(b) + 1) % len(other)] == a:
            start = other.index(a)
            rest = other[start + 1 :] + other[:start]  # from a on, without a; b comes last
            return one[: k + 1] + rest[:-1] + one[k + 1 :]
    return None


@dataclass(frozen=True)
class Outline:
    """An outline with few corners as convex polygons (overview), all counterclockwise [m]."""

    corner_m: np.ndarray  # (C, 2): the outline itself
    hull: np.ndarray  # the convex hull
    bites: list[np.ndarray]  # what the hull has and the board has not
    pieces: list[np.ndarray]  # the board

    @classmethod
    def of(cls, corner_m: np.ndarray) -> Outline:
        """From a counterclockwise polygon. Raises MicsError if it is none, or if it crosses or
        touches itself."""
        corner = np.asarray(corner_m, float)
        if corner.ndim != 2 or corner.shape[1] != 2 or len(corner) < 3 or area_m2(corner) <= 0.0:
            raise MicsError("an outline needs three corners or more, counterclockwise")
        if _crosses_itself(corner):
            raise MicsError("the outline crosses itself")
        if _touches_itself(corner):
            raise MicsError("the outline touches itself")
        on_hull = _hull(corner)
        bites = []
        for a, b in zip(on_hull, np.roll(on_hull, -1), strict=True):
            pocket = [(a + k) % len(corner) for k in range((b - a) % len(corner) + 1)]
            if len(pocket) > 2:  # corners between two of the hull's: they lie inside it
                bites += convex_parts(corner[pocket[::-1]])
        return cls(corner, corner[on_hull], bites, convex_parts(corner))


def _hull(corner: np.ndarray) -> np.ndarray:
    """The corners of the convex hull of a counterclockwise polygon, as indices, in its order. One
    that lies on a straight side of the hull is among them."""
    order = np.lexsort((corner[:, 1], corner[:, 0]))

    def half(indices: np.ndarray) -> list[int]:
        out: list[int] = []
        for i in indices:
            while len(out) > 1 and area_m2(corner[[out[-2], out[-1], i]]) < -1e-12:
                out.pop()
            out.append(int(i))
        return out[:-1]

    return np.sort(half(order) + half(order[::-1]))
