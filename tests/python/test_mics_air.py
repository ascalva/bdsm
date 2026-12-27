# -- Tests / Air: a board and the sources around it, below 2.1 kHz ---------------------------------
# OBJECT:    bdsmtools.mics.air: the two grids of frequencies, what each mode gives to the sources,
#            what all other modes give, and the shares of grids and bands.
# INVARIANT: a response worked out from the file's bytes by the overview's formula is that of all
#            the board's modes with the solver's own numbers, to the rounding of 16 bits; and at
#            every frequency the shares add up to 1.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (the made-up piano and the sound around it; grid_answer()).
"""The two grids below the bands, with a made-up sound around a made-up piano."""

from __future__ import annotations

import dataclasses
import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.mics import air, bands, patterns
from bdsmtools.mics.shapes import MicsError

PLACES = np.array([[0.30, 0.35, 0.90], [0.45, 1.90, 0.55], [0.5, 0.2, -0.5]])


@pytest.fixture(scope="module")
def piano():
    """The board, its patterns, the sound around it, and the two grids' arrays with those of the
    board's file that belong to them."""
    board, around = mics_piano.board(), mics_piano.sound_around()
    points = patterns.Points.of_live_table(mics_piano.live_table())
    found = patterns.find(points, board.strings, board.freq_hz)
    sets = air.SourceSets()
    stepped = board.freq_hz < 3000.0
    low = found.upto(3000.0, 8)
    arrays = {
        "mode.decay_per_s": board.decay_per_s[stepped],
        "mode.angular_per_s": board.damped_per_s[stepped],
        "mode.pattern": found.motion[:low, stepped].T,
    }
    for number, grid in enumerate(air.GRIDS):
        arrays |= air.work_out(board, found, around, grid, sets).arrays(number)
    arrays |= {f"source{k}": s for k, s in enumerate(sets.sets)}
    return board, found, around, arrays


def dipole(place: np.ndarray, source: np.ndarray, wave: complex) -> np.ndarray:
    """K_s by hand: how a unit dipole sounds at a place, with its mirror image under the floor. A
    dipole is two monopoles e^(-i k r) / (4 pi r) of opposite sign, close together, so its sound is
    their difference. Here they stand 0.1 mm apart along its direction, and the difference is off by
    the square of that."""
    out = np.zeros(len(source), complex)
    for mirrored in (False, True):
        at, across = source[:, :3].copy(), source[:, 3:].copy()
        if mirrored:
            at[:, 2], across[:, 2] = 2.0 * mics_piano.FLOOR_M - at[:, 2], -across[:, 2]
        for sign in (1.0, -1.0):
            r = np.linalg.norm(place - at - sign * 5e-5 * across, axis=1)
            out += sign * np.exp(-1j * wave * r) / (4.0 * math.pi * r) / 1e-4
    return out


@pytest.mark.parametrize("number", [0, 1])
def test_a_response_from_the_file_is_that_of_all_modes(piano, number):
    """T_q = sum_c a_c (sum over the stepped modes of g R Z + rest) from the bytes, with a_c the
    sources' sound at a place, against the sum over every mode of the board with the solver's own
    numbers. The difference is the rounding to 16 bits: 1.8e-4 of the sound at most, over all
    frequencies of both grids, measured on 25 December 2026."""
    board, found, around, arrays = piano
    low = arrays["mode.pattern"].shape[1]
    w0 = 2.0 * math.pi * board.freq_hz
    row = {tuple(ij): n for n, ij in enumerate(board.face.half_waves.tolist())}
    solutions = {s.freq_hz: s for s in around.solutions}
    first, count = arrays[f"air{number}.modes"].astype(int)
    for here in mics_piano.grid_answer(arrays, number)[::7]:
        solved = solutions[here["freq"]]
        w = 2.0 * math.pi * here["freq"]
        # The board's functions as the solver counts them; the one that it lacks stands still.
        moves = [
            board.face.amount[row[tuple(ij)]] if tuple(ij) in row else np.zeros(len(w0))
            for ij in solved.half_waves.tolist()
        ]
        response = -w * w / (w0**2 - w * w + 2j * board.decay_per_s * w)
        upwards = -np.array(moves) @ (response[:, None] * found.motion[:low].T)
        stepped = mics_piano.response(arrays, here["freq"])[first : first + count]
        rings = arrays["mode.pattern"][first : first + count] * stepped[:, None]
        for place in PLACES:
            k = dipole(place, solved.source, solved.wave_per_m - 1j * solved.loss_per_m)
            right = k @ solved.strength @ solved.channel @ upwards
            k = dipole(place, here["source"], here["wave"][0] - 1j * here["wave"][1])
            ours = (here["strength"] @ k) @ (here["mode"].T @ rings + here["rest"].T)
            assert np.linalg.norm(ours - right) < 5e-4 * np.linalg.norm(right)


