# -- Analysis / Live board check: does the live soundboard come close enough to the full one? ------
# OBJECT:    ADR-0012's tests 1 to 4, computed from the two tables without rendering a note: how
#            fast every partial of every string dies away and how it is tuned, how a key's strings
#            die away together, how loud each string is at the microphones, and how much of it other
#            strings pick up under the pedal; besides these, how well any string hears any other;
#            and the command that holds all of it against the limits.
# INVARIANT: the live board is taken as the engine steps it at one sample rate, and read from its
#            table alone; the full one as its table describes it, not stepped.
# ENFORCED:  test: tests/python/test_live_board_check.py.
# SEE:       ADR-0012 section 9 (the limits) and section 4 (what was measured on five tables);
#            bdsmtools/fem/live_board.py (the table under test); ADR-0005 (how a mode is stepped).
"""Holds a live soundboard's table against the full board's (ADR-0012, section 9, tests 1 to 4, and
the note at the end of its 3.2).

    uv run python -m bdsmtools.analysis.live_board_check FULL.bdsmt LIVE.bdsmt [--fs HZ]

prints every limit with what was measured, and ends with status 1 if one of them is missed. It takes
some ten seconds.

A mode as the engine steps it
-----------------------------
The engine moves a mode from sample to sample by the trapezoidal rule. Its poles are put where the
real mode has them, and its weights are multiplied by a factor a that makes its resonance as high as
the real one's (ADR-0005). Seen from outside, such a mode is an ordinary one on a bent scale of
frequency. At the frequency w its velocity for a unit force is

    h(w) = a^2 j W / (W_n^2 - W^2 + j D_n W),    W = (2 / T) tan(w T / 2),

    T        the time from sample to sample [s]
    W_n^2    the stepped mode's stiffness, D_n its damping, both for 1 kg [1/s^2, 1/s]
    a^2      1 + (T W_n / 2)^2

So a board needs no rendering: what a string feels of it is a sum of such terms, the *mobility*

    Y_ij(w) = sum_n g_in g_jn h_n(w)      [m/s per N],

the velocity of string i's place for a force at string j's.

What it is held against
-----------------------
The full board, as its table describes it: modes that nothing steps (T = 0, so W = w and a = 1), and
a spring C for all that they leave out of the board's give at rest, which adds j w C_ij. The engine
steps the full board too, and so has an error of its own: at 48 kHz a stepped mode of 20 kHz gives
way at rest 84% more than the real one, more than the spring can take back. On ADR-0012's table MA7
that changes the 60 dB times of C6 to C8 by 1.9% (median) and 4.8% (95 of 100 are within it), more
than the live board's 0.8 and 4.0%. Held against the stepped full board, a live board would be asked
to repeat that error.

What a string makes of it
-------------------------
Partial n of a string pulls at its end. If the end gives way with the mobility Y, the partial dies
away faster by g Re Y and is lowered by g Im Y, where

    g = F^2 / (2 m w^2)     [N/m],

F the force with which the partial pulls at the end for each meter of its coordinate, the part of
the string's stiffness included, and m its mass; both are the engine's own (string_modes.hpp). On a
plain string g = (T_s / L) (1 + B n^2), with the tension T_s, the length L and the inharmonicity B.
The strings of a key, tuned a cent or so apart, and both directions of each, are coupled through the
off-diagonal terms. Their amplitudes c(t) follow

    dc/dt = j A c,    A = diag(detuning + j own decay) + j g Y(w),

at most six numbers, whose motions are found from the eigenvectors of A.

The four tests, and one more
----------------------------
1, 2  One string at a time: the decay time and the pitch of every partial below 16 kHz.
3     After a blow: all strings of a key are set going together, a twentieth of it sideways.
      Compared are the times until the energy in them has fallen by 20, 40 and 60 dB, and until the
      sound at each microphone has fallen by 10 dB (counting what is still to come, so that a beat
      does not pass for the end).
4     The level of each string at each microphone in every third of an octave; and the halo: with
      the pedal down, one key is set going, and after a second the energy in all other keys'
      strings is compared.
x     How well any string hears any other: the error of Y_ij for every two strings and directions,
      as a part of sqrt(Re Y_ii Re Y_jj), at a dozen frequencies, for the modes that both boards
      share. The other four look at a string and its own key, or at a sum over all others. A piano
      whose strings no longer answer each other as they should can pass them, and one hears it. The
      live board must be as good here as it was in the form in which it was accepted.

A pair such as 1 / 5% means: the median of the errors within 1%, 95 of 100 within 5%. A third
number is the worst of all.
"""

