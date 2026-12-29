# -- Tests / Air: a board and the sources around it, where sound bends -----------------------------
# OBJECT:    bdsmtools.mics.air: the grids of frequencies, two for a board that fills its rectangle
#            and three for one with an outline; what each mode gives to the sources, what all other
#            modes give, and the shares of grids and bands.
# INVARIANT: a response worked out from the file's bytes by the overview's formula is that of all
#            the board's modes with the solver's own numbers, to the rounding of 16 bits, for a pull
#            in any of three directions; and at every frequency the shares add up to 1.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (the made-up piano and the sound around it; grid_answer()).
"""The grids below the bands, with a made-up sound around a made-up piano."""

from __future__ import annotations

import dataclasses
import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.mics import air, bands, patterns
from bdsmtools.mics.shapes import MicsError

PLACES = np.array([[0.30, 0.35, 0.90], [0.45, 1.90, 0.55], [0.5, 0.2, -0.5]])


def joined(outline: bool):
    """A board, its patterns, the sound around it, and the grids' arrays with those of the board's
    file that belong to them; and the patterns along the strings, which are in the arrays too."""
    board, around = mics_piano.board(outline, along=True), mics_piano.sound_around(outline=outline)
    points = patterns.Points.of_live_table(mics_piano.live_table())
    found = patterns.find(points, board.strings, board.freq_hz)
    third = patterns.find(points.along(), board.along, board.freq_hz, patterns.ALONG_MISS_DB)
    sets = air.SourceSets()
    stepped = board.freq_hz < (2400.0 if outline else 3000.0)
    low, its_low = (p.upto(4700.0 if outline else 3000.0, 8) for p in (found, third))
    arrays = {
        "mode.decay_per_s": board.decay_per_s[stepped],
        "mode.angular_per_s": board.damped_per_s[stepped],
        "mode.pattern": found.motion[:low, stepped].T,
        "mode.along": third.motion[:its_low, stepped].T,
    }
    for number, grid in enumerate(air.grids_of(board)):
        arrays |= air.work_out(board, found, around, grid, sets, third).arrays(number)
    arrays |= {f"source{k}": s for k, s in enumerate(sets.sets)}
    return board, found, around, arrays, third


@pytest.fixture(scope="module")
def piano():
    """The board that fills its rectangle."""
    return joined(outline=False)


@pytest.fixture(scope="module")
def bent():
    """The board with an outline."""
    return joined(outline=True)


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


@pytest.mark.parametrize("third", ["", "along_"])
@pytest.mark.parametrize(
    ("which", "number"), [("piano", 0), ("piano", 1), ("bent", 0), ("bent", 1), ("bent", 2)]
)
def test_a_response_from_the_file_is_that_of_all_modes(which, number, third, request):
    """T_q = sum_c a_c (sum over the stepped modes of g R Z + rest) from the bytes, with a_c the
    sources' sound at a place, against the sum over every mode of the board with the solver's own
    numbers. The difference is the rounding to 16 bits: 1.8e-4 of the sound at most, over all
    frequencies of both grids, measured on 25 December 2026, and no more in those of the board with
    an outline. The same for the patterns along the strings: 2.1e-4 at most (29 December 2026)."""
    board, found, around, arrays, along = request.getfixturevalue(which)
    found, moved = (along, arrays["mode.along"]) if third else (found, arrays["mode.pattern"])
    low = moved.shape[1]
    w0 = 2.0 * math.pi * board.freq_hz
    row = {tuple(ij): n for n, ij in enumerate(board.face.half_waves.tolist())}
    solutions = {s.freq_hz: s for s in around.solutions}
    first, count = arrays[f"air{number}.modes"].astype(int)
    for here in mics_piano.grid_answer(arrays, number, third)[::7]:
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
        rings = moved[first : first + count] * stepped[:, None]
        for place in PLACES:
            k = dipole(place, solved.source, solved.wave_per_m - 1j * solved.loss_per_m)
            right = k @ solved.strength @ solved.channel @ upwards
            k = dipole(place, here["source"], here["wave"][0] - 1j * here["wave"][1])
            ours = (here["strength"] @ k) @ (here["mode"].T @ rings + here["rest"].T)
            assert np.linalg.norm(ours - right) < 5e-4 * np.linalg.norm(right)


@pytest.mark.parametrize(
    ("which", "ends"),
    [
        ("piano", ((593.75, 95), (2087.5, 127))),
        ("bent", ((593.75, 95), (1687.5, 95), (4687.5, 255))),
    ],
)
def test_the_shares_add_up_to_one(which, ends, request):
    """All grids and bands of a board with their fades, from 6.25 Hz to where the last band begins
    to fade out. And the file lists every frequency at which a grid has a share: here the last one
    and how many there are."""
    board, _, _, arrays, _ = request.getfixturevalue(which)
    grids = air.grids_of(board)
    freq = np.arange(6.25, 12880.0, 6.25)
    whole = sum(grid.share(freq) for grid in grids)
    for band in bands.bands_of(board).values():
        in_low, in_high, out_low, out_high = band.edge_hz
        rises, falls = bands.fade_in(freq, in_low, in_high), bands.fade_in(freq, out_low, out_high)
        whole = whole + rises * (1.0 - falls)
    np.testing.assert_allclose(whole, 1.0, atol=1e-12)
    for number, (last, count) in enumerate(ends):
        step = arrays[f"air{number}.step_hz"][0]
        listed, share = (arrays[f"air{number}.{n}"] for n in ("frequency", "share"))
        assert len(listed) == count and listed[-1] * step == last and (np.diff(listed) == 1).all()
        np.testing.assert_allclose(share, grids[number].share(listed * step))
        assert (share > 0.0).all()


