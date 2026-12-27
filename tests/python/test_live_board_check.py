# -- Tests / Live board check: the measuring tool, against answers known by other means ------------
# OBJECT:    bdsmtools.analysis.live_board_check: a stepped mode, a string on a board, the falling
#            curves, the levels, the halo, the verdicts and the command.
# INVARIANT: every quantity is held against something that does not go through it: a simulation, an
#            exact solution, or a live board with an error put in by hand.
# ENFORCED:  test: this file.
# SEE:       live_board_check.py's overview (the formulas); ADR-0012 9 (the limits it applies).
"""The check of a live board, checked.

The made-up board (made_up_board.py) stands for the full one, with the strings of the engine's
default piano on it.
"""

from __future__ import annotations

import dataclasses
import math

import numpy as np
import pytest
from made_up_board import made_up_board

from bdsmtools.analysis import live_board_check as lc
from bdsmtools.fem import live_board as lb
from bdsmtools.fem import mode_table

FS = 48000.0


@pytest.fixture(scope="module")
def boards():
    """The made-up board's two tables, both boards as the check takes them, the engine's strings."""
    full = made_up_board()
    live = lb.make_live_table(full)
    return full, live, lc.full_board(full), lc.live_board(live, FS), lc.engine_strings(full)


# ==================================================================================================
# A mode, a string, a curve
# ==================================================================================================


def single_mode(freq: float, decay: float) -> lc.Board:
    """A board of one mode of 1 kg whose only place moves by the mode's own coordinate."""
    stepped = lc.step(np.array([freq]), np.array([decay]), FS)
    silent = np.zeros((1, 1))
    return lc.ModalBoard(1.0 / FS, *stepped, np.ones((1, 1)), None, silent, silent)


@pytest.mark.parametrize(("freq", "decay"), [(200.0, 8.0), (3000.0, 120.0), (15000.0, 900.0)])
def test_a_stepped_mode_answers_as_a_simulation_does(freq, decay):
    """h(w) is what the trapezoidal rule does. The mode is stepped by hand with a sine as its force
    until the start has died away, and force and mean velocity are compared as phasors: to 1e-9."""
    board = single_mode(freq, decay)
    stiffness, damping, boost = (x.item() for x in (board.stiffness, board.damping, board.boost))
    omega = 2.0 * math.pi * 0.9 * freq
    h = 0.5 / FS
    n = int(40.0 / decay * FS)  # e^-40 of the start is left
    turn = np.exp(1j * omega * np.arange(n + 1) / FS)
    q, v = 0j, 0j
    for k in range(n):
        force = 0.5 * (turn[k] + turn[k + 1])
        # v+ = v + 2 h (force - K q_mean - D v_mean), q+ = q + 2 h v_mean, solved for v+
        new = v + 2.0 * h * (force - stiffness * (q + 0.5 * h * v) - 0.5 * damping * v)
        new /= 1.0 + h * damping + h * h * stiffness
        q, v = q + h * (v + new), new
    before = v
    force = 0.5 * (turn[n] + turn[n] * np.exp(1j * omega / FS))
    new = v + 2.0 * h * (force - stiffness * (q + 0.5 * h * v) - 0.5 * damping * v)
    new /= 1.0 + h * damping + h * h * stiffness
    got = boost * 0.5 * (before + new) / force
    assert board.answer(np.array([omega]))[0, 0] == pytest.approx(got, rel=1e-9)


def test_a_resonance_keeps_its_height():
    """The factor a^2 makes the stepped mode's peak as high as the real one's, 1 / (2 sigma), and
    leaves it where it is, as long as it is narrow."""
    freq, decay = 5000.0, 60.0
    board = single_mode(freq, decay)
    near = 2.0 * math.pi * np.linspace(freq - 5.0, freq + 5.0, 2001)
    height = board.answer(near)[:, 0].real
    assert height.max() == pytest.approx(1.0 / (2.0 * decay), rel=1e-5)
    assert near[height.argmax()] / (2.0 * math.pi) == pytest.approx(freq, abs=0.02)


