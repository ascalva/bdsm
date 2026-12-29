# -- Tests / Bands: the board's answer to a sound field, where sound goes straight ----------------
# OBJECT:    bdsmtools.mics.bands: the choice of functions, the answers of the patterns, and their
#            bytes.
# INVARIANT: a response worked out from the file's bytes by the overview's formula is that of all
#            modes and all functions of the board, but for what the choice leaves out, for a pull in
#            any of three directions; its sign and size are those of a board that moves in a wall.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (the made-up piano, and band_answer(), which reads the bytes).
"""The upper three bands of a made-up piano."""

from __future__ import annotations

import dataclasses
import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.air.fold import Face
from bdsmtools.mics import bands, patterns
from bdsmtools.mics.outline import area_m2, inside
from bdsmtools.mics.shapes import MicsError, Shapes

# Places that are not among the trial places: over the strings, beside, far off, and under.
PLACES = np.array([[0.30, 0.35, 0.28], [0.45, 1.10, 0.35], [-0.9, 2.6, 0.9], [0.5, 0.2, -0.4]])


@pytest.fixture(scope="module")
def piano():
    """The board, its patterns, and the three bands as the file has them."""
    board = mics_piano.board()
    points = patterns.Points.of_live_table(mics_piano.live_table())
    found = patterns.find(points, board.strings, board.freq_hz)
    arrays = {}
    for number, band in enumerate(bands.BANDS):
        arrays |= bands.work_out(board, found, band).arrays(number)
    return board, found, arrays


def field(place: np.ndarray, freq_hz: float, half_waves: np.ndarray) -> np.ndarray:
    """F_n by hand: the integral over the board of e^(-i k L) / (2 pi L) times the sines, cut into
    400 by 280 cells; negative for a place under the board, because it counts the upper face's
    pressure less the lower one's."""
    x = (np.arange(400) + 0.5) * mics_piano.SIDES[0] / 400
    y = (np.arange(280) + 0.5) * mics_piano.SIDES[1] / 280
    way = np.sqrt((x[:, None] - place[0]) ** 2 + (y - place[1]) ** 2 + place[2] ** 2)
    p = np.exp(-2j * math.pi * freq_hz / mics_piano.SOUND_M_S * way) / (2.0 * math.pi * way)
    i, j = half_waves.T
    along = np.sin(np.outer(i, x) * math.pi / mics_piano.SIDES[0])
    across = np.sin(np.outer(j, y) * math.pi / mics_piano.SIDES[1])
    cell = mics_piano.SIDES[0] * mics_piano.SIDES[1] / p.size
    return np.sign(place[2]) * ((along @ p) * across).sum(axis=1) * cell


@pytest.fixture(scope="module")
def along():
    """The same board's patterns along the strings, and what the bands have for them."""
    board = mics_piano.board(along=True)
    points = patterns.Points.of_live_table(mics_piano.live_table()).along()
    found = patterns.find(points, board.along, board.freq_hz, patterns.ALONG_MISS_DB)
    arrays = {}
    for number, band in enumerate(bands.BANDS):
        arrays |= bands.work_out(board, found, band).of_patterns(f"band{number}.along_")
    return found, arrays


@pytest.mark.parametrize("third", ["", "along_"])
def test_a_response_from_the_file_is_that_of_all_modes(piano, along, third):
    """T_q = sum_n answer_qn F_n from the bytes, against the sum over every mode and every function
    of the board, at four places that nobody chose the functions for, for every ninth frequency.
    What makes the difference is what the choice left out and the rounding to 8 bits: 1.2, 2.3 and
    2.9 % of the sound in the three bands, measured on 25 December 2026 (and 1.1, 2.0 and 2.6 % at
    the trial places themselves). The same for the patterns along the strings, by what the file has
    of theirs beside the band's own numbers: 0.9, 2.5 and 3.0 % (29 December 2026)."""
    board, found, arrays = piano
    if third:
        found, arrays = along[0], arrays | along[1]
    w0 = 2.0 * math.pi * board.freq_hz
    every_function = board.face.half_waves
    for number, most in enumerate((0.02, 0.035, 0.04)):
        count = int(arrays[f"band{number}.{third}patterns"][0])
        off, whole = [], []
        for freq, functions, answer, _ in mics_piano.band_answer(arrays, number, third)[::9]:
            w = 2.0 * math.pi * freq
            response = -w * w / (w0**2 - w * w + 2j * board.decay_per_s * w)
            for place in PLACES:
                acts = board.face.amount.T @ field(place, freq, every_function)
                right = -1.204 * (found.motion[:count] * response) @ acts
                off.append(np.linalg.norm(answer @ field(place, freq, functions) - right))
                whole.append(np.linalg.norm(right))
        assert np.linalg.norm(off) < most * np.linalg.norm(whole)


