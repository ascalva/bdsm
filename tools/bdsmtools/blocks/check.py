# -- Blocks / Check: does the full board in blocks come close enough to the full board? ------------
# OBJECT:    the 18 limits of ADR-0012 9, and two more for the lowest octaves, for a block table;
#            for one with rows along the strings most of them once more with the strings along
#            themselves on it, and one for what pushes there; and the command that holds a table
#            against all of these.
# INVARIANT: the block board is read from its table alone, and answers as it is played: lags,
#            patterns, references, anchors and resistances together; nothing is taken from the way
#            it was made; and it is held against the whole board, whatever it leaves out.
# ENFORCED:  test: tests/python/test_blocks.py (the answer to a tone against play.py's, block after
#            block; a laden board against the whole system of equations).
# SEE:       bdsmtools.analysis.live_board_check (the tests and the limits, which are the same for
#            the live board); play.py (what is played); courses.py (references and anchors);
#            ADR-0012 9.
r"""Holds a block table against the full board's.

    uv run python -m bdsmtools.blocks.check WHOLE.bdsmt BLOCKS.bdsmt

prints two lists and ends with status 1 if a limit of the first is missed. It takes two minutes, and
eight for a table with rows along the strings.

The first list holds the blocks against the full board as the engine steps it sample by sample: that
is the board which an offline render plays, and which the blocks take the place of. The second holds
them against the board as its table describes it. The steps themselves are not quite that board: at
48 kHz they already miss two of ADR-0012's limits by a hair (in test 3 a median of 1.3% where 1% is
allowed, and of 2.2% where 2% is). So the second list says how far the engine is from the physics,
and the first how far the blocks are from the engine.

Both lists are for a table with any number of points, whatever its bands. The board that it is held
against always has all its modes, also those that the table has made part of its spring.

Test x counts two strings at a frequency only if both have a partial at or below it. Below its
lowest partial a string hears nothing, and the board's mobility there may be next to nothing too, so
that the smallest error looks large beside it. It looks at the modes that both boards have.

A long tone in blocks
---------------------
The tests ask what a row does when another is pushed by a force exp(j w t): its mean speed over a
sample per newton, the pair whose product is the work. A linear thing that is the same in every
sample answers with a tone. One that is only the same in every block answers with the tone and, very
faintly, with others 1500 Hz apart; what counts for a partial is its own. So with t(k) = exp(j w k
T), k = 0 .. 31, the answer is

    h(w) = 1/32 * sum over k of  conj(t(k)) * (the mean speed in sample k),

where everything turns by z = exp(j w 32 T) from one block to the next. The mean speeds are a sum of
what the 33 speeds at the edges say, of the jump J with which a block begins and of the bump that
closes the gap X (courses.py). J and X are made of the speeds and places themselves, so that in the
end

    h = sum over the edges j of  edge(j) * v(j)  +  place * (the place at the block's start)

with 34 numbers that depend on w alone. The speeds v(j) come from four sources: the states xi at the
block's start, through the patterns; the forces of the same block, through the lags; and the two
references. `_Tones` says, for some frequencies, by what each source is to be multiplied; also for
the microphones, which hear the modes as they are, without J and X, and the modes that are part of
the spring by the mode of its step that each row's force pushes alone.

Modes and the rest
------------------
A mode's own answer is put together from its state, from its `mode.course` and from what the
references stand for. The rows get more than the modes: `point.lags`, `.rest` and `.swing` have the
spring and all resistances in them. `beside` is therefore what the table's matrices say less what
the modes say of them, lag by lag. If a table's matrices did not belong to its modes, it would show
here.

With the strings along themselves
---------------------------------
If a table has rows along the strings, each string that is there along itself (strings.py) hangs on
its row whatever is played, and holds the bridge. `Laden` is a board with all of them on it. With A
for their rows, Y the board's mobility and Z the impedances of the strings along themselves, a force
f on A leaves (1 + Z Y_AA)^-1 f of itself for the board, so that

    between two other rows    Y'_ab = Y_ab - Y_aA (1 + Z Y_AA)^-1 Z Y_Ab,

and what a microphone hears of a row changes in the same way. Such a board is a Board like any
other, and goes through the same tests against the full board that is laden as well: a dozen
partials of each string and all below 200 Hz, for each frequency costs a system of 114 equations.
Test x is not among them, as it looks at nothing but the modes.

What pushes along itself is a string that is struck hard, up to some 6 kHz (ADR-0009). So there is
one more test: the level of a push on each of these rows at every microphone, by thirds of an octave
from 125 Hz to 8 kHz, for the keys up to C4.

What few points along the strings get wrong
-------------------------------------------
24 points along two bridges cannot follow waves shorter than some 25 cm, and those begin at 2 kHz.
Below that a laden table is as good as any. Above it the strings along themselves hold the bridge in
places that are a little off, and what gives way across there does so a little otherwise. On both
grands a partial across dies away by up to a fifth faster or slower than it should (95 of 100 in the
worst band below 8 kHz are closer than that, half of them within 5 %), its pitch is off by a third
of a cent at most, and its level at one microphone by 2 dB, or 9 in the worst of 20 cases. For
comparison: if the strings along themselves were left out, half of the partials there would die away
by 7 % otherwise, and one in twenty by a quarter and more. A hammer moves the strings up and down,
and there the errors are small: after a blow the energy of a key falls as it should, within 2 %.

So four of the tests have wider limits for a laden board (`LADEN_WIDER`). Nobody asked for these
numbers: they are what 24 points come to on both grands, and a little more. With a third more
points, 32, the errors between 2 and 5 kHz would be a third on the Steinway B and half on the
concert grand.
"""