def test_the_pull_of_a_string():
    """g Re Y and g Im Y against the exact motion of one partial on a board of one mode, both as
    oscillators in continuous time, weakly coupled: the partial's mass mu L / 2, its pull on the end
    T_s n pi / L times its coordinate. The rates agree within 1%, which is the coupling's square."""
    tension, length, mu, n = 700.0, 0.62, 6.0e-3, 3
    mass = 0.5 * mu * length
    pull = tension * n * math.pi / length
    omega = n * math.pi / length * math.sqrt(tension / mu)
    big, w_b, s_b = 40.0, 1.02 * omega, 60.0  # the board's mode: mass, frequency, decay
    m = np.zeros((4, 4))
    m[0, 1] = m[2, 3] = 1.0
    m[1, 0], m[1, 2] = -(omega**2), pull / mass
    m[3, 2], m[3, 3], m[3, 0] = -(w_b**2), -2.0 * s_b, pull / big
    values = np.linalg.eigvals(m)
    exact = values[np.argmin(np.abs(values - 1j * omega))]
    y = 1j * omega / (big * (w_b**2 - omega**2 + 2j * s_b * omega))
    g = tension / length
    assert -exact.real == pytest.approx(g * y.real, rel=0.01)
    assert exact.imag - omega == pytest.approx(-g * y.imag, rel=0.01)


def test_two_strings_on_one_mode():
    """The two motions of a pair tuned 3 cents apart, against the exact poles of the pair and a
    board of one mode in continuous time: how fast each dies away and how it is tuned, to 5% of
    what the coupling does. Turned round, the tuning would put them 6 cents off."""
    tension, length, mu = 700.0, 0.62, 6.0e-3
    mass, pull = 0.5 * mu * length, tension * math.pi / length
    middle = math.pi / length * math.sqrt(tension / mu)
    cents = np.array([0.0, 3.0])
    omega = middle * 2.0 ** (cents / 1200.0)
    big, w_b, s_b = 60.0, 1.05 * middle, 40.0  # the board's mode: mass, frequency, decay
    m = np.zeros((6, 6))
    for i in range(2):
        m[2 * i, 2 * i + 1] = 1.0
        m[2 * i + 1, 2 * i], m[2 * i + 1, 4] = -(omega[i] ** 2), pull / mass
        m[5, 2 * i] = pull / big
    m[4, 5], m[5, 4], m[5, 5] = 1.0, -(w_b**2), -2.0 * s_b
    poles = np.linalg.eigvals(m)
    exact = poles[np.argsort(np.abs(poles - 1j * middle))[:2]]
    y = 1j * middle / (big * (w_b**2 - middle**2 + 2j * s_b * middle))
    a = lc._coupling(middle, cents, 0.0, tension / length, y * np.ones((2, 2)))
    got = 1j * middle + 1j * np.linalg.eigvals(a)
    size = tension / length * abs(y)
    for one, two in zip(np.sort_complex(-1j * exact), np.sort_complex(-1j * got), strict=True):
        assert abs(one - two) < 0.05 * size


def at_resonance(freq: float, decay: float, weight: np.ndarray) -> lc.Board:
    """A board whose modes all lie at one frequency, where its mobility is real: w w^T / 2 decay."""
    modes = np.ones(weight.shape[1])
    stiffness, damping = (2.0 * math.pi * freq) ** 2 * modes, 2.0 * decay * modes
    silent = 0.0 * modes[None, :]
    return lc.ModalBoard(0.0, stiffness, damping, modes, weight, None, modes[None, :], silent)


def test_strings_in_tune_share_the_board():
    """Three strings in tune, struck alike. On a board with one mode for all of them each feels the
    push of all three, and they die away by c + 3 g Y each second; where each has a mode of its own
    it is c + g Y. So all the times of the second board are longer by the quotient of the two. Tuned
    thirds apart, the strings no longer feel each other, and the boards are alike."""
    sigma, own, pull = 40.0, 1.0, 1000.0
    p = lc.Partials(
        *(np.array(x) for x in ([0, 1, 2], [40] * 3, [0, 1, 2], [1] * 3)),
        *(np.full(3, x) for x in (440.0, own, pull, 0.0)),
    )
    shared = np.kron(np.eye(2), np.ones((3, 1)))  # one mode for each direction
    boards = [at_resonance(440.0, sigma, w) for w in (shared, np.eye(6))]
    got = lc.after_a_blow(p, *boards)
    each = pull / (2.0 * sigma)
    longer = (own + 3.0 * each) / (own + each) - 1.0
    np.testing.assert_allclose(got["energy"], longer, rtol=1e-6)
    np.testing.assert_allclose(got["sound"], longer, rtol=0.02)
    thirds = dataclasses.replace(p, freq_hz=440.0 * 2.0 ** (np.arange(3) / 3.0))
    np.testing.assert_allclose(lc.after_a_blow(thirds, *boards)["energy"], 0.0, atol=0.01)


