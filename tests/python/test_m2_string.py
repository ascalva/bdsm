"""M2: hammer, stiff string with two polarizations, one bridge segment on a lumped board.

T3  energy balance with contacts (double): per-sample error < 1e-9, zero Newton failures
T6  uncoupled string partials within 0.5 cent of n f0 sqrt(1 + B n^2), n <= 20, with
    mu, f0 and B computed here from the physical inputs; of a wound string, a rod with bare
    ends, of the reference in test_bare_ends.py
T7  C4 contact time 1.5-5 ms, strictly decreasing with velocity
T8  single string, A0, C4, C7: loudness-normalized velocity 120 vs 20, spectral centroid
    ratio >= 1.3
"""

from __future__ import annotations

import json

import numpy as np
import pytest

import bdsmcore
from bdsmtools.analysis import features as F
from bdsmtools.analysis import rod

FS = 48000.0
LADDER = (10, 30, 50, 70, 90, 110, 127)


def make_key(note: int, *, attach: bool = True, double: bool = False, unison: int = 1):
    spec = bdsmcore.default_piano_key(note, FS)
    spec.unison = unison
    spec.attach_to_board = attach
    return (bdsmcore.StringKeyD if double else bdsmcore.StringKey)(spec), spec


@pytest.mark.parametrize("note", [21, 60, 96])
@pytest.mark.parametrize("velocity", [10, 64, 127])
def test_t3_energy_balance_with_contact(note: int, velocity: int) -> None:
    key, _ = make_key(note, double=True)
    key.strike_velocity(velocity)
    r = key.render(int(0.25 * FS), telemetry=True, audit=True)
    assert np.max(r["force"]) > 0.0, "the hammer must reach the string"
    assert key.max_balance_error < 1e-9
    assert key.newton_failures == 0
    # Energy only falls once the contact is over (no input, passive everything).
    end = int(np.nonzero(r["force"] > 0)[0][-1]) + 1
    e = r["energy"][end:]
    assert np.all(np.diff(e) <= 1e-12 * e[:-1])


def test_t3_unison_contacts_balance() -> None:
    key, _ = make_key(60, double=True, unison=3)
    key.strike_velocity(110)
    key.render(int(0.1 * FS), audit=True)
    assert key.max_balance_error < 1e-9
    assert key.newton_failures == 0


def string_reference(s) -> tuple[float, float, float]:
    """mu [kg/m], f0 [Hz] and B of a StringPhysics, written out from DESIGN.md "Strings":

        mu = rho pi d^2 / 4 + winding,  f0 = sqrt(T / mu) / (2 L),  B = pi^3 E d^4 / (64 T L^2)

    Independent of the engine: s.mu, s.f0 and s.inharmonicity are the core's string_mu,
    string_f0 and string_inharmonicity, which also design the modes. Pole matching makes
    the modes ring exactly where those functions say, so a prediction taken from them
    could not see an error in them."""
    d, length, tension = s.core_diameter_m, s.length_m, s.tension_n
    mu = s.density_kg_m3 * np.pi * d**2 / 4.0 + s.winding_mass_kg_m
    f0 = np.sqrt(tension / mu) / (2.0 * length)
    b = np.pi**3 * s.youngs_pa * d**4 / (64.0 * tension * length**2)
    return float(mu), float(f0), float(b)


def even_string(note: int):
    """The key's string wound from pin to pin, its partials by the formula: what the texts of the
    loss law are written for. (The rods' losses: test_bare_ends.py.)"""
    s = bdsmcore.default_piano_key(note, FS).strings[0]
    s.rod = False
    s.bare_near_m = s.bare_bridge_m = s.winding_stiffens = 0.0
    assert s.valid
    return s


def given_string(winding_mass_kg_m: float = 0.0):
    """Fixed inputs (the C4 geometry at 700 N), independent of the piano table."""
    s = bdsmcore.StringPhysics()
    s.length_m, s.core_diameter_m, s.density_kg_m3 = 0.62, 1.05e-3, 7850.0
    s.youngs_pa, s.tension_n, s.winding_mass_kg_m = 2.0e11, 700.0, winding_mass_kg_m
    return s


