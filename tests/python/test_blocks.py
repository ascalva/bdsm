# -- Tests / Blocks: the full soundboard in blocks of 32 samples -----------------------------------
# OBJECT:    tests of the package bdsmtools.blocks: the board as the engine steps it, with and
#            without its highest modes, a mode's courses, the points, the numbers that are played,
#            the direction along the strings, the loop, the strings and their felts, what grows
#            under these, the file, the limits, the proof of energy and the commands.
# INVARIANT: every check goes against something worked out in another way: the core, one mode or a
#            whole board stepped sample by sample, double precision against 60 digits, a tone that
#            is played against the formula for it.
# ENFORCED:  pytest (CI, required).
# SEE:       bdsmtools/blocks/__init__.py (the way of a table through the package);
#            made_up_board.py (the boards that the tests are made on); small_block_board.py (the
#            board that the core's tests read).
"""The full soundboard in blocks.

A small made-up board does for most of it: eleven keys, 29 strings, a mode every 150 Hz. How close
the table of a real board comes is check.py's work, and that it cannot give energy proof.py's, for
every table that is made; the tests here are about the tools.
"""

from __future__ import annotations

import copy
import dataclasses
import json
import math
from types import SimpleNamespace

import numpy as np
import pytest
import scipy.linalg
import small_block_board as cores
from made_up_board import made_up_board

from bdsmtools.analysis import live_board_check as limits
from bdsmtools.analysis.live_board_check import full_board
from bdsmtools.blocks import check, closing, felts, growth, make, many_digits, points, proof, table
from bdsmtools.blocks.courses import (
    BUMP,
    EDGE_SWING,
    HELD,
    MEAN,
    RESISTOR,
    STEADY,
    SWING,
    BlockSystem,
    Courses,
    K,
    courses,
    missing_resistance,
)
from bdsmtools.blocks.design import (
    BlockBoard,
    Spec,
    even_bands,
    groups_of_rows,
    make_draft,
)
from bdsmtools.blocks.play import Player, ears_of
from bdsmtools.blocks.stepped import (
    SteppedBoard,
    Steps,
    below,
    stepped_board,
    steps,
    still_along,
)
from bdsmtools.blocks.strings import (
    ALONG_ENDS_M_N,
    ALONG_STEEL,
    ALONG_WINDING,
    EACH_TO_NOTE,
    String,
    Walk,
    along_itself,
    piano_of,
    string_of,
    strings_of,
)
from bdsmtools.fem import mode_table
from bdsmtools.fem.live_board import AXES, LOWEST_NOTE
from bdsmtools.fem.mode_table import ModeTable

FS = 48000.0
T = 1.0 / FS
NOTES = (22, 30, 36, 42, 48, 57, 66, 75, 84, 93, 102)
SPEC = Spec(points=(4, 4, 12, 12), bands_hz=even_bands(1800.0, 21600.0))
# Other choices: no modes above 16.2 kHz, bands and narrow bands of other widths, less that may be
# lost, and the points of the treble bridge a little closer to each other where it begins. Its
# strings stand between 0.07 and 0.834 m.
OTHER = Spec(
    points=(4, 4, (0.07, 0.09, 0.14, 0.21, 0.29, 0.37, 0.46, 0.55, 0.65, 0.74, 0.8, 0.84), 12),
    bands_hz=(0.0, 1500.0, 4000.0, 7000.0, 10000.0, 13000.0, 16200.0),
    narrow_hz=400.0,
    misfit=((0.0, 0.0004), (3000.0, 0.005), (10000.0, 0.03)),
)
# And with points for the motion along the strings, behind the usual ones.
THREE = dataclasses.replace(SPEC, along=(4, 12))


def small_board(every_hz: float = 150.0, along: bool = False) -> ModeTable:
    """Eleven keys on a board with modes up to 21.7 kHz; along: with rows along the strings."""
    return made_up_board(21700.0, every_hz, NOTES, along)


@pytest.fixture(scope="module")
def whole() -> ModeTable:
    """The small board's own table."""
    return small_board()


@pytest.fixture(scope="module")
def made(whole: ModeTable) -> make.Made:
    """And what is made of it."""
    return make.make(whole, FS, SPEC)


@pytest.fixture(scope="module")
def other(whole: ModeTable) -> make.Made:
    """What is made of it by the other choices."""
    return make.make(whole, FS, OTHER)


@pytest.fixture(scope="module")
def whole_along() -> ModeTable:
    """The small board with rows along the strings, each of which gives way a little more by itself,
    so that no direction of the spring is refused, as on a board that was computed."""
    whole = small_board(along=True)
    give = whole["port.compliance"]
    whole.arrays["port.compliance"] = give + 0.01 * np.diag(give).max() * np.eye(len(give))
    return whole


@pytest.fixture(scope="module")
def three(whole_along: ModeTable) -> make.Made:
    """What is made of it with points for all three directions."""
    return make.make(whole_along, FS, THREE)


def strings_along(whole: ModeTable) -> list[String]:
    """The default piano's strings along themselves, one for each string of the table."""
    note, unison = whole["string.note"], whole["string.unison"]
    return strings_of(piano_of(None, FS), note, unison, FS, AXES + 1)[AXES * len(note) :]


# ==================================================================================================
# The stepped board
# ==================================================================================================


def test_the_core_carries_the_same_modes() -> None:
    """bdsmcore.FullBoard says how many modes it steps, how many directions its spring has and how
    many it refused: the same as here, for the whole made-up piano."""
    import bdsmcore

    whole = made_up_board()
    rate = 36000.0  # the table ends at 17 kHz
    said = bdsmcore.FullBoard(mode_table.to_bytes(whole.arrays), rate).report
    ours = stepped_board(whole, rate)
    assert said["carried"] == len(ours.freq_hz)
    assert said["spring"] == ours.directions
    assert said["refused"] == ours.refused
    assert said["static_error"] == pytest.approx(ours.static_error, abs=1e-9)


def test_a_mode_keeps_its_frequency_its_decay_and_its_level(whole: ModeTable) -> None:
    """The step's poles are those of the mode; at its resonance a mode alone answers as the table's
    does, whatever the trapezoidal rule would make of it."""
    s = stepped_board(whole, FS)
    c = courses(s.modes, FS)
    sigma = whole["mode.decay_per_s"][: len(s.freq_hz)]
    pole = np.linalg.eigvals(c.step)
    pole = pole[np.arange(len(pole)), pole.imag.argmax(axis=1)]
    np.testing.assert_allclose(np.abs(pole), np.exp(-sigma * T), rtol=1e-12)
    np.testing.assert_allclose(np.angle(pole), 2.0 * math.pi * s.freq_hz * T, rtol=1e-9)
    board, full = check.as_stepped(s), limits.full_board(whole)
    for n in (0, 40, 80):  # 40 Hz, 6 kHz, 12 kHz: all below the strings' last partial
        omega = np.array([2.0 * math.pi * s.freq_hz[n]])
        level = abs(board.answer(omega)[0, n] / full.answer(omega)[0, n])
        assert level == pytest.approx(1.0, abs=1e-3)


def test_at_rest_the_stepped_board_gives_what_the_table_says(whole: ModeTable) -> None:
    """Modes and spring together. Where the stepped modes alone give more than the table says, no
    spring can take it back: nowhere more than the board reports."""
    s = stepped_board(whole, FS)
    held = s.weight / s.modes.turn_per_s
    give = whole["port.compliance"]
    more = held @ held.T + s.spring - give
    assert np.linalg.eigvalsh(more)[0] > -1e-12 * give.max()
    assert (np.diag(more) / np.diag(give)).max() == pytest.approx(s.static_error, abs=1e-10)
    assert s.static_error < 0.02


def test_a_table_that_ends_too_low_is_refused() -> None:
    """At 48 kHz every mode up to 21.6 kHz is needed."""
    with pytest.raises(ValueError, match="needs them up to 21600"):
        stepped_board(made_up_board(notes=NOTES), FS)


def test_a_board_without_its_highest_modes_moves_and_sounds_the_same(whole: ModeTable) -> None:
    """The modes above 16.2 kHz as part of the spring. At rest the board gives what it gave before.
    What is wrong with the rows' motion and with the sound at the microphones is 90 dB down at 1 kHz
    and 45 dB down at 10. Without what the microphones hear of the spring it would be 32 dB at 1
    kHz."""
    s = stepped_board(whole, FS)
    less = below(s, 16200.0)
    assert below(s, 21600.0) is s
    assert less.freq_hz[-1] < 16200.0 < s.freq_hz[len(less.freq_hz)]

    def at_rest(b: SteppedBoard) -> np.ndarray:
        held = b.weight / b.modes.turn_per_s
        return held @ held.T + b.spring

    np.testing.assert_allclose(at_rest(less), at_rest(s), atol=1e-13 * at_rest(s).max())
    rows, size = np.arange(len(s.weight)), np.linalg.norm
    there, ours = check.as_stepped(s), check.as_stepped(less)
    of_none = {"row_acceleration": s.row_acceleration, "row_velocity": s.row_velocity}
    deaf = check.as_stepped(dataclasses.replace(less, **of_none))
    for hz, most in ((100.0, 1e-5), (1000.0, 5e-5), (10000.0, 1e-2)):
        omega = 2.0 * math.pi * hz
        y, heard = there.mobility(rows, omega), there.sound(rows, omega)
        assert size(ours.mobility(rows, omega) - y) < most * size(y)
        assert size(ours.sound(rows, omega) - heard) < most * size(heard)
        assert size(deaf.sound(rows, omega) - heard) > 0.02 * size(heard)


# ==================================================================================================
# One mode over a block
# ==================================================================================================


def some_modes() -> Steps:
    """Three modes of unlike masses: low, in the middle, and one that is exact at rest."""
    f = np.array([55.0, 3210.0, 20100.0])
    exact = np.array([False, False, True])
    return steps(f, np.array([4.0, 60.0, 500.0]), np.array([1.0, 0.3, 2.0]), FS, exact)