def test_the_time_to_fall():
    """An exponential that loses 60 dB in 3 s has lost 20 after one; a curve that stops falling
    before that never gets there."""
    t = np.linspace(0.0, 5.0, 400)
    e = 10.0 ** (-6.0 * t / 3.0)
    assert lc._time_to_fall(e, t, 20.0) == pytest.approx(1.0, abs=1e-9)
    assert lc._time_to_fall(e + 0.02, t, 20.0) == math.inf


def test_the_strings_are_the_engines(boards):
    """Every string of the table has its partials, in the engine's tuning and with the engine's
    loss; and each pulls on the bridge as a plain string does by the textbook. Partial n of a stiff
    string between two hinges is a sine of n half waves, whose force on the end is mu w^2 / k times
    its height, k = n pi / L, and whose mass is mu L / 2. So g = mu L (w / n pi)^2."""
    import bdsmcore

    full, _, _, _, p = boards
    np.testing.assert_array_equal(np.unique(p.string), np.arange(len(full["string.note"])))
    key = bdsmcore.default_piano_spec(FS).keys[39].key
    for u in range(3):
        here = (p.key == 39) & (p.unison == u)
        s = key.strings[u]
        for n in (1, 7):
            i = np.flatnonzero(here & (p.number == n))[0]
            tuned = s.mode_freq(n) * 2.0 ** (key.detune_cents[u] / 1200.0)
            assert p.freq_hz[i] == pytest.approx(tuned, rel=1e-12)
            assert p.own_per_s[i] == pytest.approx(s.mode_decay(n), rel=1e-12)
            textbook = s.mu * s.length_m * (2.0 * tuned / n) ** 2
            assert p.pull[i] == pytest.approx(textbook, rel=1e-9)
        assert (p.across_cents[here] == key.polarization_detune_cents).all()
    # The engine keeps partials to 16 kHz; a string tuned a little high takes them a little further.
    assert 15900.0 < p.freq_hz.max() < 16020.0 and len(np.unique(p.key)) == 88


def test_strings_of_another_piano_are_refused(boards):
    """A table with another number of strings under a key is not for this piano."""
    full = boards[0]
    note = full["string.note"].copy()
    note[note == 60] = [59, 60, 60]
    other = dataclasses.replace(full, arrays={**full.arrays, "string.note": note})
    with pytest.raises(ValueError, match="note 59 has 4 strings in the table, 3 in the piano"):
        lc.engine_strings(other)


# ==================================================================================================
# The two boards
# ==================================================================================================


def test_the_full_board_is_the_tables(boards):
    """The full board's mobility is the table's, summed by hand at one frequency; and pushed slowly
    it gives way by exactly the table's `port.compliance`."""
    full, _, board, _, _ = boards
    rows = np.array([3, 100, len(full["string.note"]) + 100])
    give = full["port.compliance"][np.ix_(rows, rows)]
    omega, omega_n = 2.0 * math.pi * 1500.0, 2.0 * math.pi * full["mode.freq_hz"]
    g = full["port.weight"][rows]
    under = omega_n**2 - omega**2 + 2j * full["mode.decay_per_s"] * omega
    by_hand = 1j * omega * ((g / under) @ g.T + give - (g / omega_n) @ (g / omega_n).T)
    np.testing.assert_allclose(board.mobility(rows, omega), by_hand, rtol=1e-12)
    slow = 1e-3
    np.testing.assert_allclose(board.mobility(rows, slow).imag / slow, give, rtol=1e-9)