@pytest.mark.parametrize(
    "winding_mass_kg_m,mu_hand,f0_hand",
    [(0.0, 6.797327e-3, 258.7964), (0.02, 2.6797327e-2, 130.3412)],
)
def test_string_formulas_against_hand_values(
    winding_mass_kg_m: float, mu_hand: float, f0_hand: float
) -> None:
    """mu, f0 and B for given inputs, worked by hand:

    L = 0.62 m, d = 1.05 mm, rho = 7850 kg/m^3, E = 200 GPa, T = 700 N
    area = pi d^2 / 4 = pi * 1.1025e-6 / 4                 = 8.659015e-7 m^2
    mu   = rho * area = 7850 * 8.659015e-7                  = 6.797327e-3 kg/m
    f0   = sqrt(T / mu) / (2 L) = sqrt(102981.66) / 1.24
         = 320.90756 / 1.24                                  = 258.7964 Hz
    B    = pi^3 E d^4 / (64 T L^2)
         = 31.006277 * 2e11 * 1.2155063e-12 / (64 * 700 * 0.3844)
         = 7.5376646 / 17221.12                              = 4.376989e-4
    with a 0.02 kg/m winding: mu = 6.797327e-3 + 0.02       = 2.6797327e-2 kg/m
         f0 = sqrt(26122.009) / 1.24 = 161.62305 / 1.24     = 130.3412 Hz
         B is unchanged (the winding adds mass, not bending stiffness)
    """
    s = given_string(winding_mass_kg_m)
    b_hand = 4.376989e-4
    ref = string_reference(s)
    np.testing.assert_allclose(ref, (mu_hand, f0_hand, b_hand), rtol=1e-6)
    np.testing.assert_allclose((s.mu, s.f0, s.inharmonicity), ref, rtol=1e-12)
    # Every designed mode, 8 and 16 included, sits at n f0 sqrt(1 + B n^2).
    n = np.arange(1, 21)
    designed = [s.mode_freq(int(k)) for k in n]
    np.testing.assert_allclose(designed, n * ref[1] * np.sqrt(1.0 + ref[2] * n * n), rtol=1e-12)


def loss_law(s, n: np.ndarray) -> np.ndarray:
    """The decay rates [1/s] of partials n by ADR-0006 3.1, written out from its text: the drag of
    the air on a cylinder of the outer diameter, the loss of bending (the steel's own and the heat
    that crosses the wire), of crystal defects, of a winding's turns, one close layer of copper
    wire, and of what holds the ends."""
    mu, f0, b = string_reference(s)
    f = n * f0 * np.sqrt(1.0 + b * n * n)
    w = 2.0 * np.pi * f
    d = s.core_diameter_m
    wire = max(np.roots([1.0, d, -4.0 * s.winding_mass_kg_m / (8920.0 * np.pi**2)]).real)
    outer = d + 2.0 * wire
    viscosity, air = 1.81e-5, 1.204
    drag = 2.0 * np.pi * (viscosity + outer * np.sqrt(np.pi * viscosity * air * f))
    share = b * n * n / (1.0 + b * n * n)
    turn = w * d * d / (13.56 * 1.2e-5)
    heat = s.youngs_pa * 11.5e-6**2 * 293.0 / (s.density_kg_m3 * 470.0) * turn / (1.0 + turn**2)
    rub = s.loss_winding * (1.0 - share) if s.winding_mass_kg_m > 0 else 0.0
    ends = 2.0 * s.loss_ends_m_n * s.tension_n / s.length_m * (1.0 + b * n * n)
    wire = (s.loss_bending + heat) * share + 1.0 / s.loss_q + rub
    return drag / (2.0 * mu) + 0.5 * w * (wire + ends)