from __future__ import annotations

import abc
import argparse
import math
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.fem import mode_table
from bdsmtools.fem.live_board import AXES, KEYS, LOWEST_NOTE
from bdsmtools.fem.mode_table import ModeTable

GIVE_AT = 0.449  # where the live board's give modes lie, as a part of the sample rate
GIVE_DECAY_PER_S = math.log(1000.0) / 0.010  # they fall by 60 dB in 10 ms
GIVE_MODES = 2  # for each key and direction
BANDS_HZ = ((0.0, 2e3), (2e3, 5e3), (5e3, 8e3), (8e3, 1e4), (1e4, 1.6e4))
TOP_KEYS = 63  # C6 to C8 are keys 63 to 87
# Test x: the frequencies it looks at, and how large the errors may be [dB]: median, 95 of 100,
# worst. The points on a curve, with which ADR-0012 was accepted, come to -49.7, -28.8 and 4.6 on
# the full board's table of 25 December 2026.
BETWEEN_HZ = np.array([60, 110, 220, 440, 880, 1500, 2500, 4000, 5500, 7000, 8500, 9900], float)
BETWEEN_LIMIT_DB = (-49.0, -28.0, 5.0)


# ==================================================================================================
# The two boards
# ==================================================================================================


class Board(abc.ABC):
    """A board seen from the strings' places, whatever it is made of. A row is one string in one
    direction: all vertical ones, then all across. The tests know no more of a board than this:

        Y_ij(w) = sum over the modes n of  weight[i, n] h_n(w) weight[j, n],  plus what lies beside
                  them (a spring, say)."""

    weight: np.ndarray  # (rows, modes) for modal masses of 1 kg

    @abc.abstractmethod
    def answer(self, omega: np.ndarray) -> np.ndarray:
        """h(w): one row for each frequency [rad/s], one column for each mode [m/s per N, for
        1 kg]."""

    @abc.abstractmethod
    def beside(self, a: Any, b: Any, omega: np.ndarray) -> np.ndarray | float:
        """What the board gives between the rows a and b beside its modes [m/s per N]; the three
        are arrays or numbers that fit together."""

    @abc.abstractmethod
    def heard(self, omega: np.ndarray) -> list[np.ndarray]:
        """For each microphone the pressure that each mode makes there under a unit force, for 1 kg
        and before the weights: (frequencies, modes) [Pa/N]."""

    def heard_beside(self, rows: np.ndarray, omega: np.ndarray) -> np.ndarray | float:
        """The pressure that a unit force on each of these rows makes at each microphone beside the
        modes: (microphones, rows) [Pa/N]. omega: one frequency for every row, or one for all."""
        return 0.0

    def mobility(self, rows: np.ndarray, omega: float) -> np.ndarray:
        """Y between these rows at one frequency."""
        g = self.weight[rows]
        y = (g * self.answer(np.array([omega]))[0]) @ g.T
        return y + self.beside(rows[:, None], rows, np.array(omega))

    def sound(self, rows: np.ndarray, omega: float) -> np.ndarray:
        """The pressure at each microphone for a unit force at each row [Pa/N]; no rows for a board
        without microphones."""
        at = np.array([omega])
        heard = self.heard(at)
        if not heard:
            return np.zeros((0, len(rows)))
        return np.concatenate(heard) @ self.weight[rows].T + self.heard_beside(rows, at)


@dataclass(frozen=True)
class ModalBoard(Board):
    """A board of modes and perhaps a spring, stepped or not."""

    period_s: float  # from sample to sample; 0 for one that is not stepped
    stiffness: np.ndarray  # W_n^2 of the overview
    damping: np.ndarray  # D_n
    boost: np.ndarray  # a^2
    weight: np.ndarray  # (rows, modes) for modal masses of 1 kg
    spring: np.ndarray | None  # (rows, rows) [m/N], or none
    accel: np.ndarray  # (microphones, modes) [Pa s^2/m]
    vel: np.ndarray  # (microphones, modes) [Pa s/m]

    def bent(self, omega: np.ndarray) -> np.ndarray:
        """W of the overview: where the trapezoidal rule puts the frequency omega [rad/s]."""
        if self.period_s == 0.0:
            return omega
        return 2.0 / self.period_s * np.tan(0.5 * omega * self.period_s)

    def answer(self, omega: np.ndarray) -> np.ndarray:
        """h(w) of Board, by the overview's formula."""
        w = self.bent(np.atleast_1d(omega))[:, None]
        return self.boost * 1j * w / (self.stiffness - w * w + 1j * self.damping * w)

    def beside(self, a: Any, b: Any, omega: np.ndarray) -> np.ndarray | float:
        """The spring."""
        return 0.0 if self.spring is None else 1j * self.bent(omega) * self.spring[a, b]

    def heard(self, omega: np.ndarray) -> list[np.ndarray]:
        """What the table says of the modes' accelerations and speeds."""
        answer, w = self.answer(omega), omega[:, None]
        return [answer * (1j * w * a + v) for a, v in zip(self.accel, self.vel, strict=True)]