def test_the_live_board_is_read_from_its_table(boards):
    """Below the split its weights are those the fit gave the strings; above it every key's modes
    move that key's strings only; and together all of it gives way at rest, between the strings of a
    key, as the real board does, wherever a spring could make it so: to 0.3% of the give, which is
    what the patterns miss of the lowest modes. (The spring does not make up for that: where the
    strings sound, those modes no longer act like one.)"""
    full, live, _, board, _ = boards
    kept = len(live["mode.freq_hz"])
    shared = lb.share_rows(full, lb.LiveBoardSpec())
    np.testing.assert_allclose(board.weight[:, :kept], shared.strings(), atol=1e-12)
    strings, note = len(full["string.note"]), full["string.note"]
    each = len(live["own.freq_hz"]) + lc.GIVE_MODES
    for k in (0, 30, 87):
        for axis in range(2):
            mine = axis * strings + np.flatnonzero(note == 21 + k)
            at = kept + (axis * 88 + k) * each
            others = np.setdiff1d(np.arange(2 * strings), mine)
            assert not board.weight[others, at : at + each].any()
            assert board.weight[mine, at : at + 14].all()
            for m in range(2):  # the table's rows: microphones, directions, keys
                heard = live["own.mic_acceleration"][(2 * m + axis) * 88 + k]
                np.testing.assert_array_equal(board.accel[m, at : at + 14], heard)
                assert not board.accel[m, at + 14 : at + each].any()  # give modes are silent
    give = (board.weight * (board.boost / board.stiffness)) @ board.weight.T
    real = full["port.compliance"]
    for k in (5, 40, 70):
        mine = np.flatnonzero(note == 21 + k)
        off = give[np.ix_(mine, mine)] - real[np.ix_(mine, mine)]
        assert np.linalg.eigvalsh(off).min() > -4e-3 * real[mine, mine].max()


def test_give_modes_carry_what_is_missing(boards):
    """A bridge that also gives way under each key like two springs, one for its strings together
    and a stiffer one for them against each other. Then a key's own modes and its give modes hold
    what the table asks for, less what the stepped modes below the split give too much: exactly for
    one or two strings; with three the smallest of three directions is left out."""
    full = boards[0]
    note, strings = full["string.note"], len(full["string.note"])
    size = 1e-7
    soft = full["port.compliance"].copy()
    keys = [axis * strings + np.flatnonzero(note == 21 + k) for axis in range(2) for k in range(88)]
    for mine in keys:
        apart = np.arange(len(mine)) - 0.5 * (len(mine) - 1)
        soft[np.ix_(mine, mine)] += size * (1.0 + 0.3 * np.outer(apart, apart))
    table = lb.make_live_table(
        dataclasses.replace(full, arrays={**full.arrays, "port.compliance": soft})
    )
    board = lc.live_board(table, FS)
    kept = len(table["mode.freq_hz"])
    give = board.boost / board.stiffness
    surplus = give[:kept] - 1.0 / (2.0 * math.pi * table["mode.freq_hz"]) ** 2
    for j, mine in enumerate(keys):
        u = len(mine)
        below, own = board.weight[mine][:, :kept], board.weight[mine][:, kept:]
        asked = table["key.give_above"][j].reshape(3, 3)[:u, :u] - (below * surplus) @ below.T
        off = np.abs((own * give[kept:]) @ own.T - asked).max()
        assert off < (0.06 if u == 3 else 1e-6) * size


def test_masses_change_nothing(boards):
    """A table may measure each mode's coordinate in a unit of its own: with other modal masses, and
    weights to match, both boards are the ones they were. (Which way of a mode counts as positive is
    free, as long as its strings and its microphones agree on it.)"""
    full, _, a, b, _ = boards
    root = np.random.default_rng(1).uniform(0.6, 1.7, len(full["mode.freq_hz"]))
    scaled = {n: full[n] * root for n in ("port.weight", "mic.acceleration", "mic.velocity")}
    arrays = {**full.arrays, **scaled, "mode.mass_kg": root**2}
    other = dataclasses.replace(full, arrays=arrays)
    for got, want in (
        (lc.full_board(other), a),
        (lc.live_board(lb.make_live_table(other), FS), b),
    ):
        way = np.where((got.weight * want.weight).sum(axis=0) < 0.0, -1.0, 1.0)
        for name in ("weight", "accel", "vel"):
            x, y = way * getattr(got, name), getattr(want, name)
            # The give modes are roots of what is missing, so a rounding of 1e-16 shows as 1e-8.
            np.testing.assert_allclose(x, y, atol=1e-6 * np.abs(y).max())


def test_a_board_against_itself_has_no_error(boards):
    """All four tests give zero when the full board stands on both sides. For a board without
    microphones the limits on the sound are left out, and the others stay."""
    _, _, full, _, p = boards
    every = lc.verdicts(p, full, full)
    for v in every:
        assert max(v.measured) < 1e-9 and v.passed
    deaf = dataclasses.replace(full, accel=full.accel[:0], vel=full.vel[:0])
    of_sound = ("sound", "microphones", "halo")
    kept = [v.what for v in every if not any(word in v.what for word in of_sound)]
    assert [v.what for v in lc.verdicts(p, deaf, deaf)] == kept and len(kept) == len(every) - 6