from __future__ import annotations

import argparse
import dataclasses
import math
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.analysis import live_board_check as limits
from bdsmtools.analysis.live_board_check import Board, ModalBoard, Partials, Verdict
from bdsmtools.blocks.courses import BUMP, EDGE_SWING, MEAN, SWING, K
from bdsmtools.blocks.play import ears_of
from bdsmtools.blocks.stepped import SteppedBoard, Steps, stepped_board
from bdsmtools.blocks.strings import String, along_itself, piano_of
from bdsmtools.blocks.table import MOST, axes_of, from_table, read_both
from bdsmtools.fem.live_board import AXES, LOWEST_NOTE
from bdsmtools.fem.mode_table import ModeTable

LOW_HZ = 200.0  # the partials that test + looks at
LOWEST_KEYS = 8  # and the fundamentals: A0 to E1
FEW = 12  # partials of a string that the tests look at on a laden board, and all below LOW_HZ
REMEMBERED = 64  # frequencies for which a laden board keeps what it has worked out
# The test of what pushes along the strings: thirds of an octave around 1 kHz times a power of
# 2^(1/3), at how many frequencies each, for which keys, and what it allows [dB].
THIRDS = range(-9, 10)
IN_A_THIRD = 12
PUSHING_TO_NOTE = 60
PUSH_LIMIT_DB = (1.0, 4.0)
# By how much wider a laden board's limits are, by how the test's line begins (the overview).
LADEN_WIDER = {"1": 6.0, "2": 2.0, "3": 2.5, "4  level": 6.0}

# ==================================================================================================
# The two boards
# ==================================================================================================


@dataclass(frozen=True)
class SteppedModes(ModalBoard):
    """The full board as the engine steps it sample by sample (stepped.py)."""

    spring_step: tuple[float, float]  # W^2 and D of the one step that the spring's modes have
    row_accel: np.ndarray  # (microphones, rows) SteppedBoard.row_acceleration
    row_vel: np.ndarray

    def _spring(self, omega: np.ndarray) -> np.ndarray:
        """What one mode of the spring, of 1 kg, answers."""
        w = self.bent(omega)
        stiffness, damping = self.spring_step
        return 1j * w / (stiffness - w * w + 1j * damping * w)

    def beside(self, a: Any, b: Any, omega: np.ndarray) -> np.ndarray | float:
        """The spring: `spring` has the products of its modes' weights."""
        return self._spring(omega) * self.spring[a, b]

    def heard_beside(self, rows: np.ndarray, omega: np.ndarray) -> np.ndarray | float:
        """The modes that `stepped.below` made part of the spring; nothing on a board that has all
        of them."""
        read = 1j * self.bent(omega) * self.row_accel[:, rows] + self.row_vel[:, rows]
        return self._spring(omega) * read

    def heard(self, omega: np.ndarray) -> list[np.ndarray]:
        """A microphone gets (v+ - v) / T and (v+ + v) / 2, whose quotient is j W."""
        answer, w = self.answer(omega), self.bent(omega)[:, None]
        return [answer * (1j * w * a + v) for a, v in zip(self.accel, self.vel, strict=True)]