def step(freq_hz: np.ndarray, decay_per_s: np.ndarray, fs: float) -> tuple[np.ndarray, ...]:
    """W_n^2, D_n and a^2 of modes stepped at fs: the poles put on the real ones, exp((-sigma +/- j
    omega_d) T), and mapped back through the trapezoidal rule."""
    omega = 2.0 * math.pi * freq_hz
    pole = np.exp((-decay_per_s + 1j * np.sqrt(omega**2 - decay_per_s**2 + 0j)) / fs)
    s = 2.0 * fs * (pole - 1.0) / (pole + 1.0)
    stiffness = np.abs(s) ** 2
    return stiffness, -2.0 * s.real, 1.0 + stiffness / (4.0 * fs * fs)


def _without_negative(a: np.ndarray) -> np.ndarray:
    """The nearest symmetric matrix without negative eigenvalues: a spring cannot push back."""
    values, vectors = np.linalg.eigh(0.5 * (a + a.T))
    return (vectors * np.maximum(values, 0.0)) @ vectors.T


def _give(weight: np.ndarray, boost: np.ndarray, stiffness: np.ndarray) -> np.ndarray:
    """How far places give way to a slow push through these modes [m/N]."""
    return (weight * (boost / stiffness)) @ weight.T


def full_board(full: ModeTable, axes: int = AXES) -> ModalBoard:
    """The full board as its table describes it: all modes, not stepped, and the spring for what
    they leave out of its give at rest. axes: the directions whose rows are wanted; the tests here
    know two."""
    scale = 1.0 / np.sqrt(full["mode.mass_kg"])
    weight = full["port.weight"][: axes * len(full["string.note"])] * scale
    stiffness = (2.0 * math.pi * full["mode.freq_hz"]) ** 2
    boost = np.ones(len(stiffness))
    n = len(weight)
    return ModalBoard(
        0.0,
        stiffness,
        2.0 * full["mode.decay_per_s"],
        boost,
        weight,
        full["port.compliance"][:n, :n] - _give(weight, boost, stiffness),
        full["mic.acceleration"] * scale,
        full["mic.velocity"] * scale,
    )


def _four_points(live: ModeTable) -> np.ndarray:
    """What each string reads of the points, a full matrix from the table's four columns and four
    weights for each string: (rows, points)."""
    which = live["string.point"]
    out = np.zeros((len(which), len(live["point.bridge"])))
    np.add.at(out, (np.arange(len(which))[:, None], which), live["string.point_weight"])
    return out


