"""Two-axis bridge (ADR-0002 sections 4 and 5, steps A1 and its wiring) on the engine.

BridgeKey's default board is the stand-in (bdsm/assemblies/standin_board.hpp: 81 modes, and above
them elements of three times 4M/n = 1002.5 kg/s) with the FDN tail and two virtual mics. The tests
that compare with ADR-0002 4.4's and 5.6's numbers need the draft's geometry: they run on the
synthetic board (bdsm/assemblies/synthetic_board.hpp, the corrected stand-in of ADR-0002 4.4: R_v =
377 kg/s, C4 on segment 9) with the volume-velocity proxy as output, as step A1 measured them,
with the plain rule for the elements above the modes (high_band_scale 1; the instrument has 3),
and with the strings and their own loss as they were then (draft_key). Decays are measured with
bdsmtools.analysis.

ADR-0002 4.4's eigenvalues for this key on the corrected stand-in (with the high-band
elements): prompt 3.53 s, aftersound 10.27 s, aftersound -33.5 dB at its start. The two stages
lie 0.3 Hz apart, so M2's windows (early 0.05-1.0 s, late 3.0-6.0 s) see the late one mixed with
the prompt's tail; the stages themselves are measured at 0.05-1.0 s and 10-16 s.
"""

from __future__ import annotations

import ast
import math
import subprocess
import sys
from typing import Any

import numpy as np
import pytest

import bdsmcore
from bdsmtools.analysis import features as F

FS = 48000.0
F1 = 261.6


def draft_key(note: int) -> Any:
    """C4 or C7 as ADR-0002's tables have them: the default key with the strings of the first
    placeholder table (620 mm of 1.05 mm wire, 85 mm of 0.84 mm; its hammers are today's) and their
    own loss as two fitted numbers, 0.5 or 1.2 per second and 1e-9 s."""
    length_m, wire_m, b1 = {60: (0.620, 1.05e-3, 0.5), 96: (0.085, 0.84e-3, 1.2)}[note]
    spec = bdsmcore.default_bridge_key(note, FS)
    strings = spec.strings
    for s in strings:
        s.length_m, s.core_diameter_m, s.youngs_pa = length_m, wire_m, 2.0e11
        s.loss_law, s.b1, s.b2 = False, b1, 1.0e-9
        # In tune: f1^2 = T / (4 mu L^2) + pi^3 E d^4 / (256 mu L^4).
        stiffness_n = math.pi**3 * s.youngs_pa * wire_m**4 / (64.0 * length_m**2)
        s.tension_n = s.mu * (2.0 * length_m * bdsmcore.midi_note_hz(note)) ** 2 - stiffness_n
    spec.strings = strings
    return spec


def _render(
    note: int,
    unison: int,
    rocking: float,
    seconds: float,
    velocity: int = 90,
    board: str = "synthetic",
    output: str = "volume",
) -> tuple:
    spec = draft_key(note)
    spec.unison = unison
    key = bdsmcore.BridgeKey(spec, -1, rocking, high_band_scale=1.0, board=board, output=output)
    assert key.strike_velocity(velocity)
    return key, key.render(int(seconds * FS))["out"].astype(np.float64)


def _level_db(late: F.Partial, t_late: float, early: F.Partial, t_early: float) -> float:
    """The late fit's line at t_early, against the early fit's amplitude there [dB]."""
    back = late.amplitude * math.exp(late.decay_per_s * (t_late - t_early))
    return 20.0 * math.log10(back / early.amplitude)


