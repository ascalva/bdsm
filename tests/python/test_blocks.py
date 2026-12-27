# -- Tests / Blocks: the full soundboard in blocks of 32 samples -----------------------------------
# OBJECT:    tests of the package bdsmtools.blocks: the board as the engine steps it, with and
#            without its highest modes, a mode's courses, the points, the numbers that are played,
#            the loop, the strings and their felts, the file, the limits, the proof of energy and
#            the commands.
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
import re
from pathlib import Path

import numpy as np
import pytest
import scipy.linalg
import small_block_board as cores
from made_up_board import made_up_board

from bdsmtools.analysis import live_board_check as limits
from bdsmtools.analysis.live_board_check import full_board
from bdsmtools.blocks import check, closing, felts, make, many_digits, points, proof, table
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
    single,
)
from bdsmtools.blocks.play import Player, ears_of
from bdsmtools.blocks.stepped import SteppedBoard, Steps, below, stepped_board, steps
from bdsmtools.blocks.strings import String, piano_of, string_of, strings_of
from bdsmtools.fem import mode_table
from bdsmtools.fem.live_board import LOWEST_NOTE
from bdsmtools.fem.mode_table import ModeTable

FS = 48000.0
T = 1.0 / FS
NOTES = (22, 30, 36, 42, 48, 57, 66, 75, 84, 93, 102)
SPEC = Spec(points=(4, 4, 12, 12))
# Other choices: no modes above 16.2 kHz, bands and narrow bands of other widths, less that may be
# lost, and the points of the treble bridge a little closer to each other where it begins. Its
# strings stand between 0.07 and 0.834 m.
OTHER = Spec(
    points=(4, 4, (0.07, 0.09, 0.14, 0.21, 0.29, 0.37, 0.46, 0.55, 0.65, 0.74, 0.8, 0.84), 12),
    bands_hz=(0.0, 1500.0, 4000.0, 7000.0, 10000.0, 13000.0, 16200.0),
    narrow_hz=400.0,
    misfit=((0.0, 0.0004), (3000.0, 0.005), (10000.0, 0.03)),
)


def small_board(every_hz: float = 150.0) -> ModeTable:
    """Eleven keys on a board with modes up to 21.7 kHz."""
    return made_up_board(21700.0, every_hz, NOTES)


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
    denser = np.concatenate([np.linspace(treble.min(), 0.2, 8), [0.35, 0.5, 0.7, treble.max()]])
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
    The microphones hear all of it; what the energy asks for is there."""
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
    true, got = engine(stepped_board(whole, FS), force), play(b, force)[0]
    assert np.abs(got - true).max() < 1e-2 * np.abs(true).max()
    assert make.proved(other, every=10).faults == []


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
    """Bands that do not begin at 0 or do not rise, narrow bands of no width, no mode in any band,
    places that do not rise or leave strings out, shares that may be lost of everything or not said
    from 0 on; and in a file a name that is none."""
    for bands in ((), (0.0,), (100.0, 1800.0), (0.0, 1800.0, 1800.0)):
        with pytest.raises(ValueError, match="have to rise from 0 Hz"):
            make.make(whole, FS, dataclasses.replace(SPEC, bands_hz=bands))
    with pytest.raises(ValueError, match="narrow bands of 0 Hz"):
        make.make(whole, FS, dataclasses.replace(SPEC, narrow_hz=0.0))
    with pytest.raises(ValueError, match="no mode below 20 Hz"):
        make.make(whole, FS, dataclasses.replace(SPEC, bands_hz=(0.0, 20.0)))
    for shares, why in ((((0.0, 1.0),), "between 0 and 1"), (((300.0, 0.1),), "from 0 Hz on")):
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, dataclasses.replace(SPEC, misfit=shares))
    even = np.linspace(0.07, 0.84, 12)
    for places, why in ((even[::-1], "have to rise"), (0.9 * even, "points from 0.063 to 0.756 m")):
        with pytest.raises(ValueError, match=why):
            make.make(whole, FS, dataclasses.replace(SPEC, points=(4, 4, tuple(places), 12)))
    with pytest.raises(ValueError, match="no such setting: band_hz"):
        Spec.from_recipe({"band_hz": 1800.0})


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


def test_what_is_played_in_single_is_single(made: make.Made) -> None:
    """Making floats of these numbers changes none of them. What the points answer is symmetric to
    the bit, for the core plays one half for both; and the spring's parts have no negative
    eigenvalue."""
    for name, x in made.table.arrays.items():
        end = name.partition(".")[2]
        if end in ("point_weight", "mode_weight") and name != "row.point_weight":
            np.testing.assert_array_equal(x, single(x))
    for name in ("mode.into", "mode.out", "mode.course", "spring.points"):
        np.testing.assert_array_equal(made.table[name], single(made.table[name]))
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
    for g in groups_of_rows(whole["string.note"]):
        inside[np.ix_(g, g)] = True
    assert (by_key[~inside] == 0.0).all() and np.count_nonzero(by_key) > len(by_key)
    with pytest.raises(ValueError, match="springs"):
        make_draft(s, *strings, dataclasses.replace(SPEC, springs="none"))


# ==================================================================================================
# The loop with the strings
# ==================================================================================================


def test_the_closed_loop_solves_its_equation(made: make.Made) -> None:
    """G + h * s * G = h, lag by lag; and s is S' z S where a row has no spring of its own."""
    note, z = made.table["string.note"], made.strings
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
    after = made.strings[0][4:].mean()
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
    assert closing.error_norm(h, error, u) == pytest.approx(largest, rel=0.02)