def live_board(live: ModeTable, fs: float) -> ModalBoard:
    """The live board, as the engine will make it from its table: the modes below the split through
    their band's patterns, the shared rows and the points, then for each key and direction its own
    modes, and the give modes, which carry what is still missing of `key.give_above`
    (live_board.py's overview)."""
    note = live["string.note"]
    strings, kept = len(note), len(live["mode.freq_hz"])
    slices = len(live["own.freq_hz"])
    each = slices + GIVE_MODES  # modes for one key and direction
    rows = _four_points(live) @ live["point.row_weight"]
    parts = [
        rows @ live[f"band{b}.row_weight"] @ live[f"band{b}.weight"].T
        for b in range(len(live["band.patterns"]))
    ]
    below = np.concatenate(parts, axis=1) / np.sqrt(live["mode.mass_kg"])
    stiffness, damping, boost = step(live["mode.freq_hz"], live["mode.decay_per_s"], fs)
    # The stepped modes give a little more at rest than the real ones, which the table counts with.
    more = boost / stiffness - 1.0 / (2.0 * math.pi * live["mode.freq_hz"]) ** 2
    own = step(live["own.freq_hz"], live["own.decay_per_s"], fs)
    last = step(np.array([GIVE_AT * fs]), np.array([GIVE_DECAY_PER_S]), fs)

    groups = AXES * KEYS
    weight = np.zeros((AXES * strings, kept + groups * each))
    weight[:, :kept] = below
    for axis in range(AXES):
        for k in range(KEYS):
            of_key = axis * strings + np.flatnonzero(note == LOWEST_NOTE + k)
            at = kept + (axis * KEYS + k) * each
            mine = live["own.weight"][of_key]
            weight[of_key, at : at + slices] = mine
            u = len(of_key)
            missing = _without_negative(
                live["key.give_above"][axis * KEYS + k].reshape(3, 3)[:u, :u]
                - (below[of_key] * more) @ below[of_key].T
                - _give(mine, own[2], own[0])
            )
            # The largest directions of the missing give, each carried by one mode.
            values, vectors = np.linalg.eigh(missing)
            take = min(GIVE_MODES, u)
            size = np.sqrt(np.maximum(values[::-1][:take], 0.0) * last[0][0] / last[2][0])
            weight[of_key, at + slices : at + slices + take] = vectors[:, ::-1][:, :take] * size

    def with_own(modes: np.ndarray, slice_: np.ndarray, give: np.ndarray) -> np.ndarray:
        """One number per mode for all of them: the kept ones, then every key's."""
        return np.concatenate([modes, np.tile(np.concatenate([slice_, give]), groups)])

    give = np.ones(GIVE_MODES)
    mics = len(live["mic.acceleration"])
    accel = np.zeros((mics, weight.shape[1]))
    vel = np.zeros_like(accel)
    scale = 1.0 / np.sqrt(live["mode.mass_kg"])
    accel[:, :kept] = live["mic.acceleration"] * scale
    vel[:, :kept] = live["mic.velocity"] * scale
    own_mic = live["own.mic_acceleration"].reshape(mics, groups, slices)
    accel[:, kept:].reshape(mics, groups, each)[:, :, :slices] = own_mic  # give modes are silent
    return ModalBoard(
        1.0 / fs,
        with_own(stiffness, own[0], last[0][0] * give),
        with_own(damping, own[1], last[1][0] * give),
        with_own(boost, own[2], last[2][0] * give),
        weight,
        None,
        accel,
        vel,
    )


# ==================================================================================================
# The strings
# ==================================================================================================


@dataclass(frozen=True)
class Partials:
    """Every partial of every string below 16 kHz, one entry each, string by string."""

    string: np.ndarray  # the string's row in the tables
    key: np.ndarray  # 0 = A0
    unison: np.ndarray
    number: np.ndarray  # n, from 1
    freq_hz: np.ndarray  # with both ends held still, tuned as the engine tunes it
    own_per_s: np.ndarray  # the decay it would have between two rigid ends
    pull: np.ndarray  # g of the overview [N/m]
    across_cents: np.ndarray  # how much higher its sideways motion is tuned


def engine_strings(table: ModeTable, fs: float = 48000.0, piano: Any = None) -> Partials:
    """The strings of a piano (a `bdsmcore.PianoSpec`; the engine's default one if none is given),
    matched to the table's by key and unison: every partial that a string keeps at the rate fs, with
    the pitch, the loss and the pull on the bridge that the engine gives it (bdsmcore's
    `StringPhysics.partial`; a wound string's bare ends and what makes the strings of one key unlike
    are in it).

    Raises ValueError for a table that was made for other strings."""
    import bdsmcore

    spec = piano or bdsmcore.default_piano_spec(fs)
    rows = []
    for k in range(KEYS):
        key = spec.keys[k].key
        mine = np.flatnonzero(table["string.note"] == LOWEST_NOTE + k)
        if len(mine) != key.unison:
            raise ValueError(
                f"note {LOWEST_NOTE + k} has {len(mine)} strings in the table, "
                f"{key.unison} in the piano"
            )
        strings, cents = key.strings, key.detune_cents
        for u, i in enumerate(mine):
            s = strings[u]
            partials = [s.partial(n) for n in range(1, s.mode_count(fs) + 1)]
            f = np.array([p.freq_hz for p in partials]) * 2.0 ** (cents[u] / 1200.0)
            own = np.array([p.decay_per_s for p in partials])
            # g of the overview: the pull per meter of the partial's coordinate, F = boundary w^2,
            # squared, over 2 m w^2.
            boundary = np.array([p.boundary_kg for p in partials])
            mass = np.array([p.mass_kg for p in partials])
            pull = (boundary * 2.0 * math.pi * f) ** 2 / (2.0 * mass)
            same = np.ones(len(f))
            across = key.polarization_detune_cents * same
            number = np.arange(1, len(f) + 1)
            rows.append(np.stack([i * same, k * same, u * same, number, f, own, pull, across]))
    a = np.concatenate(rows, axis=1)
    return Partials(*(a[r].astype(int) for r in range(4)), *a[4:])


