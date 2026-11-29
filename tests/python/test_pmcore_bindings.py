"""pmcore binding contract: spec copies, input validation, strike results, per-key locking."""

from __future__ import annotations

import faulthandler
import math
import subprocess
import sys
import threading
import time

import numpy as np
import pytest

import pmcore

FS = 48000.0
KEYS = (pmcore.StringKey, pmcore.StringKeyD)


def c4_spec(unison: int = 1):
    spec = pmcore.default_piano_key(60, FS)
    spec.unison = unison
    return spec


# --------------------------------------------------------------------------- spec


@pytest.mark.parametrize("key_cls", KEYS)
def test_key_spec_is_a_copy(key_cls) -> None:
    """key.spec is a copy: writing to it must not reach the key's internal spec, which
    strike, the backcheck, the bridge-force tap and the output gain re-read."""
    spec = c4_spec(unison=1)
    key = key_cls(spec)
    assert key.spec is not key.spec
    key.spec.unison = 3  # an alias let this write past the key's one contact
    key.spec.output_gain = 123.0
    key.spec.hammer.mass_kg = 0.1
    key.spec.fs = 4800.0
    template = key.spec  # "use the key's spec as a template" must not touch the key
    template.horizontal_admittance_factor = 0.4
    assert key.spec.unison == 1
    assert key.spec.output_gain == spec.output_gain
    assert key.spec.hammer.mass_kg == spec.hammer.mass_kg
    assert key.spec.fs == FS
    assert key.spec.horizontal_admittance_factor == spec.horizontal_admittance_factor
    # ... and the key still renders exactly like an untouched one, with a balanced audit.
    ref = key_cls(spec)
    for k in (key, ref):
        k.strike_velocity(100)
    a = key.render(int(0.1 * FS), telemetry=True, audit=True)
    b = ref.render(int(0.1 * FS), telemetry=True, audit=True)
    for name in ("out", "force", "bridge_force"):
        np.testing.assert_array_equal(a[name], b[name])
    assert key.max_balance_error == ref.max_balance_error


# --------------------------------------------------------------------------- validation


@pytest.mark.parametrize("unison", [0, -1, 4])
@pytest.mark.parametrize("key_cls", KEYS)
def test_bad_unison_raises_value_error(key_cls, unison: int) -> None:
    spec = c4_spec()
    spec.unison = unison
    with pytest.raises(ValueError, match="unison"):
        key_cls(spec)


@pytest.mark.parametrize("unison", [100_000, 2**31 - 1])
def test_huge_unison_is_rejected_before_any_read(unison: int) -> None:
    """Huge unisons crashed (SIGBUS) or hung inside required_bytes, which read
    spec.strings[i] far past the 3-element array. Run in a subprocess with a timeout so a
    regression fails instead of taking the test run down."""
    code = (
        "import pmcore\n"
        "s = pmcore.default_piano_key(60, 48000.0)\n"
        f"s.unison = {unison}\n"
        "for cls in (pmcore.StringKey, pmcore.StringKeyD):\n"
        "    try:\n"
        "        cls(s)\n"
        "    except ValueError as e:\n"
        "        print('ValueError:', e)\n"
    )
    proc = subprocess.run(
        [sys.executable, "-c", code], capture_output=True, text=True, timeout=60, check=False
    )
    assert proc.returncode == 0, (proc.returncode, proc.stderr)
    assert proc.stdout.count("ValueError: StringKeySpec.unison must be 1..3") == 2, proc.stdout


@pytest.mark.parametrize("fs", [0.0, -48000.0, float("nan"), float("inf")])
def test_bad_fs_raises_value_error(fs: float) -> None:
    spec = c4_spec()
    spec.fs = fs
    with pytest.raises(ValueError, match="fs"):
        pmcore.StringKey(spec)


def test_out_of_range_field_is_named_in_the_value_error() -> None:
    spec = c4_spec()
    spec.pickup_position = 1.5
    with pytest.raises(ValueError, match="pickup_position"):
        pmcore.StringKey(spec)
    spec = c4_spec()
    hammer = spec.hammer
    hammer.felt_alpha = 0.8  # below 1: not a valid Hunt-Crossley exponent
    spec.hammer = hammer
    with pytest.raises(ValueError, match=r"hammer\.felt"):
        pmcore.StringKey(spec)


@pytest.mark.parametrize("key_cls", KEYS)
def test_string_modes_index_is_bounds_checked(key_cls) -> None:
    key = key_cls(c4_spec(unison=1))
    assert key.string_modes() == key.string_modes(0) > 0
    for i in (1, 2, 3, -1, 20):  # 1 and 2 returned 0, 3 and up read past the strings array
        with pytest.raises(IndexError):
            key.string_modes(i)
    key3 = key_cls(c4_spec(unison=3))
    assert all(key3.string_modes(i) > 0 for i in range(3))
    with pytest.raises(IndexError):
        key3.string_modes(3)