def test_two_stage_decay_without_detune_c4_one_string() -> None:
    """ADR-0002 9.2 item 1 on one string: with no polarization detune, M2's criterion (late T60
    >= 1.5 x early T60 at M2's windows) holds and the late stage is far above the numerical
    floor; the stages match 4.4's eigenvalues; without rocking the horizontal polarization never
    reaches the board and the decay has one stage."""
    key, x = _render(60, 1, 1.0, 16.0)
    assert key.segment == 9
    early = F.measure_partial(x, FS, F1, 30.0, t0=0.05, t1=1.0)
    late_m2 = F.measure_partial(x, FS, F1, 30.0, t0=3.0, t1=6.0)
    after = F.measure_partial(x, FS, F1, 30.0, t0=10.0, t1=16.0)
    level = _level_db(after, 10.0, early, 0.05)
    _, x0 = _render(60, 1, 0.0, 6.0)
    early0 = F.measure_partial(x0, FS, F1, 30.0, t0=0.05, t1=1.0)
    late0 = F.measure_partial(x0, FS, F1, 30.0, t0=3.0, t1=6.0)
    print(
        f"\nC4 one string, detune 0, rocking: M2 windows early {early.t60_s:.2f} s, "
        f"late {late_m2.t60_s:.2f} s; stages: prompt {early.t60_s:.2f} s at {early.freq_hz:.3f} Hz,"
        f" "
        f"aftersound {after.t60_s:.2f} s at {after.freq_hz:.3f} Hz, {level:.1f} dB at the prompt's "
        f"start (ADR-0002 4.4: 3.53 s, 10.27 s, -33.5 dB). "
        f"Without rocking: {early0.t60_s:.2f} s, {late0.t60_s:.2f} s"
    )
    assert late_m2.t60_s >= 1.5 * early.t60_s, (early, late_m2)
    assert level > -80.0, level  # the shared row's dark mode sat at -258 dB
    # Reported against 4.4, whose eigenvalues include the high-band elements (the engine with
    # them: 3.48 s, 10.27 s, -33.2 dB); gated loosely.
    assert 0.75 * 3.53 < early.t60_s < 1.25 * 3.53, early
    assert 0.75 * 10.27 < after.t60_s < 1.25 * 10.27, after
    assert abs(level - -33.5) < 8.0, level
    assert late0.t60_s < 1.2 * early0.t60_s, (early0, late0)  # one stage without rocking


def test_aftersound_present_c4_unison_three() -> None:
    """Unison 3 (the table's +-1 cent unison detunes, polarizations at 0 cent): the late output
    stays above -80 dB of the prompt (ADR-0002 9.2 item 1; the unison beats make M2's T60 fits
    meaningless here, so the level at 3 s is the measure)."""
    _, x = _render(60, 3, 1.0, 6.0)
    early = F.measure_partial(x, FS, F1, 30.0, t0=0.05, t1=1.0)
    late = F.measure_partial(x, FS, F1, 30.0, t0=3.0, t1=6.0)
    level = 20.0 * math.log10(late.amplitude / early.amplitude)
    print(f"\nC4 unison 3, detune 0: early T60 {early.t60_s:.2f} s; output at 3 s {level:.1f} dB")
    assert level > -80.0, level


def test_two_axis_key_energy_audit_double() -> None:
    """The double key's per-step energy balance through the strike and the ring (T3 < 1e-9)."""
    key = bdsmcore.BridgeKeyD(bdsmcore.default_bridge_key(60, FS))
    assert key.strike_velocity(110)
    r = key.render(int(0.1 * FS), audit=True)
    assert np.max(r["balance_error"]) < 1e-9
    assert key.max_balance_error < 1e-9


def test_signed_tilt_is_odd() -> None:
    for h in np.linspace(0.0, 1.0, 101):
        assert bdsmcore.hammer_tilt_rad(-h) == -bdsmcore.hammer_tilt_rad(h)
    assert bdsmcore.hammer_tilt_rad(0.05) == pytest.approx(math.atan2(0.05, 0.95), abs=0.0)
    spec = bdsmcore.default_bridge_key(60, FS)
    assert spec.polarization_detune_cents == 0.0
    assert spec.hammer.horizontal_fraction == 0.05