def test_the_resistance_covers_what_the_loop_asks_for(made: make.Made, whole: ModeTable) -> None:
    """The share that was chosen is half as much again as the free strings ask for, or the least
    there is; one that is too small is refused, and so is one of which nothing can be said."""
    said = made.said
    assert said["share"] >= max(closing.LEAST_SHARE, 0.99 * closing.SPARE * said["loop_asks"])
    s = stepped_board(whole, FS)
    strings = (whole["string.note"], whole["string.bridge"], whole["string.arc_m"])
    draft = make_draft(s, *strings, dataclasses.replace(SPEC, springs="row"))
    with pytest.raises(ValueError, match="resistance"):
        closing.finished(draft, strings[0], made.strings, 1e-9)


def test_only_the_low_spectra_are_rounded() -> None:
    """The error of a closed loop has nothing in the spectra that the core keeps in double, and
    about a float's last digit in the others."""
    rng = np.random.default_rng(8)
    G = rng.normal(size=(K, 4, 4))
    G = G + G.transpose(0, 2, 1)
    size = np.abs(np.fft.rfft(G, 2 * K, axis=0)).max(axis=(1, 2))
    errors = list(closing.rounding_errors(G))
    assert len(errors) == closing.ROUNDINGS
    for error in errors:
        wrong = np.abs(np.fft.rfft(error, axis=0)).max(axis=(1, 2)) / size
        low, high = wrong[: closing.FLOAT_BINS], wrong[closing.FLOAT_BINS :]
        assert low.min() > 1e-9 and low.max() < 1e-7 and high.max() < 1e-15


def test_the_core_rounds_the_spectra_that_the_tool_reckons_with() -> None:
    """The first spectrum in double is written down twice, here and in the core. If only one of the
    two is changed, a table's resistance may not cover what the core rounds."""
    core = Path(__file__).parents[2] / "core/include/bdsm/junctions/closed_loop.hpp"
    found = re.search(r"kFloatBins = (\d+);", core.read_text(encoding="utf-8"))
    assert found is not None and int(found[1]) == closing.FLOAT_BINS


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


