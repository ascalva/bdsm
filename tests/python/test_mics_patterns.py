# -- Tests / Patterns of the bridges: from the strings' forces to a few filters --------------------
# OBJECT:    bdsmtools.mics.patterns: the points of a live board's table, and the patterns that are
#            found on them.
# INVARIANT: what the header of patterns.py says: orthonormal over the strings' ends, one run each,
#            and a prefix that misses no more than it may at every edge; the same along the strings.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (the made-up piano).
"""The patterns of a made-up piano with two bridges, 48 strings and 68 points."""

from __future__ import annotations

from itertools import pairwise

import mics_piano
import numpy as np
import pytest

from bdsmtools.mics import patterns
from bdsmtools.mics.shapes import MicsError


@pytest.fixture(scope="module")
def piano():
    """The board, its points and their patterns."""
    board, points = mics_piano.board(), patterns.Points.of_live_table(mics_piano.live_table())
    return board, points, patterns.find(points, board.strings, board.freq_hz)


def test_the_points_of_a_live_table(piano):
    """Four runs, each bridge up and down and then across, and every string's weights in the places
    that the table names. A string that lies between points moves as they do together: cubic splines
    add up to 1 everywhere."""
    _, points, _ = piano
    np.testing.assert_array_equal(points.first, [0, 12, 34, 46, 68])
    np.testing.assert_allclose(points.read.sum(axis=1), 1.0, atol=1e-12)
    ends = [len(e) for e, _ in points.runs()]
    assert ends == [18, 30, 18, 30]
    table = mics_piano.live_table()
    for r, four in enumerate(table["string.point"]):
        np.testing.assert_array_equal(points.read[r, four], table["string.point_weight"][r])


def test_a_force_goes_onto_the_patterns_the_same_way_from_the_strings_and_from_the_points(piano):
    """F_q = sum_r w_rq f_r = sum_a W_aq f_a, where the points get f_a = sum_r read_ra f_r: by the
    points' weights a pattern is a motion w of the strings' ends, and these are orthonormal. So
    nothing is counted twice. The bounds are for rounding: 4e-15 for the one and 4e-16 for the other
    measured on 25 December 2026."""
    _, points, found = piano
    w = points.read @ found.weight
    real = np.abs(w).max(axis=0) > 0.0
    np.testing.assert_allclose(w[:, real].T @ w[:, real], np.eye(real.sum()), atol=1e-11)
    force = np.random.default_rng(3).normal(size=len(w))
    at_points = points.read.T @ force
    np.testing.assert_allclose(found.weight.T @ at_points, w.T @ force, atol=1e-11)


def test_a_pattern_moves_one_run_only(piano):
    """One bridge in one direction, and exactly zero elsewhere: the engine refuses any other."""
    _, points, found = piano
    moves = [np.abs(found.weight[a:b]).max(axis=0) > 0.0 for a, b in pairwise(points.first)]
    assert np.sum(moves, axis=0).max() == 1


def missing(points: patterns.Points, motion: np.ndarray, w: np.ndarray, run: int) -> float:
    """What a run's motions have that patterns w (over the strings' ends) lack, relative to all that
    the run's points can show of them. By hand: least squares on the points, and a projection."""
    ends, of_run = points.runs()[run]
    read = points.read[np.ix_(ends, of_run)]
    shown = read @ np.linalg.lstsq(read, motion[ends])[0]
    left = shown - w[ends] @ (w[ends].T @ shown)
    return float(np.linalg.norm(left) / np.linalg.norm(shown))


def test_the_first_patterns_are_enough_for_what_sounds_low_and_none_is_idle(piano):
    """In each band the patterns that it and the bands below it asked for leave out no more than
    MISS_DB says, in every run. And the last one that it asked for was needed: without it more is
    missing. Measured on 25 December 2026: between -40.2 and -18.9 dB where the bounds are -40 and
    -18, so the test is close to what the rule does."""
    board, points, found = piano
    w = points.read @ found.weight
    runs = np.array(
        [np.abs(found.weight[a:b]).max(axis=0) > 0.0 for a, b in pairwise(points.first)]
    )
    for band, (low, high) in enumerate(pairwise(patterns.EDGES_HZ)):
        motion = board.strings[:, (board.freq_hz >= low) & (board.freq_hz < high)]
        most = 10.0 ** (patterns.MISS_DB[band] / 20.0)
        so_far = found.band <= band
        for run in range(4):
            assert missing(points, motion, w[:, so_far], run) <= most
            new = np.flatnonzero((found.band == band) & runs[run])
            if len(new) > 0:
                without_one = so_far.copy()
                without_one[new[-1]] = False
                assert missing(points, motion, w[:, without_one], run) > most


