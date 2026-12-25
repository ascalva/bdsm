# -- Tests / The wound strings' bare ends (T6): the engine's rod against transfer matrices ---------
# OBJECT:    the partials of A0, C1, E1, C2 and E2 as the piano's table has them, held against
#            tests/python/data/bare_ends.json, that table held against the program that wrote it,
#            and the losses of these partials held against ADR-0006's law.
# INVARIANT: every partial below 16 kHz lies within 0.5 cent of the reference and pulls on the
#            bridge within 0.1% of it (T6, as ADR-0006 words it); both are some 1e-8 of that away in
#            truth, and the bounds here say so.
# ENFORCED:  by itself.
# SEE:       tools/bdsmtools/analysis/rod.py (the reference); core/src/resonators/string_modes.cpp
#            (what it is held against); test_string_rod.cpp (the identities a rod obeys);
#            docs/DESIGN.md, T6.
"""T6 for the wound strings: partials and pulls of a rod in three parts, by two methods.

The engine takes a partial from the waves on the wound part and the phases that the bare ends give
them, in double precision. The reference solves the same equations by transfer matrices in 340
digits, from the maker's numbers alone, tuning included. The two share no line."""

from __future__ import annotations

import json
import math

import numpy as np
import pytest

import bdsmcore
from bdsmtools.analysis import features as F
from bdsmtools.analysis import rod

TABLE = json.loads(rod.REFERENCE.read_text())["strings"]


def reference(row: dict) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A stored string's partials: their frequencies [Hz], pulls [kg] and masses [kg]."""
    freq_hz, pull_kg, mass_kg = np.array(row["partials"]).T
    return freq_hz, pull_kg, mass_kg


def engine_string(note: int) -> bdsmcore.StringPhysics:
    """The key's string, with all its partials below 16 kHz (the piano keeps 96 at most)."""
    s = bdsmcore.default_piano_key(note, 48000.0).strings[0]
    s.max_modes = 1000
    return s


def test_the_stored_table_is_what_the_solver_finds() -> None:
    """The first partials of E1 and the tension of all five strings, computed again."""
    assert [row["note"] for row in TABLE] == [s.note for s in rod.STRINGS]
    for row, string in zip(TABLE, rod.STRINGS, strict=True):
        for name in ("length_m", "core_m", "copper_m", "bare_share", "stiffens"):
            assert row[name] == getattr(string, name)
        assert row["tension_n"] == pytest.approx(rod.tuned(string), rel=1e-11)
    row, string = TABLE[2], rod.STRINGS[2]
    found = rod.partials(string, rod.tuned(string), most=6)
    again = [(p.freq_hz, p.pull_kg, p.mass_kg) for p in found]
    np.testing.assert_allclose(again, row["partials"][:6], rtol=1e-9)
    assert rod.REFERENCE.read_text() == rod.written(json.loads(rod.REFERENCE.read_text()))


def test_the_solver_has_the_closed_form_of_a_string_without_bare_ends() -> None:
    """Wound from pin to pin the partials are the lower roots of a quadratic, and each pulls with
    mu L / (n pi)."""
    string = rod.Wound(24, 1.450, 1.400e-3, 1.85e-3, 0.0, 0.52)
    r = rod.Rod(string, 1200.0)
    mu, turning, bending = (float(x) for x in r.wound)
    tension, shear = float(r.tension), float(r.shear)
    for n, p in enumerate(rod.partials(string, tension, most=5), start=1):
        k = n * math.pi / string.length_m
        a = (tension + shear) * k**2 / mu
        b = (bending * k**2 + shear) / turning
        product = k**2 * ((tension + shear) * bending * k**2 + tension * shear) / (mu * turning)
        c = (shear * k) ** 2 / (mu * turning)
        w2 = 2 * product / (a + b + math.sqrt((a - b) ** 2 + 4 * c))
        assert p.freq_hz == pytest.approx(math.sqrt(w2) / (2 * math.pi), rel=1e-12)
        assert p.pull_kg == pytest.approx(mu * string.length_m / (n * math.pi), rel=1e-12)
        turn = mu * (a - w2) / (shear * k)
        mass = string.length_m / 2 * (mu + turning * turn**2)
        assert p.mass_kg == pytest.approx(mass, rel=1e-5)