def test_a_board_that_takes_nothing_is_no_board_for_late_felts(monkeypatch) -> None:
    """One key on a board: with the losses of a soundboard its felt is safe as long as it stays as
    it is; with next to none it is not, and is named. A key without a damper has no part in it."""
    monkeypatch.setattr(felts, "STRENGTHS", np.array([1.0]))
    monkeypatch.setattr(felts, "WIDE_HZ", 100.0)
    monkeypatch.setattr(felts, "CLOSE_HZ", 25.0)
    whole = made_up_board(21700.0, 300.0, (84, 102))
    note, unison = whole["string.note"], whole["string.unison"]
    strings = strings_of(piano_of(None, FS), note, unison, FS)
    found = felts.look(stepped_board(whole, FS), strings, note)
    assert (found.note == 84).all() and len(found.note) == 6
    assert found.faults == []
    whole.arrays["mode.decay_per_s"] = whole["mode.decay_per_s"] * 1e-3
    found = felts.look(stepped_board(whole, FS), strings, note)
    assert found.open_keys == [84] and "note 84" in found.faults[0] in str(found)
    bare = [s for s, n in zip(strings, np.tile(note, 2), strict=True) if n == 102]
    nothing = felts.look(stepped_board(whole, FS), bare, note[note == 102])
    assert nothing.faults == nothing.open_keys == [] and "no dampers" in str(nothing)


# ==================================================================================================
# The file
# ==================================================================================================


def test_a_table_is_read_as_it_was_written(made: make.Made, other: make.Made, tmp_path) -> None:
    """Every number of the board, bit for bit, through the file and back, whatever was chosen; and
    every array has its meaning."""

    def same(a: object, b: object) -> bool:
        if isinstance(a, dict):
            return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
        if isinstance(a, list | tuple):
            return len(a) == len(b) and all(map(same, a, b))
        return np.array_equal(a, b)

    path = tmp_path / "board.bdsmt"
    for one in (made, other):
        mode_table.write(path, one.table)
        back = table.from_table(mode_table.read(path))
        assert same(*(dataclasses.asdict(b) for b in (one.board, back)))
        assert all(unit and says for unit, says in one.table.meaning.values())
        assert one.table.meaning.keys() == one.table.arrays.keys()


def test_the_cores_small_board() -> None:
    """The files in tests/cpp/data are what the tool makes today: the same whole board, and tables
    that play the same but for the rounding of their single numbers. And they are good boards, as
    near to the engine's own steps as the larger one."""
    whole = cores.read(cores.WHOLE)
    for name, x in cores.small_board().arrays.items():
        np.testing.assert_allclose(whole[name], x, rtol=1e-11, err_msg=name)
    rng = np.random.default_rng(8)
    for rate, path in cores.BLOCKS.items():
        board = table.from_table(cores.read(path))
        made = make.make(whole, float(rate), cores.SPECS[rate])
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


def test_the_proof_finds_what_is_wrong(made: make.Made) -> None:
    """The board as it was made passes (every tenth mode). A slow mode with one number off by a
    millionth, a spring that pushes back, a changed lag, another frequency for the spring's energy
    and too little resistance at the points are each found."""
    whole = make.proved(made, every=10)
    assert whole.faults == [] and whole.looked_at == math.ceil(made.board.modes / 10)
    assert "has to look at every mode" in str(whole)
    note, b = made.table["string.note"], made.board

    def faults(board: BlockBoard) -> list[str]:
        """What the proof says of a changed board, with its first mode looked at."""
        return proof.prove(board, made.stepped, note, made.strings, every=b.modes).faults

    changed = copy.deepcopy(b)
    changed.bands[0].into[0, 0, 0] *= 1.0 + 1e-6
    assert faults(changed) == ["1 modes can give energy, the first is 0"]
    lifted = b.spring_points - 1.1 * np.linalg.eigvalsh(b.spring_points)[-1] * np.eye(32)
    said = faults(dataclasses.replace(b, spring_points=lifted))
    assert any("negative eigenvalue" in x for x in said)
    lags = b.lags.copy()
    lags[3, 0, 0] += 1e-9 * np.abs(b.lags[3]).max()
    assert faults(dataclasses.replace(b, lags=lags)) == [
        "the points' matrices are not those of the modes"
    ]
    turn = dataclasses.replace(b.spring, turn_per_s=b.spring.turn_per_s * (1.0 + 1e-9))
    assert faults(dataclasses.replace(b, spring=turn)) == [
        "the points' matrices are not those of the modes"
    ]
    less = b.point_resistance - np.diag(0.45 * made.said["share"] * np.diag(b.lags[0]))
    said = faults(dataclasses.replace(b, point_resistance=less))
    assert "the closed loop's rounding is not covered" in said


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
    found = proof.prove(changed, made.stepped, note, made.strings, every=b.modes).faults
    assert found == ["the points' swing: its two halves differ"]


