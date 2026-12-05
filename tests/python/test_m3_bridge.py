"""Two-axis bridge (ADR-0002 section 4, step A1, part 1) on the engine.

A C4 key on the synthetic placeholder board (pm/assemblies/synthetic_board.hpp, the corrected
stand-in of ADR-0002 4.4 without its high-band elements, which are part 2): each polarization
on its own row of segment 9, coupled by the rocking of the bridge on the board. The output is
the board's volume velocity, a radiation proxy. Decays are measured with pmtools.analysis.

ADR-0002 4.4's eigenvalues for this key on the corrected stand-in (with the high-band
elements): prompt 3.53 s, aftersound 10.27 s, aftersound -33.5 dB at its start. The two stages
lie 0.3 Hz apart, so M2's windows (early 0.05-1.0 s, late 3.0-6.0 s) see the late one mixed with
the prompt's tail; the stages themselves are measured at 0.05-1.0 s and 10-16 s.
"""

from __future__ import annotations

import math

import numpy as np
import pytest

import pmcore
from pmtools.analysis import features as F

FS = 48000.0
F1 = 261.6


def _render(note: int, unison: int, rocking: float, seconds: float, velocity: int = 90) -> tuple:
    spec = pmcore.default_bridge_key(note, FS)
    spec.unison = unison
    key = pmcore.BridgeKey(spec, -1, rocking)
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
    # Reported against 4.4, gated loosely (the high-band elements of part 2 move them).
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
    key = pmcore.BridgeKeyD(pmcore.default_bridge_key(60, FS))
    assert key.strike_velocity(110)
    r = key.render(int(0.1 * FS), audit=True)
    assert np.max(r["balance_error"]) < 1e-9
    assert key.max_balance_error < 1e-9


def test_signed_tilt_is_odd() -> None:
    for h in np.linspace(0.0, 1.0, 101):
        assert pmcore.hammer_tilt_rad(-h) == -pmcore.hammer_tilt_rad(h)
    assert pmcore.hammer_tilt_rad(0.05) == pytest.approx(math.atan2(0.05, 0.95), abs=0.0)
    spec = pmcore.default_bridge_key(60, FS)
    assert spec.polarization_detune_cents == 0.0
    assert spec.hammer.horizontal_fraction == 0.05
