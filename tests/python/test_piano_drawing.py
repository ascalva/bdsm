# -- Tests / Python: a piano's lines for the plug-in's window --------------------------------------
# OBJECT:    tests of tools/bdsmtools/body/drawing.py, and of plugin/piano/drawing_grand_211.cpp and
#            drawing_grand_274.cpp, which it has written.
# INVARIANT: every line of a drawing is where the piano's file of numbers says, to a millimeter or
#            two; and the C++ files are what the program writes today, byte for byte. So whoever
#            changes a piano's numbers and forgets the drawing is told here.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       test_mics_body.py (the frame, and the outline in it); tests/plugin/
#            test_plugin_window.cpp (the same drawings in the window).
"""What is compared with what. The program turns the numbers into the microphones' frame, takes away
the points that a line can do without, and rounds to whole millimeters. Here the lines are turned
back or measured, and stand against the numbers themselves. Rounding moves a point by 0.71 mm at
most, so a length between two points is right to 1.42 mm.
"""

import math
from pathlib import Path

import numpy as np
import pytest

from bdsmtools.body import drawing
from bdsmtools.body.pianos import Piano, distance_m
from bdsmtools.mics.body import outline_of
from bdsmtools.mics.outline import area_m2, inside

IN_THE_PLUGIN = Path(__file__).parents[2] / "plugin/piano"
LONG_MM = {"grand_211": 2110, "grand_274": 2740}  # each piano from its keys to its tail
BOTH = pytest.mark.parametrize("piano", [Piano.read(name) for name in LONG_MM], ids=list(LONG_MM))
ROUNDED_M = 0.00071  # so far a point moves when both its numbers are rounded to a millimeter


def meters(points_mm: np.ndarray) -> np.ndarray:
    """From the drawing's unit."""
    return 0.001 * points_mm


def back(piano: Piano, points_mm: np.ndarray) -> np.ndarray:
    """From the drawing into the axes of the file of numbers, x along the grain [m]."""
    turn = np.array(piano.along_the_strings())
    corner = (np.array(piano.numbers["panel"]["outline_m"]) @ turn.T).min(axis=0)
    return (meters(points_mm) + corner) @ turn


def lengths(vectors: np.ndarray) -> np.ndarray:
    """Of each of them."""
    return np.hypot(vectors[..., 0], vectors[..., 1])


@pytest.mark.parametrize("name", LONG_MM)
def test_the_file_in_the_plugin_is_todays(name):
    """Write it again with the command at the top of drawing.py if this fails."""
    written = (IN_THE_PLUGIN / f"drawing_{name}.cpp").read_text()
    assert written == drawing.cpp_source(name, LONG_MM[name], Piano.read(name))


@BOTH
def test_the_edge(piano):
    """The drawn edge keeps to the board's with a tenth of its corners or so, begins at the corner
    of its rectangle, and goes around the same area."""
    drawn, whole = meters(drawing.draw(piano).outline), outline_of(piano)
    assert len(drawn) < 0.25 * len(whole)
    away = [distance_m(drawn, *corner) for corner in whole]
    assert max(away) < drawing.OUTLINE_M + ROUNDED_M
    np.testing.assert_allclose(drawn.min(axis=0), 0.0, atol=ROUNDED_M)
    assert area_m2(drawn) == pytest.approx(area_m2(whole), rel=0.002)  # and the same way around


@BOTH
def test_the_strings(piano):
    """Each key's strings cross the bridge where the numbers say and sound as long as they say. They
    lean toward the hammers, which hang 13.95 mm apart on one line, the highest straight before its
    strings. The piece behind the bridge goes on in the same direction and ends on the board."""
    given, lines = piano.numbers["strings"], drawing.draw(piano).strings
    agraffe, bridge, end = np.moveaxis(meters(lines), 1, 0)
    np.testing.assert_allclose(back(piano, lines[:, 1]), given["place_m"], atol=2 * ROUNDED_M)
    speaking = np.array(given["speaking_m"])
    np.testing.assert_allclose(lengths(bridge - agraffe), speaking, atol=2 * ROUNDED_M)

    # Each line where it crosses the hammers' own: the highest string's agraffe is on it.
    way = (bridge - agraffe) / lengths(bridge - agraffe)[:, None]
    assert abs(way[-1, 1]) < 2 * ROUNDED_M / speaking[-1]
    at_rail = bridge[:, 1] + (agraffe[-1, 0] - bridge[:, 0]) * way[:, 1] / way[:, 0]
    # What rounding turns a line by grows with the way from its agraffe to the hammers.
    slack = 2 * ROUNDED_M * (1.0 + 2.0 * np.abs(agraffe[-1, 0] - agraffe[:, 0]) / speaking)
    assert np.all(np.abs(at_rail - at_rail[-1] + 0.01395 * np.arange(87, -1, -1)) < 2 * slack)

    behind = lengths(end - bridge)
    assert np.all(behind < np.clip(speaking / 3, 0.06, 0.30) + 2 * ROUNDED_M)
    aside = way[:, 0] * (end - bridge)[:, 1] - way[:, 1] * (end - bridge)[:, 0]
    assert np.abs(aside).max() < 4 * ROUNDED_M
    corner = outline_of(piano)
    assert inside(corner, end[:, 0], end[:, 1]).all()
    assert min(distance_m(corner, *each) for each in end) > 0.5 * drawing.FROM_RIM_M


