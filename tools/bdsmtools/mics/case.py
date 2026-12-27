# -- Mics / Case: the flat walls around the soundboard that throw its sound back -------------------
# OBJECT:    the grand piano as flat walls: board, rim, lid and floor, for each state of the lid and
#            for a board of any outline.
# INVARIANT: wall 0 is the board, in the rectangle whose corner is the origin; the lid, if there is
#            one, is the last wall. Every wall is given as a rectangle, whose two sides stand at a
#            right angle; board and lid have the outline's form inside theirs. The engine has room
#            for every case that this makes.
# ENFORCED:  test: tests/python/test_mics_case.py.
# SEE:       ADR-0007 3.2 (the box, and what the lid does with the sound); outline.py (the outline
#            with few corners); air/answers.py (OPEN_LIDS); core's output/mic_ways.hpp, which
#            mirrors the sound in these walls.
"""The walls that stand for a grand piano's case.

High up, sound goes straight and is thrown back by flat walls as by mirrors. This is the list of the
walls: the frame of the microphones' files, x along the strings from the front edge of the board, y
from the bass side, z up from the board, in metres. a and b are the sides of the rectangle around
the board.

    the board     in 0 <= x <= a, 0 <= y <= b, z = 0
    the rim       walls all around it, from 0.12 m under the board to 0.20 m over it
    the floor     0.78 m under the board, far larger than the piano
    the lid       hinged on the rim's top along the bass side, as large as the board: 35 degrees
                  open on its long stick, 12 on the short one, or taken off

The heights are those of a concert grand, estimated (ADR-0007 3.2). A real lid has a front leaf,
which this one has not.

Two kinds of boards
-------------------
The plate of the first piano fills its rectangle. Its rim is a box of four walls.

A computed board (ADR-0010) has an outline: a slanted front, a bent side. Its rim follows that line
with flat walls, as many as it takes to stay within 16 mm of it: 13 for the board of the Steinway
B's size. Lid and board are cut to the same line. For them the list has the whole rectangle and a
mark, and the line itself comes with it, as convex polygons (outline.py).

The same case, with the same numbers, is what the air was solved in for the lower pitches (air.py,
fields.py), but with the outline as it is. So the two methods meet in one geometry.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from bdsmtools.mics.outline import Outline, few
from bdsmtools.mics.shapes import MicsError

RIM_TOP_M = 0.20  # over the board
RIM_BOTTOM_M = -0.12
FLOOR_M = -0.78
LID_DEG = {"open": 35.0, "half": 12.0, "off": None}  # how far the lid is open; None: none at all
WITHIN_M = 0.016  # how far a flat piece of the rim may run from the outline
# The engine's room (core's output/mic_ways.hpp: kMostWalls, kMostParts, kMostCorners).
MOST_WALLS = 24
MOST_POLYGONS = 64  # that all walls consist of together
MOST_CORNERS = 12  # of each polygon of the outline
_FLOOR_SIDE_M = 120.0  # so large that nobody hears its edges


@dataclass(frozen=True)
class Case:
    """The walls for one state of the lid (overview)."""

    corner: np.ndarray  # (W, 9): each wall's corner and its two sides [m]
    cut: np.ndarray  # (W) bool: it has the outline's form, not the whole rectangle's
    outline: Outline | None  # with few corners; None if the board fills its rectangle

    def arrays(self) -> dict[str, np.ndarray]:
        """What the air's file holds of it: with an outline, its hull, its bites and its pieces, one
        polygon after the other."""
        out = {"wall.corner": self.corner}
        if self.outline is not None:
            polygons = [self.outline.hull, *self.outline.bites, *self.outline.pieces]
            out["wall.cut"] = self.cut.astype(float)
            out["outline.corner"] = np.concatenate(polygons)
            out["outline.corners"] = np.array([float(len(p)) for p in polygons])
            out["outline.bites"] = np.array([float(len(self.outline.bites))])
        return out


def case_of(lid: str, sides_m: tuple[float, float], outline_m: np.ndarray | None = None) -> Case:
    """The walls around a board, the board first, the lid last.

    lid: "open", "half" or "off". sides_m: of the rectangle around the board, along x and y.
    outline_m: (C, 2) the board's own corners, counterclockwise, or None if it fills the rectangle.
    Raises MicsError for another lid, for what is no outline, and for one with so many corners that
    the engine has no room for its walls."""
    if lid not in LID_DEG:
        raise MicsError(f"lid {lid!r}: the case is known with the lid {', '.join(LID_DEG)}")
    a, b = sides_m
    if outline_m is None:
        line = None
        # The rim on the bass side, on the treble side, in front and at the tail.
        rim = [
            ((0.0, 0.0), (a, 0.0)),
            ((0.0, b), (a, b)),
            ((0.0, 0.0), (0.0, b)),
            ((a, 0.0), (a, b)),
        ]
    else:
        line = Outline.of(few(outline_m, WITHIN_M))
        rim = list(zip(line.corner_m, np.roll(line.corner_m, -1, axis=0), strict=True))
    height = RIM_TOP_M - RIM_BOTTOM_M
    out = [[0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, b, 0.0]]  # the board
    for (x0, y0), (x1, y1) in rim:
        out.append([x0, y0, RIM_BOTTOM_M, x1 - x0, y1 - y0, 0.0, 0.0, 0.0, height])
    edge = -0.5 * _FLOOR_SIDE_M
    out.append([edge, edge, FLOOR_M, _FLOOR_SIDE_M, 0.0, 0.0, 0.0, _FLOOR_SIDE_M, 0.0])
    cut = [True, *[False] * (len(out) - 1)]
    if (angle := LID_DEG[lid]) is not None:
        turn = math.radians(angle)
        up = [0.0, b * math.cos(turn), b * math.sin(turn)]
        out.append([0.0, 0.0, RIM_TOP_M, a, 0.0, 0.0, *up])
        cut.append(True)
    case = Case(np.array(out, dtype=float), np.array(cut) & (line is not None), line)
    _check_room(case)
    return case


def _check_room(case: Case) -> None:
    """Raises MicsError if the engine has no room for the walls. A wall with the outline's form
    counts as many polygons as this has pieces and bites, any other wall one."""
    if case.outline is None:
        return
    polygons = [case.outline.hull, *case.outline.bites, *case.outline.pieces]
    walls, cut = len(case.corner), int(case.cut.sum())
    parts = walls - cut + cut * (len(polygons) - 1)
    corners = max(len(p) for p in polygons)
    if walls > MOST_WALLS or parts > MOST_POLYGONS or corners > MOST_CORNERS:
        raise MicsError(
            f"the board's outline makes {walls} walls of {parts} polygons with up to {corners} "
            f"corners; the engine has room for {MOST_WALLS}, {MOST_POLYGONS} and {MOST_CORNERS}"
        )