# ==================================================================================================
# The tests
# ==================================================================================================


def one_string(p: Partials, full: Board, live: Board) -> tuple[np.ndarray, ...]:
    """Tests 1 and 2: the relative error of every partial's decay time, and of its pitch [cents].
    Two rows each, vertical and across."""
    strings = len(full.weight) // AXES
    decay = np.empty((AXES, len(p.freq_hz)))
    pitch = np.empty_like(decay)
    for i in range(strings):
        at = np.flatnonzero(p.string == i)
        omega = 2.0 * math.pi * p.freq_hz[at]
        answers = [(b, b.answer(omega)) for b in (full, live)]
        for axis in range(AXES):
            r = axis * strings + i
            y = [h @ b.weight[r] ** 2 + b.beside(r, r, omega) for b, h in answers]
            rate = [p.own_per_s[at] + p.pull[at] * v.real for v in y]
            decay[axis, at] = rate[0] / rate[1] - 1.0
            lower = p.pull[at] * (y[1] - y[0]).imag / omega
            pitch[axis, at] = -lower * 1200.0 / math.log(2.0)
    return decay, pitch


def _time_to_fall(energy: np.ndarray, time_s: np.ndarray, db: float) -> float:
    """When a falling curve first lies db below its start, read off between two samples of its
    logarithm; infinite if it does not."""
    level = 10.0 * np.log10(np.maximum(energy / energy[0], 1e-300)) + db
    after = np.flatnonzero(level < 0.0)
    if not len(after):
        return math.inf
    b = after[0]
    part = level[b - 1] / (level[b - 1] - level[b])
    return float(time_s[b - 1] + (time_s[b] - time_s[b - 1]) * part)


def _coupling(
    omega: float,
    cents: np.ndarray,
    own_per_s: float | np.ndarray,
    pull: float | np.ndarray,
    y: np.ndarray,
) -> np.ndarray:
    """A of the overview, for motions tuned `cents` from the frequency omega [rad/s]."""
    detuning = omega * (2.0 ** (cents / 1200.0) - 1.0)
    return np.diag(detuning + 1j * own_per_s) + 1j * pull * y


def after_a_blow(p: Partials, full: Board, live: Board) -> dict[str, np.ndarray]:
    """Test 3, for at most 24 partials of every key with two or three strings, spread evenly over
    their logarithm: `key`, `freq_hz`, and the relative errors of the times: `energy` (partials, 3)
    for 20, 40 and 60 dB, `sound` (partials, microphones) for the first 10 dB."""
    strings = len(full.weight) // AXES
    out: dict[str, list[Any]] = {"key": [], "freq_hz": [], "energy": [], "sound": []}
    for k in range(KEYS):
        mine = np.unique(p.string[p.key == k])
        u = len(mine)
        if u < 2:
            continue
        # One row for each string of the key, one column for each partial that all of them have.
        partials = [np.flatnonzero(p.string == i) for i in mine]
        shared = min(len(x) for x in partials)
        at = np.stack([x[:shared] for x in partials])
        if shared > 24:
            at = at[:, np.unique(np.geomspace(1, shared, 24).astype(int)) - 1]
        rows = np.concatenate([mine, mine + strings])
        start = np.concatenate([np.ones(u), 0.05 * np.ones(u)])
        for each in at.T:
            i = each[0]  # the first string's partial, from which the others' tuning is counted
            omega = 2.0 * math.pi * p.freq_hz[i]
            cents = 1200.0 * np.log2(p.freq_hz[each] / p.freq_hz[i])
            cents = np.concatenate([cents, cents + p.across_cents[each]])
            curves = []
            for board in (full, live):
                y = board.mobility(rows, omega)
                a = _coupling(omega, cents, p.own_per_s[i], p.pull[i], y)
                values, vectors = np.linalg.eig(a)
                share = np.linalg.solve(vectors, start)
                if board is full:  # four times as long as its slowest motion needs for 60 dB
                    time_s = np.linspace(0.0, 30.0 / values.imag.min(), 8000)
                c = vectors @ (share[:, None] * np.exp(1j * values[:, None] * time_s))
                heard = np.abs(board.sound(rows, omega) @ c) ** 2
                to_come = np.cumsum(heard[:, ::-1], axis=1)[:, ::-1]
                curves.append(((np.abs(c) ** 2).sum(axis=0), to_come))
            (e0, s0), (e1, s1) = curves

            def error(a: np.ndarray, b: np.ndarray, db: float, t: np.ndarray = time_s) -> float:
                return _time_to_fall(b, t, db) / _time_to_fall(a, t, db) - 1.0

            out["key"].append(k)
            out["freq_hz"].append(p.freq_hz[i])
            out["energy"].append([error(e0, e1, db) for db in (20.0, 40.0, 60.0)])
            out["sound"].append([error(a, b, 10.0) for a, b in zip(s0, s1, strict=True)])
    return {name: np.array(v) for name, v in out.items()}


