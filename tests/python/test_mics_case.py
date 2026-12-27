# -- Tests / Case: the walls around a soundboard ---------------------------------------------------
# OBJECT:    bdsmtools.mics.case, for a board that fills its rectangle and for one with an outline.
# INVARIANT: the board comes first and the lid last; the rim closes round the board; board and lid
#            have the outline's form.
# ENFORCED:  test: this file.
# SEE:       test_mics_outline.py (the outline); test_mics_files.py (the arrays in the file).
"""The walls, by hand."""

from __future__ import annotations

import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.body.pianos import Piano
from bdsmtools.mics import case
from bdsmtools.mics.body import outline_of
from bdsmtools.mics.outline import area_m2
from bdsmtools.mics.shapes import MicsError


def test_a_board_that_fills_its_rectangle():
    """The board at the origin, four walls of the rim from 12 cm under it to 20 cm over it, the
    floor 78 cm under it, and the lid: hinged on the rim's top over the bass side, as wide as the
    board, 35 or 12 degrees open. By hand: the open lid's far edge stands 1.45 m x sin 35 = 0.83 m
    over its hinge."""
    a, b = 2.10, 1.45
    for lid, count in (("open", 7), ("half", 7), ("off", 6)):
        around = case.case_of(lid, (a, b))
        assert around.outline is None and not around.cut.any()
        assert list(around.arrays()) == ["wall.corner"]
        walls = around.corner.reshape(-1, 3, 3)
        assert len(walls) == count
        np.testing.assert_array_equal(walls[0], [[0, 0, 0], [a, 0, 0], [0, b, 0]])
        sides = walls[:, 1:]
        np.testing.assert_allclose((sides[:, 0] * sides[:, 1]).sum(axis=1), 0.0, atol=1e-12)
        rim = walls[1:5]
        assert (rim[:, 0, 2] == -0.12).all()
        np.testing.assert_allclose(rim[:, 2], [[0, 0, 0.32]] * 4)
        # Each stands on one edge of the board, and together they go round it.
        ends = np.array([rim[:, 0, :2], rim[:, 0, :2] + rim[:, 1, :2]]).reshape(-1, 2)
        corners, times = np.unique(ends, axis=0, return_counts=True)
        assert corners.tolist() == [[0, 0], [0, b], [a, 0], [a, b]] and (times == 2).all()
        assert walls[5, 0, 2] == -0.78
    open_lid, short = (case.case_of(lid, (a, b)).corner[-1] for lid in ("open", "half"))
    np.testing.assert_allclose(open_lid[:6], [0, 0, 0.20, a, 0, 0])
    assert open_lid[8] == pytest.approx(1.45 * math.sin(math.radians(35.0)))
    assert short[8] == pytest.approx(1.45 * math.sin(math.radians(12.0)))
    np.testing.assert_allclose(np.hypot(open_lid[7], open_lid[8]), b)
    with pytest.raises(MicsError, match="closed"):
        case.case_of("closed", (a, b))


def test_a_board_with_an_outline():
    """The made-up board with its six corners: six walls of the rim, one on each side of the
    outline, as high as the box's; board, floor and lid as for the rectangle; and board and lid are
    marked as cut. The file's polygons are the hull with five corners, one bite, and the pieces,
    which are together as large as the board."""
    sides, outline = mics_piano.SIDES, mics_piano.OUTLINE
    around, box = (case.case_of("open", sides, line) for line in (outline, None))
    assert len(around.corner) == 9
    np.testing.assert_array_equal(around.corner[[0, -2, -1]], box.corner[[0, -2, -1]])
    assert np.flatnonzero(around.cut).tolist() == [0, 8]
    rim = around.corner[1:7]
    ends = np.array([rim[:, :2], rim[:, :2] + rim[:, 3:5]])
    assert sorted(map(tuple, ends[0].round(9))) == sorted(map(tuple, outline.round(9)))
    np.testing.assert_allclose(ends[1], np.roll(ends[0], -1, axis=0), atol=1e-12)
    np.testing.assert_allclose(rim[:, [2, 5, 6, 7, 8]], [[-0.12, 0, 0, 0, 0.32]] * 6)
    file = around.arrays()
    np.testing.assert_array_equal(file["wall.cut"], around.cut)
    corners = file["outline.corners"].astype(int)
    assert corners[0] == 5 and file["outline.bites"].tolist() == [1.0]
    polygons = np.split(file["outline.corner"], np.cumsum(corners)[:-1])
    areas = [area_m2(p) for p in polygons]
    assert sum(areas[2:]) == pytest.approx(area_m2(outline))
    assert areas[0] - areas[1] == pytest.approx(area_m2(outline))
    assert len(case.case_of("off", sides, outline).corner) == 8


def test_what_the_engine_has_no_room_for():
    """A round board, whose hull has a corner for each wall of its rim; and one with teeth, whose
    walls are too many. The boards of both pianos have room: 16 walls and 20."""
    turn = np.linspace(0.0, 2.0 * math.pi, 400, endpoint=False)
    disk = 0.7 + 0.7 * np.stack([np.cos(turn), np.sin(turn)], 1)
    with pytest.raises(MicsError, match="the engine has room for"):
        case.case_of("off", (1.4, 1.4), disk)
    teeth = [(2.0 - 0.1 * k, 1.0 if k % 2 == 0 else 0.5) for k in range(21)]
    with pytest.raises(MicsError, match="makes 26 walls"):
        case.case_of("open", (2.0, 1.0), np.array([(0.0, 0.0), (2.0, 0.0), *teeth]))
    grand = outline_of(Piano.read("grand_274"))
    assert len(case.case_of("open", tuple(grand.max(axis=0)), grand).corner) == 20