def test_high_band_elements_shorten_treble_partials() -> None:
    """ADR-0002 9.3 item 5 through the bindings: C7's first partial (2093 Hz, above f_N = 1.5
    kHz; one string, the hammer straight down) decays at least 3x faster with the board's 32
    high-band elements than without them, near 5.6's weak-coupling estimates (0.49 s with the
    element, 4.73 s without). It keeps the draft's board and key, which 5.6 is about; the C++ test
    (test_high_band.cpp) holds the piano's board to the estimate for C6 to C8."""
    spec = draft_key(96)
    spec.unison = 1
    spec.hammer.horizontal_fraction = 0.0
    t60 = {}
    for scale, seconds in ((1.0, 0.6), (0.0, 2.0)):
        key = bdsmcore.BridgeKey(spec, -1, 1.0, scale, board="synthetic", output="volume")
        assert key.high_band_elements == (32 if scale > 0.0 else 0)
        assert key.strike_velocity(80)
        x = key.render(int(seconds * FS))["vertical"].astype(np.float64)
        t60[scale] = F.measure_partial(x, FS, 2093.0, 30.0, t0=0.05, t1=seconds).t60_s
    print(f"\nC7 n1: T60 {t60[1.0]:.3f} s with the high-band elements, {t60[0.0]:.3f} s without")
    assert t60[0.0] >= 3.0 * t60[1.0], t60
    assert 0.5 * 0.49 < t60[1.0] < 2.0 * 0.49, t60
    with pytest.raises(ValueError):
        bdsmcore.BridgeKey(spec, -1, 1.0, -1.0)
    with pytest.raises(ValueError):
        bdsmcore.BridgeKey(spec, board="plate")
    with pytest.raises(ValueError):
        bdsmcore.BridgeKey(spec, output="pickup")


def test_high_band_audit_and_drive_double() -> None:
    """The double C7 key on the stand-in with its elements and the FDN: per-step combined
    balance below 1e-9 (the cluster and the network, whose input is outside work), the
    elements' absorbed energy per step (high_band, >= 0), and the FDN drive (n x 32,
    high-passed at f_N) carrying most of it (the rest, below f_N, is heat)."""
    key = bdsmcore.BridgeKeyD(bdsmcore.default_bridge_key(96, FS))
    assert key.high_band_elements == 32
    assert key.fdn_lines == 32
    assert key.strike_velocity(90)
    n = int(0.1 * FS)
    r = key.render(n, audit=True, drive=True)
    assert np.max(r["balance_error"]) < 1e-9
    assert r["drive"].shape == (n, 32)
    assert r["drive"].dtype == np.float32
    assert np.all(r["high_band"] >= 0.0)
    absorbed = float(np.sum(r["high_band"]))
    driven = float(np.sum(r["drive"].astype(np.float64) ** 2)) / FS
    print(f"\nC7: the FDN drive carries {100.0 * driven / absorbed:.1f}% of the absorbed energy")
    assert absorbed > 0.0
    assert 0.5 * absorbed < driven < absorbed
    assert np.max(np.abs(r["drive"][:, key.segment])) > 0.0  # the struck segment's vertical
    assert np.all(r["fdn_energy"] >= 0.0)
    assert r["fdn_energy"][-1] > 0.0  # the network rings


def test_two_stage_decay_on_the_standin_through_the_mics() -> None:
    """ADR-0002 9.2 item 1 on the stand-in, output = the two virtual mics plus the FDN path: C4
    one string, detune 0, velocity 90: late T60 >= 1.5 x early T60, the late stage far above the
    numerical floor; unison 3: the output at 3 s above -80 dB of the prompt. One string alone moves
    this stiff board so little that its first stage takes 11.3 s to fall by 60 dB, where it took 3.5
    on the draft's board. The second (49 s) starts about 40 dB below it and leads from about 10 s
    on, so the late window is 12 to 18 s, not M2's 3 to 6."""
    for mic in ("out", "out1"):
        spec = bdsmcore.default_bridge_key(60, FS)
        spec.unison = 1
        key = bdsmcore.BridgeKey(spec)
        assert key.board_modes == 81
        assert key.strike_velocity(90)
        x = key.render(int(18.0 * FS))[mic].astype(np.float64)
        early = F.measure_partial(x, FS, F1, 30.0, t0=0.05, t1=1.0)
        late = F.measure_partial(x, FS, F1, 30.0, t0=12.0, t1=18.0)
        level = 20.0 * math.log10(late.amplitude / early.amplitude)
        print(
            f"\nC4 one string on the stand-in, {mic}: early T60 {early.t60_s:.2f} s, late "
            f"{late.t60_s:.2f} s, late amplitude {level:.1f} dB"
        )
        assert late.t60_s >= 1.5 * early.t60_s, (early, late)
        assert level > -80.0, level
    spec = bdsmcore.default_bridge_key(60, FS)
    key = bdsmcore.BridgeKey(spec)
    assert key.strike_velocity(90)
    x = key.render(int(6.0 * FS))["out"].astype(np.float64)
    early = F.measure_partial(x, FS, F1, 30.0, t0=0.05, t1=1.0)
    late = F.measure_partial(x, FS, F1, 30.0, t0=3.0, t1=6.0)
    level = 20.0 * math.log10(late.amplitude / early.amplitude)
    print(f"C4 unison 3 on the stand-in: output at 3 s {level:.1f} dB")
    assert level > -80.0, level


