"""bdsmcore binding contract: spec copies, input validation, strike results, per-key locking, the
threads a key renders on, and what a fork leaves of it.

The threaded tests run their scenario in a child process: run this file as a script with
a scenario name (python tests/python/test_bdsmcore_bindings.py two_threads).
"""

from __future__ import annotations

import ctypes
import faulthandler
import gc
import math
import multiprocessing
import random
import re
import subprocess
import sys
import threading
import time
import traceback
import warnings
from collections.abc import Callable
from typing import Any

import numpy as np
import pytest

import bdsmcore

FS = 48000.0
KEYS = (bdsmcore.StringKeyF, bdsmcore.StringKeyD)


def c4_spec(unison: int = 1):
    spec = bdsmcore.default_piano_key(60, FS)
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
        "import bdsmcore\n"
        "s = bdsmcore.default_piano_key(60, 48000.0)\n"
        f"s.unison = {unison}\n"
        "for cls in (bdsmcore.StringKeyF, bdsmcore.StringKeyD):\n"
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
        bdsmcore.StringKey(spec)


def test_out_of_range_field_is_named_in_the_value_error() -> None:
    spec = c4_spec()
    spec.pickup_position = 1.5
    with pytest.raises(ValueError, match="pickup_position"):
        bdsmcore.StringKey(spec)
    spec = c4_spec()
    hammer = spec.hammer
    hammer.felt_alpha = 0.8  # below 1: not a valid Hunt-Crossley exponent
    spec.hammer = hammer
    with pytest.raises(ValueError, match=r"hammer\.felt"):
        bdsmcore.StringKey(spec)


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


# --------------------------------------------------------------------------- mode designs


def test_a_modes_role_sets_its_level_and_not_its_poles() -> None:
    """design_resonant_mode's role (ADR-0005, T22): the same c_q and delta whatever it is, and for a
    quasistatic mode the physical compliance at rest, which a plain one near 0.2 fs misses."""
    mode = 9000.0, 40.0, 0.02, FS  # Hz, 1/s, kg
    plain = bdsmcore.design_resonant_mode(*mode)
    assert plain == bdsmcore.design_resonant_mode(*mode, role=bdsmcore.ModeRole.plain)
    quasi = bdsmcore.design_resonant_mode(*mode, role=bdsmcore.ModeRole.quasistatic)
    assert (quasi["c_q"], quasi["delta"]) == (plain["c_q"], plain["delta"])
    compliance = 1.0 / (mode[2] * ((2.0 * math.pi * mode[0]) ** 2 + mode[1] ** 2))
    assert quasi["y0"] / quasi["c_q"] == pytest.approx(compliance, rel=1e-12)
    assert plain["y0"] / plain["c_q"] < 0.8 * compliance


# --------------------------------------------------------------------------- strike


MAX_SPEED_MPS = 100.0  # HammerSpec::kMaxSpeedMps


@pytest.mark.parametrize("key_cls", KEYS)
def test_strike_returns_whether_the_key_took_it(key_cls) -> None:
    """The core ignores a strike whose hammer speed is not finite and in (0, 100] m/s
    (HammerSpec::kMaxSpeedMps) and says so; the binding returned None either way, so a
    dropped strike was silent."""
    key = key_cls(c4_spec())
    too_fast = (150.0, math.nextafter(MAX_SPEED_MPS, math.inf), 1e50)
    for speed in (0.0, -2.0, math.nan, math.inf, -math.inf, *too_fast):
        assert key.strike(speed) is False, speed
    assert key.strike_velocity(math.nan) is False
    assert key.strike_velocity(1e6) is False  # v_min (v_max / v_min)^(1e6 / 127) is inf
    assert np.max(np.abs(key.render(int(0.05 * FS))["out"])) == 0.0  # nothing struck
    assert key.strike(3.0) is True
    assert np.max(np.abs(key.render(int(0.05 * FS))["out"])) > 0.0
    assert key_cls(c4_spec()).strike_velocity(100) is True
    assert key_cls(c4_spec()).strike(MAX_SPEED_MPS) is True