def test_half_way_between_two_of_them():
    """Half a cosine over the logarithm: in the geometric middle each has a half."""
    middle = np.sqrt(np.array([500.0 * 600.0, 1706.0 * 2100.0]))
    fine, wide = (grid.share(middle) for grid in air.GRIDS)
    np.testing.assert_allclose(fine, [0.5, 0.0], atol=1e-12)
    np.testing.assert_allclose(wide, [0.5, 0.5], atol=1e-12)


def test_which_modes_are_stepped(piano):
    """The fine grid steps all below 750 Hz, the wide one those from 350 to 3,000 Hz."""
    board, _, _, arrays, _ = piano
    for number, (low, high) in enumerate(((0.0, 750.0), (350.0, 3000.0))):
        first, count = arrays[f"air{number}.modes"].astype(int)
        inside = np.flatnonzero((board.freq_hz >= low) & (board.freq_hz < high))
        assert (first, count) == (inside[0], len(inside))


def test_a_set_of_sources_stands_in_the_file_once(piano):
    """The made-up sound has two sets, one up to 1,000 Hz and one above; 222 frequencies share
    them."""
    _, _, _, arrays, _ = piano
    assert "source1" in arrays and "source2" not in arrays
    np.testing.assert_array_equal(arrays["air0.set"], 0)
    freq = arrays["air1.frequency"] * 12.5
    np.testing.assert_array_equal(arrays["air1.set"], (freq > 1000.0).astype(int))


def test_a_folded_grid_has_as_few_channels_as_the_board_has_patterns(bent):
    """The made-up sound has 13 to 29 channels in the high grid and comes from 7 sources, so that
    seven are enough. Nothing is stepped there, and the file has no matrix for it. The patterns
    along the strings have as few of their own there, and the grids' own channels below."""
    _, _, _, arrays, _ = bent
    assert arrays["air2.modes"].tolist() == [0.0, 0.0]
    assert "air2.mode" not in arrays and "air1.mode" in arrays
    for channels in (arrays["air2.channels"], arrays["air2.along_channels"]):
        assert (channels <= 7).all() and (channels >= 5).all()
    assert {name for name in arrays if "along" in name and "channels" in name} == {
        "air2.along_channels"
    }
    wide = [3 + int(12.5 * number) // 160 for number in arrays["air1.frequency"]]
    assert arrays["air1.channels"].tolist() == wide


def test_what_folding_leaves_out():
    """Strengths of 60 sources for 40 channels, and 24 patterns of which each is 3 dB weaker than
    the one before: folded, 20 channels or one less are left, and their product misses a thousandth
    of the whole, 60 dB."""
    rng = np.random.default_rng(3)

    def orthonormal(rows: int, columns: int) -> np.ndarray:
        numbers = rng.normal(size=(2, rows, columns))
        return np.linalg.qr(numbers[0] + 1j * numbers[1])[0]

    strength = orthonormal(60, 40)
    rest = orthonormal(24, 24) * 10.0 ** (-0.15 * np.arange(24)) @ orthonormal(40, 24).T
    few, given = air._folded(strength, rest)
    assert few.shape[1] == given.shape[1] and few.shape[1] in (19, 20)
    whole = strength @ rest.T
    missing = np.linalg.norm(few @ given.T - whole) / np.linalg.norm(whole)
    assert 5e-4 < missing <= 1e-3


def test_what_is_refused(piano, bent):
    """A sound around another board or another outline, and one that lacks a frequency; and patterns
    along the strings for a board that does not say how it moves there."""
    board, found, around, _, along = piano
    flat = dataclasses.replace(board, along=None)
    with pytest.raises(MicsError, match="along the strings"):
        air.work_out(flat, found, around, air.GRIDS[0], air.SourceSets(), along)
    longer = dataclasses.replace(around, sides_m=(1.0, 0.6))
    with pytest.raises(MicsError, match="around a board of"):
        air.work_out(board, found, longer, air.GRIDS[0], air.SourceSets())
    aside = dataclasses.replace(bent[2], outline_m=mics_piano.OUTLINE + np.array([1e-4, 0.0]))
    for ours, theirs in ((board, bent[2]), (bent[0], around), (bent[0], aside)):
        with pytest.raises(MicsError, match="another outline"):
            air.work_out(ours, found, theirs, air.GRIDS[0], air.SourceSets())
    torn = dataclasses.replace(around, solutions=around.solutions[:20] + around.solutions[21:])
    with pytest.raises(MicsError, match=r"not worked out at 131\.25 Hz"):
        air.work_out(board, found, torn, air.GRIDS[0], air.SourceSets())