def test_fdn_gain_is_built_with_the_gil() -> None:
    """BridgeKey.fdn_gain built its tuple inside the key's lock, with the GIL released, and
    crashed the interpreter. It is read in a child process, so a regression fails here instead
    of taking the run down. Its values are the level rule's (high_band_mic_gain, ADR-0002 B22)
    at the stand-in's two mics, computed here from the description's weights: g_j = sqrt(n_net
    <eps_j>), <eps_j> the mean of ((2 pi f ra)^2 + rv^2) / m over the modes in [f_N 2^-1/3,
    f_N]; the network's n_net is its realized total delay / fs, within 1e-3 of the board's n.
    On a board without mics (the synthetic one) both are 0."""
    code = (
        "import bdsmcore\n"
        "s = bdsmcore.default_bridge_key(60, 48000.0)\n"
        "for cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):\n"
        "    print(repr(cls(s).fdn_gain))\n"
        "    print(repr(cls(s, board='synthetic', output='volume').fdn_gain))\n"
    )
    proc = subprocess.run(
        [sys.executable, "-c", code], capture_output=True, text=True, timeout=120, check=False
    )
    assert proc.returncode == 0, (proc.returncode, proc.stderr[-2000:])
    gains = [ast.literal_eval(line) for line in proc.stdout.splitlines()]
    assert len(gains) == 4, proc.stdout
    for g in gains:
        assert isinstance(g, tuple) and len(g) == 2 and all(isinstance(x, float) for x in g), g
    standin, synthetic = gains[0], gains[1]
    assert gains[2] == standin  # float and double keys: the same plan-time gains
    assert gains[3] == synthetic == (0.0, 0.0)

    b = bdsmcore.board_standin(bdsmcore.default_board_standin())
    f, m = b["freq_hz"], b["mass_kg"]
    fn, n = b["max_freq_hz"], b["modal_density_per_hz"]
    band = (f >= fn * 2.0 ** (-1.0 / 3.0)) & (f <= fn)
    eps = ((2.0 * math.pi * f * b["rad_accel"]) ** 2 + b["rad_vel"] ** 2) / m  # mics x N
    rule = np.sqrt(n * eps[:, band].mean(axis=1))
    print(f"\nfdn_gain {standin}, the rule with the board's n: ({rule[0]:.6g}, {rule[1]:.6g})")
    assert np.count_nonzero(band) >= 10
    assert standin[0] == pytest.approx(rule[0], rel=1e-3)
    assert standin[1] == pytest.approx(rule[1], rel=1e-3)
    assert standin[1] / standin[0] == pytest.approx(rule[1] / rule[0], rel=1e-12)  # n_net cancels


def test_a_board_without_mics_refuses_the_mics_output() -> None:
    """The synthetic board has no mics: through the mics output (the default) its key rendered
    exact zeros while the 32-line network ran. Such a key is refused, naming the output; the
    volume proxy builds and sounds."""
    spec = bdsmcore.default_bridge_key(60, FS)
    for cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):
        with pytest.raises(ValueError, match="output"):
            cls(spec, board="synthetic")
        key = cls(spec, board="synthetic", output="volume")
        assert key.strike_velocity(90)
        assert np.max(np.abs(key.render(int(0.2 * FS))["out"])) > 0.0