def test_the_sign_and_the_size_by_hand():
    """A board of one mode, far above its pitch: it answers 1 N with 1 / kg, downwards, because the
    shapes and the forces count away from the strings. Its mode is one half-wave each way of 0.5 per
    square root of a kilogram, so its face accelerates by 0.5 x sin x sin [m/s^2]. Four meters over
    it, for a wave that is 70 m long, all of it is one source of the strength 0.5 a b (2 / pi)^2 in
    a wall: the pressure is -rho / (2 pi 4 m) times that, and under the board as much with the other
    sign. The board's edges are a little farther away than its middle: 0.15 % measured on 25
    December 2026."""
    a, b = mics_piano.SIDES
    face = Face(np.array([[1, 1]]), (a, b), np.array([[0.5]], dtype=np.float32))
    one = Shapes(np.array([0.01]), np.array([1e-4]), np.array([[1.0], [0.0]]), face, 1.204)
    freq = np.array([4.9])
    cells = bands.Cells.cut((60, 40), (a, b), np.array([1, 1]))
    answer = bands.board_answer(one, np.array([[1.0]]), freq, np.array([0]))
    size = 1.204 * 0.5 * a * b * (2.0 / math.pi) ** 2 / (2.0 * math.pi * 4.0)
    turn = np.exp(-2j * math.pi * 4.9 / 343.0 * 4.0)
    for height, sign in ((4.0, -1.0), (-4.0, 1.0)):
        place = np.array([0.5 * a, 0.5 * b, height])
        sound = cells.on_functions(bands.direct_sound(place, freq, cells), face.half_waves)
        np.testing.assert_allclose((answer @ sound[0])[0, 0], sign * size * turn, rtol=0.004)


@pytest.mark.parametrize(("number", "most"), [(0, 0.006), (1, 0.064), (2, 0.1)])
def test_the_direct_sound_on_the_functions(number, most):
    """F_n from a band's cells at its highest frequency, against 400 by 280 cells: the largest error
    of any function, relative to the largest function, at the trial places. It is for the choice of
    functions only, so a few percent do not matter: 0.3, 3.2 and 5.0 % measured on 25 December
    2026."""
    band, board = bands.BANDS[number], mics_piano.board()
    half_waves = board.face.half_waves
    cells = bands.Cells.cut(band.cells, mics_piano.SIDES, half_waves.max(axis=0))
    top = band.freq_hz[-1:]
    for place in bands.trial_places(mics_piano.SIDES):
        ours = cells.on_functions(bands.direct_sound(place, top, cells), half_waves)[0]
        right = field(place, float(top[0]), half_waves)
        assert np.abs(ours - right).max() < most * np.abs(right).max()


def test_only_the_board_sounds():
    """A board with an outline. A cell counts by how much of it is board: together they are as large
    as the board, one well inside counts whole, one well outside not at all. And the function with
    one half-wave each way under a pressure of 1 Pa everywhere, against the sum over 1,800 by 1,200
    points of the rectangle, those inside the outline."""
    a, b = mics_piano.SIDES
    cells = bands.Cells.cut((96, 64), (a, b), np.array([1, 1]), mics_piano.OUTLINE)
    size = cells.board.mean() * a * b
    assert size == pytest.approx(area_m2(mics_piano.OUTLINE), rel=1e-3)
    assert cells.board[10, 10] == 1.0 and cells.board[90, 60] == 0.0
    x, y = (np.arange(1800) + 0.5) * a / 1800, (np.arange(1200) + 0.5) * b / 1200
    there = inside(mics_piano.OUTLINE, x[:, None], y[None])
    wave = np.outer(np.sin(math.pi * x / a), np.sin(math.pi * y / b))
    right = (wave * there).mean() * a * b
    ours = cells.on_functions(np.ones((1, 96, 64)), np.array([[1, 1]]))[0, 0]
    assert ours == pytest.approx(right, rel=2e-3)