def step_by_step(s: Steps, n: int, force: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Speeds and places at the edges of the samples: mode n from rest under this force."""
    q, v, h = 0.0, 0.0, 0.5 * T
    speed, place = [0.0], [0.0]
    for f in force:
        after = v - s.c_q[n] * (q + h * v) - s.delta[n] * v + s.y0[n] * f
        q, v = q + h * (v + after), after
        speed.append(v)
        place.append(q)
    return np.array(speed), np.array(place)


def in_blocks(
    c: Courses, n: int, into: np.ndarray, out: np.ndarray, force: np.ndarray
) -> tuple[np.ndarray, np.ndarray]:
    """What `step_by_step` returns, for a mode of 1 kg, block by block and without anchors: the
    speeds at the 33 edges of every block, (blocks, K + 1), and the places at the blocks' starts."""
    xi, phi, sigma = np.zeros(2), 0.0, 0.0
    speeds, places = [], []
    for g in force.reshape(-1, K):
        g = g - phi - sigma * SWING
        said = out[n] @ xi
        near = [sum(c.speeds[j - 1 - i, n] * g[i] for i in range(j)) for j in range(K + 1)]
        speeds.append(said[: K + 1] + near + c.swing[n] * sigma * EDGE_SWING)
        places.append(said[K + 1] * K * T + c.rest[n] * phi)
        xi = c.block_step[n] @ xi + into[n] @ g
        phi, sigma = phi + g @ STEADY / K, sigma + g @ SWING / K
    return np.array(speeds), np.array(places)


def rough(c: Courses, by: float) -> tuple[np.ndarray, np.ndarray]:
    """The courses with an error, as patterns would leave one."""
    rng = np.random.default_rng(2)
    return tuple(x * (1.0 + by * rng.normal(size=x.shape)) for x in (c.into, c.out))


def test_blocks_of_a_mode_are_its_steps() -> None:
    """Six blocks with the exact courses, references and all, against 192 steps."""
    s = some_modes()
    c = courses(s, FS)
    force = np.random.default_rng(1).normal(size=6 * K)
    for n in range(3):
        speed, place = step_by_step(s, n, force)
        speeds, places = in_blocks(c, n, c.into, c.out, force)
        own = 1.0 / s.mass_kg[n]
        for b in range(6):
            np.testing.assert_allclose(speeds[b] * own, speed[b * K : (b + 1) * K + 1], atol=1e-12)
        np.testing.assert_allclose(places * own, place[: 6 * K : K], atol=1e-14)


def test_steady_and_swinging_forces_meet_no_error() -> None:
    """With courses that are wrong by a tenth, a mode under both forces still ends where it
    belongs: displaced by the one, swinging with the other."""
    s = some_modes()
    c = courses(s, FS)
    into, out = rough(c, 0.1)
    force = np.tile(2.0 * STEADY + 3.0 * SWING, 120)  # 80 ms: 347 dB down for the last mode
    speeds, places = in_blocks(c, 2, into, out, force)
    assert places[-1] * s.turn_per_s[2] ** 2 == pytest.approx(2.0, rel=1e-10)
    np.testing.assert_allclose(speeds[-1], -1.5 * T * EDGE_SWING, atol=1e-10 * T)


def test_the_bump_and_the_resistance() -> None:
    """The bump moves a row by one and leaves it still. A resistance's mean speeds are the
    forces."""
    assert (MEAN @ BUMP).sum() == pytest.approx(1.0, abs=1e-14)
    assert max(abs(BUMP[0]), abs(BUMP[K])) < 1e-16
    np.testing.assert_allclose(MEAN @ RESISTOR, np.eye(K), atol=1e-12)
    np.testing.assert_allclose(HELD @ HELD, HELD, atol=1e-14)


def test_the_missing_resistance_is_enough_and_not_too_much() -> None:
    """With exact courses nothing is missing. With rough ones the 60 digits say that a little more
    than what is found is enough, and that a little less is not."""
    s = some_modes()
    c = courses(s, FS)
    assert missing_resistance(c, c.into, c.out).max() < 1e-9
    into, out = rough(c, 1e-4)
    r = missing_resistance(c, into, out)
    n = 1
    assert r[n] > 1e-8
    five = np.array([s.c_q[n], s.delta[n], s.y0[n], s.mass_kg[n], s.stiffness_n_m[n]])
    held: list[bool] = []
    for share in (1.05, 0.9):
        pivots = many_digits.balance(
            five, np.eye(K), np.eye(K + 2), into[n], out[n].T, share * r[n], FS
        )
        held.append(min(pivots) > 0)
    assert held == [True, False]


def test_60_digits_and_double_have_the_same_system() -> None:
    """The proof looks at the system that BlockSystem writes down."""
    s = some_modes()
    c = courses(s, FS)
    into, out = rough(c, 1e-3)
    r = 1e-6
    double = BlockSystem(c, into, out, np.full(3, r * T))
    for n in range(3):
        five = np.array([s.c_q[n], s.delta[n], s.y0[n], s.mass_kg[n], s.stiffness_n_m[n]])
        with many_digits.many_digits():
            found = many_digits.system(five, np.eye(K), np.eye(K + 2), into[n], out[n].T, r, FS)
        for many, few in zip(found[:4], (double.A, double.B, double.C, double.D), strict=True):
            many = np.array(many, dtype=float)
            np.testing.assert_allclose(many, few[n], atol=1e-10 * np.abs(few[n]).max())


# ==================================================================================================
# The points
# ==================================================================================================


def test_a_row_reads_four_points_of_its_own(whole: ModeTable) -> None:
    """Neighbors, on its own bridge and in its own direction, and to begin with a spline's weights,
    which add up to 1."""
    bridge, counts = whole["string.bridge"], (4, 4, 12, 12)
    allowed, weight, _ = points.first_points(whole["string.arc_m"], bridge, counts)
    begins = np.array([0, 4, 8, 20])
    for r, which in enumerate(allowed):
        at = np.flatnonzero(which)
        assert len(at) == points.READS
        assert (np.diff(at) == 1).all()
        group = 2 * int(bridge[r % len(bridge)]) + r // len(bridge)
        assert begins[group] <= at[0] and at[-1] < begins[group] + counts[group]
    np.testing.assert_allclose(weight.sum(axis=1), 1.0, rtol=1e-12)
    assert (weight[~allowed] == 0.0).all()


def test_the_points_stand_where_they_are_put(whole: ModeTable) -> None:
    """An even spread reaches from the first string to the last, and a row's own place is what its
    four weights make of the places of its points. The same places given one by one are the same
    points. Where more of them are put, a row reads points that are nearer."""
    arc, bridge = whole["string.arc_m"], whole["string.bridge"]
    allowed, weight, even = points.first_points(arc, bridge, (4, 4, 12, 12))
    treble = arc[bridge == 1]
    places = even.arc_m[8:20]
    assert (even.bridge[8:20] == 1).all() and (even.direction[8:20] == 0).all()
    assert places[0] == treble.min() and places[-1] == pytest.approx(treble.max(), rel=1e-12)
    np.testing.assert_allclose(weight @ even.arc_m, np.tile(arc, 2), atol=1e-12)
    again, same, _ = points.first_points(arc, bridge, (4, 4, tuple(places), 12))
    np.testing.assert_array_equal(again, allowed)
    np.testing.assert_allclose(same, weight, atol=1e-12)
    denser = np.append(np.linspace(treble.min(), 0.2, 6), np.linspace(0.3, treble.max(), 6))
    which, _, put = points.first_points(arc, bridge, (4, 4, tuple(denser), 12))
    np.testing.assert_array_equal(put.arc_m[8:20], denser)
    first = int(np.flatnonzero(bridge == 1)[0])  # the row of the bridge's first string

    def reach(which: np.ndarray, there: points.Places) -> float:
        return float(np.ptp(there.arc_m[which[first]]))

    assert reach(which, put) < 0.6 * reach(allowed, even)


# ==================================================================================================
# What is played
# ==================================================================================================


def engine(s: SteppedBoard, force: np.ndarray) -> np.ndarray:
    """The rows' speeds at the edges of the samples, (rows, samples + 1), sample by sample as the
    engine steps the full board."""
    m, x, h = s.modes, s.spring_step, 0.5 / s.rate_hz
    gain = m.y0 * m.mass_kg
    q, v = np.zeros((2, len(gain)))
    Q, V = np.zeros((2, len(force)))
    out = np.zeros((len(force), force.shape[1] + 1))
    for i, f in enumerate(force.T):
        after = v - m.c_q * (q + h * v) - m.delta * v + gain * (s.weight.T @ f)
        q, v = q + h * (v + after), after
        after = V - x.c_q * (Q + h * V) - x.delta * V + x.y0 * f
        Q, V = Q + h * (V + after), after
        out[:, i + 1] = s.weight @ v + s.spring_weights @ V
    return out


def play(board: BlockBoard, force: np.ndarray) -> tuple[np.ndarray, Player]:
    """The same as the blocks play it, and the player at the end."""
    p = Player(board)
    d = [p.block(f) for f in np.split(force, force.shape[1] // K, axis=1)]
    return np.cumsum(np.column_stack([np.zeros(len(force)), *d]), axis=1), p


def test_bare_bridge_counts_for_no_more_than_it_is_said_to() -> None:
    """Ten strings, 200 mm of bare wood and ten more: when that counts for as much as the 20 mm from
    string to string, each string reads the points as on a bridge without the gap, the points before
    it stand as they do there, and those behind it 180 mm farther on. Where nothing is longer than
    what it may count for, it is the even spread; and places that are given stay where they are."""
    one, dense = np.zeros(20, dtype=np.uint8), 0.02 * np.arange(20)
    apart = dense + 0.18 * (np.arange(20) >= 10)
    counts = (9, 12)
    allowed, weight, even = points.first_points(dense, one, counts)
    which, same, places = points.first_points(apart, one, counts, gap_m=0.02)
    np.testing.assert_array_equal(which, allowed)
    np.testing.assert_allclose(same, weight, atol=1e-12)
    behind = even.arc_m >= dense[10]
    between = (even.arc_m > dense[9]) & ~behind
    np.testing.assert_allclose(
        places.arc_m[~between], (even.arc_m + 0.18 * behind)[~between], atol=1e-12
    )
    assert between.any() and (places.arc_m[between] > 0.18).all()
    assert (places.arc_m[between] < 0.38).all()
    for x, y in zip(
        points.first_points(apart, one, counts, gap_m=0.2),
        points.first_points(apart, one, counts),
        strict=True,
    ):
        if isinstance(x, points.Places):
            x, y = x.arc_m, y.arc_m
        np.testing.assert_allclose(x, y, atol=1e-12)
    given = (tuple(np.linspace(0.0, apart[-1], 9)), 12)
    stay = points.first_points(apart, one, given, gap_m=0.02)[2]
    np.testing.assert_array_equal(stay.arc_m[:9], given[0])


def test_points_may_stand_closer_at_the_low_end() -> None:
    """With `widen` the distances between the points of a bridge grow by the same factor from one to
    the next, until the last is so many times the first; and each string reads the points as if
    these places had been given. Where bare bridge counts for less, all this holds on the bridge
    that is left."""
    one, dense = np.zeros(20, dtype=np.uint8), 0.02 * np.arange(20)
    allowed, weight, places = points.first_points(dense, one, (9, 12), widen=2.5)
    for stand in (places.arc_m[:9], places.arc_m[9:]):
        apart = np.diff(stand)
        assert stand[0] == 0.0 and stand[-1] == pytest.approx(dense[-1], rel=1e-12)
        assert apart[-1] == pytest.approx(2.5 * apart[0], rel=1e-9)
        np.testing.assert_allclose(apart[1:] / apart[:-1], 2.5 ** (1.0 / (len(apart) - 1)))
    given = tuple(tuple(x.tolist()) for x in np.split(places.arc_m, [9]))
    given = points.first_points(dense, one, given)
    np.testing.assert_array_equal(allowed, given[0])
    np.testing.assert_allclose(weight, given[1], atol=1e-12)
    wide = dense + 0.18 * (np.arange(20) >= 10)
    which, same, there = points.first_points(wide, one, (9, 12), gap_m=0.02, widen=2.5)
    np.testing.assert_array_equal(which, allowed)
    np.testing.assert_allclose(same, weight, atol=1e-12)
    before = places.arc_m < dense[9]
    np.testing.assert_allclose(there.arc_m[before], places.arc_m[before], atol=1e-12)
    behind = places.arc_m > dense[10]
    np.testing.assert_allclose(there.arc_m[behind], places.arc_m[behind] + 0.18, atol=1e-12)


def test_points_that_no_string_tells_apart_are_refused() -> None:
    """Four keys of three strings each, 88 mm from key to key as at the low end of the concert
    grand's long bridge, and eight more that stand close, under waves of every length down to 60 mm.
    18 points on their bridge can be told apart. With 20 the wide keys would have three and more
    each, which their three strings cannot; but 22 are well when bare bridge counts for less, for
    then the close keys get what the wide ones had too much."""
    wide = 0.088 * np.arange(4)[:, None] + 0.013 * np.arange(3)
    close = wide[-1, 0] + 0.05 + 0.02 * np.arange(8)[:, None] + 0.006 * np.arange(3)
    at = np.concatenate([wide.ravel(), close.ravel()])
    one, both = np.zeros(36, dtype=np.uint8), np.tile(at, 2)
    turns, rng = 2.0 * np.pi / np.geomspace(1.5, 0.06, 60), np.random.default_rng(3)
    waves = np.cos(both[:, None] * turns + rng.uniform(0.0, 2.0 * np.pi, 60))

    def fitted(count: int, gap_m: float | None) -> tuple[np.ndarray, points.Places]:
        allowed, weight, places = points.first_points(at, one, (count, 12), gap_m)
        return points.fit_points(waves @ waves.T, allowed, weight)[0], places

    points.told_apart(*fitted(18, None))
    with pytest.raises(ValueError, match=r"the points at 0.* m of the bass bridge apart"):
        points.told_apart(*fitted(20, None))
    points.told_apart(*fitted(22, 0.02))


def test_the_blocks_play_the_engines_board(made: make.Made) -> None:
    """Tones that swell and fall on six rows: 40 dB below the loudest row, or better. A steady push:
    the rows come to stand where the engine's do."""
    rows, blocks = len(made.board.row_weight), 40
    t = np.arange(blocks * K) * T
    force = np.zeros((rows, len(t)))
    for r, hz in ((0, 55.0), (5, 220.0), (9, 1000.0), (16, 3300.0), (20, 220.0), (30, 5000.0)):
        force[r] = np.sin(2.0 * math.pi * hz * t) * np.exp(-t * 40.0) * (1.0 - np.exp(-t * 2000.0))
    true, got = engine(made.stepped, force), play(made.board, force)[0]
    assert np.abs(got - true).max() < 1e-2 * np.abs(true).max()
    push = np.zeros((rows, len(t)))
    push[3] = 1.0
    true, (got, player) = engine(made.stepped, push), play(made.board, push)
    place = T * (true[:, :-1] + 0.5 * np.diff(true, axis=1)).sum(axis=1)
    assert np.abs(player.place - place).max() < 2e-3 * np.abs(place).max()


def test_other_choices_play_the_same_board(whole: ModeTable, other: make.Made) -> None:
    """Points at places that are given, six bands of unequal widths with narrow bands of 400 Hz, and
    no modes above them: the same tones as above, against the whole board, and the same distance.
    What the energy asks for is there. The microphones hear all of it: 1% is wrong, and without the
    numbers for the rows, which stand for the modes above the bands, it would be 3%."""
    b = other.board
    assert [(q.low_hz, q.high_hz) for q in b.bands] == [
        *zip(OTHER.bands_hz, OTHER.bands_hz[1:], strict=False)
    ]
    assert [q.high_hz - q.low_hz for q in b.bands[0].narrow] == [400.0, 400.0, 400.0, 300.0]
    assert b.top_hz == 16200.0 and b.modes == len(other.stepped.freq_hz)
    np.testing.assert_array_equal(b.places.arc_m[8:20], OTHER.points[2])
    t = np.arange(40 * K) * T
    force = np.zeros((len(b.row_weight), len(t)))
    for r, hz in ((0, 55.0), (5, 220.0), (9, 1000.0), (16, 3300.0), (20, 220.0), (30, 5000.0)):
        force[r] = np.sin(2.0 * math.pi * hz * t) * np.exp(-t * 40.0) * (1.0 - np.exp(-t * 2000.0))
    full = stepped_board(whole, FS)
    true, got = engine(full, force), play(b, force)[0]
    assert np.abs(got - true).max() < 1e-2 * np.abs(true).max()
    assert make.proved(other, every=10).faults == []
    heard, played = check.as_stepped(full), check.Blocks(other.table, full.level)
    rows = np.arange(len(b.row_weight))
    for omega in 2.0 * math.pi * np.array([100.0, 300.0, 1000.0]):
        there = heard.sound(rows, omega)
        off = np.linalg.norm(played.sound(rows, omega) - there)
        assert off < 0.015 * np.linalg.norm(there)


def test_a_band_loses_no_more_than_it_may(made: make.Made, other: make.Made) -> None:
    """What the patterns leave of the modes' weights at the points: over the share that may be lost
    at each mode's frequency, no more than the weights themselves, in the sum of squares over a
    band; and with a pattern less it would be more."""
    np.testing.assert_array_equal(
        OTHER.may_lose(np.array([0.0, 2999.0, 3000.0, 16000.0])), [0.0004, 0.0004, 0.005, 0.03]
    )
    for x, spec in ((made, SPEC), (other, OTHER)):
        S, stepped = x.board.row_weight, x.stepped
        for band in x.board.bands:
            n = slice(band.first, band.last)
            W, may_lose = stepped.weight[:, n], spec.may_lose(stepped.freq_hz[n])
            at_best = S @ np.linalg.lstsq(S, W, rcond=None)[0]
            r = band.point_weight.shape[1]
            for kept, enough in ((r, True), (r - 1, False)):
                has = S @ band.point_weight[:, :kept] @ band.mode_weight[:, :kept].T
                lost = (((at_best - has) / may_lose) ** 2).sum()
                assert (lost < (1.0 + 1e-3) * (W**2).sum()) == enough or not kept


def test_choices_that_cannot_be(whole: ModeTable) -> None:
    """Bands that do not begin at 0 or do not rise, bare bridge that counts for nothing, narrow
    bands of no width, no mode in any band, places that do not rise or leave strings out or lie
    where no string is, shares that may be lost of everything or not said from 0 on; in a file a
    name that is none; and even bands of no width or up to nowhere."""
    for bands in ((), (0.0,), (100.0, 1800.0), (0.0, 1800.0, 1800.0)):
        with pytest.raises(ValueError, match="have to rise from 0 Hz"):
            make.make(whole, FS, dataclasses.replace(SPEC, bands_hz=bands))
    with pytest.raises(ValueError, match="bare bridge that counts for 0 m"):
        make.make(whole, FS, dataclasses.replace(SPEC, gap_m=0.0))
    with pytest.raises(ValueError, match="narrow bands of 0 Hz"):
        make.make(whole, FS, dataclasses.replace(SPEC, narrow_hz=0.0))
    with pytest.raises(ValueError, match="no mode below 20 Hz"):
        make.make(whole, FS, dataclasses.replace(SPEC, bands_hz=(0.0, 20.0)))
    for shares, why in ((((0.0, 1.0),), "between 0 and 1"), (((300.0, 0.1),), "from 0 Hz on")):
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, dataclasses.replace(SPEC, misfit=shares))
    for along, why in (
        ({"along": (16,)}, "those along the strings for 2, not for 4 and 1"),
        ({"along": (4, 12), "along_hz": 0.0}, "from 0 Hz"),
        ({"along": (4, 12), "along_widen": 0.0}, "grow 0 times"),
        ({"along": (4, 12), "along_widen": math.inf}, "grow inf times"),
        ({"along": (4, 12)}, "nothing of the board's motion along"),  # this whole table does not
        ({"along": (4, 13)}, "49 points: the engine takes a multiple of 8"),
    ):
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, dataclasses.replace(SPEC, **along))
    even = np.linspace(0.07, 0.84, 12)
    crowded = np.append(np.linspace(0.0, 0.05, 8), even[-4:])
    for places, why in (
        (even[::-1], "have to rise"),
        (0.9 * even, "points from 0.063 to 0.756 m"),
        (crowded, r"no string reads the points at \[0\. "),
    ):
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, dataclasses.replace(SPEC, points=(4, 4, tuple(places), 12)))
    with pytest.raises(ValueError, match="no such setting: band_hz"):
        Spec.from_recipe({"band_hz": 1800.0})
    for width, top in ((0.0, 16200.0), (-1800.0, 16200.0), (1800.0, 0.0), (1800.0, math.inf)):
        with pytest.raises(ValueError, match="bands of"):
            even_bands(width, top)