@BOTH
def test_the_bridges(piano):
    """Both bridges are as wide as the numbers say, from their first point to their last; every key
    presses on wood; and the bend lies between its two circles and touches both bridges."""
    drawn, given = drawing.draw(piano), piano.numbers["bridges"]
    half = 0.5 * given["width_m"]
    for line, middle in ((drawn.treble, given["treble"]), (drawn.bass, given["bass"])):
        middle_m = np.array(middle["line_m"])
        away = [
            distance_m(np.concatenate([middle_m, middle_m[::-1]]), *p) for p in back(piano, line)
        ]
        np.testing.assert_allclose(away, half, atol=0.0012)

    # The highest string of the short bridge lies on the very end of it, so "on" is "inside, or on
    # the line around it".
    first = piano.numbers["strings"]["first_treble_key"]
    at = meters(drawn.strings[:, 1])
    for wood, keys in ((meters(drawn.bass), at[:first]), (meters(drawn.treble), at[first:])):
        away = np.array([distance_m(wood, *p) for p in keys])
        assert np.all(inside(wood, *keys.T) | (away < 2 * ROUNDED_M))

    bend = back(piano, drawn.bend)
    radius = lengths(bend - np.array(given["bend"]["center_m"]))
    np.testing.assert_allclose(np.abs(radius - given["bend"]["radius_m"]), half, atol=0.001)
    for line in (drawn.treble, drawn.bass):
        nearest = min(distance_m(meters(line), *p) for p in meters(drawn.bend))
        assert nearest < 0.01


@BOTH
def test_the_ribs(piano):
    """Each stands square to the grain, with the place, the width and the ends of the numbers, and
    lies under the board."""
    ribs = drawing.draw(piano).ribs
    middle, width, low, high = np.array(piano.numbers["ribs"]["each_m"]).T
    at = back(piano, ribs)  # (ribs, 4 corners, 2)
    np.testing.assert_allclose(at[:, :, 0].mean(axis=1), middle, atol=ROUNDED_M)
    np.testing.assert_allclose(np.ptp(at[:, :, 0], axis=1), width, atol=2 * ROUNDED_M)
    np.testing.assert_allclose(at[:, :, 1].min(axis=1), low, atol=ROUNDED_M)
    np.testing.assert_allclose(at[:, :, 1].max(axis=1), high, atol=ROUNDED_M)
    corner = outline_of(piano)
    assert inside(corner, *meters(ribs).reshape(-1, 2).T).all()


def test_a_line_with_fewer_points():
    """A straight one keeps its two ends; a bent one keeps to all its points as closely as asked."""
    straight = np.stack([np.linspace(0, 1, 50), np.linspace(0, 2, 50)], axis=1)
    np.testing.assert_array_equal(drawing.thinned(straight, 1e-6), straight[[0, -1]])
    turn = np.linspace(0, math.pi, 400)
    bent = np.stack([np.cos(turn), np.sin(turn)], axis=1)
    kept = drawing.thinned(bent, 0.002)
    assert 10 < len(kept) < 40
    np.testing.assert_array_equal(kept[[0, -1]], bent[[0, -1]])
    there_and_back = np.concatenate([kept, kept[-2:0:-1]])
    assert max(distance_m(there_and_back, *p) for p in bent) <= 0.002


def test_a_string_stops_before_the_rim():
    """On a board of one meter by one, along x from its middle: as far as is asked, and 15 mm short
    of the rim at most."""
    corners = np.array([(0, 0), (1, 0), (1, 1), (0, 1)], float)
    middle, along = np.array([0.5, 0.5]), np.array([1.0, 0.0])
    assert drawing.before_the_rim(corners, middle, along, 0.2) == pytest.approx(0.2)
    assert drawing.before_the_rim(corners, middle, along, 0.9) == pytest.approx(0.485, abs=0.0015)
