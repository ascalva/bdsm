# -- Blocks / Strings: a piano's strings as the core steps them, seen from the bridge --------------
# OBJECT:    a String, one string in one direction at one sample rate, with the felt of its damper;
#            its walk through a block of 32 samples and its answer to a tone; all strings of a
#            piano, along themselves too if that is asked for, and how they answer their ends.
# INVARIANT: the numbers of the core's strings (piano_strings.hpp, cb_string.hpp, substep.hpp), to
#            rounding; in a sample in which the bridge's speed changes, a felt feels nothing of it.
# ENFORCED:  test: tests/python/test_blocks.py (the answers against the strings' own equations; the
#            books of a string under its felt; a string along itself against a rod's impedance).
# SEE:       core/include/bdsm/assemblies/piano_strings.hpp (what a string is made of);
#            resonators/cb_string.hpp ("The added partial", "A pair"); junctions/substep.hpp (small
#            steps, and a lever for each); closing.py (what the answers are for); felts.py (what the
#            felts are for); ADR-0009 (6 and 13: a string along itself, and what it loses there).
r"""The strings of a piano, for the tables of a board.

A block table is made for strings: the loop between them and the board is closed with their answers,
and what its rounding can do depends on them (closing.py). A few of them have felts on them that
hear the bridge a block late, and whether this is safe depends on the board (felts.py).
This file has what both need.

A string
--------
The partials of a string whose ends are held still are its modes, each with a place q_n and a speed
v_n. What the string does because its end on the bridge moves comes on top: a straight line from the
other end, which stands still, to this one. The partials feel the end's acceleration by the inertia
B_n, so that a jump d of the end's speed changes theirs by -(B_n / m_n) d. The end in turn feels

    pull = bare d / T + stiffness (its place) + sum_n B_n (change of v_n) / T,

`bare` being the mass that is left there when the partials have theirs, and the stiffness the
string's tension over its length.

A high string goes in several small steps a sample. The bridge's speed goes in a straight line
between two samples, so half of a jump comes before the small steps and half after them.

Two more things that the core does, for reasons that its files tell:

- it adds one partial above the string's own, at 0.42 of the sample rate at most, which nobody
  hears and which is gone in 2 ms;
- it raises each B_n by x / sin(x), x = pi f_n / rate, because the trapezoidal rule makes the
  acceleration of a sine too weak by that much.

The felt
--------
A damper's felt lies on the string along some centimeters. It pulls against the string's speed at
two points, the mean over its length and what that leaves, at each by c times the speed. A point's
speed is made of the partials', each times its shape there, and of its share of the end's speed.

A wave needs time from the bridge to the felt. The added partial has such a weight at each point
that a jump of the end is not felt there in the sample in which it happens: what the partials' own
jumps make of it in a small step and the share of the end's speed in the same small step (`lever`)
cancel. Later both go on, and the wave arrives.

Along itself
------------
A string is a thin rod of steel too. When the bridge moves along it, it is made longer or shorter,
and with E its steel's stiffness and A the core's cross-section it pulls back by E A / L times that
way: on a Steinway B's A0 by 275 N/mm, some four hundred times as much as across. So all strings
hold the bridge in this direction, struck or not. For a table with rows along the strings they are
the third kind of strings that hang on it. The equation is the same as across, with E A in the place
of the tension, so a String says it: partials at multiples of sqrt(E A / mu) / (2 L), each of half
the string's mass, moved by the end with M_k = mu L / (k pi), every second one the other way round.

- The winding of a bass string weighs but does not hold: sound runs along A0 at 1,460 m/s, along
  plain steel at 5,050.
- All partials lose the same part of their energy in a turn: the steel's own, more for the rubbing
  of a winding, and most of all what the string's ends take.
- Those above `ALONG_TOP_HZ` are left out. Their mass stays at the end.
- Up to `EACH_TO_NOTE` every string is there for itself; so the core has them, for these can be
  struck so hard that they are lengthened by their own swing and pull of their own accord. Above,
  the strings of a key are one, on the row of the middle one, and the others' rows carry nothing.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.blocks.courses import K
from bdsmtools.blocks.stepped import Steps, steps
from bdsmtools.fem.live_board import AXES, LOWEST_NOTE

# The partial that the core adds to every string, so that its touches give enough (ADR-0016): never
# higher than this part of the sample rate, and 60 dB down in 2 ms (kAddedMaxShare, kAddedDecay).
ADDED_AT = 0.42
ADDED_DECAY_PER_S = math.log(1000.0) / 0.002

# A string along itself: the loss factor of its steel, what a winding adds, what the ends add for
# each N/m of its spring, halved [m/N]; the end of its partials; and the highest key each of whose
# strings is one for itself.
ALONG_STEEL, ALONG_WINDING, ALONG_ENDS_M_N = 3.5e-4, 1.0e-3, 1.0e-8
ALONG_TOP_HZ = 9000.0
EACH_TO_NOTE = 47


@dataclass(frozen=True)
class String:
    """One string in one direction (the overview). N partials, the added one among them; P points of
    its felt, none for a string without a damper; L small steps a sample."""

    period_s: float  # of a sample
    small_steps: int  # L
    steps: Steps  # (N,) of the partials, one small step
    end_kg: np.ndarray  # (N,) B_n
    bare_kg: float
    stiffness_n_m: float  # at the end
    felt: np.ndarray  # (P, N) the partials' shapes at the felt's points
    lever: np.ndarray  # (P, L) the points' shares of the end's speed, small step by small step
    full_kg_s: float  # c of the felt when it lies on the string with its whole weight

    def walk(
        self,
        moves: np.ndarray,
        start: tuple[np.ndarray, ...] | None = None,
        strength: float = 0.0,
        pulls: np.ndarray | None = None,
    ) -> Walk:
        """One block, for C cases side by side. moves: (K, C) by how much the end's speed changes in
        each sample [m/s]. start: q and v of the partials, (N, C) each, and the end's place and
        speed, (C,) each; at rest if none is given.

        The felt pulls with this strength c [kg/s] against the points' motion, or, if `pulls` are
        given, (P, K L, C) [N], with these, whatever the points do."""
        s, T, small = self.steps, self.period_s, self.small_steps
        h, cases, points = 0.5 * T / small, moves.shape[1], len(self.felt)
        q, v, place, speed = start or (
            *np.zeros((2, len(self.end_kg), cases)),
            *np.zeros((2, cases)),
        )
        c_q, delta, y0 = s.c_q[:, None], s.delta[:, None], s.y0[:, None]
        jump = (self.end_kg / s.mass_kg)[:, None]
        # How far the points' mean speeds in a small step give way to the pulls of that step.
        gives = 0.5 * (self.felt * s.y0) @ self.felt.T
        law = np.linalg.inv(np.eye(points) + strength * gives) * strength
        pull = np.empty((K, cases))
        heard, pulled = np.zeros((2, points, K * small, cases))
        for m, d in enumerate(moves):
            mean = speed + 0.5 * d
            v = v - 0.5 * jump * d
            before, on_end = v, np.zeros(cases)
            for j in range(small):
                i = m * small + j
                after = v - c_q * (q + h * v) - delta * v
                alone = 0.5 * self.felt @ (v + after) + self.lever[:, j, None] * mean
                e = pulls[:, i] if pulls is not None else -law @ alone
                after = after + y0 * (self.felt.T @ e)
                heard[:, i], pulled[:, i] = alone + gives @ e, e
                on_end = on_end + self.lever[:, j] @ e / small
                q, v = q + h * (v + after), after
            pull[m] = self.bare_kg * d / T + self.stiffness_n_m * (place + 0.5 * T * mean)
            pull[m] += self.end_kg @ (v - before) / T - on_end
            v = v - 0.5 * jump * d
            place, speed = place + T * mean, speed + d
        return Walk(pull, heard, pulled, (q, v, place, speed))

    def impedance(self, omega: np.ndarray) -> np.ndarray:
        """By how much the end is pulled back when it moves in a tone, over its mean speed in each
        sample: (F,) [N s/m] for F angular frequencies. For a string without small steps, and with
        no felt on it."""
        assert self.small_steps == 1
        s, T = self.steps, self.period_s
        z = np.exp(1j * T * np.asarray(omega))[:, None]
        # For a jump of 1 m/s that turns by z from sample to sample: the partials from
        #     z q = q + h (mid + after),  z v = after - jump / 2,  mid = v - jump / 2,
        #     after = keeps * mid - c_q q,
        # which are two equations for q and v.
        half, keeps, h = 0.5 * self.end_kg / s.mass_kg, 1.0 - s.delta - 0.5 * T * s.c_q, 0.5 * T
        a, b = z - keeps, h * (1.0 + keeps)  # a v + c_q q = -(1 + keeps) half
        d = z - 1.0 + h * s.c_q  # -b v + d q = -b half
        whole = a * d + b * s.c_q
        v = (-(1.0 + keeps) * half * d + s.c_q * b * half) / whole
        q = (-b * half * a - b * (1.0 + keeps) * half) / whole
        change = (keeps - 1.0) * (v - half) - s.c_q * q
        # The end itself: its speed at the sample's start, the mean, its place.
        z = z[:, 0]
        mean = 0.5 + 1.0 / (z - 1.0)
        place = T * mean / (z - 1.0)
        pull = self.bare_kg / T + self.stiffness_n_m * (place + h * mean)
        return (pull + change @ self.end_kg / T) / mean

    def energy(self, state: tuple[np.ndarray, ...]) -> np.ndarray:
        """What the string holds in such a state [J], for each case: the partials, the string's
        weight on the moving end, and its tension."""
        q, v, place, speed = state
        s = self.steps
        moving = s.mass_kg @ v**2 + 2.0 * speed * (self.end_kg @ v)
        moving += (self.bare_kg + (self.end_kg**2 / s.mass_kg).sum()) * speed**2
        return 0.5 * (moving + s.stiffness_n_m @ q**2 + self.stiffness_n_m * place**2)


@dataclass(frozen=True)
class Walk:
    """What came of a block, for C cases."""

    pull: np.ndarray  # (K, C) by how much the end is pulled back, mean over each sample [N]
    heard: np.ndarray  # (P, K L, C) the points' mean speeds in the small steps [m/s]
    pulled: np.ndarray  # (P, K L, C) the felt's pulls on the string there [N]
    end: tuple[np.ndarray, ...]  # as `start`


def string_of(piano: Any, note: int, unison: int, axis: int, rate_hz: float) -> String:
    """A string of a piano (a `bdsmcore.PianoSpec`): which key, which of its strings, and 0 for its
    motion up and down, 1 for the one across."""
    import bdsmcore

    key, T = piano.keys[note - LOWEST_NOTE], 1.0 / rate_hz
    small = max(1, key.key.substeps)  # 0 for a key without small steps
    row = bdsmcore.piano_string(piano, note, unison, axis)
    # 1. The partials: the string's own that the core keeps, all below 0.45 of the rate, and the
    #    first above them, moved.
    kept = row["modes_kept"]
    n, own = slice(0, kept + 1), np.arange(kept + 1) < kept
    freq = np.where(own, row["freq_hz"][n], np.minimum(row["freq_hz"][n], ADDED_AT * rate_hz))
    decay = np.where(own, row["decay_per_s"][n], ADDED_DECAY_PER_S)
    s = steps(freq, decay, row["mass_kg"][n], rate_hz * small, np.zeros(kept + 1, dtype=bool))
    # 2. The end, at its level for the bridge's rate (bridge_end_level).
    x = math.pi * np.minimum(freq * T, 0.3628)
    end = row["boundary_kg"][n] * x / np.sin(x)
    # 3. The felt. Its weights are raised so that each partial loses to it what it should, for all
    #    that the trapezoidal rule does (warp_compensate_port). The added partial's weight follows
    #    from the rest.
    felt, lever = np.zeros((0, kept + 1)), np.zeros((0, small))
    if key.damper.has_damper:
        spec, length = key.damper, key.key.strings[unison].length_m
        points = ("damper", "damper_rest") if spec.two_points else ("damper",)
        felt = np.array([row[p][n] for p in points])
        if spec.compensate_warping:
            felt = felt * np.sqrt(1.0 + (0.5 * T / small) ** 2 * s.turn_per_s**2)
        shares = np.array([spec.position, 0.5 * spec.width_m / length / math.sqrt(3.0)])
        # What the partials' jumps leave on the mean of each small step, for a jump of 1.
        q, v, left = np.zeros(kept + 1), np.ones(kept + 1), np.empty((small, kept + 1))
        for j in range(small):
            after = v - s.c_q * (q + 0.5 * T / small * v) - s.delta * v
            left[j] = 0.5 * (v + after)
            q, v = q + 0.5 * T / small * (v + after), after
        left = left * end / s.mass_kg
        missing = shares[: len(felt)] - (felt[:, :kept] @ left[:, :kept].T).mean(axis=1)
        felt[:, kept] = missing / left[:, kept].mean()
        lever = felt @ left.T
    return String(
        period_s=T,
        small_steps=small,
        steps=s,
        end_kg=end,
        bare_kg=row["boundary_mass_kg"] - (end**2 / row["mass_kg"][n]).sum(),
        stiffness_n_m=row["boundary_stiffness_n_m"],
        felt=felt,
        lever=lever,
        full_kg_s=row["damper_full_kg_s"] if len(felt) else 0.0,
    )


def along_itself(piano: Any, note: int, unison: int, rate_hz: float) -> String:
    """What hangs on the row along a string of a piano (the overview, "Along itself"): the string,
    or all strings of its key as one, or nothing, which is a string without weight or stiffness."""
    key, T = piano.keys[note - LOWEST_NOTE].key, 1.0 / rate_hz
    s = key.strings[unison]
    as_one = 1 if note <= EACH_TO_NOTE else key.unison if unison == key.unison // 2 else 0
    hold = s.youngs_pa * math.pi / 4.0 * s.core_diameter_m**2  # E A of one [N]
    loss = ALONG_STEEL + 2.0 * ALONG_ENDS_M_N * hold / s.length_m
    loss += ALONG_WINDING if s.winding_mass_kg_m > 0.0 else 0.0
    # 1. Its partials below the limit.
    first_hz = math.sqrt(hold / s.mu) / (2.0 * s.length_m)
    k = np.arange(1, math.ceil(ALONG_TOP_HZ / first_hz)) if as_one else np.zeros(0)
    freq, mass = k * first_hz, as_one * s.mu * s.length_m
    of_partials = steps(
        freq, math.pi * freq * loss, np.full(len(k), 0.5 * mass), rate_hz, np.zeros(len(k), bool)
    )
    # 2. How the end moves them, at its level for the bridge's rate; and the end itself.
    x = math.pi * freq * T
    end = np.where(k % 2 == 1, 1.0, -1.0) * mass / (math.pi * k) * x / np.sin(x)
    return String(
        period_s=T,
        small_steps=1,
        steps=of_partials,
        end_kg=end,
        bare_kg=mass / 3.0 - float((end**2 / of_partials.mass_kg).sum()),
        stiffness_n_m=as_one * hold / s.length_m,
        felt=np.zeros((0, len(k))),
        lever=np.zeros((0, 1)),
        full_kg_s=0.0,
    )


def piano_of(scene: Path | None, rate_hz: float) -> Any:
    """The piano (a `bdsmcore.PianoSpec`) of this scene file; the engine's default one for None. Its
    dampers have their own strength, whatever factor the scene puts on it: a player can change that
    factor at any time, so felts.py asks for all of them."""
    import bdsmcore

    if scene is None:
        piano = bdsmcore.default_piano_spec(rate_hz)
    else:
        from bdsmtools.render.piano import build_piano_spec
        from bdsmtools.render.scene import load_scene

        piano = build_piano_spec(load_scene(scene)["assembly"], round(rate_hz))
    piano.damper_strength = 1.0
    return piano


def strings_of(
    piano: Any, note: np.ndarray, unison: np.ndarray, rate_hz: float, axes: int = AXES
) -> list[String]:
    """One for each row: these keys' strings with these numbers within their keys, all of them up
    and down first, then across and, if there are three axes, along themselves.

    Raises ValueError if the piano has more or fewer strings on one of these keys."""
    for n, count in zip(*np.unique(note, return_counts=True), strict=True):
        there = piano.keys[int(n) - LOWEST_NOTE].key.unison
        if there != count:
            raise ValueError(f"note {n} has {count} strings in the table, {there} in the piano")
    each = list(zip(note.tolist(), unison.tolist(), strict=True))
    return [
        string_of(piano, n, u, axis, rate_hz) if axis < AXES else along_itself(piano, n, u, rate_hz)
        for axis in range(axes)
        for n, u in each
    ]


def answers_of(strings: list[String]) -> np.ndarray:
    """(strings, K) z: by how much less each pulls its end, l samples after the end's speed has
    changed by 1 m/s [N s/m], with no felt on it."""
    first = np.eye(K)[:, :1]
    return np.array([s.walk(first).pull[:, 0] for s in strings])