def test_no_energy_comes_out(made: make.Made) -> None:
    """From rest, whatever the forces: noise, steady, swinging, and forces against the rows' own
    motion. The work done on the board is never negative."""
    rng = np.random.default_rng(4)
    rows = len(made.board.row_weight)
    p, work, greatest = Player(made.board), 0.0, 0.0
    for b in range(120):
        kinds = (rng.normal(size=K), 5.0 * STEADY, 5.0 * SWING, STEADY)
        force = np.outer(rng.normal(size=rows), kinds[b // 30])
        if b // 30 == 3:  # brakes, as strings do that take back what they gave
            force = np.outer(-50.0 * p.speed, STEADY)
        before = p.speed
        speed = np.cumsum(np.column_stack([before, p.block(force)]), axis=1)
        work += T * float((force * (speed @ MEAN.T)).sum())
        greatest = max(greatest, work)
        assert work > 0.0
    assert work < 0.95 * greatest  # some of it did come back


def test_the_points_answers_are_mirror_images(made: make.Made) -> None:
    """To the bit, for the core plays one half of each for both; and the spring's parts have no
    negative eigenvalue."""
    b = made.board
    for m in (*b.lags, b.rest, b.swing, b.point_resistance):
        np.testing.assert_array_equal(m, m.T)
    for m in (b.spring_points, b.spring_own):
        np.testing.assert_array_equal(m, m.T)
        assert np.linalg.eigvalsh(m)[0] > -1e-12 * np.linalg.norm(m, 2)


def test_springs_of_rows_or_of_keys(whole: ModeTable, made: make.Made) -> None:
    """The kind "row" has one number for each row, "key" a matrix within each key and direction."""
    s = stepped_board(whole, FS)
    strings = (whole["string.note"], whole["string.bridge"], whole["string.arc_m"])
    by_row = make_draft(s, *strings, dataclasses.replace(SPEC, springs="row")).spring_own
    np.testing.assert_array_equal(by_row, np.diag(np.diag(by_row)))
    by_key = made.board.spring_own
    inside = np.zeros(by_key.shape, dtype=bool)
    for g in groups_of_rows(whole["string.note"], AXES):
        inside[np.ix_(g, g)] = True
    assert (by_key[~inside] == 0.0).all() and np.count_nonzero(by_key) > len(by_key)
    with pytest.raises(ValueError, match="springs"):
        make_draft(s, *strings, dataclasses.replace(SPEC, springs="none"))


# ==================================================================================================
# The direction along the strings
# ==================================================================================================


def test_high_modes_stand_still_along_the_strings(whole_along: ModeTable) -> None:
    """From 9 kHz on. Far below that nobody notices, neither a row nor a microphone: what these
    modes give there is in the spring and is heard by the rows. Up and down and across nothing
    changes."""
    s = stepped_board(whole_along, FS, AXES + 1)
    cut = still_along(s, 9000.0)
    strings = len(whole_along["string.note"])
    first, rows = AXES * strings, np.arange(len(s.weight))
    high = s.freq_hz >= 9000.0
    assert high.any() and (cut.weight[first:, high] == 0.0).all()
    np.testing.assert_array_equal(cut.weight[first:, ~high], s.weight[first:, ~high])
    np.testing.assert_array_equal(cut.weight[:first], s.weight[:first])
    np.testing.assert_array_equal(cut.spring[:first, :first], s.spring[:first, :first])
    a, b = check.as_stepped(s), check.as_stepped(cut)
    along = rows[first:]
    for hz, off in ((50.0, 1e-4), (500.0, 5e-3)):
        omega = 2.0 * math.pi * hz
        for x, y in (
            (a.mobility(along, omega), b.mobility(along, omega)),
            (a.sound(along, omega), b.sound(along, omega)),
        ):
            assert np.abs(y - x).max() < off * np.abs(x).max()


def test_the_third_direction_changes_nothing_in_the_others(
    whole_along: ModeTable, three: make.Made
) -> None:
    """What a table has for up and down and across is what it has without rows along the strings;
    the numbers for these lie behind. A row along reads the points along only, and none of them is
    read by another. And as long as nothing pulls along the strings, the rows move as they do
    without."""
    two, b = make.make(whole_along, FS, SPEC), three.board
    rows, count = two.board.row_weight.shape
    assert b.row_weight.shape == (rows // 2 * 3, count + 16) and three.stepped.refused == 0
    assert not b.row_weight[:rows, count:].any() and not b.row_weight[rows:, :count].any()
    np.testing.assert_array_equal(b.places.direction[count:], 2)
    assert b.places.bridge[count:].tolist() == [0] * 4 + [1] * 12
    np.testing.assert_array_equal(b.block_step, two.board.block_step)
    np.testing.assert_array_equal(b.resistance, two.board.resistance)
    for name in ("row_weight", "lags", "rest", "swing", "spring_points", "spring_own"):
        ours, theirs = getattr(b, name), getattr(two.board, name)
        ours = ours[..., : theirs.shape[-2], : theirs.shape[-1]]
        np.testing.assert_allclose(ours, theirs, atol=1e-9 * np.abs(theirs).max(), err_msg=name)
    force = np.random.default_rng(3).normal(size=(len(b.row_weight), 8 * K))
    force[rows:] = 0.0
    theirs = play(two.board, force[:rows])[0]
    np.testing.assert_allclose(play(b, force)[0][:rows], theirs, atol=1e-8 * np.abs(theirs).max())


def test_a_band_loses_no_more_than_it_may_along_the_strings(three: make.Made) -> None:
    """By the same rule as in the other directions. Where all modes stand still along the strings,
    the points there stand still too."""
    b, s = three.board, three.stepped
    rows, along = AXES * len(b.row_weight) // 3, b.places.direction == 2
    S = b.row_weight[rows:]
    for band in b.bands:
        n = slice(band.first, band.last)
        W, may_lose = s.weight[rows:, n], THREE.may_lose(s.freq_hz[n])
        at_best = S @ np.linalg.lstsq(S, W, rcond=None)[0]
        has = S @ band.point_weight @ band.mode_weight.T
        assert (((at_best - has) / may_lose) ** 2).sum() <= (1.0 + 1e-3) * (W**2).sum()
        if band.low_hz >= 9000.0:
            assert np.abs(band.point_weight[along] @ band.mode_weight.T).max() < 1e-12


def test_the_blocks_play_the_engines_board_along_the_strings_too(three: make.Made) -> None:
    """Pushed there and across, by tones below 9 kHz: 30 dB below the loudest row, or better, for
    there are few points; and its rounding is paid for, although the strings hold on to this
    direction by some four hundred times as much as to the others."""
    b = three.board
    rows, strings = len(b.row_weight), len(b.row_weight) // 3
    t = np.arange(40 * K) * T
    force = np.zeros((rows, len(t)))
    for r, hz in (
        (0, 220.0),
        (strings + 9, 1000.0),
        (2 * strings, 330.0),
        (2 * strings + 11, 2300.0),
    ):
        force[r] = np.sin(2.0 * math.pi * hz * t) * np.exp(-t * 40.0) * (1.0 - np.exp(-t * 2000.0))
    true, got = engine(three.stepped, force), play(b, force)[0]
    assert np.abs(got - true).max() < 3e-2 * np.abs(true).max()
    found = make.proved(three, every=10)
    assert found.faults == [] and found.reserve > 1.0


def test_no_energy_comes_out_along_the_strings(three: make.Made) -> None:
    """From rest, pushed in all directions by noise, steadily and swinging: the work done on the
    board is never negative."""
    rng, b = np.random.default_rng(14), three.board
    p, work = Player(b), 0.0
    for i in range(90):
        kinds = (rng.normal(size=K), 5.0 * STEADY, 5.0 * SWING)
        force = np.outer(rng.normal(size=len(b.row_weight)), kinds[i // 30])
        before = p.speed
        speed = np.cumsum(np.column_stack([before, p.block(force)]), axis=1)
        work += T * float((force * (speed @ MEAN.T)).sum())
        assert work > 0.0


# ==================================================================================================
# The loop with the strings
# ==================================================================================================


def test_the_closed_loop_solves_its_equation(made: make.Made) -> None:
    """G + h * s * G = h, lag by lag; and s is S' z S where a row has no spring of its own."""
    note, z = made.table["string.note"], made.answers
    bare = dataclasses.replace(made.board, spring_own=np.zeros_like(made.board.spring_own))
    s = closing.through_own_springs(bare, note, z)
    S = made.board.row_weight
    for m in (0, 7, 31):
        np.testing.assert_allclose(s[m], (S.T * z[:, m]) @ S, atol=1e-12 * np.abs(s[m]).max())
    s = closing.through_own_springs(made.board, note, z)
    h = made.board.lags
    G, _ = closing.closed_loop(h, s)
    for m in range(K):
        u = [sum(h[i] @ s[k - i] for i in range(k + 1)) for k in range(m + 1)]
        made_up = G[m] + sum(u[m - i] @ G[i] for i in range(m + 1))
        np.testing.assert_allclose(made_up, h[m], atol=1e-11 * np.abs(h[0]).max())


def test_a_string_answers_with_its_impedance(made: make.Made) -> None:
    """Over a block, before a wave comes back from the hammer's end, a string holds against a steady
    speed with about its wave impedance: that of note 28, from its mass and tension."""
    import bdsmcore

    string = bdsmcore.piano_string(bdsmcore.default_piano_spec(FS), 28, 0, 0)
    mass = string["boundary_mass_kg"] * 3.0  # the end of a string that is held feels a third of it
    impedance = math.sqrt(mass * string["boundary_stiffness_n_m"])
    after = made.answers[0][4:].mean()
    assert after == pytest.approx(impedance, rel=0.3)


def test_the_rounding_norm_is_the_largest_singular_value() -> None:
    """error_norm against the matrix written out, for six points."""
    rng = np.random.default_rng(6)
    n = 6
    fall = np.exp(-0.2 * np.arange(K))[:, None, None]
    h = rng.normal(size=(K, n, n)) * fall * 0.1
    h = h + h.transpose(0, 2, 1)
    h[0] += 3.0 * np.eye(n)
    u = rng.normal(size=(K, n, n)) * fall * 0.05
    error = rng.normal(size=(2 * K, n, n)) * 1e-6
    error = error + error.transpose(0, 2, 1)
    size = np.diag(1.0 / np.sqrt(0.5 * np.diag(h[0])))

    def over_lags(x: np.ndarray, circular: bool = False) -> np.ndarray:
        """Sums over lags as one matrix over 32 samples; the error's go round in 64."""
        out = np.zeros((K * n, K * n))
        for m in range(K):
            for i in range(K):
                if circular or m >= i:
                    out[m * n : (m + 1) * n, i * n : (i + 1) * n] = x[m - i]
        return out

    one, each = np.eye(K * n), np.kron(np.eye(K), size)
    loop, turned = over_lags(u), over_lags(u.transpose(0, 2, 1))
    sums = np.kron(np.tril(np.ones((K, K))), np.eye(n))
    whole = each @ sums @ (one + loop) @ over_lags(error, True) @ (one + turned) @ each
    largest = np.linalg.norm(whole, 2)
    assert closing.error_norm(np.diag(size), error, u) == pytest.approx(largest, rel=0.02)


def test_the_proof_counts_more_than_is_wrong_with_the_table() -> None:
    """The closed loop of six points in double precision, its strings' answers rounded to doubles,
    against the same with 60 digits and the answers before they were rounded: what the proof takes
    for its errors is more than that, and not beyond all measure."""
    rng = np.random.default_rng(8)
    n = 6
    fall = np.exp(-0.2 * np.arange(K))[:, None, None]
    h, s = rng.normal(size=(2, K, n, n)) * fall * 0.1
    h, s = h + h.transpose(0, 2, 1), s + s.transpose(0, 2, 1)
    h[0] += 3.0 * np.eye(n)
    s[0] += 2.0 * np.eye(n)
    G = closing.closed_loop(h, s)[0]
    half = rng.uniform(-(2.0**-53), 2.0**-53, s.shape)  # of a last digit, which s has lost
    wrong, exact, loop = np.zeros((2 * K, n, n)), [], []
    with many_digits.many_digits():
        times, plus = many_digits.times, many_digits.plus
        H, Z, last = ([many_digits.exact(x) for x in a] for a in (h, s, s * half))
        Z = [plus(x, y) for x, y in zip(Z, last, strict=True)]
        for m in range(K):
            loop.append(times(H[0], Z[m]))  # h * s, and then G from (1 + h * s) * G = h
            for i in range(1, m + 1):
                loop[m] = plus(loop[m], times(H[i], Z[m - i]))
            right = H[m]
            for i in range(m):
                right = plus(right, times(loop[m - i], exact[i]), -1)
            exact.append(many_digits.solved(plus(many_digits.identity(n), loop[0]), right))
            off = plus(many_digits.exact(G[m]), exact[m], -1)
            wrong[m] = [[float(x) for x in row] for row in off]
    assert 0.0 < np.abs(wrong).max() < 1e-13
    errors, u = closing.table_errors(SimpleNamespace(lags=h), s)
    assert len(errors) == closing.ORDERS
    size = 1.0 / np.sqrt(0.5 * np.diag(h[0]))
    true = closing.error_norm(size, wrong, u)
    for error in errors:
        assert true < closing.error_norm(size, error, u) < 50.0 * true


# ==================================================================================================
# The strings and their felts
# ==================================================================================================


def test_the_strings_take_their_pianos_small_steps(whole: ModeTable) -> None:
    """How often a string is stepped within a sample is said by its key, not by its pitch: a scale
    of other strings may ask for more. A key without small steps goes once."""
    piano = piano_of(None, FS)
    note = whole["string.note"]
    there = [s.small_steps for s in strings_of(piano, note, whole["string.unison"], FS)]
    asked = [max(1, piano.keys[n - LOWEST_NOTE].key.substeps) for n in note.tolist()]
    assert there == asked * 2 and max(there) > 1


@pytest.mark.parametrize("note", [22, 44, 60])
def test_a_string_along_itself_is_a_rod(note: int) -> None:
    """Moved at one end by x and held at the other, a uniform rod pulls back by E A k cot(k L) x,
    with k = w sqrt(mu / (E A)); at a partial by what its losses leave, as an E A that turns by the
    loss factor says. So does each string up to B2, wound or plain; above, all strings of a key do
    so as one, on the row of the middle one, and on the others' hangs nothing."""
    piano = piano_of(None, FS)
    key = piano.keys[note - LOWEST_NOTE].key
    ones = [1] * key.unison if note <= EACH_TO_NOTE else [0, key.unison, 0]
    for unison, (s, as_one) in enumerate(zip(key.strings[: key.unison], ones, strict=True)):
        hold = s.youngs_pa * math.pi / 4.0 * s.core_diameter_m**2
        first_hz = math.sqrt(hold / s.mu) / (2.0 * s.length_m)
        hz = first_hz * np.array([0.3, 0.7, 1.4, 4.6])
        omega = 2.0 * math.pi * hz[hz < 3500.0]  # far below the partials that are left out
        turn = omega * s.length_m * math.sqrt(s.mu / hold)
        rod = hold / s.length_m * turn / np.tan(turn) / (1j * omega)
        loss = ALONG_STEEL + 2.0 * ALONG_ENDS_M_N * hold / s.length_m
        loss += ALONG_WINDING * (s.winding_mass_kg_m > 0.0)
        peak = 2.0 * math.sqrt(s.mu * hold) / (math.pi * loss)
        string = along_itself(piano, note, unison, FS)
        z = string.impedance(omega)
        np.testing.assert_allclose(z.imag, as_one * rod.imag, rtol=0.03)
        assert (z.real >= 0.0).all()
        at_first = string.impedance(np.array([2.0 * math.pi * first_hz]))[0]
        assert at_first.real == pytest.approx(as_one * peak, rel=0.03)


def test_a_strings_impedance_is_what_it_does_in_a_tone() -> None:
    """The end moves in a tone that grows from nothing, so that nothing is left of the beginning:
    what the string pulls back in the last block is `impedance` times the mean speed. For a string
    up and down and for one along itself."""
    piano = piano_of(None, FS)
    for string in (string_of(piano, 30, 0, 0, FS), along_itself(piano, 30, 0, FS)):
        for hz in (180.0, 2900.0):
            omega = 2.0 * math.pi * hz - 1j * 30.0 / (40 * K * T)
            speed = np.exp(1j * omega * T * (np.arange(40 * K + 1) - 40 * K))
            d, state = np.diff(speed), None
            for block in np.split(np.column_stack([d.real, d.imag]), 40):
                walk = string.walk(block, state)
                state = walk.end
            pull = walk.pull[:, 0] + 1j * walk.pull[:, 1]
            mean = 0.5 * (speed[:-1] + speed[1:])[-K:]
            said = string.impedance(np.array([omega]))[0] * mean
            np.testing.assert_allclose(pull, said, atol=1e-8 * np.abs(said).max())


@pytest.fixture(scope="module", params=[(30, 0), (84, 1)], ids=["30", "84 across"])
def damped(request) -> String:
    """A string with a felt: a long one, and a short one of two small steps a sample."""
    note, axis = request.param
    return string_of(piano_of(None, FS), note, 0, axis, FS)


def driven(
    string: String, moves: np.ndarray, strength: np.ndarray, start: tuple[np.ndarray, ...]
) -> tuple[np.ndarray, np.ndarray, tuple[np.ndarray, ...]]:
    """A string whose end moves so, block by block, (blocks, K, C), under a felt that hears it a
    block late, with a strength for each block. Returns what the bridge gave the string and what the
    felt gave it, (blocks, C) each [J], and the string's state at the end."""
    T_small = string.period_s / string.small_steps
    from_bridge, from_felt = [], []
    for d, c in zip(moves, strength, strict=True):
        mean = start[3] + MEAN[:, 1:] @ np.cumsum(d, axis=0)
        late = string.walk(np.zeros_like(d), start, strength=c)
        now = string.walk(d, start, pulls=late.pulled)
        from_bridge.append(string.period_s * (now.pull * mean).sum(axis=0))
        from_felt.append(T_small * (now.pulled * now.heard).sum(axis=(0, 1)))
        start = now.end
    return np.array(from_bridge), np.array(from_felt), start


def still(string: String, cases: int) -> tuple[np.ndarray, ...]:
    """The state of a string that does not move."""
    return (*np.zeros((2, len(string.end_kg), cases)), *np.zeros((2, cases)))


def alike(kg_s: float) -> felts.Takes:
    """A board that takes this from every row at every frequency."""
    freq = np.arange(felts.CLOSE_HZ, 0.5 * FS, felts.CLOSE_HZ)
    return felts.Takes(freq, np.full(len(freq), kg_s))


def test_the_books_of_a_string_balance(damped: String) -> None:
    """Without losses of its own, a string holds what the bridge and the felt gave it, to the last
    digits, however its end moves and the felt presses. In a sample in which the end's speed
    changes, the felt's points feel nothing of that, in the mean over the small steps."""
    s, small, rng = damped.steps, damped.small_steps, np.random.default_rng(11)
    freq = np.arcsin(0.5 * np.sqrt(s.c_q * T / small)) * small / (math.pi * T)
    own = steps(freq, 0.0 * freq, s.mass_kg, FS * small, np.zeros(len(freq), dtype=bool))
    lossless = dataclasses.replace(damped, steps=own)
    moves, strength = rng.normal(size=(9, K, 3)), damped.full_kg_s * rng.uniform(size=9)
    from_bridge, from_felt, end = driven(lossless, moves, strength, still(damped, 3))
    given = from_bridge.sum(axis=0) + from_felt.sum(axis=0)
    np.testing.assert_allclose(lossless.energy(end), given, rtol=1e-9)
    assert np.abs(from_felt[-1]).min() > 0.0
    H = felts.reach(damped)
    in_samples = H.reshape(-1, K, small, K).mean(axis=2)
    assert H.any()
    assert np.abs(in_samples[:, np.arange(K), np.arange(K)]).max() < 1e-12 * np.abs(H).max()


def test_a_board_takes_at_least_its_least_resistance(whole: ModeTable) -> None:
    """`least_resistance` against the impedance of all rows written out: no motion of all of them
    takes less, and for a push at one row alone the board takes more. Between the frequencies that
    were asked for counts the lower of the two beside; where none is near nothing is said."""
    s = below(stepped_board(whole, FS), 16200.0)
    board, rows = check.as_stepped(s), np.arange(len(s.weight))
    for hz in (45.0, 1234.0, 15000.0, 20000.0):
        give = board.mobility(rows, 2.0 * math.pi * hz)
        impedance = np.linalg.inv(give)
        least = np.linalg.eigvalsh(0.5 * (impedance + impedance.conj().T))[0]
        r = felts.least_resistance(board, hz)
        assert r == pytest.approx(least, rel=1e-6)
        assert 0.0 < r < (1.0 / np.diag(give)).real.min()
    takes = felts.Takes(
        np.array([100.0, 105.0, 110.0, 3000.0, 3020.0, 3040.0]), np.arange(1.0, 7.0)
    )
    assert takes.near(np.array([[-102.5, 108.0], [3000.0, 3030.0]])).tolist() == [[1, 2], [4, 5]]
    with pytest.raises(ValueError, match="not asked at all frequencies"):
        takes.near(np.array([100.0, 200.0]))


def test_no_order_of_strengths_gives_more_than_the_bound(damped: String) -> None:
    """The worst motion of the bridge, from tones that come again after a hundred blocks: of what a
    resistance takes from it, the felt could give back the share that `any_order` says. A felt that
    presses with all its weight in the blocks where this gives, and not at all in the others, gives
    something on a short string, and stays below."""
    r, blocks = 0.7, 100
    tones = felts.Tones.on(alike(r), FS, blocks // 2)
    worst, H = (0.0, np.zeros(0), np.zeros(0)), felts.reach(damped)
    for b in range(1, blocks // 2 + 1):
        turns = b + blocks * np.arange(-K // 2, K // 2)
        turns = turns[np.abs(turns) < felts.TONES_END * blocks * K]
        edges = np.exp(2j * math.pi / (blocks * K) * np.outer(np.arange(K + 1), turns))
        u, mean = H @ np.diff(edges, axis=0), MEAN @ edges
        gives = damped.full_kg_s / (4.0 * damped.small_steps) * u.conj().T @ u
        share, mix = scipy.linalg.eigh(gives, r * mean.conj().T @ mean)
        worst = max(worst, (share[-1], turns, mix[:, -1]), key=lambda x: x[0])
    share, turns, mix = worst
    assert felts.any_order(damped, tones) == pytest.approx(share, rel=1e-9)
    speed = np.exp(2j * math.pi / (blocks * K) * np.outer(np.arange(blocks * K + 1), turns)) @ mix
    moves, start = np.diff(speed.real).reshape(blocks, K, 1), still(damped, 1)
    start, given = (*start[:3], speed.real[:1]), 0.0
    for d in moves:
        off, on = (driven(damped, d[None], np.array([c]), start) for c in (0.0, damped.full_kg_s))
        gives = float(on[1][0, 0])
        given, start = given + max(gives, 0.0), (on if gives > 0.0 else off)[2]
    taken = r * T * ((0.5 * (speed.real[1:] + speed.real[:-1])) ** 2).sum()
    assert (given > 0.0) == (damped.small_steps > 1) and given < share * taken


def test_a_steady_felt_gives_what_it_is_said_to_give() -> None:
    """The tones of ten angles go on until a string, whose partials die away fast, does the same in
    every block. What it then takes from the bridge is a form of 32 numbers for each angle, and the
    least of all is what `steady` says: this felt feeds a bridge that takes little. It gives less
    than one that may do as it likes, and nothing to a bridge that takes much."""
    string, angles, blocks = string_of(piano_of(None, FS), 84, 0, 0, FS), 10, 120
    s, small = string.steps, string.small_steps
    freq = np.arcsin(0.5 * np.sqrt(s.c_q * T / small)) * small / (math.pi * T)
    fast = steps(freq, 0.0 * freq + 400.0, s.mass_kg, FS * small, np.zeros(len(freq), dtype=bool))
    string, r = dataclasses.replace(string, steps=fast), 0.01
    tones = felts.Tones.on(alike(r), FS, angles)
    least = 0.0
    for b in range(1, angles + 1):
        turns = b + 2 * angles * np.arange(-K // 2, K // 2)
        turns = turns[np.abs(turns) < felts.TONES_END * 2 * angles * K]
        omega = 2.0 * math.pi * turns / (2 * angles * K)
        edges = np.exp(1j * np.outer(np.arange(blocks * K + 1), omega))
        d = np.diff(edges, axis=0).reshape(blocks, K, -1)
        place = 0.5j * T / np.tan(0.5 * omega) * -1.0
        n = len(turns)
        start = still(string, 2 * n)
        start = (*start[:2], np.append(place.real, place.imag), np.repeat([1.0, 0.0], n))
        end = start
        for moves in np.concatenate([d.real, d.imag], axis=2):
            end, before = (
                driven(string, moves[None], np.array([0.9 * string.full_kg_s]), end)[2],
                end,
            )
        late = string.walk(np.zeros((K, 2 * n)), before, strength=0.9 * string.full_kg_s)
        pull = string.walk(moves, before, pulls=late.pulled).pull
        pull = pull[:, :n] + 1j * pull[:, n:]
        mean = MEAN @ edges[-K - 1 :]
        takes, there = mean.conj().T @ pull, r * mean.conj().T @ mean
        least = min(least, scipy.linalg.eigh(0.5 * (takes + takes.conj().T), there)[0][0])
    says = felts.steady(string, tones, 0.9)
    assert says == pytest.approx(-least, rel=1e-6) and says > 1.0
    assert says < felts.any_order(string, tones)
    assert felts.steady(string, felts.Tones.on(alike(5.0), FS, angles), 0.9) < 1.0


def one_block(s: SteppedBoard, strings: list[String], part: float) -> np.ndarray:
    """What a block makes of every state of a board with a string on each row, sample by sample:
    (states, states). The states are the places and speeds of the board's modes, of its spring's and
    of the strings' partials. Each felt presses with this part of its strength, and pulls as if the
    bridge kept the speed that it had when the block began."""
    m, x, h, W, spring = s.modes, s.spring_step, 0.5 * T, s.weight, s.spring_weights
    rows, modes = np.arange(len(W)), W.shape[1]
    sizes = [modes, modes, len(W), len(W), *(len(t.end_kg) for t in strings for _ in range(2))]
    every = np.eye(sum(sizes))
    q, v, Q, V, *partials = np.split(every, np.cumsum(sizes)[:-1])
    own = list(zip(partials[::2], partials[1::2], strict=True))
    push, first = (m.y0 * m.mass_kg)[:, None], np.eye(K)[:, :1]
    at_once = (W * push.T) @ W.T + x.y0[0] * spring  # how the rows answer a force in its own sample
    meets = np.array([t.walk(first).pull[0, 0] for t in strings])  # and how the strings a move
    loop = np.linalg.inv(np.eye(len(W)) + at_once * meets)
    place, speed = W @ q + spring @ Q, W @ v + spring @ V
    late = [
        t.walk(np.zeros((K, len(every))), (*own[r], place[r], speed[r]), part * t.full_kg_s).pulled
        for r, t in enumerate(strings)
    ]

    def sample(k: int, r: int, move: np.ndarray) -> Walk:
        """String r from its present state over sample k, in which its end's speed changes so, under
        its felt's late pull."""
        small, pulls = strings[r].small_steps, np.zeros_like(late[r])
        pulls[:, :small] = late[r][:, k * small : (k + 1) * small]
        return strings[r].walk(move[None], (*own[r], place[r], speed[r]), pulls=pulls)

    for k in range(K):
        # If the strings did not pull, the rows would change their speeds by `free`. If the rows
        # kept their speeds, the strings would pull by `rest`. What happens agrees with both.
        free = W @ (-m.c_q[:, None] * (q + h * v) - m.delta[:, None] * v)
        free += spring @ (-x.c_q[0] * (Q + h * V) - x.delta[0] * V)
        rest = np.array([sample(k, r, 0.0 * free[r]).pull[0] for r in rows])
        move = loop @ (free - at_once @ rest)
        force = -(rest + meets[:, None] * move)
        after = v - m.c_q[:, None] * (q + h * v) - m.delta[:, None] * v + push * (W.T @ force)
        q, v = q + h * (v + after), after
        after = V - x.c_q[0] * (Q + h * V) - x.delta[0] * V + x.y0[0] * force
        Q, V = Q + h * (V + after), after
        own = [sample(k, r, move[r]).end[:2] for r in rows]
        place, speed = W @ q + spring @ Q, W @ v + spring @ V
    return np.vstack([q, v, Q, V, *(y for pair in own for y in pair)])


@pytest.mark.parametrize(
    ("losses", "softer", "part", "grow"),
    [(1.0, 1.0, 4.0, 0), (1e-3, 1.0, 1.0, 0), (1e-3, 30.0, 4.0, 2), (0.1, 30.0, 30.0, 10)],
)
def test_the_count_of_what_grows(losses: float, softer: float, part: float, grow: int) -> None:
    """The strings of one key on a board, with felts that hear it a block late. Nothing grows on the
    made-up board, and nothing if it loses a thousandth of what it should, where the slowest motion
    loses four millionths in a block. On boards that are far too soft something does. The count is
    that of the eigenvalues of what a block makes of all states, one of them always outside |z| = 1
    by more than the count passes over."""
    whole = made_up_board(21700.0, 300.0, (84,))
    whole.arrays["mode.decay_per_s"] = whole["mode.decay_per_s"] * losses
    whole.arrays["port.weight"] = whole["port.weight"] * softer
    whole.arrays["port.compliance"] = whole["port.compliance"] * softer**2
    s = stepped_board(whole, FS)
    strings = strings_of(piano_of(None, FS), whole["string.note"], whole["string.unison"], FS)
    size = np.abs(np.linalg.eigvals(one_block(s, strings, part)))
    assert np.count_nonzero(size > 1.0 + growth.FASTER) == np.count_nonzero(size > 1.0) == grow
    count = growth.Loop(check.as_stepped(s), np.arange(len(strings)), strings).growing(part)
    assert count == pytest.approx(grow, abs=0.1 * felts.NEAR_WHOLE)


def test_a_board_that_takes_nothing_is_no_board_for_late_felts(monkeypatch) -> None:
    """One key on a board. With the losses of a soundboard no order of moves can make its felts feed
    it. With a hundredth of them that is not certain any more for a player who presses them harder,
    but nothing grows. With next to none they may feed it even as they are, and the key is named.
    What the board takes is asked of its table. A key without a damper has no part in it."""
    monkeypatch.setattr(felts, "STEADY_AT", np.array([1.0]))
    monkeypatch.setattr(felts, "COUNT_AT", (1.0,))
    monkeypatch.setattr(felts, "WIDE_HZ", 100.0)
    monkeypatch.setattr(felts, "CLOSE_HZ", 25.0)
    asked = []

    def look(losses: float, along: tuple[int, ...] = ()) -> felts.Felts:
        """At such a board, with losses that are smaller by this. along: points for a third
        direction, by which the strings along themselves hold the board."""
        whole = made_up_board(21700.0, 300.0, (84, 102), bool(along))
        whole.arrays["mode.decay_per_s"] = whole["mode.decay_per_s"] * losses
        spec = dataclasses.replace(SPEC, points=(0, 0, 4 + len(along), 4 + len(along)), along=along)
        made = make.make(whole, FS, spec)
        asked.append(made)
        return felts.look(made.table, made.stepped, made.strings)

    safe, softer, bare = look(1.0), look(0.01), look(1e-3)
    assert (safe.note == 84).all() and len(safe.note) == 6
    assert safe.faults == [] and safe.bounded_to == safe.growing == {}
    assert softer.faults == softer.open_keys == [] and list(softer.growing) == [84]
    assert "nothing grows" in str(softer)
    assert softer.bounded_to == {84: pytest.approx(1.0 / softer.any_order.max())}
    assert bare.open_keys == [84] and "note 84" in bare.faults[0] in str(bare)
    of_table = check.Blocks(asked[1].table, asked[1].stepped.level)
    tones = felts.Tones.on(felts.board_takes(of_table, asked[1].stepped.freq_hz, FS), FS)
    assert softer.any_order[0] == felts.any_order(asked[1].strings[0], tones)
    none = [dataclasses.replace(s, felt=s.felt[:0], lever=s.lever[:0]) for s in asked[1].strings]
    nothing = felts.look(asked[1].table, asked[1].stepped, none)
    assert nothing.faults == nothing.open_keys == [] and "no dampers" in str(nothing)
    held = look(1.0, (0, 4))
    assert held.faults == [] and (held.note == 84).all() and held.any_order.max() < 1.0


def test_a_count_that_is_not_near_nothing_is_a_fault() -> None:
    """Motions that grow, and a number that no count can give: both are said, with the key and the
    strength. The strength below which no order of moves can feed the piano is said for each key for
    which a player could choose more."""
    safe = felts.Felts(
        np.array([30, 76, 84]), np.array([0.1, 0.5, 1.7]), np.array([0.0, 0.0, 0.6]), {}
    )
    assert safe.open_keys == [84] and safe.bounded_to == {76: 2.0, 84: pytest.approx(1.0 / 1.7)}
    whole = [0.01, -0.01, 0.0, 0.0, 0.0]
    well = dataclasses.replace(safe, growing={76: whole, 84: whole})
    assert well.faults == [] and "76: 2  84: 0.59" in str(well)
    for wrong in (2.02, -1.96, 0.5, math.nan):
        found = dataclasses.replace(safe, growing={76: whole, 84: [0.0, 0.0, 0.0, wrong, 0.0]})
        (fault,) = found.faults
        assert "strength 2 " in fault and fault.endswith("note 84") and fault in str(found)
        assert "nothing grows" not in str(found)


# ==================================================================================================
# The file
# ==================================================================================================


def test_a_table_is_read_as_it_was_written(
    made: make.Made, other: make.Made, three: make.Made, tmp_path
) -> None:
    """Every number of the board, bit for bit, through the file and back, whatever was chosen; and
    every array has its meaning."""

    def same(a: object, b: object) -> bool:
        if isinstance(a, dict):
            return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
        if isinstance(a, list | tuple):
            return len(a) == len(b) and all(map(same, a, b))
        return np.array_equal(a, b)

    path = tmp_path / "board.bdsmt"
    for one in (made, other, three):
        mode_table.write(path, one.table)
        back = table.from_table(mode_table.read(path))
        assert same(*(dataclasses.asdict(b) for b in (one.board, back)))
        assert all(unit and says for unit, says in one.table.meaning.values())
        assert one.table.meaning.keys() == one.table.arrays.keys()


def test_a_finished_table_says_which_board_it_is(
    whole: ModeTable, whole_along: ModeTable, other: make.Made, three: make.Made
) -> None:
    """`made_of` finds the board that a table was made of: how many directions it has, which modes
    are part of its spring, and which stand still along the strings."""
    for one, source, axes in ((other, whole, AXES), (three, whole_along, AXES + 1)):
        assert table.axes_of(one.table) == axes
        again = dataclasses.asdict(table.made_of(source, one.table))
        for name, x in dataclasses.asdict(one.stepped).items():
            np.testing.assert_equal(again[name], x, err_msg=name)


def test_the_cores_small_board() -> None:
    """The files in tests/cpp/data are what the tool makes today: the same whole boards, and tables
    that play the same. (Not every number of them is the same on every machine: which patterns carry
    next to nothing is a matter of rounding.) And they are good boards, as near to the engine's own
    steps as the larger one."""
    wholes = {False: cores.read(cores.WHOLE), True: cores.read(cores.ALONG_WHOLE)}
    for along, whole in wholes.items():
        for name, x in cores.small_board(along).arrays.items():
            np.testing.assert_allclose(whole[name], x, rtol=1e-11, err_msg=name)
    rng = np.random.default_rng(8)
    files = [(rate, cores.SPECS[rate], path) for rate, path in cores.BLOCKS.items()]
    for rate, spec, path in [*files, (48000, cores.ALONG_SPEC, cores.ALONG_BLOCKS)]:
        board = table.from_table(cores.read(path))
        made = make.make(wholes[bool(spec.along)], float(rate), spec)
        rows = len(board.row_weight)
        force = rng.normal(size=(rows, 8 * K)) + 1.0
        ours, today = play(board, force)[0], play(made.board, force)[0]
        np.testing.assert_allclose(ours, today, atol=1e-6 * np.abs(today).max())
        t = np.arange(40 * K) / rate
        swells = np.sin(2.0 * math.pi * 330.0 * t) * np.exp(-t * 40.0) * (1.0 - np.exp(-t * 2e3))
        force = np.outer(rng.normal(size=rows), swells)
        true, ours = engine(made.stepped, force), play(board, force)[0]
        assert np.abs(ours - true).max() < 1e-2 * np.abs(true).max()


def test_another_table_is_refused(whole: ModeTable) -> None:
    """The whole board's own table is no block table."""
    with pytest.raises(ValueError, match="blocks of 32"):
        table.from_table(whole)


# ==================================================================================================
# The check and the proof
# ==================================================================================================


def test_the_check_knows_what_a_long_tone_does() -> None:
    """A tone is played on a board whose modes die away fast, until nothing is left of its
    beginning. Rows and microphones then do what check.Blocks says, to rounding. The modes above
    16.2 kHz are part of its spring, so that the microphones hear them by the rows."""
    whole = small_board(400.0)
    whole.arrays["mode.decay_per_s"] = np.full(len(whole["mode.freq_hz"]), 200.0)
    made = make.make(whole, FS, dataclasses.replace(SPEC, bands_hz=even_bands(1800.0, 16200.0)))
    board, ears = check.Blocks(made.table, stepped_board(whole, FS).level), ears_of(made.table)
    assert (ears[2] != 0.0).any()
    rng = np.random.default_rng(7)
    rows = np.arange(len(made.board.row_weight))
    for hz in (130.0, 7000.0):
        omega = 2.0 * math.pi * hz
        shape = rng.normal(size=len(rows)) + 1j * rng.normal(size=len(rows))
        real, imaginary = Player(made.board, ears), Player(made.board, ears)
        for b in range(200):  # 133 ms: 230 dB down
            tone = np.exp(1j * omega * T * (np.arange(K) + b * K))
            force = shape[:, None] * tone
            before = real.speed + 1j * imaginary.speed
            d = real.block(force.real) + 1j * imaginary.block(force.imag)
        speed = np.column_stack([before, before[:, None] + np.cumsum(d, axis=1)]) @ MEAN.T
        moves = (speed * tone.conj()).mean(axis=1)
        says = board.mobility(rows, omega) @ shape
        np.testing.assert_allclose(moves, says, atol=1e-9 * np.abs(says).max())
        heard = ((real.pressure + 1j * imaginary.pressure) * tone.conj()).mean(axis=1)
        says = board.sound(rows, omega) @ shape
        np.testing.assert_allclose(heard, says, atol=1e-9 * np.abs(says).max())


def test_a_laden_board_is_the_whole_system(whole_along: ModeTable, three: make.Made) -> None:
    """With the strings' impedances Z on the rows along them, a force f on all rows moves these by
    (1 + Y Z)^-1 Y f, and the board feels f - Z v. `Laden` comes to the same with a system of
    equations for the strings that are there only, for the stepped board and for the blocks."""
    s = stepped_board(whole_along, FS, AXES + 1)
    along, rows = strings_along(whole_along), np.arange(len(s.weight))
    first = AXES * len(along)
    for board in (check.as_stepped(s), check.Blocks(three.table, s.level, AXES + 1)):
        laden = check.Laden(board, along)
        assert len(laden.weight) == first and len(laden.rows) < len(along)
        for hz in (90.0, 1234.0, 5100.0):
            at = np.array([2.0 * math.pi * hz])
            Z = np.zeros(len(rows), dtype=complex)
            Z[first:] = [x.impedance(at)[0] for x in along]
            Y = board.mobility(rows, at[0])
            moves = np.linalg.solve(np.eye(len(rows)) + Y * Z, Y)
            heard = board.sound(rows, at[0]) @ (np.eye(len(rows)) - Z[:, None] * moves)
            two = rows[:first]
            for got, true in (
                (laden.mobility(two, at[0]), moves[:first, :first]),
                (laden.sound(two, at[0]), heard[:, :first]),
                (laden.pushed_along(at[0]), heard[:, laden.rows]),
            ):
                np.testing.assert_allclose(got, true, atol=1e-9 * np.abs(true).max())


def test_the_check_of_a_board_with_strings_along_themselves(
    whole_along: ModeTable, three: make.Made, monkeypatch
) -> None:
    """A table with rows along the strings is asked for more: the usual limits, and then these again
    with the strings along themselves on it, and how loud a push along them is. Twice as loud a
    board is 6 dB louder in this. The partials that are looked at are the same ones for the strings
    of a key."""
    # The partials of a whole piano's strings, less those that are not on the small board.
    p = limits.engine_strings(made_up_board(100.0), FS)
    here = np.isin(p.key + LOWEST_NOTE, NOTES)
    p = limits.Partials(*(getattr(p, x.name)[here] for x in dataclasses.fields(p)))
    p = dataclasses.replace(p, string=np.unique(p.string, return_inverse=True)[1])
    monkeypatch.setattr(limits, "engine_strings", lambda *_: p)
    monkeypatch.setattr(limits, "HALO_NOTES", (36, 66))
    monkeypatch.setattr(check, "FEW", 5)  # and of these a few only, for the time that it takes
    monkeypatch.setattr(check, "IN_A_THIRD", 3)
    few = check.fewer(p)
    for key in np.unique(p.key):
        of_key = [
            few.number[(few.key == key) & (few.string == i)]
            for i in np.unique(p.string[p.key == key])
        ]
        assert all(np.array_equal(of_key[0], x) for x in of_key) and 1 in of_key[0]
        high = few.freq_hz[few.key == key] >= check.LOW_HZ
        assert np.count_nonzero(high) <= check.FEW * len(of_key)
    steps, of_table = check.compare(whole_along, three.table)
    for lines in (steps, of_table):
        said = [v.what for v in lines]
        laden = [x.removeprefix("laden: ") for x in said if x.startswith("laden: ")]
        plain = said[: len(said) - len(laden)]
        assert len(laden) > 15 and not any(x.startswith("laden") for x in plain)
        assert [x for x in laden if x not in plain] == [laden[-1]] and "push along" in laden[-1]
    full = check.as_stepped(stepped_board(whole_along, FS, AXES + 1))
    loud = dataclasses.replace(
        full, **{x: 2.0 * getattr(full, x) for x in ("accel", "vel", "row_accel", "row_vel")}
    )
    along = strings_along(whole_along)
    louder = check.pushes(check.Laden(full, along), check.Laden(loud, along))
    np.testing.assert_allclose(louder, 20.0 * math.log10(2.0), rtol=1e-9)
    assert louder.shape == (len(check.THIRDS), 2, len(check.Laden(full, along).rows))


def test_the_proof_finds_what_is_wrong(made: make.Made) -> None:
    """The board as it was made passes (every tenth mode). A slow mode with one number off by a
    millionth, a spring that pushes back, a changed lag, another frequency for the spring's energy
    and resistances that do not pay for the loop's rounding are each found."""
    whole = make.proved(made, every=10)
    assert whole.faults == [] and whole.looked_at == math.ceil(made.board.modes / 10)
    assert "has to look at every mode" in str(whole) and whole.reserve > 1.0
    note, b = made.table["string.note"], made.board

    def faults(board: BlockBoard) -> list[str]:
        """What the proof says of a changed board, with its first mode looked at."""
        return proof.prove(board, made.stepped, note, made.answers, every=b.modes).faults

    changed = copy.deepcopy(b)
    changed.bands[0].into[0, 0, 0] *= 1.0 + 1e-6
    assert faults(changed) == ["1 modes can give energy, the first is 0"]
    lifted = b.spring_points - 1.1 * np.linalg.eigvalsh(b.spring_points)[-1] * np.eye(32)
    said = faults(dataclasses.replace(b, spring_points=lifted))
    assert any("negative eigenvalue" in x for x in said)
    lags = b.lags.copy()
    lags[3, 0, 0] += 1e-12 * np.abs(b.lags[3]).max()
    assert faults(dataclasses.replace(b, lags=lags)) == [
        "the points' matrices are not those of the modes"
    ]
    turn = dataclasses.replace(b.spring, turn_per_s=b.spring.turn_per_s * (1.0 + 1e-12))
    assert faults(dataclasses.replace(b, spring=turn)) == [
        "the points' matrices are not those of the modes"
    ]
    less = 0.5 / whole.reserve * b.point_resistance
    assert faults(dataclasses.replace(b, point_resistance=less)) == [
        "the closed loop's rounding is not covered",
        "the points' matrices are not those of the modes",
    ]


def test_the_proof_wants_mirror_images(made: make.Made) -> None:
    """Each matrix of the points and of the strings' own springs has to be its own mirror image to
    the last bit; one number that differs from its partner is a fault, and named."""
    note, b = made.table["string.note"], made.board
    assert proof.lopsided(b) == []
    for name, said in (
        ("spring_points", "the spring at the points"),
        ("spring_own", "the strings' own springs"),
        ("point_resistance", "the points' resistance"),
        ("lags", "the points' lags"),
        ("rest", "the points' rest"),
        ("swing", "the points' swing"),
    ):
        x = getattr(b, name).copy()
        x[..., 0, 1] = np.nextafter(x[..., 0, 1], 1.0)
        changed = dataclasses.replace(b, **{name: x})
        assert proof.lopsided(changed) == [said]
    found = proof.prove(changed, made.stepped, note, made.answers, every=b.modes).faults
    assert found == ["the points' swing: its two halves differ"]


def test_the_proof_does_not_pass_over_what_is_no_number(made: make.Made) -> None:
    """NaN is neither more nor less than anything, so it has to be looked for. In a mode, in a
    matrix, in the lags."""
    note, b = made.table["string.note"], made.board

    def faults(board: BlockBoard, every: int = b.modes) -> list[str]:
        """What the proof says of a changed board."""
        return proof.prove(board, made.stepped, note, made.answers, every=every).faults

    changed = copy.deepcopy(b)
    changed.bands[0].out[0, 1, 2] = np.nan
    assert faults(changed) == ["1 modes can give energy, the first is 0"]
    springs = b.spring_points.copy()
    springs[3, 3] = np.nan
    said = proof.least_eigenvalues(dataclasses.replace(b, spring_points=springs), note)
    assert math.isnan(said["the spring at the points"])
    rest = b.rest.copy()
    rest[3, 3] = np.nan
    said = faults(dataclasses.replace(b, rest=rest))
    assert "the points' matrices are not those of the modes" in said


def test_what_is_written_is_what_is_proved(made: make.Made) -> None:
    """The proof reads the table and not the board that the table was made of."""
    arrays = {name: x.copy() for name, x in made.table.arrays.items()}
    arrays["mode.into"][0, 0] *= 1.0 + 1e-6
    changed = dataclasses.replace(made, table=dataclasses.replace(made.table, arrays=arrays))
    said = make.proved(changed, every=made.board.modes).faults
    assert said == ["1 modes can give energy, the first is 0"]


# ==================================================================================================
# The command
# ==================================================================================================


def test_the_command_writes_only_what_holds(
    whole: ModeTable, made: make.Made, tmp_path, monkeypatch, capsys
) -> None:
    """A missed limit, or a felt that feeds the piano: nothing is written. All of them held: the
    table stands beside the whole board's, under a name that says its rate, and a second call finds
    it there. A file that is cut short, or that lost its description, is made again. A trial has a
    name of its own."""
    source = tmp_path / "small.bdsmt"
    mode_table.write(source, whole)
    ask = [str(source), "--points", "4,4,12,12"]
    held = limits.Verdict("a limit", "%", (1.0,), (2.0,))
    missed = limits.Verdict("a limit", "%", (3.0,), (2.0,))
    times_made = []

    def quickly(_whole, _rate, spec: Spec, _piano, checked: bool) -> make.Made:
        """`make.make` takes some seconds; its table is there, and gets the recipe asked for."""
        times_made.append(checked)
        recipe = table.recipe_of(whole, FS, spec, made.strings, checked)
        return dataclasses.replace(made, table=dataclasses.replace(made.table, recipe=recipe))

    monkeypatch.setattr(make, "make", quickly)
    monkeypatch.setattr(make, "strings_of", lambda *_: made.strings)  # which takes long too
    few = make.proved(made, every=50)
    monkeypatch.setattr(make, "proved", lambda *_, **__: few)
    safe = felts.Felts(
        np.array([30, 84]), np.array([0.1, 1.7]), np.array([0.0, 0.6]), {84: [0.0] * 5}
    )
    feeds = dataclasses.replace(safe, steady=np.array([0.0, 1.1]))
    grows = dataclasses.replace(safe, growing={84: [0.0, 0.0, 0.0, 0.0, 2.0]})
    asked = []
    for compared, late, why in (
        (([missed], [held]), safe, "a limit"),
        (([held], [held]), feeds, "may feed the piano: note 84"),
        (([held], [held]), grows, "2 motions grow: note 84"),
    ):
        monkeypatch.setattr(check, "compare", lambda *_, compared=compared: compared)
        monkeypatch.setattr(make, "look", lambda *a, late=late: asked.append(a) or late)
        assert make.main(ask) == 1
        assert "not written" in (said := capsys.readouterr().out) and why in said
        assert not list(tmp_path.glob("*-blocks-*"))
    assert asked[0][0].arrays is made.table.arrays and asked[0][1:] == (made.stepped, made.strings)
    monkeypatch.setattr(check, "compare", lambda *_: ([held], [missed]))
    monkeypatch.setattr(make, "look", lambda *_: safe)
    times_made.clear()
    assert make.main(ask) == 0
    (path,) = tmp_path.glob("small-blocks-48k-*.bdsmt")
    back = mode_table.read(path)
    assert back.recipe["full_board"] == whole.recipe and back.recipe["checked"] is True
    assert make.main(ask) == 0 and len(times_made) == 1
    assert "is there already" in capsys.readouterr().out
    path.write_bytes(path.read_bytes()[:-8])
    assert make.main(ask) == 0 and len(times_made) == 2
    path.with_suffix(".json").unlink()
    assert make.main(ask) == 0 and len(times_made) == 3
    assert mode_table.read(path).recipe == back.recipe
    assert make.main([*ask, "--again"]) == 0 and len(times_made) == 4
    assert make.main([*ask, "--unchecked"]) == 0 and times_made[-1] is False
    (trial,) = set(tmp_path.glob("small-blocks-48k-*.bdsmt")) - {path}
    assert mode_table.read(trial).recipe["checked"] is False


def test_the_commands_for_a_finished_table(
    whole: ModeTable, made: make.Made, other: make.Made, tmp_path, monkeypatch, capsys
) -> None:
    """They want the board that the table was made from, and a table of today's version. A proof
    that has not looked at every mode does not end as one that has. Proof and felts are asked for
    the board that the table was made of, without the modes above its bands."""
    source, path = tmp_path / "small.bdsmt", tmp_path / "blocks.bdsmt"
    mode_table.write(source, whole)
    mode_table.write(path, other.table)
    assert proof.main([str(source), str(path), "--every", "100"]) == 2
    assert "other strings" not in capsys.readouterr().out
    few, asked = make.proved(made, every=50), []
    monkeypatch.setattr(proof, "prove", lambda *a: asked.append(a[1]) or few)
    assert proof.main([str(source), str(path)]) == 2
    monkeypatch.setattr(felts, "strings_of", lambda *_: other.strings)
    safe = felts.Felts(np.array([84]), np.array([1.7]), np.array([0.6]), {84: [0.0] * 5})
    for late, ends_with in ((safe, 0), (dataclasses.replace(safe, steady=np.array([1.1])), 1)):
        monkeypatch.setattr(felts, "look", lambda *a, late=late: asked.append(a[1]) or late)
        assert felts.main([str(source), str(path)]) == ends_with
        assert "84: 0.59" in (said := capsys.readouterr().out) and "other strings" not in said
    assert [len(s.freq_hz) for s in asked] == [other.board.modes] * 3
    moved = dataclasses.replace(whole, arrays=whole.arrays | {"mic.distance_m": np.ones(2)})
    mode_table.write(tmp_path / "moved.bdsmt", moved)
    old = {"made_by": "bdsmtools.blocks.table 4"}
    old = dataclasses.replace(other.table, recipe=other.table.recipe | old)
    mode_table.write(tmp_path / "old.bdsmt", old)
    for command in (proof.main, check.main, felts.main):
        assert command([str(tmp_path / "moved.bdsmt"), str(path)]) == 1
        assert "was not made from" in capsys.readouterr().out
        assert command([str(source), str(tmp_path / "old.bdsmt")]) == 1
        assert "make it again" in capsys.readouterr().out


def test_the_options_say_what_is_made(whole: ModeTable, tmp_path, monkeypatch, capsys) -> None:
    """An option goes before the settings file. Whole numbers, as they stand in such a file, are the
    same choice as the numbers with a point. What cannot be is refused before anything is worked
    out, and so are `--band` and `--top` beside a file with bands of its own."""
    source, settings, asked = tmp_path / "small.bdsmt", tmp_path / "settings.json", []
    mode_table.write(source, whole)
    monkeypatch.setattr(make, "is_there", lambda _, recipe: asked.append(recipe["spec"]) or True)
    monkeypatch.setattr(make, "strings_of", lambda *_: [])
    monkeypatch.setattr(make, "recipe_of", lambda *a: {"spec": a[2].recipe(), "rate_hz": a[1]})

    def ask(said: str, *options: str) -> dict:
        settings.write_text(said)
        assert make.main([str(source), "--settings", str(settings), *options]) == 0
        return asked[-1]

    points = '"points": [4, 4, 12, 12]'
    integers = (
        f'{{{points}, "narrow_hz": 400, "bands_hz": [0, 1500, 16200], "misfit": [[0, 0.01]]}}'
    )
    same = dataclasses.replace(
        SPEC, narrow_hz=400.0, bands_hz=(0.0, 1500.0, 16200.0), misfit=((0.0, 0.01),)
    )
    assert json.dumps(ask(integers)) == json.dumps(same.recipe())
    assert ask(integers, "--narrow", "300")["narrow_hz"] == 300.0
    assert "gap_m" not in ask(integers) and ask(integers, "--gap", "0.03")["gap_m"] == 0.03
    assert ask(f"{{{points}}}")["bands_hz"] == list(even_bands(1800.0, 16200.0))
    assert ask(f"{{{points}}}", "--top", "21600")["bands_hz"] == list(even_bands(1800.0, 21600.0))
    assert ask(f"{{{points}}}", "--band", "2000")["bands_hz"] == list(even_bands(2000.0, 16200.0))
    said = ask(f"{{{points}}}", "--along", "4,12")
    assert (said["along"], said["along_widen"], said["along_hz"]) == ([4, 12], 2.5, 9000.0)
    assert ask(f'{{{points}, "along": [4, 12], "along_widen": 2}}')["along_widen"] == 2.0
    done = len(asked)
    for said, options, why in (
        (integers, ("--top", "16200"), "has its own"),
        (integers, ("--band", "1800"), "has its own"),
        (f"{{{points}}}", ("--band", "0"), "bands of 0 Hz"),
        (f"{{{points}}}", ("--top", "0"), "up to 0 Hz"),
        (f"{{{points}}}", ("--points", "4,4,12,13"), "multiple of 8"),
        (f"{{{points}}}", ("--along", "4,13"), "multiple of 8"),
        (f"{{{points}}}", ("--along", "16"), "two numbers"),
        (f"{{{points}, ", (), "Expecting"),
        ('{"point": 3}', (), "no such setting: point"),
    ):
        with pytest.raises(SystemExit) as end:
            ask(said, *options)
        assert end.value.code == 2 and why in capsys.readouterr().err
    with pytest.raises(SystemExit):
        make.main([str(source), "--settings", str(tmp_path / "none.json")])
    assert len(asked) == done


def test_a_recipe_tells_tables_apart(whole: ModeTable, made: make.Made) -> None:
    """Whatever changes the numbers changes the name: the whole board's own numbers, although its
    recipe is the same; the strings, but not in their last digits; the rate; the choices; and
    whether it was checked. So do the felts, for which the table was found good."""
    ours = made.strings
    first = table.recipe_of(whole, FS, SPEC, ours, True)
    moved = whole.arrays | {"port.weight": whole["port.weight"] * (1.0 + 1e-15)}

    def but(**changes) -> list[String]:
        """The strings, one of them in the middle with other numbers."""
        assert len(ours[20].felt)
        return [*ours[:20], dataclasses.replace(ours[20], **changes), *ours[21:]]

    others = [
        table.recipe_of(dataclasses.replace(whole, arrays=moved), FS, SPEC, ours, True),
        table.recipe_of(whole, FS, SPEC, but(bare_kg=1.001 * ours[20].bare_kg), True),
        table.recipe_of(whole, FS, SPEC, but(felt=1.001 * ours[20].felt), True),
        table.recipe_of(whole, FS, SPEC, but(lever=1.001 * ours[20].lever), True),
        table.recipe_of(whole, FS, SPEC, but(full_kg_s=1.001 * ours[20].full_kg_s), True),
        table.recipe_of(
            whole, FS, SPEC, but(felt=ours[20].felt[:0], lever=ours[20].lever[:0]), True
        ),
        table.recipe_of(whole, 44100.0, SPEC, ours, True),
        table.recipe_of(whole, FS, Spec(), ours, True),
        table.recipe_of(whole, FS, dataclasses.replace(SPEC, narrow_hz=200.0), ours, True),
        table.recipe_of(whole, FS, dataclasses.replace(SPEC, bands_hz=(0.0, 16200.0)), ours, True),
        table.recipe_of(whole, FS, OTHER, ours, True),
        table.recipe_of(whole, FS, SPEC, ours, False),
    ]
    names = {mode_table.recipe_hash(r) for r in [first, *others]}
    assert len(names) == 13
    single = but(felt=ours[20].felt.astype(np.float32).astype(float))
    assert table.recipe_of(whole, FS, SPEC, single, True) == first
    places = dataclasses.replace(THREE, along=((0.0, 0.05, 0.1, 0.4), 12), along_widen=1.0)
    for spec in (SPEC, OTHER, dataclasses.replace(SPEC, gap_m=0.03), THREE, places):
        assert Spec.from_recipe(json.loads(json.dumps(spec.recipe()))) == spec  # every choice
    # What is not chosen is not spoken of, so that the names of the tables before stay as they were.
    assert SPEC.recipe().keys() == {"points", "bands_hz", "narrow_hz", "misfit", "springs"}


def test_a_scenes_dampers_are_in_the_recipe(tmp_path) -> None:
    """But not the strength that the scene begins with, for a player can change that, and felts.py
    asks for all that he may choose."""

    def digest(**dampers) -> str:
        """Of two keys of the piano in a scene with these dampers."""
        scene = {"schema": "bdsm-scene/2", "name": "two keys", "render": {"tail_s": 1.0}}
        scene["assembly"] = {"type": "piano", "dampers": dampers}
        path = tmp_path / "scene.json"
        path.write_text(json.dumps(scene))
        note, unison = np.repeat([60, 84], 3), np.tile(np.arange(3), 2)
        return table.strings_digest(strings_of(piano_of(path, FS), note, unison, FS))

    assert digest() == digest(strength_scale=2.5) == digest(strength_scale=0.0)
    assert digest() != digest(highest_damped_note=80)


def test_points_that_cannot_be(whole: ModeTable) -> None:
    """The engine takes them eight at a time, and 248 at most; a row reads four; and a bridge with
    eight strings has no room for twelve points. (A bridge without strings needs none: the core's
    small board.)"""
    wrong = (
        ((4, 4, 12, 13), "multiple of 8"),
        ((3, 5, 12, 12), "3 points"),
        ((20, 20, 104, 112), "248 at most"),
    )
    for counts, why in wrong:
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, Spec(points=counts))
    with pytest.raises(ValueError, match="12 points for the 8 strings"):
        make.make(whole, FS, Spec(points=(12, 4, 12, 12)))


def test_modes_above_the_bands_are_part_of_the_spring() -> None:
    """At 96 kHz a whole board's table may go up to 40 kHz; the bands end at 21.6."""
    high = made_up_board(23000.0, 150.0, NOTES)
    made = make.make(high, 96000.0, SPEC)
    assert made.table["block.top_hz"][0] == 21600.0 < high["mode.freq_hz"][-1]
    assert made.board.modes == np.count_nonzero(high["mode.freq_hz"] < 21600.0)
    assert (made.table["mic.row_acceleration"] != 0.0).any()


def test_a_board_without_microphones_is_silent() -> None:
    """live_board_check asks every board for its sound: one that nobody listens to has none."""
    deaf = made_up_board(2000.0, 150.0, NOTES)
    for name in ("mic.acceleration", "mic.velocity"):
        deaf.arrays[name] = deaf[name][:0]
    board, rows = full_board(deaf), np.arange(5)
    assert board.sound(rows, 1000.0).shape == (0, 5)