def test_the_shares_add_up_to_one(piano):
    """Fine grid, wide grid and the three bands with their fades, from 6.25 Hz to where the last
    band begins to fade out. And the file lists every frequency at which a grid has a share."""
    _, _, _, arrays = piano
    freq = np.arange(6.25, 12880.0, 6.25)
    whole = sum(grid.share(freq) for grid in air.GRIDS)
    for band in bands.BANDS:
        in_low, in_high, out_low, out_high = band.edge_hz
        rises, falls = bands.fade_in(freq, in_low, in_high), bands.fade_in(freq, out_low, out_high)
        whole = whole + rises * (1.0 - falls)
    np.testing.assert_allclose(whole, 1.0, atol=1e-12)
    for number, (last, count) in enumerate(((593.75, 95), (2087.5, 127))):
        step = arrays[f"air{number}.step_hz"][0]
        listed, share = (arrays[f"air{number}.{n}"] for n in ("frequency", "share"))
        assert len(listed) == count and listed[-1] * step == last and (np.diff(listed) == 1).all()
        np.testing.assert_allclose(share, air.GRIDS[number].share(listed * step))
        assert (share > 0.0).all()


def test_half_way_between_two_of_them():
    """Half a cosine over the logarithm: in the geometric middle each has a half."""
    middle = np.sqrt(np.array([500.0 * 600.0, 1706.0 * 2100.0]))
    fine, wide = (grid.share(middle) for grid in air.GRIDS)
    np.testing.assert_allclose(fine, [0.5, 0.0], atol=1e-12)
    np.testing.assert_allclose(wide, [0.5, 0.5], atol=1e-12)


def test_which_modes_are_stepped(piano):
    """The fine grid steps all below 750 Hz, the wide one those from 350 to 3,000 Hz."""
    board, _, _, arrays = piano
    for number, (low, high) in enumerate(((0.0, 750.0), (350.0, 3000.0))):
        first, count = arrays[f"air{number}.modes"].astype(int)
        inside = np.flatnonzero((board.freq_hz >= low) & (board.freq_hz < high))
        assert (first, count) == (inside[0], len(inside))


def test_a_set_of_sources_stands_in_the_file_once(piano):
    """The made-up sound has two sets, one up to 1,000 Hz and one above; 222 frequencies share
    them."""
    _, _, _, arrays = piano
    assert "source1" in arrays and "source2" not in arrays
    np.testing.assert_array_equal(arrays["air0.set"], 0)
    freq = arrays["air1.frequency"] * 12.5
    np.testing.assert_array_equal(arrays["air1.set"], (freq > 1000.0).astype(int))


def test_what_is_refused(piano):
    """A sound around another board, and one that lacks a frequency of the grid."""
    board, found, around, _ = piano
    longer = dataclasses.replace(around, sides_m=(1.0, 0.6))
    with pytest.raises(MicsError, match="around a board of"):
        air.work_out(board, found, longer, air.GRIDS[0], air.SourceSets())
    torn = dataclasses.replace(around, solutions=around.solutions[:20] + around.solutions[21:])
    with pytest.raises(MicsError, match=r"not worked out at 131\.25 Hz"):
        air.work_out(board, found, torn, air.GRIDS[0], air.SourceSets())