def test_the_points_of_the_pulls_along_the_strings(piano):
    """Those of the pulls up and down: the first two runs, with the same places and weights, for the
    48 strings. A table whose runs stand in another order, bridge by bridge, gives the same."""
    _, points, _ = piano
    table = mics_piano.live_table()
    order = np.r_[0:12, 34:46, 12:34, 46:68]  # the points as the other table counts them
    other = {k: table[k][order] for k in ("point.bridge", "point.axis", "point.arc_m")}
    other["string.point"] = np.argsort(order)[table["string.point"]]
    other["string.point_weight"] = table["string.point_weight"]
    for some in (points, patterns.Points.of_live_table(other)):
        there = some.along()
        np.testing.assert_array_equal(there.first, [0, 12, 34])
        np.testing.assert_array_equal(there.arc_m, table["point.arc_m"][:34])
        np.testing.assert_array_equal(there.read, points.read[:48, :34])
        np.testing.assert_array_equal(there.four, table["string.point"][:48])
        np.testing.assert_array_equal(there.share, table["string.point_weight"][:48])


def test_the_patterns_along_the_strings():
    """They are orthonormal over the strings' ends, and in each band and run they leave out no more
    than ALONG_MISS_DB says. So they are fewer than with the limits of the other directions."""
    board = mics_piano.board(along=True)
    points = patterns.Points.of_live_table(mics_piano.live_table()).along()
    found = patterns.find(points, board.along, board.freq_hz, patterns.ALONG_MISS_DB)
    w = points.read @ found.weight
    real = np.abs(w).max(axis=0) > 0.0
    np.testing.assert_allclose(w[:, real].T @ w[:, real], np.eye(real.sum()), atol=1e-11)
    for band, (low, high) in enumerate(pairwise(patterns.EDGES_HZ)):
        motion = board.along[:, (board.freq_hz >= low) & (board.freq_hz < high)]
        most = 10.0 ** (patterns.ALONG_MISS_DB[band] / 20.0)
        for run in range(2):
            assert missing(points, motion, w[:, found.band <= band], run) <= most
    stricter = patterns.find(points, board.along, board.freq_hz)
    assert real.sum() < (np.abs(stricter.weight).max(axis=0) > 0.0).sum()


def test_the_order(piano):
    """By the band that asked for a pattern, and in a band by how much of the band's motion it
    holds, relative to all that its run's points can show of it: the strongest first. So a count
    that is rounded up takes the best of the next band."""
    board, points, found = piano
    real = np.abs(found.weight).max(axis=0) > 0.0
    assert (np.diff(found.band) >= 0).all()
    for band, (low, high) in enumerate(pairwise(patterns.EDGES_HZ)):
        here = (board.freq_hz >= low) & (board.freq_hz < high)
        holds = []
        for q in np.flatnonzero((found.band == band) & real):
            run = int(np.searchsorted(points.first, np.flatnonzero(found.weight[:, q])[0], "right"))
            ends, of_run = points.runs()[run - 1]
            read, motion = points.read[np.ix_(ends, of_run)], board.strings[np.ix_(ends, here)]
            shown = np.linalg.norm(read @ np.linalg.lstsq(read, motion)[0])
            holds.append(np.linalg.norm(found.motion[q, here]) / shown)
        assert (np.diff(holds) <= 1e-9).all()


def test_how_a_mode_moves_a_pattern(piano):
    """motion[q, m] is the pattern's share of mode m's motion at the strings' ends (to rounding,
    7e-13 of 2.2 measured on 25 December 2026). By all patterns together one gets that motion back
    as far as the points show it: to 0.5 % for the modes below 10 kHz, where the filters may miss a
    little (measured the same day)."""
    board, points, found = piano
    w = points.read @ found.weight
    np.testing.assert_allclose(found.motion, w.T @ board.strings, atol=1e-11)
    shown = points.read @ np.linalg.lstsq(points.read, board.strings)[0]
    low = board.freq_hz < 10000.0
    off = (w @ found.motion - shown)[:, low]
    assert np.linalg.norm(off) < 0.01 * np.linalg.norm(shown[:, low])


def test_how_many_patterns_a_sound_needs(piano):
    """More for higher sounds, in multiples, and never fewer than were asked for by the bands below
    it. All together are a multiple of 16; what fills them up is zero and comes last."""
    _, _, found = piano
    counts = [found.upto(f, 8) for f in (100.0, 300.0, 1000.0, 3000.0, 8000.0, 14000.0)]
    assert counts == sorted(counts) and all(c % 8 == 0 for c in counts)
    assert found.count % 16 == 0 and found.upto(14000.0, 16) == found.count
    real = np.abs(found.weight).max(axis=0) > 0.0
    assert real[: real.sum()].all() and not found.motion[real.sum() :].any()
    for edge in patterns.EDGES_HZ[1:]:
        asked = (found.band[: real.sum()] < patterns.EDGES_HZ.index(edge)).sum()
        assert found.upto(edge, 8) >= asked


def test_what_is_refused(piano):
    """Points of a run that do not lie side by side, a string on a point that is not there, and the
    shapes of a board with other strings."""
    board, points, _ = piano
    table = mics_piano.live_table()
    torn = table | {"point.bridge": np.roll(table["point.bridge"], 1)}
    with pytest.raises(MicsError, match="side by side"):
        patterns.Points.of_live_table(torn)
    beyond = table | {"string.point": table["string.point"] + 1}
    with pytest.raises(MicsError, match="does not have"):
        patterns.Points.of_live_table(beyond)
    with pytest.raises(MicsError, match="strings' ends"):
        patterns.find(points, board.strings[:-1], board.freq_hz)