@pytest.mark.parametrize("row", TABLE, ids=lambda row: f"note{row['note']}")
def test_t6_the_wound_strings_partials_and_pulls(row: dict) -> None:
    """T6: every partial below 16 kHz of the five strings within 0.5 cent of the reference, and its
    pull on the bridge within 0.1%. The engine's own string gives them, tuned by the engine."""
    s = engine_string(row["note"])
    assert s.rod and s.valid
    assert s.length_m == row["length_m"] and s.core_diameter_m == row["core_m"]
    assert s.bare_near_m == s.bare_bridge_m == pytest.approx(row["bare_share"] * row["length_m"])
    assert s.winding_stiffens == row["stiffens"]
    assert s.tension_n == pytest.approx(row["tension_n"], rel=1e-11)

    freq_hz, pull_kg, mass_kg = reference(row)
    count = s.mode_count(48000.0)
    assert count == len(freq_hz)
    found = [s.partial(n) for n in range(1, count + 1)]
    cents = np.abs(F.cents(np.array([p.freq_hz for p in found]), freq_hz))
    pull = np.array([p.boundary_kg for p in found]) / pull_kg
    assert np.max(cents) < 0.5 and np.max(np.abs(np.abs(pull) - 1.0)) < 1e-3  # T6's own words
    assert np.max(cents) < 1e-6
    assert np.max(np.abs(np.abs(pull) - 1.0)) < 1e-8
    assert np.all(pull[::2] > 0) and np.all(pull[1::2] < 0)
    # The reference has its masses from Simpson's rule, good to 1e-5.
    np.testing.assert_allclose([p.mass_kg for p in found], mass_kg, rtol=2e-5)


def test_the_bare_ends_are_heard_where_the_formula_is_not() -> None:
    """What the law is for, on A0, against a string whose formula runs through its first twelve
    partials: the 40th some 10 cents lower, and pulling 5 dB less."""
    s = engine_string(21)
    n = np.arange(1, 13)
    y = np.array([(s.mode_freq(int(k)) / k) ** 2 for k in n])
    slope, start = np.polyfit(n.astype(float) ** 2, y, 1)
    formula = 40 * math.sqrt(start + slope * 40**2)
    assert -20 < F.cents(s.mode_freq(40), formula) < -5
    p = s.partial(40)
    even = s.mu * s.length_m / (40 * math.pi) / math.sqrt(s.mu * s.length_m / 2)
    assert -6 < 20 * math.log10(abs(p.boundary_kg) / math.sqrt(p.mass_kg) / even) < -4.5


@pytest.mark.parametrize("row", TABLE, ids=lambda row: f"note{row['note']}")
def test_the_wound_strings_losses_are_adr_0006s(row: dict) -> None:
    """Each partial's decay against the law written out from its text (ADR-0006 3.1 and its
    derivations, 13). The tension's share of a partial's stiffness is T kappa / (m omega^2), and by
    Rayleigh that is how much of omega^2 goes with the tension: d ln(omega^2) / d ln(T), taken from
    the frequencies at two tensions. What the ends take follows from the reference's pull."""
    s = engine_string(row["note"])
    d = s.core_diameter_m
    wire = max(np.roots([1.0, d, -4.0 * s.winding_mass_kg_m / (8920.0 * np.pi**2)]).real)
    assert wire == pytest.approx(row["copper_m"], rel=1e-12)
    viscosity, air = 1.81e-5, 1.204
    for n in (1, 5, 20, 60, 110):
        f, pull, mass = row["partials"][n - 1]
        w = 2.0 * np.pi * f
        near = []
        for step in (-1e-4, 1e-4):
            other = engine_string(row["note"])
            other.tension_n = s.tension_n * (1.0 + step)
            near.append(other.mode_freq(n) ** 2)
        tension_share = (near[1] - near[0]) / (2e-4 * f**2)
        share = 1.0 - tension_share
        drag = 2.0 * np.pi * (viscosity + (d + 2.0 * wire) * np.sqrt(np.pi * viscosity * air * f))
        turn = w * d * d / (13.56 * 1.2e-5)
        heat = s.youngs_pa * 11.5e-6**2 * 293.0 / (s.density_kg_m3 * 470.0) * turn / (1.0 + turn**2)
        inner = share * (s.loss_bending + heat) + 1.0 / s.loss_q + tension_share * s.loss_winding
        ends = w**3 * s.loss_ends_m_n * pull**2 / (2.0 * mass)
        want = drag / (2.0 * s.mu) + 0.5 * w * inner + ends
        assert s.mode_decay(n) == pytest.approx(want, rel=1e-5), n
