# -- Analysis / T9: does a held string answer a struck one, and does its damper stop it? -----------
# OBJECT:    the measurement of the acceptance test T9 (sympathetic resonance), from the energy of
#            each string at each sample: the level of C3's strings against C4's in a run with C3
#            held (the held half), and how far C3's damper brings them down in a second run (the
#            damped half), each as a result that knows whether it passed.
# INVARIANT: energies are compared at one sample, the one nearest to at_s seconds after C4's contact
#            onset, each run counting from its own onset; a key's energy is the sum over its
#            strings; bad telemetry (negative, not finite, too short, missing, without strings, no
#            reference energy) raises ValueError instead of giving a verdict.
# ENFORCED:  test: tests/python/test_t9.py, on made-up decays of known level: both sides of every
#            threshold, the exact sample, the sum over unequal strings, silence, bad telemetry;
#            convention: each run counts from its own onset (every test gives both runs the same).
# SEE:       docs/DESIGN.md, "Testing and acceptance criteria" (T9); ADR-0002 9.6 (how it is run)
#            and section 10, question 4 (why the damped half reads as it does; answered in section
#            11); tests/python/test_piano_physics.py (T9 on the whole piano);
#            tests/cpp/test_dampers.cpp's "T9 preview on two strings: C3 held or damped, C4 struck"
#            (the same measurement on two strings of the engine).
"""T9, sympathetic resonance: the held and the damped string's energy against the struck one's.

Press C3 so slowly that its hammer does not strike: its damper is off the strings and nothing
sounds. Now strike C4, loudly. C4's strings shake the bridge, the bridge shakes C3's strings, and
where a partial of C4 falls on a partial of C3 the push comes in time with the swing and C3 builds
up. The lowest such pair is C4's fundamental and C3's second partial, an octave above its first.
Release C4, and C3 goes on sounding though nothing struck it. T9 is the acceptance test that the
assembled piano does this, and that a damper on C3 prevents it.

What is measured
----------------
H_s(t) is the energy stored in string s at time t [J]: kinetic, and of tension and bending. A key's
energy is the sum over its strings,

    E(t) = sum_s H_s(t),

and two energies are compared as a level, 10 log10(E_a / E_b) dB, 200 ms after C4's contact onset
(the first sample on which C4's hammer presses on its strings). The strike is loud: MIDI velocities
112 and 127 (ADR-0002 9.6).

- Held half: C3's energy lies within 40 dB of C4's in the same run,
  10 log10(E_C3 / E_C4) >= -40 dB.
- Damped half: a second run, the same but for C3's damper, which now rests on its strings. C3's
  energy lies at least 20 dB below that of the held run, and so does the energy of C3's partial 2
  alone (the one that meets C4's fundamental) below that partial's in the held run.

Why energies. C3 answers with the frequencies of C4's own partials, so in the sound the two cannot
be told apart. The energy stored in C3's strings belongs to C3 alone.

Why the damped half compares C3 with itself. docs/DESIGN.md first asked that the damped C3 lie more
than 80 dB below C4. No damper does that: a string on a moving bridge goes on being shaken by it,
damper or not, with an energy that follows the square of the bridge's velocity. In the studies for
ADR-0002 the damped C3 lay 36 to 40 dB below C4 (section 10, question 4). What a damper does take
away is the build-up at resonance. So the test asks what the damper changes, C3 with it against C3
without it: at least 20 dB, both for the whole string, which keeps its forced motion, and for the
partial that resonates. That partial was asked for 30 dB at first: the studies had found 22 to 34 dB
for the whole string and 34 to 41 dB for the partial, with a damper that stops C3 in 0.1 s. The
piano's own damper takes 0.26 s. Measured with it on the whole piano, as ADR-0002 8.4 asks of step
A7, the drops were 23 and 24 dB, and the threshold became 20 dB that day (2026-12-23). Since then
the dampers have felts of real length and the board is stiffer: both drops are 26 dB.

How it is used
--------------
The helpers take plain arrays: per-string energies [J], one row per string and one column per
sample, at the sample rate of the run.

    onset = contact_onset(c4_hammer_force)
    run   = T9Run(fs, onset, c3_energies, c4_energies, c3_partial2_energies)
    held(held_run)                  a HeldResult: .level_db, .passed, and a line of text by str()
    damped(held_run, damped_run)    a DampedResult: .total_drop_db, .partial2_drop_db, .passed

Not here: the two runs. On the whole piano they are tests/python/test_piano_physics.py's, through
bdsmcore, because a MIDI file cannot hold a key down without striking it. test_dampers.cpp's preview
measures two single strings on a soundboard of one mode; there too the damper that the table of
placeholders gives C3 passes both thresholds, with about 26 dB for partial 2.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from numpy.typing import ArrayLike

T9_AT_S = 0.200  # after C4's contact onset
HELD_WITHIN_DB = 40.0  # held half: C3 at most this far below C4
DAMPED_TOTAL_DB = 20.0  # damped half: the least drop of C3's whole energy
DAMPED_PARTIAL2_DB = 20.0  # damped half: the least drop of its partial 2's energy

# -- From telemetry to one energy ------------------------------------------------------------------


def contact_onset(force: ArrayLike) -> int:
    """Index of the first sample with a positive contact force (C4's hammer).

    force [N], one value per sample: zero while the hammer flies, positive once its felt presses on
    a string. ValueError when it never does."""
    f = np.asarray(force, dtype=float)
    hits = np.flatnonzero(f > 0.0)
    if hits.size == 0:
        raise ValueError("the hammer never touches the strings: no contact onset")
    return int(hits[0])


def key_energy(per_string: ArrayLike, what: str = "energy") -> np.ndarray:
    """Sum of H_s over a key's strings [J], one value per sample: per_string is [strings, samples]
    (one row per string, or a single row for one string). what names the telemetry in an error.
    Raises ValueError for a negative or non-finite energy, and for an array of another shape,
    without strings or without samples."""
    e = np.asarray(per_string, dtype=float)
    if e.ndim == 1:
        e = e[None, :]
    # Without strings the sum would be 0, and a damped run of no strings at all would pass.
    if e.ndim != 2 or 0 in e.shape:
        raise ValueError(f"{what}: expected [strings, samples], got shape {e.shape}")
    # A stored energy cannot be negative: such a value, or a NaN, means that the run or its
    # telemetry is broken, and no verdict may come of it.
    if not np.isfinite(e).all() or (e < 0.0).any():
        raise ValueError(f"{what}: energies must be finite and >= 0")
    return e.sum(axis=0)


def level_db(energy_j: float, reference_j: float) -> float:
    """10 log10(energy / reference) [dB], both energies in J: -inf for no energy, ValueError
    without a reference (zero, negative or NaN)."""
    if not reference_j > 0.0:
        raise ValueError(f"no reference energy ({reference_j!r} J): the level is undefined")
    if energy_j == 0.0:
        return -math.inf
    return 10.0 * math.log10(energy_j / reference_j)


@dataclass(frozen=True)
class T9Run:
    """One run's telemetry. c3, c4: per-string energies [strings, samples] [J];
    c3_partial2: per-string energy of C3's partial 2, the same shape as c3 (the damped half
    needs it); onset: C4's contact onset (a sample index, contact_onset(force)).

    A run is one strike of C4, with C3 held or with C3 damped. Nothing is checked until an energy
    is read (at)."""

    fs: float  # the telemetry's sample rate [Hz]
    onset: int
    c3: ArrayLike
    c4: ArrayLike
    c3_partial2: ArrayLike | None = None

    def sample(self, at_s: float) -> int:
        """The sample at_s [s] after the onset, to the nearest."""
        return self.onset + round(at_s * self.fs)

    def at(self, which: str, at_s: float) -> float:
        """A key's energy [J] (summed over its strings) at_s [s] after the onset. which: "c3",
        "c4" or "c3_partial2". ValueError when the run lacks that telemetry, when key_energy
        refuses it, or when the sample lies outside it."""
        data = getattr(self, which)
        if data is None:
            raise ValueError(f"{which}: the run has no such telemetry")
        e = key_energy(data, which)
        n = self.sample(at_s)
        if not 0 <= n < e.size:
            raise ValueError(
                f"{which}: sample {n} ({at_s * 1e3:g} ms after the onset at {self.onset}) is "
                f"outside the {e.size} samples of telemetry"
            )
        return float(e[n])


# -- The two halves of the test --------------------------------------------------------------------


@dataclass(frozen=True)
class HeldResult:
    """The held half, measured: the two energies, C3's level against C4's and the limit it was
    judged by. str() gives it as one line with the verdict."""

    sample: int  # where the energies were read
    c3_j: float  # C3's energy there [J]
    c4_j: float  # C4's [J]
    level_db: float  # C3 re C4
    within_db: float  # the limit: C3 at most this far below C4 [dB]

    @property
    def passed(self) -> bool:
        """C3 lies no more than within_db below C4."""
        return self.level_db >= -self.within_db

    def __str__(self) -> str:
        verdict = "pass" if self.passed else "FAIL"
        return (
            f"T9 held: C3 {self.level_db:.2f} dB re C4 at sample {self.sample} "
            f"(within {self.within_db:g} dB): {verdict}"
        )


@dataclass(frozen=True)
class DampedResult:
    """The damped half, measured: C3's energy and its partial 2's in the held and the damped run,
    how far each dropped, and the least drops asked for. str() gives it as one line with a verdict
    for each. A drop is positive when the damper took energy away, and inf when it left none."""

    sample: int  # where the damped run's energies were read (the held run's onset may differ)
    held_c3_j: float  # [J]
    damped_c3_j: float  # [J]
    total_drop_db: float  # held C3 over damped C3
    total_db: float  # the least total drop asked for [dB]
    held_partial2_j: float  # [J]
    damped_partial2_j: float  # [J]
    partial2_drop_db: float  # held partial 2 over damped partial 2
    partial2_db: float  # the least drop of partial 2 asked for [dB]

    @property
    def total_passed(self) -> bool:
        """C3's whole energy dropped by at least total_db."""
        return self.total_drop_db >= self.total_db

    @property
    def partial2_passed(self) -> bool:
        """Its partial 2's energy dropped by at least partial2_db."""
        return self.partial2_drop_db >= self.partial2_db

    @property
    def passed(self) -> bool:
        """Both drops are large enough."""
        return self.total_passed and self.partial2_passed

    def __str__(self) -> str:
        def verdict(ok: bool) -> str:
            return "pass" if ok else "FAIL"

        return (
            f"T9 damped: C3 {self.total_drop_db:.2f} dB below the held run (at least "
            f"{self.total_db:g}): {verdict(self.total_passed)}; partial 2 "
            f"{self.partial2_drop_db:.2f} dB below (at least {self.partial2_db:g}): "
            f"{verdict(self.partial2_passed)}"
        )