def test_one_string_feels_the_whole_board(boards):
    """The errors of single partials, worked out from the whole mobility at their frequencies, the
    full board's spring included."""
    _, _, full, live, p = boards
    decay, pitch = lc.one_string(p, full, live)
    strings = len(full.weight) // 2
    for i in (0, 700, 5000, len(p.key) - 1):
        omega = 2.0 * math.pi * p.freq_hz[i]
        for axis in range(2):
            row = np.array([axis * strings + p.string[i]])
            a, b = (x.mobility(row, omega)[0, 0] for x in (full, live))
            loss = [p.own_per_s[i] + p.pull[i] * y.real for y in (a, b)]
            assert decay[axis, i] == pytest.approx(loss[0] / loss[1] - 1.0, abs=1e-12)
            cents = -1200.0 / math.log(2.0) * p.pull[i] * (b - a).imag / omega
            assert pitch[axis, i] == pytest.approx(cents, abs=1e-12)


def test_an_error_put_in_comes_out(boards):
    """The board's modes 2% too strong at the strings: every partial dies away too soon, and where
    the board takes nearly all of its energy by 1 - 1 / 1.02^2 = 3.9%, nowhere by more. The sound of
    a push is 2% louder, 0.17 dB, at every microphone."""
    _, _, full, _, p = boards
    strong = dataclasses.replace(full, weight=1.02 * full.weight, spring=1.02**2 * full.spring)
    decay, _ = lc.one_string(p, full, strong)
    assert decay.min() == pytest.approx(1.0 / 1.02**2 - 1.0, rel=0.02) and decay.max() < 0.0
    db = lc.levels(p, full, strong)["db"]
    np.testing.assert_allclose(db, 20.0 * math.log10(1.02), atol=1e-9)
    # One microphone too loud shows at that one only, for both directions of the push.
    one = np.array([[1.0], [1.1]])
    loud = dataclasses.replace(full, accel=one * full.accel, vel=one * full.vel)
    db = lc.levels(p, full, loud)["db"]
    np.testing.assert_allclose(db[:, [0, 2]], 0.0, atol=1e-9)
    np.testing.assert_allclose(db[:, [1, 3]], 20.0 * math.log10(1.1), atol=1e-9)


def test_what_other_strings_pick_up(boards):
    """Two strings that share a partial, weakly joined: what gets over grows with the square of the
    mobility between them. A board whose modes answer half as strongly from string to string gives
    others a quarter of the energy, 6 dB less, as long as they lose little of it."""
    _, _, full, _, p = boards
    quiet = dataclasses.replace(p, own_per_s=np.full(len(p.own_per_s), 3.0))
    # Joined so weakly that the way back does not count: a thousandth of the board's motion.
    weak = dataclasses.replace(full, weight=1e-3 * full.weight, spring=1e-6 * full.spring)
    half = dataclasses.replace(full, weight=math.sqrt(0.5) * weak.weight, spring=0.5 * weak.spring)
    freq, more = lc.halo(quiet, weak, half)
    assert len(freq) > 50
    np.testing.assert_allclose(more, 20.0 * math.log10(0.5), atol=1e-3)
    # The same where the spring alone joins the strings.
    still = dataclasses.replace(weak, weight=0.0 * weak.weight)
    _, more = lc.halo(quiet, still, dataclasses.replace(still, spring=0.5 * still.spring))
    np.testing.assert_allclose(more, 20.0 * math.log10(0.5), atol=1e-3)


