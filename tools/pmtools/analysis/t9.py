"""T9, sympathetic resonance (DESIGN.md L568 as amended by ADR-0002 question 4), from
per-string energy telemetry.

C3 is held silently (its damper lifted, no hammer throw) and C4 struck ff (velocities 112
and 127 in ADR-0002 9.6). A key's energy is the sum of H_s over its strings, compared in dB
200 ms after C4's contact onset:

- held half: C3's energy within 40 dB of C4's, i.e. 10 log10(E_C3 / E_C4) >= -40 dB;
- damped half (ADR-0002 section 11, question 4, replacing "more than 80 dB below"): in a
  second run with C3 damped, C3's energy at least 20 dB below the held run's, and the
  energy of C3's partial 2 (coincident with C4's fundamental) at least 30 dB below the held
  run's partial 2. The thresholds are re-measured with the damper at step A7.

The engine's piano and its telemetry come with ADR-0002 steps A5 and A7; these helpers take
plain arrays: energies [J] per string (rows) and sample (columns), at the run's rate.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from numpy.typing import ArrayLike

T9_AT_S = 0.200  # after C4's contact onset
HELD_WITHIN_DB = 40.0
DAMPED_TOTAL_DB = 20.0
DAMPED_PARTIAL2_DB = 30.0


def contact_onset(force: ArrayLike) -> int:
    """Index of the first sample with a positive contact force (C4's hammer)."""
    f = np.asarray(force, dtype=float)
    hits = np.flatnonzero(f > 0.0)
    if hits.size == 0:
        raise ValueError("the hammer never touches the strings: no contact onset")
    return int(hits[0])


def key_energy(per_string: ArrayLike, what: str = "energy") -> np.ndarray:
    """Sum of H_s over a key's strings: per_string is [strings, samples] (one row per
    string, or a single row for one string). Raises ValueError for a negative or non-finite
    energy."""
    e = np.asarray(per_string, dtype=float)
    if e.ndim == 1:
        e = e[None, :]
    if e.ndim != 2 or e.shape[1] == 0:
        raise ValueError(f"{what}: expected [strings, samples], got shape {e.shape}")
    if not np.isfinite(e).all() or (e < 0.0).any():
        raise ValueError(f"{what}: energies must be finite and >= 0")
    return e.sum(axis=0)


def level_db(energy_j: float, reference_j: float) -> float:
    """10 log10(energy / reference): -inf for no energy, ValueError without a reference."""
    if not reference_j > 0.0:
        raise ValueError(f"no reference energy ({reference_j!r} J): the level is undefined")
    if energy_j == 0.0:
        return -math.inf
    return 10.0 * math.log10(energy_j / reference_j)


@dataclass(frozen=True)
class T9Run:
    """One run's telemetry. c3, c4: per-string energies [strings, samples] [J];
    c3_partial2: per-string energy of C3's partial 2, the same shape as c3 (the damped half
    needs it); onset: C4's contact onset (a sample index, contact_onset(force))."""

    fs: float
    onset: int
    c3: ArrayLike
    c4: ArrayLike
    c3_partial2: ArrayLike | None = None

    def sample(self, at_s: float) -> int:
        """The sample at_s after the onset."""
        return self.onset + round(at_s * self.fs)

    def at(self, which: str, at_s: float) -> float:
        """A key's energy (summed over its strings) at_s after the onset. which: "c3",
        "c4" or "c3_partial2"."""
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


@dataclass(frozen=True)
class HeldResult:
    sample: int
    c3_j: float
    c4_j: float
    level_db: float  # C3 re C4
    within_db: float

    @property
    def passed(self) -> bool:
        return self.level_db >= -self.within_db

    def __str__(self) -> str:
        verdict = "pass" if self.passed else "FAIL"
        return (
            f"T9 held: C3 {self.level_db:.2f} dB re C4 at sample {self.sample} "
            f"(within {self.within_db:g} dB): {verdict}"
        )


@dataclass(frozen=True)
class DampedResult:
    sample: int
    held_c3_j: float
    damped_c3_j: float
    total_drop_db: float  # held C3 over damped C3
    total_db: float
    held_partial2_j: float
    damped_partial2_j: float
    partial2_drop_db: float
    partial2_db: float

    @property
    def total_passed(self) -> bool:
        return self.total_drop_db >= self.total_db

    @property
    def partial2_passed(self) -> bool:
        return self.partial2_drop_db >= self.partial2_db

    @property
    def passed(self) -> bool:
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
    """T9's held half: C3's energy within within_db of C4's, at_s after C4's onset."""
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
    hold energy (they are the references)."""
    if held_run.fs != damped_run.fs:
        raise ValueError(f"the runs' rates differ: {held_run.fs} and {damped_run.fs} Hz")
    h3, d3 = held_run.at("c3", at_s), damped_run.at("c3", at_s)
    h2, d2 = held_run.at("c3_partial2", at_s), damped_run.at("c3_partial2", at_s)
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