def levels(p: Partials, full: Board, live: Board) -> dict[str, np.ndarray]:
    """Test 4, first half: for each key, each third of an octave that holds a partial of it, each
    direction and microphone, the level of the live board over the full one's [dB]. The first string
    of a key stands for all; each of its partials pushes with the same force."""
    strings = len(full.weight) // AXES
    first = np.flatnonzero(p.unison == 0)
    omega = 2.0 * math.pi * p.freq_hz[first]
    power = []
    for board in (full, live):
        each = []
        for a in range(0, len(first), 256):  # 256 partials at a time, for the memory
            q = slice(a, a + 256)
            heard, sent = board.heard(omega[q]), []
            for axis in range(AXES):
                rows = axis * strings + p.string[first[q]]
                modes = [(h * board.weight[rows]).sum(axis=1) for h in heard]
                sent.append(np.reshape(modes, (-1, len(rows))) + board.heard_beside(rows, omega[q]))
            each.append(np.abs(np.array(sent)) ** 2)  # axis, microphone, partial
        power.append(np.concatenate(each, axis=2))
    # Thirds of an octave around 125 Hz times a power of 2^(1/3).
    third = np.round(3.0 * np.log2(p.freq_hz[first] / 125.0)).astype(int)
    out: dict[str, list[Any]] = {"key": [], "freq_hz": [], "db": []}
    for key, number in sorted(set(zip(p.key[first].tolist(), third.tolist(), strict=True))):
        here = (p.key[first] == key) & (third == number)
        a, b = (x[:, :, here].sum(axis=2).ravel() for x in power)
        out["key"].append(key)
        out["freq_hz"].append(125.0 * 2.0 ** (number / 3.0))
        out["db"].append(10.0 * np.log10(b / a))
    return {name: np.array(v) for name, v in out.items()}


# The keys that are struck for the halo: C2 to C7, more of them where keys share many partials.
HALO_NOTES = (36, 43, 48, 55, 60, 64, 67, 72, 76, 79, 84, 90, 96)
HALO_PARTIALS = (1, 2, 3, 4, 6, 8, 12, 16)


def halo(
    p: Partials, full: Board, live: Board, after_s: float = 1.0
) -> tuple[np.ndarray, np.ndarray]:
    """Test 4, second half: the struck partials' frequencies, and how much more energy than on the
    full board all other keys' strings hold after that time [dB].

    Every partial of any string within 10 Hz (15 Hz above 1 kHz) of the struck one takes part, in
    both directions: what lies farther away hardly rings along."""
    strings = len(full.weight) // AXES
    freq, more = [], []
    for note in HALO_NOTES:
        k = note - LOWEST_NOTE
        struck = p.string[np.flatnonzero(p.key == k)[0]]
        for n in HALO_PARTIALS:
            i = np.flatnonzero((p.string == struck) & (p.number == n))
            if not len(i) or p.freq_hz[i[0]] > 9900.0:
                continue
            f0 = p.freq_hz[i[0]]
            q = np.flatnonzero(np.abs(p.freq_hz - f0) < (10.0 if f0 < 1000.0 else 15.0))
            rows = np.concatenate([p.string[q], p.string[q] + strings])
            key, number = np.tile(p.key[q], 2), np.tile(p.number[q], 2)
            others = key != k
            if not others.any():
                continue
            f = np.concatenate([p.freq_hz[q], p.freq_hz[q] * 2.0 ** (p.across_cents[q] / 1200.0)])
            omega = 2.0 * math.pi * f
            own, pull = np.tile(p.own_per_s[q], 2), np.tile(p.pull[q], 2)
            start = np.where((key == k) & (number == n), np.where(rows < strings, 1.0, 0.05), 0.0)
            energy = []
            for board in (full, live):
                g = board.weight[rows]
                y = (g * board.answer(omega)) @ g.T  # each row at its own partial's frequency
                y = y + board.beside(rows[:, None], rows, omega[:, None])
                g_ij = np.sqrt(np.outer(pull, pull))
                cents = 1200.0 * np.log2(f / f0)
                a = _coupling(2.0 * math.pi * f0, cents, own, g_ij, 0.5 * (y + y.T))
                values, vectors = np.linalg.eig(a)
                share = np.linalg.solve(vectors, start)
                c = vectors @ (share * np.exp(1j * values * after_s))
                energy.append((np.abs(c[others]) ** 2).sum())
            freq.append(f0)
            more.append(10.0 * math.log10(energy[1] / energy[0]))
    return np.array(freq), np.array(more)