def test_what_stays_out_and_what_was_needed(piano):
    """The rule of the choice, for the third group of each band: what a function brings is the power
    of its column times (|F_n| / the sound at the place)^2, averaged over the trial places by the
    fourth power of the share, and over the group. All that stay out bring less than the bound, and
    with the last one that is in left out as well it would be more. The order is by what they
    bring."""
    board, found, arrays = piano
    places = bands.trial_places(mics_piano.SIDES)
    row = {tuple(ij): n for n, ij in enumerate(board.face.half_waves.tolist())}
    for number, band in enumerate(bands.BANDS):
        motion = found.motion[: int(arrays[f"band{number}.patterns"][0])]
        could = bands.candidates(board, band)
        half_waves = board.face.half_waves[could]
        cells = bands.Cells.cut(band.cells, mics_piano.SIDES, half_waves.max(axis=0))
        freq = band.freq_hz[32:48]
        answer = bands.board_answer(board, motion, freq, could)
        share = []
        for place in places:
            f = cells.on_functions(bands.direct_sound(place, freq, cells), half_waves)
            sound = np.array([np.linalg.norm(answer[k] @ f[k]) for k in range(16)])
            share.append(np.abs(f) ** 2 / sound[:, None] ** 2)
        power = (np.abs(answer) ** 2).sum(axis=1)
        brings = (power * np.sqrt(np.mean(np.square(share), axis=0))).mean(axis=0)
        some = mics_piano.band_answer(arrays, number)[32][1]
        kept = np.searchsorted(could, [row[tuple(ij)] for ij in some.tolist()])
        out = np.setdiff1d(np.arange(len(could)), kept)
        most = 10.0 ** (-band.leave_out_db / 10.0)
        assert brings[out].sum() <= most * (1.0 + 1e-5)
        assert brings[out].sum() + brings[kept[-1]] > most * (1.0 - 1e-5)
        assert (np.diff(brings[kept]) <= 1e-5 * brings[kept][:-1]).all()


def test_the_numbers_that_describe_a_band(piano):
    """Its frequencies begin with an even number at or under its lower edge and go to the upper one;
    16 of them share a choice; no function stands in it twice; and power is the squared size of a
    column of the answer (to the rounding of 8 bits, 0.7 % measured on 25 December 2026)."""
    _, _, arrays = piano
    for number, band in enumerate(bands.BANDS):
        rows = mics_piano.band_answer(arrays, number)
        freq = np.array([r[0] for r in rows])
        first = arrays[f"band{number}.first"][0]
        assert first % 2 == 0 and first / band.window_s <= band.edge_hz[0]
        np.testing.assert_allclose(freq, (first + np.arange(len(rows))) / band.window_s)
        assert freq[-1] <= band.edge_hz[3] < freq[-1] + 1.0 / band.window_s
        assert len(arrays[f"band{number}.functions"]) == -(-len(rows) // 16)
        for start in range(0, len(rows), 16):
            for other in rows[start : start + 16]:
                np.testing.assert_array_equal(other[1], rows[start][1])
            assert len(np.unique(rows[start][1], axis=0)) == len(rows[start][1])
        for _, _, answer, power in rows[::20]:
            np.testing.assert_allclose((np.abs(answer) ** 2).sum(axis=0), power, rtol=0.02)


def test_the_trial_places():
    """Twenty: over the board, under it, and round about, none nearer than 40 cm to it. For a larger
    board those round about move out with its edges."""
    for sides in (mics_piano.SIDES, (2.10, 1.45), (2.40, 1.50)):
        places = bands.trial_places(sides)
        assert places.shape == (20, 3) and (places[:, 2] < 0.0).sum() == 2
        nearest = np.clip(places, 0.0, [*sides, 0.0])
        way = np.linalg.norm(places - nearest, axis=1)
        assert way.min() > 0.35 and 3.0 < way.max() < 3.8


def test_a_body_that_ends_too_low(piano):
    """The top band asks for modes at its upper edge, and says so when there are none."""
    board, _, _ = piano
    low = board.freq_hz < 12000.0
    face = dataclasses.replace(board.face, amount=board.face.amount[:, low])
    short = dataclasses.replace(
        board, freq_hz=board.freq_hz[low], decay_per_s=board.decay_per_s[low], face=face
    )
    with pytest.raises(MicsError, match="no modes around 14000 Hz"):
        bands.candidates(short, bands.BANDS[2])