def test_the_proof_does_not_pass_over_what_is_no_number(made: make.Made) -> None:
    """NaN is neither more nor less than anything, so it has to be looked for. In a mode, in a
    matrix, in the lags."""
    note, b = made.table["string.note"], made.board

    def faults(board: BlockBoard, every: int = b.modes) -> list[str]:
        """What the proof says of a changed board."""
        return proof.prove(board, made.stepped, note, made.strings, every=every).faults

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
    few = make.proved(made, every=50)
    monkeypatch.setattr(make, "proved", lambda *_, **__: few)
    safe = felts.Felts(np.array([30, 84]), np.array([0.1, 1.7]), np.array([0.0, 0.6]))
    feeds = dataclasses.replace(safe, steady=np.array([0.0, 1.1]))
    asked = []
    for compared, late, why in (
        (([missed], [held]), safe, "a limit"),
        (([held], [held]), feeds, "feeds the piano: note 84"),
    ):
        monkeypatch.setattr(check, "compare", lambda *_, compared=compared: compared)
        monkeypatch.setattr(make, "look", lambda *a, late=late: asked.append(a) or late)
        assert make.main(ask) == 1
        assert "not written" in (said := capsys.readouterr().out) and why in said
        assert not list(tmp_path.glob("*-blocks-*"))
    assert asked[0][0] is made.stepped and len(asked[0][1]) == 2 * len(asked[0][2])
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
    # The commands that look at a finished table want the board that it was made from; a proof that
    # has not looked at every mode does not end as one that has; and the felts are asked for the
    # board that the table was made of, without the modes above its bands.
    capsys.readouterr()
    assert proof.main([str(source), str(path), "--every", "100"]) == 2
    assert "not the strings" not in capsys.readouterr().out
    other = dataclasses.replace(whole, arrays=whole.arrays | {"mic.distance_m": np.ones(2)})
    mode_table.write(tmp_path / "other.bdsmt", other)
    for command in (proof.main, check.main, felts.main):
        assert command([str(tmp_path / "other.bdsmt"), str(path)]) == 1
        assert "was not made from" in capsys.readouterr().out
    for late, ends_with in ((safe, 0), (feeds, 1)):
        monkeypatch.setattr(felts, "look", lambda *a, late=late: asked.append(a) or late)
        assert felts.main([str(source), str(path)]) == ends_with
        assert "not bounded so: notes 84;" in capsys.readouterr().out
        assert len(asked[-1][0].freq_hz) == made.board.modes


def test_a_recipe_tells_tables_apart(whole: ModeTable, made: make.Made) -> None:
    """Whatever changes the numbers changes the name: the whole board's own numbers, although its
    recipe is the same; the strings, but not in their last digits; the rate; the choices; and
    whether it was checked."""
    z = made.strings
    first = table.recipe_of(whole, FS, SPEC, z, True)
    moved = whole.arrays | {"port.weight": whole["port.weight"] * (1.0 + 1e-15)}
    others = [
        table.recipe_of(dataclasses.replace(whole, arrays=moved), FS, SPEC, z, True),
        table.recipe_of(whole, FS, SPEC, 1.001 * z, True),
        table.recipe_of(whole, 44100.0, SPEC, z, True),
        table.recipe_of(whole, FS, Spec(), z, True),
        table.recipe_of(whole, FS, dataclasses.replace(SPEC, narrow_hz=200.0), z, True),
        table.recipe_of(whole, FS, dataclasses.replace(SPEC, bands_hz=(0.0, 16200.0)), z, True),
        table.recipe_of(whole, FS, OTHER, z, True),
        table.recipe_of(whole, FS, SPEC, z, False),
    ]
    names = {mode_table.recipe_hash(r) for r in [first, *others]}
    assert len(names) == 9
    single = z.astype(np.float32).astype(float)
    assert table.recipe_of(whole, FS, SPEC, single, True) == first
    for spec in (SPEC, OTHER):  # and a recipe says all that was chosen
        assert Spec.from_recipe(json.loads(json.dumps(spec.recipe()))) == spec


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