def between_strings(
    full: Board, live: Board, shared: int, freq_hz: np.ndarray, lowest_hz: np.ndarray | None = None
) -> list[np.ndarray]:
    """Test x: the error of the mobility between every two rows, as a part of what each of the two
    has by itself: for each frequency (rows, rows). With lowest_hz, the lowest partial of every row,
    only the rows that have one at or below the frequency.

    Only the first `shared` modes count, those that both boards have, and each answers as on the
    full board, so that nothing is compared but how the strings are tied to them."""
    out = []
    lowest = np.zeros(len(full.weight)) if lowest_hz is None else lowest_hz
    for f, answer in zip(freq_hz, full.answer(2.0 * math.pi * freq_hz)[:, :shared], strict=True):
        ours, its = (b.weight[lowest <= f, :shared] for b in (full, live))
        y, got = (ours * answer) @ ours.T, (its * answer) @ its.T
        alone = np.sqrt(np.diag(y).real)
        out.append(np.abs(got - y) / np.outer(alone, alone))
    return out


# ==================================================================================================
# The limits
# ==================================================================================================


@dataclass(frozen=True)
class Verdict:
    """One line of the report."""

    what: str
    unit: str
    measured: tuple[float, ...]  # one number; median and 95 of 100; or these and the worst
    limit: tuple[float, ...]

    @property
    def passed(self) -> bool:
        """No measured number is above its limit; a number that is none fails."""
        return all(m <= b for m, b in zip(self.measured, self.limit, strict=True))

    def __str__(self) -> str:
        """The line itself."""
        got = " / ".join(f"{x:.2g}" for x in self.measured)
        allowed = " / ".join(f"{x:g}" for x in self.limit)
        word = "ok    " if self.passed else "MISSED"
        return f"{word} {self.what}: {got} {self.unit}, limit {allowed}"


def _pair(x: np.ndarray) -> tuple[float, float]:
    """Median and 95th percentile of the sizes, the latter without interpolation, so that a few
    infinite errors do not spoil it."""
    a = np.abs(x).ravel()
    return float(np.percentile(a, 50)), float(np.percentile(a, 95, method="lower"))


def _worst(pairs: list[tuple[float, float]]) -> tuple[float, float]:
    """The larger of each of the two numbers."""
    return max(a for a, _ in pairs), max(b for _, b in pairs)