@pytest.mark.parametrize("key_cls", KEYS)
def test_strike_docstrings_state_the_speed_bound_the_key_enforces(key_cls) -> None:
    """help(StringKey.strike) said a strike is refused only for a speed that is not finite
    and positive, but the core also refuses one above HammerSpec::kMaxSpeedMps: a speed
    sweep past 100 m/s got False with no documented reason."""
    bound = re.compile(r"finite and in \(0, (\d+)\] m/s\s+\(HammerSpec::kMaxSpeedMps\)")
    for method in (key_cls.strike, key_cls.strike_velocity):
        found = bound.search(method.__doc__)
        assert found is not None, method.__doc__
        assert float(found.group(1)) == MAX_SPEED_MPS, method.__doc__


# --------------------------------------------------------------------------- velocity map


@pytest.mark.parametrize("key_cls", KEYS)
def test_velocity_127_strikes_a_spec_at_the_speed_bound(key_cls) -> None:
    """With v_min 0.3 m/s and v_max 100 m/s (HammerSpec::kMaxSpeedMps), v_min (v_max / v_min)
    rounded to 100.00000000000001 m/s at velocity 127, which strike() refused: a spec every
    validator accepts dropped its loudest note."""
    spec = c4_spec()
    hammer = spec.hammer
    hammer.v_min_mps, hammer.v_max_mps = 0.3, 100.0
    spec.hammer = hammer
    assert hammer.speed_for_velocity(127) == 100.0
    assert hammer.speed_for_velocity(0) == 0.3
    key = key_cls(spec)
    assert key.strike_velocity(127) is True
    assert np.max(np.abs(key.render(int(0.01 * FS))["out"])) > 0.0


# Velocities just inside the ends of the curve, where rounding still crossed them.
JUST_BELOW_127 = math.nextafter(127.0, 0.0)
JUST_ABOVE_0 = math.nextafter(0.0, 1.0)


def test_every_velocity_maps_between_v_min_and_v_max() -> None:
    """speed_for_velocity is v_min exactly at velocity 0 and v_max exactly at 127, and never
    outside the two in between: just below 127, rounding put the speed one ulp past v_max
    (or below it, on a falling curve) for hundreds of v_min values."""
    hammer = bdsmcore.HammerSpec()
    velocities = [0.0, JUST_ABOVE_0, *map(float, range(1, 127)), JUST_BELOW_127, 127.0]
    for v_max in (100.0, 6.0, 0.5):
        for i in range(1, 1000):  # v_min from 0.1 to 99.9 m/s, rising and falling curves
            hammer.v_min_mps, hammer.v_max_mps = i / 10.0, v_max
            lo, hi = min(i / 10.0, v_max), max(i / 10.0, v_max)
            speeds = [hammer.speed_for_velocity(v) for v in velocities]
            assert speeds[0] == i / 10.0 and speeds[-1] == v_max, (i / 10.0, v_max)
            outside = [(v, s) for v, s in zip(velocities, speeds, strict=True) if not lo <= s <= hi]
            assert not outside, (i / 10.0, v_max, outside)
    # Outside [0, 127] the curve still extrapolates (strike() refuses what it cannot take).
    hammer.v_min_mps, hammer.v_max_mps = 0.5, 6.0
    assert hammer.speed_for_velocity(254.0) == pytest.approx(6.0 * 6.0 / 0.5)
    assert hammer.speed_for_velocity(-127.0) == pytest.approx(0.5 * 0.5 / 6.0)


# --------------------------------------------------------------------------- threads=
#
# A key made with threads=N shares each render's work among N threads: the caller's and N - 1 of
# the key's own (bindings/python/key_pool.hpp). It must give the bits of the key without them,
# which steps serially, in every array it returns.

THREAD_COUNTS = (2, 4, 8)
# Renders around the pool's blocks of 1024 samples, struck before the second and the fifth.
RENDER_LENGTHS = (0, 1, 1023, 1024, 1025, 1500)
STRUCK_BEFORE = {1: 110, 4: 60}
ALL_KEYS = (bdsmcore.StringKeyF, bdsmcore.StringKeyD, bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD)


def _key(key_cls, threads: int = 1, substeps: int = 0) -> Any:
    """A three-string C4 of either kind on `threads` threads; substeps: its contact's sub-steps."""
    bridge = key_cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD)
    spec = bdsmcore.default_bridge_key(60, FS) if bridge else c4_spec(unison=3)
    spec.substeps = substeps
    return key_cls(spec, threads=threads)


def _bits(arrays: dict[str, np.ndarray]) -> dict[str, bytes]:
    """A render's arrays as bytes: equal means bit for bit, signed zeros and all."""
    return {name: a.tobytes() for name, a in arrays.items()}