def test_the_halo_of_one_other_string(monkeypatch):
    """Two keys of one string each, in tune, on a board that only takes, y = g Y = 1 a second. One
    is struck. Its motion is half a motion together, which dies away by 2 y a second, and half one
    against each other, which stays; so the other string holds (1 - e^(-2 y t))^2 / 4 after t. A
    board twice as mobile leaves it 20 log10(1 + e^-2) = 1.10 dB more after a second."""
    monkeypatch.setattr(lc, "HALO_NOTES", (60,))
    sigma = 40.0
    p = lc.Partials(
        *(np.array(x) for x in ([0, 1], [39, 40], [0, 0], [1, 1])),
        *(np.full(2, x) for x in (440.0, 0.0, 2.0 * sigma, 0.3)),
    )
    up_down = np.array([[1.0], [1.0], [0.0], [0.0]])
    boards = (at_resonance(440.0, sigma, w) for w in (up_down, math.sqrt(2.0) * up_down))
    _, more = lc.halo(p, *boards)
    np.testing.assert_allclose(more, 20.0 * math.log10(1.0 + math.exp(-2.0)), rtol=1e-6)


def test_how_strings_hear_each_other(boards, monkeypatch):
    """Weights 2% too large make every mobility 1.02^2 - 1 = 4.04% too large, so test x gives 4.04%
    of each Y_ij, over what the two strings have by themselves; the modes that the boards do not
    share do not count. A string moved to its neighbor's place hears the others wrongly, and only
    its own rows show it."""
    _, _, full, _, _ = boards
    freq, shared = np.array([200.0, 3000.0]), 400
    strong = dataclasses.replace(full, weight=1.02 * full.weight)
    strong.weight[:, shared:] = 0.0
    error = lc.between_strings(full, strong, shared, freq)
    g = full.weight[:, :shared]
    for f, got in zip(freq, error, strict=True):
        y = (g * full.answer(np.array([2.0 * math.pi * f]))[0, :shared]) @ g.T
        own = np.sqrt(y.diagonal().real)
        np.testing.assert_allclose(got, 0.0404 * np.abs(y) / np.outer(own, own), rtol=1e-9)
    moved = dataclasses.replace(full, weight=full.weight.copy())
    moved.weight[100] = full.weight[101]
    error = np.array(lc.between_strings(full, moved, shared, freq))
    others = np.arange(len(g)) != 100
    assert error[:, 100].max() > 0.01 and not error[:, others][:, :, others].any()
    v = lc.hear_each_other(full, full, shared, 10000.0)
    assert v.measured == pytest.approx((-300.0,) * 3) and v.passed
    # Strings whose lowest partial lies above a frequency do not count at it.
    lowest = np.where(others, 50.0, 1e4)
    left = lc.between_strings(full, moved, shared, freq, lowest)
    assert [len(e) for e in left] == [len(g) - 1] * len(freq)
    assert not np.array(left).any()

    # The verdict is taken over all pairs at the frequencies below the split, and in decibels.
    asked = []
    pairs = np.array([1e-3] * 60 + [1e-1] * 39 + [2.0])  # of 100, 99 are 0.1 or less
    monkeypatch.setattr(lc, "between_strings", lambda *a: asked.append((a[2], a[3])) or pairs)
    v = lc.hear_each_other(full, full, shared, 4000.0)
    assert asked[0][0] == shared and list(asked[0][1]) == [60, 110, 220, 440, 880, 1500, 2500]
    assert v.measured == pytest.approx((-60.0, -20.0, 20.0 * math.log10(2.0))) and not v.passed


# ==================================================================================================
# The verdicts and the command
# ==================================================================================================


def test_a_verdict():
    """At the limit is within it; what never falls (infinite) or cannot be said (nan) is not."""
    assert lc.Verdict("x", "%", (1.0, 5.0), (1.0, 5.0)).passed
    for bad in ((1.0, 5.1), (0.0, math.inf), (math.nan, 0.0)):
        assert not lc.Verdict("x", "%", bad, (1.0, 5.0)).passed


def test_the_command(boards, tmp_path, capsys):
    """It prints a line for each of the 17 limits of ADR-0012 and one for test x, and says by its
    status whether all are kept; a live table of another board is refused."""
    full, live, *_ = boards
    a, b = tmp_path / "full.bdsmt", tmp_path / "live.bdsmt"
    mode_table.write(a, full)
    mode_table.write(b, live)
    status = lc.main([str(a), str(b)])
    lines = capsys.readouterr().out.splitlines()
    missed = sum(line.startswith("MISSED") for line in lines)
    assert len(lines) == 19 and status == (1 if missed else 0)
    assert lines[-1].startswith("every limit" if not missed else f"{missed} of 18")

    mode_table.write(a, dataclasses.replace(full, recipe={"made": "otherwise"}))
    assert lc.main([str(a), str(b)]) == 1 and "was not made from" in capsys.readouterr().out