def verdicts(p: Partials, full: Board, live: Board) -> list[Verdict]:
    """All four tests with their limits (ADR-0012 9). Where a limit covers several bands, directions
    or microphones, the worst of them counts. The limits on the sound are left out for a board
    without microphones."""
    out = []
    top = p.key >= TOP_KEYS
    decay, pitch = one_string(p, full, live)

    def bands(low: float, high: float) -> list[tuple[float, float]]:
        return [b for b in BANDS_HZ if low <= b[0] and b[1] <= high]

    def inside(f: np.ndarray, band: tuple[float, float]) -> np.ndarray:
        return (f >= band[0]) & (f < band[1])

    whole = np.ones(len(p.key), dtype=bool)
    for keys, name, limits in (
        (whole, "every key", ((1.0, 5.0), (3.0, 10.0), (5.0, 25.0))),
        (top, "C6 to C8", ((2.0, 6.0), (6.0, 12.0), (10.0, 30.0))),
    ):
        for (low, high), limit in zip(
            ((0.0, 8000.0), (8000.0, 10000.0), (10000.0, 16000.0)), limits, strict=True
        ):
            got = _worst(
                [
                    _pair(100.0 * decay[axis, keys & inside(p.freq_hz, b)])
                    for axis in range(AXES)
                    for b in bands(low, high)
                ]
            )
            where = f"{low / 1e3:g} to {high / 1e3:g} kHz, {name}"
            out.append(Verdict(f"1  decay time, {where}", "%", got, limit))
    largest = float(np.abs(pitch[:, p.freq_hz < 10000.0]).max())
    out.append(Verdict("2  pitch below 10 kHz, the largest error", "cent", (largest,), (0.2,)))

    listened = len(full.sound(np.zeros(1, dtype=int), 1000.0)) > 0
    blow = after_a_blow(p, full, live)
    blow_top = blow["key"] >= TOP_KEYS
    blow_all = np.ones(len(blow["key"]), dtype=bool)
    for keys, name, low, high, what, limit in (
        (blow_all, "every key", 0.0, 8000.0, "energy", (1.0, 5.0)),
        (blow_top, "C6 to C8", 0.0, 8000.0, "energy", (1.0, 5.0)),
        (blow_all, "every key", 8000.0, 10000.0, "energy", (2.0, 10.0)),
        (blow_top, "C6 to C8", 8000.0, 10000.0, "energy", (4.0, 15.0)),
        (blow_all, "every key", 0.0, 8000.0, "sound", (1.0, 5.0)),
        (blow_top, "C6 to C8", 0.0, 8000.0, "sound", (2.0, 12.0)),
    ):
        if what == "sound" and not listened:
            continue
        q = keys & (blow["freq_hz"] >= low) & (blow["freq_hz"] < high)
        x = 100.0 * blow[what][q]
        # For the energy the worst of 20, 40 and 60 dB; the sound's microphones count together.
        got = _worst([_pair(x[:, c]) for c in range(3)]) if what == "energy" else _pair(x)
        where = f"{low / 1e3:g} to {high / 1e3:g} kHz, {name}"
        out.append(Verdict(f"3  after a blow, {what}, {where}", "%", got, limit))

    if not listened:
        return out
    level = levels(p, full, live)
    level_top = level["key"] >= TOP_KEYS
    level_all = np.ones(len(level["key"]), dtype=bool)
    for keys, name, low, high, limit in (
        (level_all, "every key", 0.0, 8000.0, (0.5, 2.0)),
        (level_top, "C6 to C8", 0.0, 8000.0, (1.0, 6.0)),
        (level_all, "every key", 8000.0, 10000.0, (1.0, 5.0)),
    ):
        got = _worst(
            [
                _pair(level["db"][keys & inside(level["freq_hz"], b)][:, c])
                for b in bands(low, high)
                for c in range(level["db"].shape[1])
            ]
        )
        where = f"{low / 1e3:g} to {high / 1e3:g} kHz, {name}"
        out.append(Verdict(f"4  level at the microphones, {where}", "dB", got, limit))
    f, more = halo(p, full, live)
    median = float(np.median(np.abs(more[f < 8000.0])))
    out.append(Verdict("4  halo below 8 kHz, the median", "dB", (median,), (0.5,)))
    return out


def hear_each_other(
    full: Board, live: Board, shared: int, split_hz: float, lowest_hz: np.ndarray | None = None
) -> Verdict:
    """Test x with its limits, at the frequencies below the split."""
    at = BETWEEN_HZ[BETWEEN_HZ < split_hz]
    error = np.concatenate([e.ravel() for e in between_strings(full, live, shared, at, lowest_hz)])
    # No error at all is -300 dB, so that the report never says -inf.
    got = tuple(20.0 * math.log10(max(x, 1e-15)) for x in np.percentile(error, (50, 95, 100)))
    return Verdict("x  any string at any other, below the split", "dB", got, BETWEEN_LIMIT_DB)


def compare(
    full: ModeTable, live: ModeTable, fs: float = 48000.0, piano: Any = None
) -> list[Verdict]:
    """The report on a live table and the full one it was made from, for the strings of a piano
    (engine_strings()): the 17 limits of ADR-0012 9 and test x. live_board.py asks for it before a
    table is written."""
    a, b = full_board(full), live_board(live, fs)
    shared, split = len(live["mode.freq_hz"]), float(live["mode.complete_to_hz"][0])
    p = engine_strings(full, fs, piano)
    return [*verdicts(p, a, b), hear_each_other(a, b, shared, split)]


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("full", type=Path, help="the full board's table")
    ap.add_argument("live", type=Path, help="the live board's, made from it")
    ap.add_argument("--fs", type=float, default=48000.0, help="the sample rate [Hz]")
    a = ap.parse_args(argv)
    full, live = mode_table.read(a.full), mode_table.read(a.live)
    if live.recipe.get("full_board") != full.recipe:
        print(f"{a.live} was not made from {a.full}")
        return 1
    lines = compare(full, live, a.fs)
    print(*lines, sep="\n")
    missed = sum(not v.passed for v in lines)
    print("every limit is kept" if not missed else f"{missed} of {len(lines)} limits missed")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
