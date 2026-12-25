"""bdsmcore's case bank and action impactors (ADR-0002 step I7): the bindings against the core's
own guarantees (the C++ tests in tests/cpp/test_case_noise.cpp cover the physics in depth)."""

from __future__ import annotations

import math

import numpy as np
import pytest

import bdsmcore

FS = 48000.0


def hammer_speed(velocity: float) -> float:
    """HammerSpec's default curve: 0.5 * 12^(velocity / 127) m/s."""
    return 0.5 * 12.0 ** (velocity / 127.0)


def test_case_bank_description() -> None:
    d = bdsmcore.case_bank()
    f = d["freq_hz"]
    assert f.shape == (64,)
    assert np.all(np.diff(f) > 0.0)
    assert 80.0 <= f[0] and f[-1] <= 4000.0
    eta = d["loss_factor"]
    assert np.all((eta >= 0.02 - 1e-15) & (eta <= 0.05 + 1e-15))
    np.testing.assert_allclose(d["decay_per_s"], math.pi * eta * f, rtol=1e-12)
    assert d["keybed_ports"] == 6 and d["rail_ports"] == 3 and d["lyre_port"] == 9
    assert d["weights"].shape == (10, 64)
    assert np.all(np.abs(d["weights"]) <= math.sqrt(2.0) + 1e-15)
    assert d["rad_accel"].shape == (2, 64)
    np.testing.assert_array_equal(d["port_y"][:6], np.arange(6) / 5.0)
    other = bdsmcore.case_bank(seed=7)
    assert not np.array_equal(other["weights"], d["weights"])
    np.testing.assert_array_equal(bdsmcore.case_bank()["weights"], d["weights"])  # deterministic


def test_key_bottom_books_close() -> None:
    cn = bdsmcore.CaseNoiseD()
    assert cn.mics == 2
    assert cn.mic_distance_m == pytest.approx(
        list(bdsmcore.case_bank()["mic_distance_m"]), rel=1e-15
    )
    assert cn.key_bottom(60, cn.key_speed_for_hammer(hammer_speed(100.0)))
    assert cn.hammer_return(60, 0.008, 2.0, offset=40)
    out = cn.process(4800, telemetry=True, audit=True)
    assert out["mics"].shape == (2, 4800) and out["mics"].dtype == np.float32
    assert np.max(np.abs(out["mics"])) > 0.0
    assert np.max(out["force"]) > 0.0
    assert np.max(out["balance_error"]) < 1e-9
    b = cn.books
    assert b["max_balance_error"] < 1e-9
    assert b["injected"] == pytest.approx(
        cn.energy + b["case_dissipated"] + b["contact_dissipated"] + b["caught"], rel=1e-9
    )
    assert cn.solver_failures == 0
    assert cn.active_impacts == 0


def test_louder_thump_at_ff() -> None:
    """B20's placeholder criterion: the thump's radiated energy over 30 ms rises by at least
    20 dB from velocity 20 to 120 (DESIGN.md L447: louder key thump at ff)."""
    energies = []
    for vel in (20.0, 60.0, 120.0):
        cn = bdsmcore.CaseNoiseD()
        cn.key_bottom(60, cn.key_speed_for_hammer(hammer_speed(vel)))
        x = cn.process(int(0.03 * FS))["mics"].astype(np.float64)
        energies.append(float(np.sum(x * x)) / FS)
    assert energies[0] < energies[1] < energies[2]
    assert 10.0 * math.log10(energies[2] / energies[0]) >= 20.0


def test_block_size_invariance_and_events() -> None:
    def run(block: int) -> np.ndarray:
        cn = bdsmcore.CaseNoise()
        events = {3: [("key", 60, 0.5)], 70: [("hammer", 60, 2.0)], 300: [("press", 2, 0.2)]}
        chunks = []
        t = 0
        while t < 2400:
            n = min(block, 2400 - t)
            for when, evs in events.items():
                if t <= when < t + n:
                    for kind, idx, v in evs:
                        if kind == "key":
                            assert cn.key_bottom(idx, v, when - t)
                        elif kind == "hammer":
                            assert cn.hammer_return(idx, 0.008, v, when - t)
                        else:
                            assert cn.pedal_impact(idx, True, v, when - t)
            chunks.append(cn.process(n)["mics"])
            t += n
        return np.concatenate(chunks, axis=1)

    a = run(2400)
    for block in (1, 37, 256):
        np.testing.assert_array_equal(run(block), a)
    cn = bdsmcore.CaseNoise()
    assert not cn.key_bottom(20, 1.0)
    assert not cn.key_bottom(60, 0.0)
    assert not cn.pedal_impact(3, True, 0.1)
    assert not cn.hammer_return(60, 0.0, 1.0)
    with pytest.raises(ValueError):
        bdsmcore.CaseNoise(slots=0)
    assert cn.process(0)["mics"].shape == (2, 0)


def test_empty_block_applies_its_events_at_the_next_block_start() -> None:
    """engine.hpp: a block of n = 0 applies its events at sample_time(). A key queued at offset 5
    before process(0) takes effect at the next block's start, before that block's own events:
    the same output as both keys pushed at offset 0 of one block."""
    a = bdsmcore.CaseNoiseD()
    assert a.key_bottom(40, 0.5, 5)
    assert a.process(0)["mics"].shape == (2, 0)
    assert a.sample_time == 0 and a.pending_events == 1
    assert a.key_bottom(80, 0.9, 0)
    x = a.process(400)["mics"]
    b = bdsmcore.CaseNoiseD()
    assert b.key_bottom(40, 0.5, 0)
    assert b.key_bottom(80, 0.9, 0)
    np.testing.assert_array_equal(x, b.process(400)["mics"])
    assert int(np.flatnonzero(x[0])[0]) == 2  # two samples of travel from the block's start


def test_case_sleeps_after_an_impact() -> None:
    cn = bdsmcore.CaseNoise()
    cn.key_bottom(60, cn.key_speed_for_hammer(hammer_speed(127.0)))
    x = cn.process(int(4.0 * FS), audit=True)["mics"]
    assert cn.idle
    assert cn.energy == 0.0
    b = cn.books
    assert 0.0 < b["slept"] <= cn.sleep_energy
    nonzero = np.nonzero(np.any(x != 0.0, axis=0))[0]
    last = int(nonzero[-1])
    hold = int(0.05 * FS)
    assert np.max(np.abs(x[:, last - hold : last + 1])) <= 10.0 ** (-110.0 / 20.0)
