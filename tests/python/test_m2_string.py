"""M2: hammer, stiff string with two polarizations, one bridge segment on a lumped board.

T3  energy balance with contacts (double): per-sample error < 1e-9, zero Newton failures
T6  uncoupled string partials within 0.5 cent of n f0 sqrt(1 + B n^2), n <= 20
T7  C4 contact time 1.5-5 ms, strictly decreasing with velocity
T8  single string: loudness-normalized velocity 120 vs 20, spectral centroid ratio >= 1.3
"""

from __future__ import annotations

import numpy as np
import pytest

import pmcore
from pmtools.analysis import features as F

FS = 48000.0
LADDER = (10, 30, 50, 70, 90, 110, 127)


def make_key(note: int, *, attach: bool = True, double: bool = False, unison: int = 1):
    spec = pmcore.default_piano_key(note, FS)
    spec.unison = unison
    spec.attach_to_board = attach
    return (pmcore.StringKeyD if double else pmcore.StringKey)(spec), spec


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


def excited_partials(spec, n_max: int) -> np.ndarray:
    k = np.arange(1, n_max + 1)
    ok = (np.abs(np.sin(k * np.pi * spec.hammer.strike_position)) > 0.05) & (
        np.abs(np.sin(k * np.pi * spec.pickup_position)) > 0.05
    )
    return k[ok]


@pytest.mark.parametrize("note,seconds", [(21, 6.0), (60, 3.0), (96, 2.0)])
def test_t6_uncoupled_string_partials(note: int, seconds: float) -> None:
    key, spec = make_key(note, attach=False)
    key.strike_velocity(80)
    r = key.render(int(seconds * FS), telemetry=True)
    s = spec.strings[0]
    ks = excited_partials(spec, min(20, key.string_modes(0)))
    f0, b = s.f0, s.inharmonicity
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


@pytest.mark.parametrize("note", [60])
def test_t8_velocity_timbre_single_string(note: int) -> None:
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
    spec = pmcore.default_piano_key(60, FS)
    h = spec.hammer
    assert h.speed_for_velocity(0) == pytest.approx(h.v_min_mps)
    assert h.speed_for_velocity(127) == pytest.approx(h.v_max_mps)
    key, _ = make_key(60)
    key.strike_velocity(100)
    r = key.render(int(0.05 * FS), telemetry=True)
    hv = r["hammer_velocity"]
    assert hv[0] > 0.0
    assert np.min(hv) < 0.0 or np.all(hv[-10:] == 0.0)  # rebounded (and possibly caught)


def test_pmrender_string_key_with_midi(tmp_path) -> None:
    """pmrender drives the key from MIDI note-ons (velocity) and writes telemetry."""
    import subprocess
    import sys
    from pathlib import Path

    from pmtools.render import midi, wav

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
            "pmtools.render.cli",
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
    assert "warning" not in proc.stderr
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