def as_stepped(s: SteppedBoard) -> SteppedModes:
    """The stepped board for the tests, its weights brought to the table's level."""

    def stiffness_and_damping(x: Steps) -> tuple[np.ndarray, np.ndarray]:
        return x.stiffness_n_m / x.mass_kg, x.delta / (x.y0 * x.mass_kg)

    stiffness, damping = stiffness_and_damping(s.modes)
    of_spring = stiffness_and_damping(s.spring_step)
    return SteppedModes(
        period_s=1.0 / s.rate_hz,
        stiffness=stiffness,
        damping=damping,
        boost=s.level**2,
        weight=s.weight / s.level,
        spring=s.spring_weights,
        accel=s.mic_acceleration / s.level,
        vel=s.mic_velocity / s.level,
        spring_step=(float(of_spring[0][0]), float(of_spring[1][0])),
        row_accel=s.row_acceleration,
        row_vel=s.row_velocity,
    )


class _Tones:
    """How long tones of these frequencies meet the blocks (the overview): F frequencies."""

    def __init__(self, omega: np.ndarray, T: float) -> None:
        """omega: (F,) [rad/s]; T: the time of a sample."""
        tone = np.exp(1j * T * np.outer(omega, np.arange(K)))
        self.T, self.back = T, tone.conj() / K
        self.early = np.exp(-1j * K * T * omega)[:, None]  # what a block before was like
        self.turn = 1.0 / self.early  # (F, 1) z
        # What the references hold of the block before, and what they leave of the force.
        self.phi = self.early * tone.mean(axis=1)[:, None]
        self.sigma = self.early * (tone @ SWING)[:, None] / K
        self.left = tone - self.phi - self.sigma * SWING  # (F, K)

    def work(self) -> tuple[np.ndarray, np.ndarray]:
        """What the strings meet: the mean speeds of the rows, anchors and all; as `read` gives
        it."""
        # The rows begin a block at the speed of their own, J off the modes', and the first d takes
        # J back: so J counts by -1/2 in the first sample. X counts by its bump. J is the speed at
        # the first edge less that at the last edge of the block before; X the place at the start
        # less the one at the start before, the way in between and T / 2 of J.
        gap = self.back @ (MEAN @ BUMP)[:, None] / self.T
        jump = -0.5 * self.back[:, :1] + 0.5 * self.T * gap
        edge = self.back @ MEAN - gap * self.early * self.T * MEAN.sum(axis=0)
        edge[:, :1] += jump
        edge[:, K:] -= jump * self.early
        return self.read(edge, gap * (1.0 - self.early))

    def read(self, edge: np.ndarray, place: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """For a reading that takes `edge` (F, K + 1) of the speeds at the edges and `place` (F, 1)
        of the place at the start, by what it takes the sources: `seen` (F, K + 2), what the states
        show, in the order of `band.time_out`'s rows; `beside` (F, K + 2), the speeds l + 1 samples
        after a force, the place under a steady one, the speed under a swinging one."""
        seen = np.hstack([edge, place * K * self.T])
        near = [(edge[:, 1 + k :] * self.left[:, : K - k]).sum(axis=1) for k in range(K)]
        still = [(self.phi * place)[:, 0], self.sigma[:, 0] * (edge @ EDGE_SWING)]
        return seen, np.stack(near + still, axis=1)

    def heard(self) -> list[tuple[np.ndarray, np.ndarray]]:
        """What a microphone meets, as `read` gives it, without anchors: the change of the speeds in
        a sample, over T, and their mean."""
        no_place = np.zeros((len(self.turn), 1))
        change = np.diff(np.eye(K + 1), axis=0) / self.T
        return [self.read(self.back @ x, no_place) for x in (change, MEAN)]


class Blocks(Board):
    """The full board as a block table plays it."""

    def __init__(self, table: ModeTable, level: np.ndarray, axes: int = AXES) -> None:
        """level: the engine's weights over the whole board's table's, mode by mode
        (stepped.py), so that `weight` can be compared with that table's. The table may have fewer
        modes than there are levels. axes: the directions whose rows are wanted; the tests know up
        and down and across."""
        b = from_table(table)
        rows = slice(0, axes * len(table["string.note"]))
        n, S, L, D = b.modes, b.row_weight[rows], b.spring_points, b.spring_own[rows, rows]
        s, level = b.spring, level[: b.modes]
        self.T = 1.0 / b.rate_hz
        engine = S @ b.weights()
        self.weight, self.level = engine / level, level
        self.turn_per_s = b.turn_per_s
        self.block_step = b.block_step.astype(complex)
        # 1. The narrow bands: their patterns, stacked, and their modes' numbers.
        inner = [(band, q) for band in b.bands for q in band.narrow]
        self.time_in, self.time_out = (
            np.zeros((len(inner), K, MOST)),
            np.zeros((len(inner), K + 2, MOST)),
        )
        self.modes, self.into, self.out = [], [], []
        for j, (band, q) in enumerate(inner):
            t = q.mix_in.shape[1]
            self.time_in[j, :, :t] = band.time_in @ q.mix_in
            self.time_out[j, :, :t] = band.time_out @ q.mix_out
            at = slice(q.first - band.first, q.last - band.first)
            self.modes.append(slice(q.first, q.last))
            self.into.append(band.into[at].transpose(1, 2, 0).astype(complex))  # (2, t, modes)
            self.out.append(band.out[at].transpose(1, 2, 0).astype(complex))
        # 2. A mode's K + 2 numbers beside its state, in the order of `_Tones.read`.
        speeds = np.cumsum(b.course[:, :K], axis=1)
        own = np.column_stack([speeds, 1.0 / b.turn_per_s**2, b.course[:, K]])
        self.own = own.T.astype(complex)  # (K + 2, N)
        # 3. The same for the rows, less what the modes have of it: the spring and the resistances.
        of_points = np.concatenate([np.cumsum(b.lags, axis=0), b.rest[None], b.swing[None]])
        of_spring = np.concatenate([np.cumsum(s.lags), [s.rest, s.swing]])
        self.rest = np.array(
            [
                S @ of_points[k] @ S.T + of_spring[k] * D - (engine * own[:, k]) @ engine.T
                for k in range(K + 2)
            ]
        )
        # And the spring's state, for all its modes together.
        self.spring, self.spring_part, self.spring_own = S @ L @ S.T + D, s, of_spring
        self.accel, self.vel, *self.of_rows = ears_of(table)
        assert self.weight.shape[1] == n

    @staticmethod
    def _state(turn: np.ndarray, step: np.ndarray, push: Any) -> tuple[np.ndarray, np.ndarray]:
        """(z - step)^-1 push for states of two numbers: step (..., 2, 2), push a pair."""
        a, b = turn - step[..., 0, 0], turn - step[..., 1, 1]
        c, d = step[..., 0, 1], step[..., 1, 0]
        whole = a * b - c * d
        return (b * push[0] + c * push[1]) / whole, (d * push[0] + a * push[1]) / whole

    def _modes(self, tones: _Tones, readings: list[tuple[np.ndarray, np.ndarray]]) -> list[Any]:
        """For each reading (`_Tones.read`) what it takes of every mode under a unit force on the
        mode: (F, N), at the table's level."""
        out = [beside @ self.own for _, beside in readings]
        push = tones.left @ self.time_in  # (narrow bands, F, t)
        shown = [seen @ self.time_out for seen, _ in readings]
        for j, n in enumerate(self.modes):
            state = self._state(tones.turn, self.block_step[n], push[j] @ self.into[j])
            for total, seen in zip(out, shown, strict=True):
                total[:, n] += (seen[j] @ self.out[j][0]) * state[0]
                total[:, n] += (seen[j] @ self.out[j][1]) * state[1]
        return [x * self.level**2 for x in out]

    def answer(self, omega: np.ndarray) -> np.ndarray:
        """h(w) of the overview for every mode."""
        tones = _Tones(np.atleast_1d(omega), self.T)
        return self._modes(tones, [tones.work()])[0]

    def heard(self, omega: np.ndarray) -> list[np.ndarray]:
        """A microphone hears the modes themselves, without anchors: the change of their speeds in a
        sample, over T, and the mean."""
        tones = _Tones(np.atleast_1d(omega), self.T)
        change, mean = self._modes(tones, tones.heard())
        return [
            (change * a + mean * v) / self.level for a, v in zip(self.accel, self.vel, strict=True)
        ]

    def _spring(self, tones: _Tones, seen: np.ndarray) -> np.ndarray:
        """What a reading (`_Tones.read`) takes of the state of one mode of the spring, of 1 kg,
        under a unit force: (F,)."""
        s = self.spring_part
        push = (tones.left @ s.time_in) @ s.into.T
        state = self._state(tones.turn[:, 0], s.block_step, push.T)
        shown = (seen @ s.time_out) @ s.out.T
        return shown[:, 0] * state[0] + shown[:, 1] * state[1]

    def heard_beside(self, rows: np.ndarray, omega: np.ndarray) -> np.ndarray | float:
        """The modes that are part of the spring, by the one mode that each row pushes alone."""
        tones = _Tones(np.atleast_1d(omega), self.T)
        out: np.ndarray | float = 0.0
        for number, (seen, beside) in zip(self.of_rows, tones.heard(), strict=True):
            out = out + number[:, rows] * (self._spring(tones, seen) + beside @ self.spring_own)
        return out

    def beside(self, a: Any, b: Any, omega: np.ndarray) -> np.ndarray | float:
        """The spring and all resistances."""
        omega = np.asarray(omega)
        tones = _Tones(omega.ravel(), self.T)
        seen, beside = tones.work()
        out = self._spring(tones, seen).reshape(omega.shape) * self.spring[a, b]
        for factor, part in zip(beside.T, self.rest, strict=True):
            out = out + factor.reshape(omega.shape) * part[a, b]
        return out


class Laden(Board):
    """A board with strings along themselves on it, as the motion up and down and across meets it
    (the overview): A strings along themselves."""

    def __init__(self, board: Board, along: list[String]) -> None:
        """board: with rows in all three directions. along: what hangs on each of those along the
        strings (`strings.along_itself`)."""
        there = np.flatnonzero([s.stiffness_n_m > 0.0 for s in along])
        self.board, self.weight = board, board.weight[: AXES * len(along)]
        self.along, self.rows = [along[i] for i in there], AXES * len(along) + there
        self.known: dict[float, tuple[np.ndarray, ...]] = {}

    def _between(self, a: np.ndarray, b: np.ndarray, h: np.ndarray, omega: float) -> np.ndarray:
        """Y between these rows of the board alone, whose modes answer h."""
        x, y = self.board.weight[a], self.board.weight[b].T
        beside = self.board.beside(a[:, None], b, np.array(omega))
        return (x * h.real) @ y + 1j * ((x * h.imag) @ y) + beside

    def _at(self, omega: float) -> tuple[np.ndarray, ...]:
        """At this frequency: (N,) how the modes answer, (A, A) Y between the laden rows, (A, A)
        (1 + Z Y)^-1, what they leave of a force there, and that times Z."""
        if omega not in self.known:
            if len(self.known) >= REMEMBERED:
                self.known.clear()
            h = self.board.answer(np.array([omega]))[0]
            Y = self._between(self.rows, self.rows, h, omega)
            Z = np.array([s.impedance(np.array([omega]))[0] for s in self.along])
            leaves = np.linalg.inv(np.eye(len(Z)) + Z[:, None] * Y)
            self.known[omega] = h, Y, leaves, leaves * Z
        return self.known[omega]

    def answer(self, omega: np.ndarray) -> np.ndarray:
        """The modes are the board's own; what the strings make of them lies beside them."""
        return self.board.answer(omega)

    def heard(self, omega: np.ndarray) -> list[np.ndarray]:
        """The same for the microphones."""
        return self.board.heard(omega)

    def _held(self, a: np.ndarray, b: np.ndarray, omega: float) -> np.ndarray:
        """By how much less the rows a move under a force on the rows b, because the strings hold
        the board; a and b fit together."""
        h, _, _, holds = self._at(omega)
        rows = np.union1d(a, b)
        to = self._between(self.rows, rows, h, omega)
        return (to.T @ holds @ to)[np.searchsorted(rows, a), np.searchsorted(rows, b)]

    def beside(self, a: Any, b: Any, omega: np.ndarray) -> np.ndarray:
        """What the board has beside its modes, less what the strings hold."""
        a, b, omega = (np.asarray(x) for x in (a, b, omega))
        shape = np.broadcast_shapes(a.shape, b.shape, omega.shape)
        out = np.zeros(shape, dtype=complex) + self.board.beside(a, b, omega)
        if omega.size == 1:  # all pairs of many rows, perhaps: these are not to be sorted
            return out - self._held(a, b, float(omega.ravel()[0]))
        a, b, omega = np.broadcast_arrays(a, b, omega)
        for w in np.unique(omega):
            here = omega == w
            out[here] -= self._held(a[here], b[here], float(w))
        return out

    def heard_beside(self, rows: np.ndarray, omega: np.ndarray) -> np.ndarray:
        """The same for what the microphones hear."""
        rows, omega = np.broadcast_arrays(rows, omega)
        mics = len(self.board.sound(self.rows[:1], float(omega[0])))
        out = self.board.heard_beside(rows, omega) + np.zeros((mics, len(rows)), dtype=complex)
        for w in np.unique(omega):
            here = omega == w
            h, _, _, holds = self._at(float(w))
            to = self._between(self.rows, rows[here], h, float(w))
            out[:, here] -= self.board.sound(self.rows, float(w)) @ holds @ to
        return out

    def pushed_along(self, omega: float) -> np.ndarray:
        """(microphones, A) the pressure for a push of 1 N along each of these strings, at its end
        on the bridge, beside what it pulls there itself."""
        return self.board.sound(self.rows, omega) @ self._at(omega)[2]


# ==================================================================================================
# The limits
# ==================================================================================================


def lowest(p: Partials, full: Board, blocks: Board) -> list[Verdict]:
    """Test +: the decay of the partials below 200 Hz and of the lowest fundamentals. There a
    partial of the bass meets a few modes of the board, one by one, and ADR-0012's medians over
    2 kHz would not notice if one of them were wrong."""
    decay = 100.0 * np.abs(limits.one_string(p, full, blocks)[0])
    low = decay[:, p.freq_hz < LOW_HZ]
    first = decay[:, (p.number == 1) & (p.key < LOWEST_KEYS)]
    name = f"note {LOWEST_NOTE} to {LOWEST_NOTE + LOWEST_KEYS - 1}"
    return [
        Verdict(f"+  decay time below {LOW_HZ:g} Hz, the median", "%", (np.median(low),), (1.0,)),
        Verdict(
            f"+  decay time of the fundamentals, {name}, the worst", "%", (first.max(),), (2.0,)
        ),
    ]


def held_against(full: Board, blocks: Blocks, p: Partials) -> list[Verdict]:
    """The 18 limits and the two for the lowest octaves."""
    modes = blocks.weight.shape[1]
    lowest_hz = np.array([p.freq_hz[p.string == i].min() for i in range(p.string.max() + 1)])
    return [
        *limits.verdicts(p, full, blocks),
        limits.hear_each_other(full, blocks, modes, np.inf, np.tile(lowest_hz, AXES)),
        *lowest(p, full, blocks),
    ]


def fewer(p: Partials) -> Partials:
    """FEW partials of every string, spread evenly over their logarithm, the same ones for all
    strings of a key, and all below LOW_HZ."""
    kept = p.freq_hz < LOW_HZ
    for k in np.unique(p.key):
        mine = p.key == k
        shared = min(p.number[mine & (p.string == i)].max() for i in np.unique(p.string[mine]))
        kept |= mine & np.isin(p.number, np.round(np.geomspace(1, shared, FEW)))
    return Partials(*(getattr(p, x.name)[kept] for x in dataclasses.fields(p)))


def pushes(full: Laden, blocks: Laden) -> np.ndarray:
    """(thirds of an octave, microphones, strings) how much louder than on the full board a push
    along each of the strings is that are there along themselves [dB]."""
    steps = (np.arange(IN_A_THIRD) + 0.5) / IN_A_THIRD - 0.5
    out = []
    for third in THIRDS:
        omega = 2.0 * math.pi * 1000.0 * 2.0 ** ((third + steps) / 3.0)
        a, b = (
            sum(np.abs(board.pushed_along(float(w))) ** 2 for w in omega)
            for board in (full, blocks)
        )
        out.append(10.0 * np.log10(b / a))
    return np.array(out)


def held_against_laden(full: Laden, blocks: Laden, p: Partials, note: np.ndarray) -> list[Verdict]:
    """The limits for a board that is laden, but for test x, some of them wider; and the one for
    pushes along."""

    def for_laden(v: Verdict) -> Verdict:
        by = next((x for test, x in LADEN_WIDER.items() if v.what.startswith(test)), 1.0)
        return dataclasses.replace(v, what=f"laden: {v.what}", limit=tuple(by * x for x in v.limit))

    lines = [*limits.verdicts(p, full, blocks), *lowest(p, full, blocks)]
    if len(full.board.sound(full.rows[:1], 1000.0)):
        off = np.abs(pushes(full, blocks))
        low = note[full.rows - AXES * len(note)] <= PUSHING_TO_NOTE
        got = tuple(float(np.percentile(off[:, :, low], q)) for q in (50, 95))
        what = f"a  level of a push along a string, up to note {PUSHING_TO_NOTE}, 125 Hz to 8 kHz"
        lines.append(Verdict(what, "dB", got, PUSH_LIMIT_DB))
    return [for_laden(v) for v in lines]


def compare(
    whole: ModeTable, blocks: ModeTable, piano: Any = None
) -> tuple[list[Verdict], list[Verdict]]:
    """The overview's two lists for the strings of a piano (a `bdsmcore.PianoSpec`; the engine's
    default one if none is given): against the engine's steps, against the table. A table with rows
    along the strings has the tests with these on it at the end of both."""
    rate_hz, note = float(blocks["block.rate_hz"][0]), whole["string.note"]
    stepped = stepped_board(whole, rate_hz)
    board = Blocks(blocks, stepped.level)
    p = limits.engine_strings(whole, rate_hz, piano)
    lists = [held_against(b, board, p) for b in (as_stepped(stepped), limits.full_board(whole))]
    axes = axes_of(blocks)
    if axes > AXES:
        piano = piano or piano_of(None, rate_hz)
        each = zip(note.tolist(), whole["string.unison"].tolist(), strict=True)
        along, few = [along_itself(piano, n, u, rate_hz) for n, u in each], fewer(p)
        laden = Laden(Blocks(blocks, stepped.level, axes), along)
        full = (as_stepped(stepped_board(whole, rate_hz, axes)), limits.full_board(whole, axes))
        for found, b in zip(lists, full, strict=True):
            found += held_against_laden(Laden(b, along), laden, few, note)
    return lists[0], lists[1]


def as_text(steps: list[Verdict], table: list[Verdict]) -> str:
    """The two lists, for a reader."""
    return "\n".join(
        [
            "against the full board stepped sample by sample:",
            *map(str, steps),
            "against the full board as its table describes it:",
            *map(str, table),
        ]
    )


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("blocks", type=Path, help="the block table, made from it")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    a = ap.parse_args(argv)
    try:
        whole, blocks = read_both(a.whole, a.blocks)
    except ValueError as why:
        print(why)
        return 1
    steps, table = compare(whole, blocks, piano_of(a.scene, float(blocks["block.rate_hz"][0])))
    print(as_text(steps, table))
    missed = sum(not v.passed for v in steps)
    print(f"{missed} of {len(steps)} limits missed" if missed else "every limit is kept")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