@pytest.mark.parametrize("constants", [None, (5.5e3, 2.0e-3, 7.0e-5, 0)], ids=["default", "lossy"])
def test_the_loss_law_is_adr_0006s(constants: tuple[float, float, float, float] | None) -> None:
    """Every partial of every key's string, wound from pin to pin, within 1e-12 of the law's text,
    with the constants that the strings have and with those of the ADR's lossy end, on rigid
    ends."""
    worst = 0.0
    for note in range(21, 109):
        s = even_string(note)
        assert s.loss_law
        assert (s.loss_q, s.loss_bending, s.loss_winding) == (2.0e4, 1.5e-4, 5.0e-6)
        assert s.loss_ends_m_n == 6.0e-9
        if constants is not None:
            s.loss_q, s.loss_bending, s.loss_winding, s.loss_ends_m_n = constants
        n = np.arange(1, s.mode_count(FS) + 1)
        got = np.array([s.mode_decay(int(k)) for k in n])
        worst = max(worst, float(np.max(np.abs(got / loss_law(s, n) - 1.0))))
    assert worst < 1e-12


def decay_on_a_support(s, n: int, stiffness_n_m: float, loss_factor: float) -> float:
    """The decay [1/s] of partial n of a stiff string without losses, hinged at one end on something
    rigid and at the other on a spring that gives and loses: the complex root of its equation. The
    shape a sin(k1 x) + b sinh(k2 x) has no moment at the far end, and pulls there as hard as the
    spring pushes back."""
    tension, length, mu = s.tension_n, s.length_m, s.mu
    bending = s.youngs_pa * np.pi * s.core_diameter_m**4 / 64.0  # E I
    spring = stiffness_n_m * (1.0 + 1j * loss_factor)

    def mismatch(w: complex) -> complex:
        root = np.sqrt(tension**2 + 4.0 * bending * mu * w * w)
        k1 = np.sqrt((root - tension) / (2.0 * bending))
        k2 = np.sqrt((root + tension) / (2.0 * bending))
        b = k1 * k1 * np.sin(k1 * length) / (k2 * k2)  # b sinh(k2 L), for a = 1
        pull = (tension * k1 + bending * k1**3) * np.cos(k1 * length)
        pull += b * (tension * k2 - bending * k2**3) / np.tanh(k2 * length)
        return pull + spring * (np.sin(k1 * length) + b)

    w = complex(2.0 * np.pi * s.mode_freq(n))
    step = 1e-6 * w
    for _ in range(50):  # Newton's method, the slope by a difference
        here = mismatch(w)
        step = here * step / (mismatch(w + step) - here)
        w -= step
        if abs(step) < 1e-12 * abs(w):
            return w.imag
        step = 1e-7 * w
    raise AssertionError((n, w))


@pytest.mark.parametrize("note", [21, 60, 84, 108])
def test_the_ends_take_what_a_lossy_support_takes(note: int) -> None:
    """The law's term for the ends, omega e (T / L) (1 + B n^2), is what the exact stiff string
    loses on a support of 5 million N/m with a loss factor of 3%, whose e is 6e-9 m/N: within 1% for
    the first ten partials. (The term is of first order in T / (L k), 0.3% at C8.)"""
    s = even_string(note)
    stiffness, loss_factor = 5.0e6, 0.03
    assert s.loss_ends_m_n == pytest.approx(loss_factor / stiffness, rel=1e-12)
    for n in range(1, min(10, s.mode_count(FS)) + 1):
        held = even_string(note)
        held.loss_ends_m_n = 0.0
        term = s.mode_decay(n) - held.mode_decay(n)
        assert term == pytest.approx(decay_on_a_support(s, n, stiffness, loss_factor), rel=0.01), n