def test_the_default_key_builds_from_16_khz_up() -> None:
    """The default key's network asks for 32 delay lines at spread 0.5, which has no set of lengths
    for the stand-in's n fs below 67.4 kHz. There its lengths take the first wider spread on the
    0.01 grid that has one, and below 45.8 kHz, where n fs falls below the 2800 samples that a
    network has at least (kMinNetworkSamples), it gets those. The key builds and sounds at every
    rate, with its network and without it."""
    b = bdsmcore.board_standin(bdsmcore.default_board_standin())
    for fs, spread in (
        (16000.0, 0.75), (22050.0, 0.75), (44100.0, 0.75), (48000.0, 0.73), (96000.0, 0.5)
    ):  # fmt: skip
        for cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):
            key = cls(bdsmcore.default_bridge_key(60, fs))
            assert key.fdn_lines == 32
            assert key.fdn_length_spread == pytest.approx(spread, abs=1e-12)
            assert key.strike_velocity(90)
            out = key.render(int(0.2 * fs))["out"]
            assert np.max(np.abs(out)) > 0.0
            assert key.fdn_energy > 0.0
    spec = bdsmcore.default_bridge_key(60, 16000.0)
    assert round(b["modal_density_per_hz"] * 16000.0) == 978
    for cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):
        key = cls(spec, fdn=False)
        assert key.fdn_lines == 0
        assert key.fdn_length_spread == 0.0
        assert key.strike_velocity(90)
        assert np.max(np.abs(key.render(int(0.2 * 16000.0))["out"])) > 0.0


def test_the_mics_output_has_its_own_gain() -> None:
    """The mics' pressure [Pa] went out through output_gain (4.0, M2's calibration for a board
    velocity in m/s): an ff C4 peaked at +14.9 dBFS. The mics output has its own placeholder
    gain, mic_gain_per_pa (full scale per pascal): an ff C4 (velocity 127, unison 3) peaks at
    -7.3 dBFS, and each channel is that gain times its own mic's radiation plus its FDN part. The
    volume proxy keeps output_gain."""
    spec = bdsmcore.default_bridge_key(60, FS)
    n = int(0.3 * FS)
    for cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):
        key = cls(spec)
        g = key.mic_gain_per_pa
        assert g == 0.22
        assert key.strike_velocity(127)
        r = key.render(n)
        peak = max(float(np.max(np.abs(r["out"]))), float(np.max(np.abs(r["out1"]))))
        dbfs = 20.0 * math.log10(peak)
        print(f"\n{cls.__name__}: ff C4 through the mics peaks at {dbfs:+.2f} dBFS (gain {g}/Pa)")
        assert -8.5 < dbfs < -6.5, dbfs
        for ch, j in (("out", 0), ("out1", 1)):
            want = g * (r[f"radiation{j}"].astype(np.float64) + r[f"fdn{j}"].astype(np.float64))
            assert np.max(np.abs(r[ch] - want)) <= 1e-6 * peak
        loud = cls(spec, mic_gain_per_pa=2.0 * g)
        assert loud.strike_velocity(127)
        twice = (2.0 * r["out"].astype(np.float64)).astype(np.float32)
        assert np.array_equal(loud.render(n)["out"], twice)
    proxy = bdsmcore.BridgeKey(spec, output="volume")
    assert proxy.strike_velocity(127)
    rv = proxy.render(int(0.1 * FS))
    want = spec.output_gain * rv["volume"].astype(np.float64)
    assert spec.output_gain == 4.0
    assert np.max(np.abs(want)) > 0.0
    assert np.max(np.abs(rv["out"] - want)) <= 1e-6 * np.max(np.abs(want))
    for bad in (float("nan"), 2.0e6, -2.0e6):
        with pytest.raises(ValueError, match="mic_gain_per_pa"):
            bdsmcore.BridgeKey(spec, mic_gain_per_pa=bad)