def _play(key: Any, audit: bool) -> list[dict[str, bytes]]:
    """The bits of RENDER_LENGTHS' renders, with every array a key of its kind can give."""
    bridge = isinstance(key, bdsmcore.BridgeKeyF | bdsmcore.BridgeKeyD)
    options = {"audit": audit, "drive": True} if bridge else {"audit": audit, "telemetry": True}
    renders = []
    for i, n in enumerate(RENDER_LENGTHS):
        if i in STRUCK_BEFORE:
            assert key.strike_velocity(STRUCK_BEFORE[i])
        renders.append(_bits(key.render(n, **options)))
    return renders


@pytest.mark.parametrize("substeps", [0, 4])
@pytest.mark.parametrize("key_cls", ALL_KEYS)
def test_a_key_gives_the_same_bits_on_any_number_of_threads(key_cls, substeps: int) -> None:
    """Every array of every render, with and without the audit, at 2, 4 and 8 threads against one,
    whether or not the machine has as many cores; and the threads came and did a part of the
    work."""
    serial, audited = _key(key_cls, 1, substeps), _key(key_cls, 1, substeps)
    reference, checked = _play(serial, audit=False), _play(audited, audit=True)
    assert any(np.frombuffer(r["out"], np.float32).any() for r in reference), "nothing sounded"
    assert audited.max_balance_error > 0.0, "the audit recorded nothing"
    assert serial.pool_stats == {"threads": 1, "blocks": 0, "joins": 0, "units": [0]}
    blocks = sum(-(-n // 1024) for n in RENDER_LENGTHS)
    joins, shared, work = 0, 0, set()
    for threads in THREAD_COUNTS:
        key = _key(key_cls, threads, substeps)
        assert _play(key, audit=False) == reference, f"{threads} threads"
        assert key.energy == serial.energy
        stats = key.pool_stats
        assert (key.threads, stats["threads"], stats["blocks"]) == (threads, threads, blocks)
        assert len(stats["units"]) == threads
        joins += stats["joins"]
        shared += sum(stats["units"][1:])
        work.add(sum(stats["units"]))
        key = _key(key_cls, threads, substeps)
        assert _play(key, audit=True) == checked, f"{threads} threads, audited"
        assert key.max_balance_error == audited.max_balance_error
    assert joins > 0, "no thread but the caller ever came to a block"
    # Only the key on the bridge has enough to do for another thread to get a piece of it whatever
    # else the machine does.
    if key_cls in (bdsmcore.BridgeKeyF, bdsmcore.BridgeKeyD):
        assert shared > 0, "the caller did all of the work"
    assert len(work) == 1 and work != {0}, f"the units of work differ with the threads: {work}"


@pytest.mark.parametrize("threads", [0, -1, bdsmcore.MAX_THREADS + 1])
@pytest.mark.parametrize("key_cls", ALL_KEYS)
def test_threads_outside_the_range_raise(key_cls, threads: int) -> None:
    with pytest.raises(ValueError, match=rf"threads must be 1\.\.64, got {threads}"):
        _key(key_cls, threads)


@pytest.mark.skipif(sys.platform != "darwin", reason="Linux has no quality of service")
def test_a_threaded_render_raises_its_callers_quality_of_service() -> None:
    """A thread of a low class renders at the class of its key's threads, user-interactive, and has
    its own back afterwards (key_pool.hpp): the scheduler would keep it below the threads that wait
    for it. A render on one thread changes nothing."""
    libc = ctypes.CDLL(None)
    libc.pthread_self.restype = ctypes.c_void_p
    libc.pthread_get_qos_class_np.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
    utility, interactive = 0x11, 0x21  # <sys/qos.h>

    def class_of(thread: int) -> tuple[int, int]:
        qos, relative = ctypes.c_uint(), ctypes.c_int()
        status = libc.pthread_get_qos_class_np(thread, ctypes.byref(qos), ctypes.byref(relative))
        assert status == 0
        return qos.value, relative.value

    for threads, during in ((3, interactive), (1, utility)):
        key = _struck_key(threads=threads)
        started = threading.Event()
        ends: dict[str, Any] = {}

        def work(key=key, started=started, ends=ends) -> None:
            assert libc.pthread_set_qos_class_self_np(utility, -2) == 0
            ends["thread"] = libc.pthread_self()
            started.set()
            key.render(int(5.0 * FS))
            ends["after"] = class_of(ends["thread"])

        renderer = threading.Thread(target=work)
        renderer.start()
        started.wait()
        seen = set()
        while "after" not in ends and renderer.is_alive():
            seen.add(class_of(ends["thread"])[0])
            time.sleep(0.001)
        renderer.join()
        assert during in seen and seen <= {utility, during}, (threads, seen)
        assert ends["after"] == (utility, -2)


def test_the_performance_cluster_has_cores() -> None:
    cores = bdsmcore.performance_cluster_cores()
    assert isinstance(cores, int) and 1 <= cores <= (multiprocessing.cpu_count() or 1)


# --------------------------------------------------------------------------- Python's threads
#
# Each threaded scenario runs in a child process (this file run as a script) under a
# watchdog. A lock-order regression deadlocks: one thread holds the key's lock and waits
# for the GIL while another holds the GIL and waits for the lock. In-process, that hung
# the whole pytest run; in a child it fails the test, with every thread's stack.

WATCHDOG_S = 30.0  # the child dumps its stacks and exits; a scenario takes 1 to 5 s
CHILD_TIMEOUT_S = WATCHDOG_S + 15.0  # backstop if the child cannot even do that


def _run_in_child(scenario: str) -> None:
    try:
        proc = subprocess.run(
            [sys.executable, __file__, scenario],
            capture_output=True,
            text=True,
            timeout=CHILD_TIMEOUT_S,
            check=False,
        )
    except subprocess.TimeoutExpired as e:  # its output is bytes whatever text= says
        err = e.stderr.decode(errors="replace") if isinstance(e.stderr, bytes) else e.stderr
        pytest.fail(f"{scenario}: no result after {CHILD_TIMEOUT_S:.0f} s (deadlock?)\n{err}")
    # stderr holds the failed assert, or the watchdog's "Timeout" and every thread's stack.
    assert proc.returncode == 0, f"{scenario}: rc {proc.returncode}\n{proc.stderr}"
    assert proc.stdout.strip().endswith("ok"), proc.stdout


def _struck_key(unison: int = 3, threads: int = 1):
    key = bdsmcore.StringKey(c4_spec(unison=unison), threads=threads)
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


def _two_threads(key_threads: int = 1) -> None:
    n = int(0.5 * FS)
    ref = _struck_key()
    serial = [ref.render(n)["out"], ref.render(n)["out"]]
    for _ in range(3):
        a, b = _render_in_threads(_struck_key(threads=key_threads), n, threads=2)
        assert np.all(np.isfinite(a)) and np.all(np.isfinite(b)), "a render went non-finite"
        in_order = np.array_equal(a, serial[0]) and np.array_equal(b, serial[1])
        swapped = np.array_equal(a, serial[1]) and np.array_equal(b, serial[0])
        assert in_order or swapped, "the two renders interleaved"


def test_two_threads_rendering_one_key_get_the_serial_result() -> None:
    """render() releases the GIL. Two threads rendering one key at once raced on the
    cluster and modal state and turned it to NaN; with the per-key lock the renders run
    one after the other, so the two outputs are the two serial chunks in some order.
    A render that took the lock before it released the GIL deadlocks here."""
    _run_in_child("two_threads")


def _two_threads_on_threaded_keys() -> None:
    _two_threads(key_threads=3)
    # And a key each, both rendering at once, each on threads of its own.
    n = int(0.5 * FS)
    expected = _struck_key().render(n)["out"]
    keys = [_struck_key(threads=3) for _ in range(2)]
    outs: dict[int, np.ndarray] = {}
    workers = [
        threading.Thread(target=lambda i=i: outs.update({i: keys[i].render(n)["out"]}))
        for i in range(2)
    ]
    for t in workers:
        t.start()
    for t in workers:
        t.join()
    assert all(np.array_equal(outs[i], expected) for i in range(2)), "two keys disturbed each other"


def test_two_threads_rendering_threaded_keys_get_the_serial_result() -> None:
    """The same with keys that render on three threads each: a key's pool has one caller at a
    time, whichever Python thread it is, and two keys have a pool each."""
    _run_in_child("two_threads_on_threaded_keys")


def _strike_during() -> None:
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


def test_strike_during_a_render_waits_for_it() -> None:
    """A strike from another thread lands before or after a render, never inside it."""
    _run_in_child("strike_during")


def _getters_during() -> None:
    n = int(0.5 * FS)
    expected = _struck_key().render(n)["out"]
    key = _struck_key()
    result: dict[str, np.ndarray] = {}
    t = threading.Thread(target=lambda: result.update(out=key.render(n)["out"]))
    t.start()
    values = []
    while t.is_alive():
        values += [key.energy, key.max_balance_error, key.newton_failures]
        _ = (key.newton_iterations, key.string_modes(0), key.spec.unison)
    t.join()
    assert np.all(np.isfinite(values))
    assert np.array_equal(result["out"], expected), "reads disturbed the render"


def test_getters_during_a_render_do_not_deadlock() -> None:
    """Getters called while another thread renders wait for the render, then read, and the
    reads do not disturb it. A getter holding the GIL while it waits would not deadlock
    against today's render, which unlocks before it re-takes the GIL, but it would freeze
    every other Python thread (the next test checks that); with a render that re-took the
    GIL while still holding the lock, it would deadlock here."""
    _run_in_child("getters_during")


def _getter_wait(n: int, key_threads: int) -> tuple[float, int]:
    """(seconds a getter waited for an n-sample render on another thread, ticks a third
    thread made inside that wait, away from its ends), on a key of `key_threads` threads."""
    key = _struck_key(threads=key_threads)
    ticks: list[float] = []
    stop = threading.Event()
    rendering = threading.Event()

    def tick() -> None:
        last = 0.0
        while not stop.is_set():
            now = time.perf_counter()
            if now - last > 1e-3:
                ticks.append(now)
                last = now

    def render() -> None:
        rendering.set()
        key.render(n)

    pool = [threading.Thread(target=tick), threading.Thread(target=render)]
    for t in pool:
        t.start()
    rendering.wait()
    time.sleep(0.05)  # the render releases the GIL and takes the key's lock
    t0 = time.perf_counter()
    _ = key.energy  # waits for the render
    t1 = time.perf_counter()
    stop.set()
    for t in pool:
        t.join()
    # A getter holding the GIL through its wait lets the ticker run only within a switch
    # interval or two (5 ms each) of either end.
    margin = 0.25 * (t1 - t0)
    return t1 - t0, sum(1 for t in ticks if t0 + margin < t < t1 - margin)


def _python_runs_while_a_getter_waits(key_threads: int = 1) -> None:
    n = int(10.0 * FS)  # about 0.2 s of rendering here; doubled until the getter waits
    for _ in range(4):
        waited, inside = _getter_wait(n, key_threads)
        if waited > 0.1:
            break
        n *= 2
    assert waited > 0.1, (
        f"the getter waited only {waited:.3f} s: the render ended first, or it does not "
        "hold the key's lock"
    )
    assert inside > 0, f"no other Python thread ran in the getter's {waited:.3f} s wait"


def test_python_threads_run_while_a_getter_waits_for_a_render() -> None:
    """A getter waits for the key's lock with the GIL released, so while it waits for a
    render, other Python threads keep running. A getter that waited with the GIL held
    passed every other test here: it only froze the rest of the interpreter."""
    _run_in_child("python_runs_while_a_getter_waits")


def test_python_threads_run_while_a_key_renders_on_threads_of_its_own() -> None:
    """The same for a render shared among three threads: it holds no GIL either."""
    _run_in_child("python_runs_during_a_threaded_render")


# --------------------------------------------------------------------------- forks
#
# fork() copies a process with the calling thread alone. A key's other threads do not exist in the
# child, and neither does a Python thread that was rendering a key at that moment, so the child must
# render an idle key by itself and refuse one that was in use, without waiting for anybody
# (bindings/python/fork_lock.hpp, key_pool.hpp). Linux only: nothing forks a process of several
# threads on macOS, whose own frameworks do not survive it. By hand the scenarios run there too.

forks = pytest.mark.skipif(sys.platform != "linux", reason="forks a process of several threads")


def _in_a_fork(task: Callable[[], Any]) -> Any:
    """What task() returns in a child of this process, made with fork(). Its exceptions, and a
    child that dies or does not answer, fail here."""
    context = multiprocessing.get_context("fork")
    mine, childs = context.Pipe(duplex=False)

    def work() -> None:
        try:
            childs.send((True, task()))
        except BaseException:
            childs.send((False, traceback.format_exc()))

    child = context.Process(target=work)
    with warnings.catch_warnings():
        # "This process is multi-threaded, use of fork() may lead to deadlocks in the child":
        # the case under test.
        warnings.simplefilter("ignore", DeprecationWarning)
        child.start()
    childs.close()  # the child has its own end: with this one shut, its death ends the wait
    if not mine.poll(WATCHDOG_S / 2):
        child.kill()
        raise AssertionError("the forked child hung")
    try:
        good, answer = mine.recv()
    except EOFError:
        good, answer = False, "no answer"
    child.join()
    mine.close()
    assert good, f"in the forked child (exit code {child.exitcode}):\n{answer}"
    return answer


def _fork_idle() -> None:
    """Keys idle at the fork, one of each kind, rendered before it."""
    n = 3000
    kinds = [(cls, substeps) for cls in ALL_KEYS for substeps in (0, 4)]
    keys, expected = [], []
    for cls, substeps in kinds:
        for threads in (1, 4):
            key = _key(cls, threads, substeps)
            key.strike_velocity(100)
            key.render(n)
            if threads == 1:
                expected.append(_bits(key.render(n)))
            else:
                keys.append(key)

    def child() -> tuple:
        counts = [k.threads for k in keys]
        renders = [_bits(k.render(n)) for k in keys]
        # A key made here has threads of its own: given half a second of audio, one of them comes.
        fresh = _key(bdsmcore.StringKeyD, 2)
        fresh.strike_velocity(100)
        fresh.render(n)
        bits = _bits(fresh.render(n))
        fresh.render(int(0.5 * FS))
        made_here = (fresh.threads, fresh.pool_stats["joins"] > 0, bits)
        keys.clear()  # and the old ones go without waiting for threads that do not exist
        gc.collect()
        return counts, renders, made_here

    counts, renders, made_here = _in_a_fork(child)
    assert counts == [1] * len(kinds), "the child has the caller alone"
    assert renders == expected, "the child's bits"
    assert made_here == (2, True, expected[kinds.index((bdsmcore.StringKeyD, 0))])
    # The parent's keys go on with their threads.
    joins = [k.pool_stats["joins"] for k in keys]
    assert [_bits(k.render(n)) for k in keys] == expected, "the parent's bits"
    assert [k.threads for k in keys] == [4] * len(kinds)
    assert sum(k.pool_stats["joins"] for k in keys) > sum(joins)


@forks
def test_a_forked_child_renders_idle_keys_alone_with_the_same_bits() -> None:
    _run_in_child("fork_idle")


def _knocked_case(knocks: int) -> Any:
    """The case, knocked on every 2.5 s and never quiet enough to sleep."""
    case = bdsmcore.CaseNoise(sleep_bound_dbfs=-1000.0)
    for i in range(knocks):
        assert case.key_bottom(60, 2.0, offset=int(2.5 * i * FS))
    return case


def _struck_bridge_key(threads: int = 1) -> Any:
    key = _key(bdsmcore.BridgeKeyD, threads)
    key.strike_velocity(100)
    return key


def _fork_during() -> None:
    """A fork while three other Python threads are inside a render: one of a string key on four
    threads, whose own threads are in the middle of the engine's work, one of a key on the bridge on
    one, and one of the case; beside an idle object of each kind."""
    n = int(10.0 * FS)  # half a second or more of rendering
    few = 3000
    long_render = _struck_key().render(n)["out"]
    # What the idle ones are to give, in the child and in the parent.
    idle_bits = [
        _bits(_struck_key().render(few)),
        _bits(_struck_bridge_key().render(few)),
        _bits(_knocked_case(1).process(few)),
    ]
    idle = {"key": _struck_key(threads=4), "bridge": _struck_bridge_key(), "case": _knocked_case(1)}
    busy = {
        "key": _struck_key(threads=4),
        "bridge": _struck_bridge_key(),
        "case": _knocked_case(24),  # a minute of audio: half a second or more of rendering
    }
    result: dict[str, np.ndarray] = {}
    inside = threading.Barrier(4)

    def work(name: str, call: Callable[[], np.ndarray]) -> None:
        inside.wait()
        result[name] = call()

    calls = {
        "key": lambda: busy["key"].render(n)["out"],
        "bridge": lambda: busy["bridge"].render(n)["out"],
        "case": lambda: busy["case"].process(int(60.0 * FS))["mics"],
    }
    threads = [threading.Thread(target=work, args=item) for item in calls.items()]
    for t in threads:
        t.start()
    inside.wait()
    time.sleep(0.1)  # each releases the GIL and takes its lock

    def render_idle() -> list[dict[str, bytes]]:
        return [
            _bits(idle["key"].render(few)),
            _bits(idle["bridge"].render(few)),
            _bits(idle["case"].process(few)),
        ]

    def child() -> tuple:
        refusals = []
        for name, call in (
            ("key", lambda: busy["key"].render(8)),
            ("key", lambda: busy["key"].strike(1.0)),
            ("key", lambda: busy["key"].energy),
            ("key", lambda: busy["key"].threads),
            ("key", lambda: busy["bridge"].render(8)),
            ("key", lambda: busy["bridge"].strike(1.0)),
            ("key", lambda: busy["bridge"].energy),
            ("case", lambda: busy["case"].process(8)),
            ("case", lambda: busy["case"].energy),
        ):
            try:
                refusals.append((name, f"no error: {call()!r}"))
            except RuntimeError as e:
                refusals.append((name, str(e)))
        bits = render_idle()
        idle.clear()  # the idle ones end here, their threads not waited for
        gc.collect()
        return refusals, bits

    refusals, bits = _in_a_fork(child)
    for what, text in refusals:
        assert text.startswith(
            f"this {what} was in use on another thread when the process was forked"
        ), text
    assert bits == idle_bits, "the idle objects in the child"
    for t in threads:
        t.join()
    assert np.array_equal(result["key"], long_render), "the parent's render"
    assert np.all(np.isfinite(result["bridge"])) and np.all(np.isfinite(result["case"]))
    assert render_idle() == idle_bits, "the idle objects in the parent"


@forks
def test_a_forked_child_refuses_what_was_in_use_and_renders_the_rest() -> None:
    """The child waited forever for a lock whose holder does not exist there: with a std::mutex
    every call on a busy object hung."""
    _run_in_child("fork_during")


def _fork_often() -> None:
    """Forks while a thread renders one key in short pieces, so that many land where one piece has
    ended and the next has not begun: the child finds the key in use, or whole, at the piece it had
    come to, never a mixture of two moments."""
    piece, pieces, per_key = 300, 600, 40
    reference = _struck_key()
    order = {_bits(reference.render(piece))["out"]: i for i in range(pieces)}
    assert len(order) == pieces, "two pieces of the reference are the same"
    whole = refused = 0
    for key_threads in (1, 3, 1, 3):
        key = _struck_key(threads=key_threads)
        done, stop = [0], threading.Event()

        def work(key=key, done=done, stop=stop) -> None:
            while not stop.is_set() and done[0] < pieces - 4:
                key.render(piece)
                done[0] += 1

        def child(key=key) -> Any:
            try:
                return [order.get(_bits(key.render(piece))["out"], -1) for _ in range(2)]
            except RuntimeError as e:
                return str(e)

        renderer = threading.Thread(target=work)
        renderer.start()
        for _ in range(per_key):
            time.sleep(random.random() * 0.0005)
            if not renderer.is_alive():
                break
            before = done[0]
            answer = _in_a_fork(child)
            if isinstance(answer, str):
                assert answer.startswith("this key was in use on another thread"), answer
                refused += 1
            else:
                # Two pieces of the reference, one after the other, from where the thread had come.
                first, second = answer
                assert before <= first <= done[0] + 1 and second == first + 1, (before, answer)
                whole += 1
        stop.set()
        renderer.join()
    print(f"{whole} children found the key whole, {refused} in use")
    assert whole > 0 and refused + whole > per_key


@forks
def test_a_forked_child_never_finds_a_key_half_way_between_two_renders() -> None:
    """macOS's fork() copies the memory while the other threads run on: a render that ended
    meanwhile left the child the key's old memory under a lock that said free. No lock changes hands
    during a copy now (fork_lock.hpp)."""
    _run_in_child("fork_often")


SCENARIOS = {
    "two_threads": _two_threads,
    "two_threads_on_threaded_keys": _two_threads_on_threaded_keys,
    "strike_during": _strike_during,
    "getters_during": _getters_during,
    "python_runs_while_a_getter_waits": _python_runs_while_a_getter_waits,
    "python_runs_during_a_threaded_render": lambda: _python_runs_while_a_getter_waits(3),
    "fork_idle": _fork_idle,
    "fork_during": _fork_during,
    "fork_often": _fork_often,
}

if __name__ == "__main__":
    faulthandler.dump_traceback_later(WATCHDOG_S, exit=True)  # stacks, then exit code 1
    SCENARIOS[sys.argv[1]]()
    print("ok")
