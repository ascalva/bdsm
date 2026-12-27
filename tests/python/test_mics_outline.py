# -- Tests / Outline: a bent side drawn with few straight ones, and cut into convex polygons -------
# OBJECT:    bdsmtools.mics.outline: few(), Outline and inside().
# INVARIANT: the outline with few corners runs as near to the real one as was asked and holds as
#            much area; hull less bites and the pieces together are the board, point for point.
# ENFORCED:  test: this file.
# SEE:       test_mics_case.py (the walls that stand on such an outline).
"""Outlines: a circle, a comb, and a real piano's board."""

from __future__ import annotations

import math

import numpy as np
import pytest

from bdsmtools.body.pianos import Piano
from bdsmtools.mics.body import outline_of
from bdsmtools.mics.outline import Outline, area_m2, few, inside, turns
from bdsmtools.mics.shapes import MicsError


def circle(count: int, radius_m: float) -> np.ndarray:
    """A circle's points, counterclockwise."""
    turn = 2.0 * math.pi * np.arange(count) / count
    return radius_m * np.stack([np.cos(turn), np.sin(turn)], axis=1)


def way_to(corner: np.ndarray, points: np.ndarray) -> np.ndarray:
    """How far each point lies from a polygon's line [m]."""
    out = np.full(len(points), np.inf)
    for a, b in zip(corner, np.roll(corner, -1, axis=0), strict=True):
        along = np.clip((points - a) @ (b - a) / ((b - a) @ (b - a)), 0.0, 1.0)
        out = np.minimum(out, np.linalg.norm(points - a - along[:, None] * (b - a), axis=1))
    return out


def test_few_corners_of_a_circle():
    """A side of a regular polygon runs inside its circle everywhere, by up to h. Moved to where it
    is right on average, it is off by h / 3 at its ends' and 2 h / 3 at its middle's side, or the
    other way round; the area comes out right. Here for a circle of 0.5 m and 10 mm."""
    line = circle(720, 0.5)
    corner = few(line, 0.010)
    assert 10 <= len(corner) <= 17  # with 10 mm a side may turn by 23 degrees, 16 sides in all
    assert way_to(corner, line).max() < 0.010
    assert area_m2(corner) == pytest.approx(math.pi * 0.25, rel=0.004)
    assert len(few(line, 0.001)) > 2 * len(corner)


def test_straight_sides_stay_as_they_are():
    """A polygon with many points on its straight sides gets its corners back, however it runs."""
    corner = np.array([(0.0, 0.0), (0.9, 0.0), (0.9, 0.2), (0.5, 0.35), (0.25, 0.6), (0.0, 0.6)])
    along = np.linspace(0.0, 1.0, 40, endpoint=False)[:, None]
    line = np.concatenate(
        [a + along * (b - a) for a, b in zip(corner, np.roll(corner, -1, axis=0), strict=True)]
    )
    for way in (line, line[::-1]):
        found = few(way, 0.01)
        assert len(found) == 6 and area_m2(found) > 0.0
        assert way_to(found, corner).max() < 1e-9


def test_the_board_of_a_piano():
    """The concert grand's board within 16 mm: 17 corners draw its line of some hundred points, none
    of which lies farther off than that, and the area is right to 3 parts in a thousand."""
    line = outline_of(Piano.read("grand_274"))
    corner = few(line, 0.016)
    assert len(corner) <= 18 and len(line) > 100
    assert way_to(corner, line).max() < 0.016
    assert area_m2(corner) == pytest.approx(area_m2(line), rel=0.003)


@pytest.mark.parametrize("which", ["piano", "comb"])
def test_the_convex_polygons_are_the_board(which):
    """20,000 points in and around the board: hull less bites, the pieces together, and the board
    itself hold the same ones; no point lies in two pieces or in two bites; and all are convex."""
    if which == "piano":
        corner = few(outline_of(Piano.read("grand_274")), 0.016)
    else:  # two bites, one of them with a corner that turns in twice
        teeth = [(6, 3), (5, 3), (5, 1), (4, 0.5), (3, 1), (3, 3), (2, 3), (1, 1)]
        corner = np.array([(0, 0), (6, 0), *teeth], float)
    whole = Outline.of(corner)
    low, high = corner.min(axis=0) - 0.05, corner.max(axis=0) + 0.05
    x, y = np.random.default_rng(1).uniform(low, high, size=(20000, 2)).T
    board, hull = inside(corner, x, y), inside(whole.hull, x, y)
    bites = sum(inside(p, x, y).astype(int) for p in whole.bites)
    pieces = sum(inside(p, x, y).astype(int) for p in whole.pieces)
    np.testing.assert_array_equal(pieces, board.astype(int))
    np.testing.assert_array_equal(hull.astype(int) - bites, board.astype(int))
    for polygon in [whole.hull, *whole.bites, *whole.pieces]:
        assert (turns(polygon) > -1e-12).all()
    assert 0.1 < board.mean() < 0.9


def test_a_convex_board_has_no_bites():
    """A rectangle is its own hull and its only piece."""
    corner = np.array([(0.0, 0.0), (2.0, 0.0), (2.0, 1.0), (0.0, 1.0)])
    whole = Outline.of(corner)
    assert whole.bites == [] and len(whole.pieces) == 1
    assert area_m2(whole.hull) == area_m2(whole.pieces[0]) == 2.0


def test_what_is_no_outline():
    """Clockwise, a line there and back, one that crosses itself, and three that touch themselves: a
    corner on another side, two corners in one place, and one corner twice in a row."""
    corner = np.array([(0.0, 0.0), (2.0, 0.0), (2.0, 1.0), (0.0, 1.0)])
    for wrong in (corner[::-1], corner[:2]):
        with pytest.raises(MicsError, match="counterclockwise"):
            Outline.of(wrong)
    star = circle(5, 1.0)[[0, 2, 4, 1, 3]]  # it runs twice round its middle
    assert area_m2(star) > 0.0
    with pytest.raises(MicsError, match="crosses itself"):
        Outline.of(star)
    box = [(0, 0), (4, 0), (4, 2), (0, 2)]
    for more in ([(2, 0)], [(2, 0.1), (2.5, 1), (2, 0.1)], [(3, 2)]):
        with pytest.raises(MicsError, match="touches itself"):
            Outline.of(np.array([*box[:3], (3, 2), *more, (1, 2), box[3]], float))