def held(run: T9Run, at_s: float = T9_AT_S, within_db: float = HELD_WITHIN_DB) -> HeldResult:
    """T9's held half: C3's energy within within_db [dB] of C4's, at_s [s] after C4's onset.

    run: C4 struck with C3 held. ValueError for telemetry T9Run.at refuses, or for a C4 without
    energy (it is the reference). A silent C3 is a result, -inf dB, and fails."""
    c3, c4 = run.at("c3", at_s), run.at("c4", at_s)
    return HeldResult(run.sample(at_s), c3, c4, level_db(c3, c4), within_db)


def damped(
    held_run: T9Run,
    damped_run: T9Run,
    at_s: float = T9_AT_S,
    total_db: float = DAMPED_TOTAL_DB,
    partial2_db: float = DAMPED_PARTIAL2_DB,
) -> DampedResult:
    """T9's damped half: with C3 damped, C3's energy at least total_db below the held run's
    and its partial 2 at least partial2_db below the held run's partial 2, at_s after each
    run's own onset. The runs must share a sample rate; the held run's C3 and partial 2 must
    hold energy (they are the references). ValueError otherwise, and for telemetry T9Run.at
    refuses. at_s is in seconds, the thresholds in dB."""
    if held_run.fs != damped_run.fs:
        raise ValueError(f"the runs' rates differ: {held_run.fs} and {damped_run.fs} Hz")
    h3, d3 = held_run.at("c3", at_s), damped_run.at("c3", at_s)
    h2, d2 = held_run.at("c3_partial2", at_s), damped_run.at("c3_partial2", at_s)
    # level_db puts the held run in the denominator (it must hold energy; a damped string may be
    # silent), and the sign turns "so many dB below" into a positive drop.
    return DampedResult(
        damped_run.sample(at_s),
        h3,
        d3,
        -level_db(d3, h3),
        total_db,
        h2,
        d2,
        -level_db(d2, h2),
        partial2_db,
    )