def test_the_laws_air_is_stokes_cylinder() -> None:
    """The drag's two terms against Stokes's exact solution for a cylinder that moves to and fro in
    still air, on every default string's partials up to 16 kHz: within 3%."""
    from scipy.special import kve

    rho, nu = 1.204, 1.81e-5 / 1.204
    for note in (21, 40, 41, 60, 84, 108):
        s = even_string(note)
        s.loss_law, s.loss_q = True, 1e300
        s.loss_bending = s.loss_winding = s.loss_ends_m_n = 0.0
        s.youngs_pa = 0.0  # no stiffness, so nothing but the air takes energy
        d, wound = s.core_diameter_m, s.winding_mass_kg_m
        wire = max(np.roots([1.0, d, -4.0 * wound / (8920.0 * np.pi**2)]).real)
        r = 0.5 * d + wire
        for n in range(1, s.mode_count(FS) + 1):
            w = 2.0 * np.pi * s.mode_freq(n)
            z = r * np.sqrt(1j * w / nu)
            exact = (1j * w * rho * np.pi * r * r * (1.0 + 4.0 * kve(1, z) / (z * kve(0, z)))).real
            assert s.mode_decay(n) == pytest.approx(exact / (2.0 * s.mu), rel=0.03), (note, n)


def excited_partials(spec, n_max: int) -> np.ndarray:
    """Partials n <= n_max that both the hammer and the pickup see.

    One with a node near the strike point or the pickup hardly rings there, and has no frequency to
    measure. It is designed by the same code as every other, and
    test_string_formulas_against_hand_values checks its design frequency.
    """
    k = np.arange(1, n_max + 1)
    ok = (np.abs(np.sin(k * np.pi * spec.hammer.strike_position)) > 0.05) & (
        np.abs(np.sin(k * np.pi * spec.pickup_position)) > 0.05
    )
    return k[ok]


@pytest.mark.parametrize("note,seconds", [(21, 6.0), (60, 3.0), (96, 0.25)])
def test_t6_uncoupled_string_partials(note: int, seconds: float) -> None:
    """The fixed-bridge string's measured partials within 0.5 cent of n f0 sqrt(1 + B n^2),
    with mu, f0 and B from string_reference, and the engine's own values equal to them; A0's, whose
    ends are bare, of those by transfer matrices. C7's time is short because its 6th partial falls
    by 60 dB in 0.43 s: over 2 s its neighbors drown it."""
    spec = bdsmcore.default_piano_key(note, FS)
    spec.unison = 1
    spec.attach_to_board = False
    spec.detune_cents = [0.0, 0.0, 0.0]  # string 0 plays its physics as given
    key = bdsmcore.StringKey(spec)
    key.strike_velocity(80)
    r = key.render(int(seconds * FS), telemetry=True)
    s = spec.strings[0]
    mu, f0, b = string_reference(s)
    np.testing.assert_allclose((s.mu, s.f0, s.inharmonicity), (mu, f0, b), rtol=1e-12)
    ks = excited_partials(spec, min(20, key.string_modes(0)))
    if s.rod:
        table = json.loads(rod.REFERENCE.read_text())["strings"]
        partials = next(row["partials"] for row in table if row["note"] == note)
        predicted = np.array(partials)[ks - 1, 0]
    else:
        predicted = F.stiff_string_partials(f0, b, int(ks[-1]))[ks - 1]
    measured = F.partial_frequencies(r["pickup"].astype(np.float64), FS, predicted, t0=0.05)
    err = np.abs(F.cents(measured, predicted))
    assert np.max(err) < 0.5, dict(zip(ks.tolist(), np.round(err, 4).tolist(), strict=True))


def test_t7_c4_contact_time() -> None:
    durations = []
    for vel in LADDER:
        key, _ = make_key(60)
        key.strike_velocity(vel)
        r = key.render(int(0.1 * FS), telemetry=True)
        durations.append(F.contact_duration(r["force"], FS))
    d = np.array(durations) * 1e3
    assert np.all((d >= 1.5) & (d <= 5.0)), d
    assert np.all(np.diff(d) < 0.0), d


@pytest.mark.parametrize("note", [21, 60, 96])
def test_t8_velocity_timbre_single_string(note: int) -> None:
    """Ratios at the M2 placeholder table: A0 2.06, C4 1.90 (551 -> 1048 Hz), C7 1.326
    (2.0% above the threshold, the thinnest margin of the three; 1.96 when the strike
    follows a 10 ms lead-in). Keys 74-76 and 88-93, not tested here, fall below 1.3
    (key 91 lowest at 1.04): PROGRESS.md open question 6."""
    centroid = {}
    for vel in (20, 120):
        key, _ = make_key(note)
        key.strike_velocity(vel)
        x = key.render(int(2.0 * FS))["out"].astype(np.float64)
        centroid[vel] = F.spectral_centroid(F.normalize_loudness(x, FS, -23.0), FS, 0.0, 1.0)
    assert centroid[120] / centroid[20] >= 1.3, centroid