# --------------------------------------------------------------------------- strike


@pytest.mark.parametrize("key_cls", KEYS)
def test_strike_returns_whether_the_key_took_it(key_cls) -> None:
    """The core ignores a strike whose hammer speed is not finite and positive and says so;
    the binding returned None either way, so a dropped strike was silent."""
    key = key_cls(c4_spec())
    for speed in (0.0, -2.0, math.nan, math.inf, -math.inf):
        assert key.strike(speed) is False, speed
    assert key.strike_velocity(math.nan) is False
    assert key.strike_velocity(1e6) is False  # v_min (v_max / v_min)^(1e6 / 127) is inf
    assert np.max(np.abs(key.render(int(0.05 * FS))["out"])) == 0.0  # nothing struck
    assert key.strike(3.0) is True
    assert np.max(np.abs(key.render(int(0.05 * FS))["out"])) > 0.0
    assert key_cls(c4_spec()).strike_velocity(100) is True


# --------------------------------------------------------------------------- threads


def _struck_key(unison: int = 3):
    key = pmcore.StringKey(c4_spec(unison=unison))
    key.strike_velocity(100)
    return key


def _render_in_threads(key, n: int, threads: int) -> list[np.ndarray]:
    """Start `threads` renders of n samples on one key at the same moment."""
    outs: list[np.ndarray | None] = [None] * threads
    barrier = threading.Barrier(threads)

    def work(i: int) -> None:
        barrier.wait()
        outs[i] = key.render(n)["out"]

    pool = [threading.Thread(target=work, args=(i,)) for i in range(threads)]
    for t in pool:
        t.start()
    for t in pool:
        t.join()
    assert all(o is not None for o in outs), "a render thread raised"
    return [o for o in outs if o is not None]


def test_two_threads_rendering_one_key_get_the_serial_result() -> None:
    """render() releases the GIL. Two threads rendering one key at once raced on the
    cluster and modal state and turned it to NaN; with the per-key lock the renders run
    one after the other, so the two outputs are the two serial chunks in some order."""
    n = int(0.5 * FS)
    ref = _struck_key()
    serial = [ref.render(n)["out"], ref.render(n)["out"]]
    for _ in range(3):
        a, b = _render_in_threads(_struck_key(), n, threads=2)
        assert np.all(np.isfinite(a)) and np.all(np.isfinite(b))
        in_order = np.array_equal(a, serial[0]) and np.array_equal(b, serial[1])
        swapped = np.array_equal(a, serial[1]) and np.array_equal(b, serial[0])
        assert in_order or swapped


def test_strike_during_a_render_waits_for_it() -> None:
    """A strike from another thread lands before or after a render, never inside it."""
    n = int(0.5 * FS)
    ref_after = _struck_key()
    render_then_strike = ref_after.render(n)["out"]
    ref_before = _struck_key()
    ref_before.strike_velocity(40)
    strike_then_render = ref_before.render(n)["out"]

    key = _struck_key()
    started = threading.Barrier(2)
    result: dict[str, np.ndarray] = {}

    def work() -> None:
        started.wait()
        result["out"] = key.render(n)["out"]

    t = threading.Thread(target=work)
    t.start()
    started.wait()
    time.sleep(0.002)  # land the strike inside the render (it takes tens of ms)
    key.strike_velocity(40)
    t.join()
    out = result["out"]
    assert np.array_equal(out, render_then_strike) or np.array_equal(out, strike_then_render)


def test_getters_during_a_render_do_not_deadlock() -> None:
    """Getters release the GIL before they wait for the key's lock. Waiting for the lock
    with the GIL held would deadlock against the render thread re-taking the GIL, so a
    watchdog turns a hang into a failure."""
    n = int(0.5 * FS)
    expected = _struck_key().render(n)["out"]
    key = _struck_key()
    result: dict[str, np.ndarray] = {}
    t = threading.Thread(target=lambda: result.update(out=key.render(n)["out"]))
    faulthandler.dump_traceback_later(120, exit=True)
    try:
        t.start()
        values = []
        while t.is_alive():
            values += [key.energy, key.max_balance_error, key.newton_failures]
            _ = (key.newton_iterations, key.string_modes(0), key.spec.unison)
        t.join()
    finally:
        faulthandler.cancel_dump_traceback_later()
    assert np.all(np.isfinite(values))
    np.testing.assert_array_equal(result["out"], expected)  # reads do not disturb the render