def test_double_decay_from_polarizations() -> None:
    """Vertical couples strongly (fast decay), horizontal weakly (slow): two-stage decay."""
    key, _ = make_key(60)
    key.strike_velocity(90)
    x = key.render(int(6.0 * FS))["out"].astype(np.float64)
    p_early = F.measure_partial(x, FS, 261.8, 30.0, t0=0.05, t1=1.0)
    p_late = F.measure_partial(x, FS, 261.8, 30.0, t0=3.0, t1=6.0)
    assert p_early.decay_per_s > 1.5 * p_late.decay_per_s, (p_early, p_late)


def test_velocity_mapping_and_hammer_rebound() -> None:
    spec = bdsmcore.default_piano_key(60, FS)
    h = spec.hammer
    assert h.speed_for_velocity(0) == pytest.approx(h.v_min_mps)
    assert h.speed_for_velocity(127) == pytest.approx(h.v_max_mps)
    key, _ = make_key(60)
    key.strike_velocity(100)
    r = key.render(int(0.05 * FS), telemetry=True)
    hv = r["hammer_velocity"]
    assert hv[0] > 0.0
    assert np.min(hv) < 0.0 or np.all(hv[-10:] == 0.0)  # rebounded (and possibly caught)


def test_bdsmrender_string_key_with_midi(tmp_path) -> None:
    """bdsmrender drives the key from MIDI note-ons (velocity) and writes telemetry."""
    import subprocess
    import sys
    from pathlib import Path

    from bdsmtools.render import midi, wav

    repo = Path(__file__).resolve().parents[2]
    mid = tmp_path / "two.mid"
    midi.write_midi(
        mid,
        [
            midi.MidiEvent(0.05, midi.NOTE_ON, 0, 60, 40),
            midi.MidiEvent(0.50, midi.NOTE_OFF, 0, 60, 0),
            midi.MidiEvent(0.60, midi.NOTE_ON, 0, 60, 120),
            midi.MidiEvent(0.90, midi.NOTE_ON, 0, 72, 120),  # another key: ignored by a C4 scene
        ],
        tempo_us=400_000,  # 150 BPM: not the reader's 120 BPM default
    )
    out = tmp_path / "c4.wav"
    npz = tmp_path / "c4.npz"
    proc = subprocess.run(
        [
            sys.executable,
            "-m",
            "bdsmtools.render.cli",
            str(repo / "scenes" / "string_key_c4.json"),
            "--midi",
            str(mid),
            "--out",
            str(out),
            "--duration",
            "1.2",
            "--telemetry",
            str(npz),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, proc.stderr
    # The note-72 key is not played, and bdsmrender says so; nothing else is warned about.
    warnings = [line for line in proc.stderr.splitlines() if "warning" in line]
    assert warnings == [
        "bdsmrender: warning: 1 note(s) for keys other than note 60 are dropped (notes 72): "
        "a string_key scene plays only its assembly.note"
    ], proc.stderr
    y, fs = wav.read_wav(out)
    assert y.shape == (int(1.2 * fs), 2)
    tel = np.load(npz)
    tel_fs = int(tel["fs"])  # telemetry rate (2 fs with --hq)
    assert tel_fs == fs
    # Three strikes, on time: the scene's own at 10 ms plus the two C4 note-ons.
    starts = [s for s, _ in F.contact_intervals(tel["force"], tel_fs)]
    first_strikes = [s for i, s in enumerate(starts) if i == 0 or s - starts[i - 1] > 0.005]
    np.testing.assert_allclose(first_strikes, [0.01, 0.05, 0.60], atol=1e-3, err_msg=str(starts))
    assert int(tel["newton_failures"][0]) == 0
