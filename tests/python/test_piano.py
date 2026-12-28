# -- Tests / Piano for Python: bdsmcore's piano, a scene's piano and its renders -------------------
# OBJECT:    bindings/python/piano.cpp (PianoSpec, Piano), bdsmtools.render.piano (a scene made a
#            spec and played), the overrides of a scene, and the listening takes of piano_demo.py.
# INVARIANT: these tests judge the way in and out, never the sound: the physics (one key against
#            BridgeKey, energy, block sizes, dampers, una corda) is tests/cpp/test_piano.cpp's.
# ENFORCED:  by themselves; every render here is short: 88 keys cost about 0.1 ms a sample.
# SEE:       tests/cpp/test_piano.cpp; tests/python/test_piano_scene.py (the scene's fields and
#            limits); tests/python/test_bdsmcore_bindings.py (StringKey, bound the same way).
"""The whole piano from Python and from a scene (ADR-0002 steps A5 and A7).

Three questions, in three parts. Does the binding hand over what the C++ piano takes and gives:
the spec edited in place, a refusal naming its field, events at their samples, one caller at a
time? Does every field of a scene reach that spec? And does ``bdsmrender`` play a MIDI file through
it?

A spec is compared through :func:`snapshot`, which reads every field of it, nested ones too, into
plain numbers. So a field that no scene value reaches, or one a scene changes by accident, shows as
a difference and not as a feeling.
"""

from __future__ import annotations

import copy
import dataclasses
import json
import re
import threading
from pathlib import Path
from typing import Any

import numpy as np
import pytest
from made_up_board import made_up_board as board_to_17k

import bdsmcore
from bdsmtools.analysis import live_board_check
from bdsmtools.body import table as body_table
from bdsmtools.body.pianos import Piano
from bdsmtools.fem import board_table, mode_table
from bdsmtools.render import cli
from bdsmtools.render import piano as R
from bdsmtools.render import piano_scene as P
from bdsmtools.render.midi import CONTROL, NOTE_OFF, NOTE_ON, MidiEvent, write_midi
from bdsmtools.render.piano_demo import (
    TAKES,
    Take,
    measure_take,
    note_numbers,
    render_take,
    write_index,
)
from bdsmtools.render.scene import SceneError, SceneEvent

FS = 48000
C4 = 60


def on(note: int, velocity: int = 90) -> bytes:
    """A note-on message on channel 1."""
    return bytes([0x90, note, velocity])


def off(note: int) -> bytes:
    """A note-off message on channel 1, release velocity 64."""
    return bytes([0x80, note, 64])


def cc(controller: int, value: int) -> bytes:
    """A control change on channel 1."""
    return bytes([0xB0, controller, value])


def small_spec(*notes: int) -> Any:
    """The default piano with only these keys present: the same board, a fraction of the work."""
    spec = bdsmcore.default_piano_spec(float(FS))
    for i, key in enumerate(spec.keys):
        key.present = 21 + i in notes
    return spec


# --------------------------------------------------------------------------- the spec


def snapshot(obj: Any) -> Any:
    """obj as plain Python: every property of a bdsmcore object, by name, recursively."""
    if isinstance(obj, list | tuple):
        return [snapshot(v) for v in obj]
    if type(obj).__module__ != "bdsmcore":
        return obj
    if hasattr(type(obj), "__members__"):  # an enumeration's value
        return str(obj)
    return {
        name: snapshot(getattr(obj, name))
        for name, v in vars(type(obj)).items()
        if isinstance(v, property) and not name.startswith("_")
    }


def test_a_spec_is_edited_in_place_and_a_copy_is_another_piano() -> None:
    spec = bdsmcore.default_piano_spec(float(FS))
    assert spec.fs == FS
    assert [k.key.midi_note for k in spec.keys] == list(range(21, 109))
    before = snapshot(spec)
    other = bdsmcore.PianoSpec(spec)
    assert snapshot(other) == before
    spec.keys[39].hammer_gap_m = [0.0, 1e-4, 2e-4]
    spec.keys[39].key.hammer.mass_kg = 0.0123
    spec.control.params.touch.gamma = 1.5
    spec.control.pedals[0].curve.bite = 0.4
    spec.board.plate.loss_factor = 0.03
    spec.case_spec.bank.modes = 32
    assert spec.keys[39].hammer_gap_m == [0.0, 1e-4, 2e-4]
    assert spec.keys[39].key.hammer.mass_kg == 0.0123
    assert spec.control.params.touch.gamma == 1.5
    assert spec.control.pedals[0].curve.bite == 0.4
    assert spec.board.plate.loss_factor == 0.03
    assert spec.case_spec.bank.modes == 32
    assert snapshot(other) == before  # the copy did not move


def _set(path: str, value: Any):
    """A change to a spec: `path` as Python writes it after "spec."."""

    def change(spec: Any) -> None:
        *parents, last = path.split(".")
        obj = spec
        for p in parents:
            name, _, index = p.partition("[")
            obj = getattr(obj, name)
            if index:
                obj = obj[int(index[:-1])]
        setattr(obj, last, value)

    return change


@pytest.mark.parametrize(
    "change,message",
    [
        (_set("keys[39].hammer_gap_m", [0.0, 0.0, 0.006]), r"hammer_gap_m \(note 60\)"),
        (_set("keys[39].hammer_gap_m", [0.0, 0.0, -1e-6]), r"hammer_gap_m \(note 60\)"),
        (_set("keys[0].key.midi_note", 22), r"midi_note \(note 21\)"),
        (_set("keys[39].key.unison", 4), r"\(note 60\)"),
        (_set("keys[39].segment", 16), r"segment \(note 60\)"),
        (_set("damper_strength", float("nan")), "damper_strength"),
        (_set("una_corda_felt_scale", 0.0), "una_corda_felt_scale"),
        (_set("output_gain", float("inf")), "output_gain"),
        (_set("case_spec.bank.modes", 257), "case"),
        (_set("keys[39].damper.has_damper", False), r"dampers \(note 60\)"),
    ],
)
def test_a_spec_the_piano_cannot_be_built_from_names_the_field(change, message: str) -> None:
    """ValueError before anything is built: no arena is sized from a field out of range."""
    spec = bdsmcore.default_piano_spec(float(FS))
    change(spec)
    for cls in (bdsmcore.PianoF, bdsmcore.PianoD):
        with pytest.raises(ValueError, match=message):
            cls(spec)


def test_a_string_of_the_table_as_data() -> None:
    """piano_string is the row the builder reads: C4's first partial near 261.6 Hz (the table's
    inharmonicity and the bridge end move it by less than 5 cents), one value per partial."""
    spec = bdsmcore.default_piano_spec(float(FS))
    row = bdsmcore.piano_string(spec, C4)
    n = len(row["freq_hz"])
    assert abs(1200 * np.log2(row["freq_hz"][0] / 261.6256)) < 5.0
    assert np.all(np.diff(row["freq_hz"]) > 0)
    for name in ("decay_per_s", "mass_kg", "boundary_kg", "hammer", "damper"):
        assert row[name].shape == (n,) and np.all(np.isfinite(row[name]))
    assert 0 < row["modes_kept"] <= n
    assert row["freq_hz"][row["modes_kept"] - 1] < 0.45 * FS
    for note, unison in ((20, 0), (109, 0), (21, 1), (C4, 3), (C4, -1)):
        with pytest.raises(ValueError, match=r"no key for note|no string"):
            bdsmcore.piano_string(spec, note, unison)


def test_the_concert_grand_has_the_strings_that_its_board_is_computed_from() -> None:
    """One published list was read twice, into the engine's tables and into the numbers of the
    computed soundboard (bdsmtools/body/pianos/grand_274.json). Key by key they have as many
    strings, of the same length, with the same pull but for 1.6%: the engine counts the wire's
    stiffness in, which holds up a part of the pitch."""
    board = Piano.read("grand_274").numbers["strings"]
    model = bdsmcore.PianoModel.grand_274
    keys = [bdsmcore.default_piano_key(21 + k, float(FS), model) for k in range(88)]
    assert [key.unison for key in keys] == board["count"]
    strings = [key.strings[0] for key in keys]
    np.testing.assert_allclose([s.length_m for s in strings], board["speaking_m"], rtol=1e-9)
    np.testing.assert_allclose([s.tension_n for s in strings], board["tension_n"], rtol=2e-2)


# --------------------------------------------------------------------------- a render


def test_an_event_acts_at_its_sample() -> None:
    """A note-on at sample 100: silence through sample 100, then the case's thump and the strings.
    The hammer is thrown there and reaches C4's strings some samples later."""
    piano = bdsmcore.PianoD(small_spec(C4))
    r = piano.render(1000, [(100, on(C4))], watch=C4, parts=True)
    assert r["out"].shape == (2, 1000) and r["out"].dtype == np.float32
    assert np.all(r["out"][:, :100] == 0.0)
    assert np.any(r["out"] != 0.0)
    first_contact = int(np.flatnonzero(r["force"] > 0)[0])
    assert 100 <= first_contact < 200
    assert r["hammer_velocity"][99] == 0.0 and r["hammer_velocity"][100] != 0.0
    assert piano.sample_time == 1000


@pytest.mark.parametrize(
    "events",
    [
        [(10, on(C4)), (9, off(C4))],  # going back
        [(480, on(C4))],  # at the end
        [(-1, on(C4))],
        [(0, b"")],
        [(0, bytes([0x90, C4, 90, 0]))],  # four bytes
    ],
)
def test_events_that_cannot_be_placed_raise(events) -> None:
    piano = bdsmcore.PianoD(small_spec(C4))
    with pytest.raises(ValueError, match=r"events must|a MIDI message has"):
        piano.render(480, events)
    assert piano.sample_time == 0  # nothing was rendered


def test_the_split_of_a_render_changes_no_sample() -> None:
    """The same second in one call and in calls of 1 to 700 samples, events and all: bit for bit
    (the C++ piano's own claim, B24, through the binding's offsets)."""
    events = [(0, cc(64, 127)), (37, on(48)), (38, on(C4)), (2500, off(48)), (3000, on(C4, 120))]
    notes = (48, C4, 96)
    whole = bdsmcore.PianoD(small_spec(*notes)).render(4800, events)["out"]
    rng = np.random.default_rng(5)
    piano = bdsmcore.PianoD(small_spec(*notes))
    parts, at = [], 0
    while at < 4800:
        n = min(int(rng.integers(1, 701)), 4800 - at)
        now = [(t - at, m) for t, m in events if at <= t < at + n]
        parts.append(piano.render(n, now)["out"])
        at += n
    np.testing.assert_array_equal(np.concatenate(parts, axis=1), whole)


def test_the_default_piano_goes_in_blocks_and_sounds_as_one_that_does_not() -> None:
    """The same notes with the strings in blocks, as the default piano has them, and sample by
    sample: the outputs differ, but by roundings only. (Which of the two is nearer to the exact
    step is the accuracy gate's question, in C++.) And a string's state, asked for in the middle of
    a block, is the present one: it has the energy of the other piano's string, and its partials
    move as those do. (Not so to a rounding where a key goes in small steps, as C7 does: there the
    partials' speeds are counted from what the bridge did in the last sample, which only a piano
    without blocks remembers.)"""
    events = [(0, cc(64, 127)), (37, on(48)), (38, on(C4)), (2500, off(48)), (3000, on(C4, 120))]
    spec = small_spec(48, C4, 96)
    assert spec.blocks
    blocks = bdsmcore.PianoD(spec)
    spec.blocks = False
    plain = bdsmcore.PianoD(spec)
    assert blocks.blocks_ready and not plain.blocks_ready
    a, b = (p.render(4807, events, parts=True)["board"] for p in (blocks, plain))
    assert not np.array_equal(a, b)
    assert np.max(np.abs(a - b)) < 1e-10 * np.max(np.abs(b))
    assert [spec.keys[note - 21].key.substeps > 0 for note in (48, C4, 96)] == [False, False, True]
    for note in (48, C4, 96):
        s, t = (p.string_state(note) for p in (blocks, plain))
        assert s["energy"] == pytest.approx(t["energy"], rel=1e-9)
        if note != 96:
            assert np.max(np.abs(s["v"] - t["v"])) < 1e-9 * np.max(np.abs(t["v"]))


def test_the_books_of_an_audited_render_close() -> None:
    """Every step's energy balance, and the whole render's: what the hammers brought in is what the
    piano still holds plus every loss. The chord's worst step was off by 2.2e-15, its books by
    7.5e-16 J with 0.097 J thrown (2026-12-23); the bounds leave both a hundredfold and more."""
    piano = bdsmcore.PianoD(small_spec(36, C4, 100))
    events = [(0, cc(64, 127)), (10, on(36)), (10, on(C4)), (10, on(100)), (2400, cc(64, 0))]
    r = piano.render(4800, events, audit=True)
    books = piano.books
    assert np.max(r["balance_error"]) == books["max_step_error"] < 1e-12
    assert books["thrown"] > 0 and books["caught"] > 0 and books["dissipated"] > 0
    assert abs(piano.energy - books["expected_energy"]) < 1e-12 * books["turnover"]
    assert r["energy"][-1] == pytest.approx(piano.energy, rel=1e-12)
    assert piano.solver_failures == 0
    case = piano.case_books
    assert case["injected"] > 0 and case["max_step_error"] < 1e-9


def test_the_parts_add_up_to_the_output_before_the_limiter() -> None:
    """out is the sum of board, network and case, times the gains, rounded to float32; the limiter
    then bends what lies above -1 dBFS, and counts it."""
    spec = small_spec(C4)
    spec.output_gain = 8.0  # loud enough to reach the limiter
    r = bdsmcore.PianoD(spec).render(4800, [(0, on(C4, 127))], parts=True, limiter=False)
    parts = r["board"] + r["fdn"] + r["case"]
    gain = spec.mic_gain_per_pa * spec.output_gain
    np.testing.assert_allclose(r["out"], gain * parts, rtol=0, atol=1e-6 * np.max(np.abs(r["out"])))
    peak = float(np.max(np.abs(r["out"])))
    assert peak > 1.0
    piano = bdsmcore.PianoD(spec)
    limited = piano.render(4800, [(0, on(C4, 127))])["out"]
    assert float(np.max(np.abs(limited))) <= 1.0
    assert piano.limiter["over_knee"] > 0 and piano.limiter["nonfinite"] == 0
    assert piano.limiter["peak_in"] == peak
    quiet = np.abs(r["out"]) < 0.8  # below the knee it changes nothing
    np.testing.assert_array_equal(limited[quiet], r["out"][quiet])


def test_a_silently_held_key_rings_with_another() -> None:
    """C3 held without a strike resonates with C4 (T9's effect): its strings take far more energy
    than under their damper, 1.9e-3 J against 7e-6 J in the C++ test."""
    held = bdsmcore.PianoD(small_spec(48, C4))
    damped = bdsmcore.PianoD(small_spec(48, C4))
    assert held.hold_silently(48)
    assert not held.hold_silently(100)  # the top keys have no damper
    for piano in (held, damped):
        piano.render(9600, [(480, on(C4, 120))])
    assert held.key_energy(48) > 100 * damped.key_energy(48)
    assert held.in_flight(48) is False


@pytest.mark.parametrize("note", [48, 84])
def test_clear_and_reset(note: int) -> None:
    """clear() stills the piano in place; reset() also takes the clock and the books to zero, and
    the same events then give the same sound, bit for bit (C3 is at the host rate, C6
    sub-stepped)."""
    piano = bdsmcore.PianoD(small_spec(note))
    events = [(0, on(note)), (600, off(note)), (1800, on(note, 40))]
    first = piano.render(2400, events)["out"]
    assert piano.energy > 0
    piano.clear()
    assert piano.energy == 0.0 and piano.sample_time == 2400
    piano.reset()
    assert piano.sample_time == 0 and piano.books["thrown"] == 0.0
    np.testing.assert_array_equal(piano.render(2400, events)["out"], first)


def test_a_piano_that_cannot_be_heard_sleeps_until_the_next_note() -> None:
    """At rest a piano falls asleep after two looks 50 ms apart, renders zeros, and plays the next
    note as a piano that does not sleep; the level and the hold are the spec's, and off is off."""
    spec = small_spec(C4)
    assert (spec.sleep, spec.sleep_bound_dbfs, spec.sleep_hold_s) == (True, -110.0, 0.05)
    piano = bdsmcore.PianoD(spec)
    assert not piano.asleep
    assert not piano.render(4800)["out"].any()
    piano.render(480)
    assert piano.asleep
    assert piano.books["slept"] == 0.0  # it held nothing
    spec.sleep = False
    awake = bdsmcore.PianoD(spec)
    awake.render(4800)
    awake.render(480)
    assert not awake.asleep
    note = [(100, on(C4, 90))]
    np.testing.assert_array_equal(piano.render(2400, note)["out"], awake.render(2400, note)["out"])
    assert not piano.asleep


def test_two_threads_render_one_piano_one_at_a_time() -> None:
    """Two Python threads share a piano: every call renders its samples whole, in some order."""
    piano = bdsmcore.PianoD(small_spec(C4))
    errors: list[BaseException] = []

    def work() -> None:
        try:
            for _ in range(20):
                assert piano.render(100, [(0, on(C4))])["out"].shape == (2, 100)
                assert piano.energy >= 0.0
        except BaseException as e:
            errors.append(e)

    threads = [threading.Thread(target=work) for _ in range(2)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert errors == []
    assert piano.sample_time == 4000


# --------------------------------------------------------------------------- a scene's spec


def test_the_default_scene_is_the_default_piano() -> None:
    """Writing every default of a scene over default_piano_spec changes nothing: the scene table and
    the C++ spec have the same defaults, in every field a scene has."""
    for fs in (44100, 48000, 96000):
        want = snapshot(bdsmcore.default_piano_spec(float(fs)))
        assert snapshot(R.build_piano_spec({"type": "piano"}, fs)) == want


def _other(field: P.Field) -> Any:
    """A valid value of field that is not its default."""
    if isinstance(field, P.Boolean):
        return not field.default
    if isinstance(field, P.Choice):
        return next(v for v in field.values if v != field.default)
    if isinstance(field, P.Integer):
        default = field.default if field.default is not None else field.minimum
        return default - 1 if default > field.minimum else default + 1
    if isinstance(field, P.Number):
        assert field.default is not None
        if field.default == 0.0:
            return 0.25
        return 0.9 * field.default
    if isinstance(field, P.Unison):
        return 1
    raise AssertionError(type(field))


# Fields whose changed value needs a hand: an object of overrides, arrays, vectors of length 1.
_BY_HAND: dict[str, Any] = {
    "keys.string": {"tension_n": 700.0},
    "keys.hammer": {"mass_kg": 0.009},
    "keys.hammer_gap_m": [0.0, 1e-4, 2e-4],
    "keys.overrides.60.unison": 1,
    "keys.overrides.60.detune_cents": [2.0, 0.0, -2.0],
    "keys.overrides.60.string": {"tension_n": 700.0},
    "keys.overrides.60.hammer": {"mass_kg": 0.009},
    "keys.overrides.60.hammer_gap_m": [0.0, 1e-4, 2e-4],
    "board.bridges.string_dir": [0.6, 0.8],
    "tuning.scale": {
        "text": "one note a little high\n 12\n 101.\n"
        + "".join(f" {100 * n}.\n" for n in range(2, 13))
    },
    "tuning.key_map": {"text": "0\n0\n127\n60\n69\n432.0\n12\n"},
    "tuning.key_cents": {"60": 3.0},
}

# What stands beside a field that decides nothing by itself: the fields of a tuning are judged on a
# piano that is tuned too, a tonic with a temperament that has one, and the pull on a board that
# has it.
_BESIDE: dict[str, dict[str, Any]] = {
    "tuning": {"tuning": {}},
    "tuning.tonic": {"tuning": {"temperament": "vallotti"}},
    "tuning.as_it_sounds": {"tuning": {}, "board": {"model": "full"}},
}


def _leaves(block: P.Block, path: str = "") -> list[tuple[str, Any]]:
    """Every field of the scene's piano as (dotted path, a value that is not the default)."""
    out: list[tuple[str, Any]] = []
    for name, field in block.fields.items():
        where = f"{path}{name}"
        if where in _BY_HAND:
            out.append((where, _BY_HAND[where]))
        elif isinstance(field, P.Block):
            out += _leaves(field, f"{where}.")
        elif isinstance(field, P.BlockArray):
            out += _leaves(field.item, f"{where}.0.")
        elif isinstance(field, P.KeyMap):
            out += _leaves(field.item, f"{where}.60.")
        else:
            out.append((where, _other(field)))
    return out


LEAVES = _leaves(P.PIANO)


def _without(path: str) -> dict[str, Any]:
    """The piano assembly against which a field is judged: nothing but what _BESIDE names."""
    beside = _BESIDE.get(path, _BESIDE.get(path.split(".")[0], {}))
    return {"type": "piano", **copy.deepcopy(beside)}


def _assembly(path: str, value: Any) -> dict[str, Any]:
    """The same with the field set; a mic's field on a copy of the default mics."""
    assembly = _without(path)
    *parents, last = path.split(".")
    if parents[:1] == ["mics"]:
        assembly["mics"] = copy.deepcopy([dict(m) for m in P.MICS.default])
        assembly["mics"][0][last] = value
        return assembly
    node = assembly
    for p in parents:
        node = node.setdefault(p, {})
    node[last] = value
    return assembly


def test_the_scenes_fields_are_all_listed() -> None:
    """The walk finds every field: as many leaves as the table has (82 on 2026-12-26), each once."""
    names = [name for name, _ in LEAVES]
    assert len(set(names)) == len(names) >= 80
    assert set(_BY_HAND) <= set(names)
    assert set(R.NOT_BUILT) <= set(names)


@pytest.mark.parametrize("path,value", LEAVES, ids=[name for name, _ in LEAVES])
def test_every_scene_field_reaches_the_spec(path: str, value: Any) -> None:
    """One field changed in the scene changes the spec the piano is built from, or is one of those
    named as not built yet. precision picks the class instead of a field (a test below),
    board.body says where a computed board comes from (a test below), which is no part of the
    spec, keep_strings decides whether a far scale is refused (test_piano_tuning.py), and
    as_it_sounds is done when the board is there (a test below)."""
    default = snapshot(R.build_piano_spec(_without(path), FS))
    changed = snapshot(R.build_piano_spec(_assembly(path, value), FS))
    no_part_of_it = ("precision", "board.body", "tuning.keep_strings", "tuning.as_it_sounds")
    if path in R.NOT_BUILT or path in no_part_of_it:
        assert changed == default
    else:
        assert changed != default, path


def test_key_overrides_reach_their_key_only() -> None:
    assembly = {
        "type": "piano",
        "keys": {
            "hammer": {"mass_kg": 0.009},
            "hammer_gap_m": [0.0, 1e-4, 0.0],
            "overrides": {
                "60": {"unison": 2, "hammer": {"mass_kg": 0.01}, "hammer_gap_m": [0.0, 0.0, 3e-4]}
            },
        },
    }
    spec = R.build_piano_spec(assembly, FS)
    default = bdsmcore.default_piano_spec(float(FS))
    c4, b3 = spec.keys[39], spec.keys[38]
    assert (c4.key.unison, b3.key.unison) == (2, default.keys[38].key.unison)
    assert (c4.key.hammer.mass_kg, b3.key.hammer.mass_kg) == (0.01, 0.009)
    assert (c4.hammer_gap_m, b3.hammer_gap_m) == ([0.0, 0.0, 3e-4], [0.0, 1e-4, 0.0])
    assert c4.key.hammer.width_m == default.keys[39].key.hammer.width_m  # the rest as it was


def test_a_count_of_strings_brings_its_detunes() -> None:
    """A scene's unison, for every key or for one, detunes the strings as the table has it for so
    many (unison_table.hpp): a single one, once the left of three, is not left off the pitch; two
    lie as far above it as below; three are the default's again. A key's detune_cents replaces
    that."""
    overrides = {
        "60": {"unison": 2},
        "61": {"unison": 3},
        "62": {"unison": 2, "detune_cents": [-1.0, 1.0, 0.0]},
    }
    assembly = {"type": "piano", "keys": {"unison": 1, "overrides": overrides}}
    keys = R.build_piano_spec(assembly, FS).keys
    got = {
        note: (keys[note - 21].key.unison, keys[note - 21].key.detune_cents)
        for note in range(59, 63)
    }
    pair = got[60][1]
    assert pair[0] == -pair[1] != 0.0
    assert got == {
        59: (1, [0.0, 0.0, 0.0]),
        60: (2, [*pair[:2], 0.0]),
        61: (3, bdsmcore.default_piano_spec(float(FS)).keys[61 - 21].key.detune_cents),
        62: (2, [-1.0, 1.0, 0.0]),
    }


def test_a_loss_that_nothing_reads_is_refused() -> None:
    """The piano's strings lose by a law (loss_law), so a scene's b1 alone would change nothing: it
    is refused with a word on what to do, and taken with loss_law false. That in turn needs both
    numbers, since there are none to fall back on. The other way round, the law's constants are
    refused once it is off."""

    def string(block: dict[str, Any], **one: Any) -> Any:
        keys = {"string": block, "overrides": {"60": {"string": one}} if one else {}}
        return R.build_piano_spec({"type": "piano", "keys": keys}, FS).keys[60 - 21].key.strings[0]

    with pytest.raises(SceneError, match=r"keys\.string\.b1: not read while the string's loss_law"):
        string({"b1": 0.5})
    fitted = string({"loss_law": False, "b1": 0.5, "b2": 1.0e-9}, b1=0.7)
    assert not fitted.loss_law and (fitted.b1, fitted.b2) == (0.7, 1.0e-9)
    for half in ({}, {"b1": 0.5}, {"b2": 1.0e-9}):
        with pytest.raises(SceneError, match=r"keys\.string\.loss_law: false needs b1 .* and b2"):
            string({"loss_law": False, **half})
    with pytest.raises(SceneError, match=r"overrides\.60\.string\.loss_q: .* loss_law to true"):
        string({"loss_law": False, "b1": 0.5, "b2": 1.0e-9}, loss_q=5.0e3)
    assert string({"loss_q": 5.0e3}).loss_q == 5.0e3


def test_bare_ends_that_nothing_reads_are_refused() -> None:
    """A wound string is a rod with bare ends, a plain one is not and has no use for them: a scene
    that sets one on it is refused with a word on what to do. A rod turned into a formula's string
    loses its bare ends, and the piano still takes it."""

    def strings(block: dict[str, Any]) -> list[Any]:
        spec = R.build_piano_spec({"type": "piano", "keys": {"string": block}}, FS)
        return [k.key.strings[0] for k in spec.keys]

    for name, value in (("bare_near_m", 0.02), ("winding_stiffens", 0.5), ("shear_pa", 7.0e10)):
        with pytest.raises(SceneError, match=rf"keys\.string\.{name}: .* set rod to true with it"):
            strings({name: value})
    table = strings({})
    assert [s.rod for s in table] == [note < 41 for note in range(21, 109)]
    even = strings({"rod": False})
    assert all(s.valid and not s.rod and s.bare_bridge_m == 0.0 for s in even)
    assert even[0].mode_freq(40) == pytest.approx(
        40 * even[0].f0 * (1.0 + 1600 * even[0].inharmonicity) ** 0.5, rel=1e-12
    )
    rods = strings({"rod": True, "shear_pa": 7.0e10})
    assert all(s.valid and s.rod and s.shear_pa == 7.0e10 for s in rods)
    assert rods[60 - 21].mode_freq(20) < table[60 - 21].mode_freq(20)


def test_the_unisons_can_be_opened_and_closed() -> None:
    """unison_detuning_cents scales every key's offsets, 1.39 being the table's own: 2.78 opens the
    unisons to twice that, 0 tunes a key's strings to one first partial. A key's own detune_cents is
    taken as it stands."""

    def detunes(cents: float) -> list[list[float]]:
        overrides = {"62": {"detune_cents": [-1.0, 1.0, 0.5]}}
        keys = {"unison_detuning_cents": cents, "overrides": overrides}
        return [
            k.key.detune_cents for k in R.build_piano_spec({"type": "piano", "keys": keys}, FS).keys
        ]

    table = [k.key.detune_cents for k in bdsmcore.default_piano_spec(float(FS)).keys]
    table[62 - 21] = [-1.0, 1.0, 0.5]
    assert detunes(1.39) == table
    for i, (wide, closed, one) in enumerate(zip(detunes(2.78), detunes(0.0), table, strict=True)):
        if 21 + i != 62:
            assert wide == [2.0 * c for c in one] and closed == [0.0, 0.0, 0.0]
        else:
            assert wide == closed == one


@pytest.mark.parametrize(
    "path,value,message",
    [
        ("keys.string", {"tension": 700.0}, r"\$\.assembly\.keys\.string\.tension: unknown field"),
        ("keys.hammer", {"mass_kg": True}, r"\$\.assembly\.keys\.hammer\.mass_kg: must be of type"),
        (
            "keys.overrides.60.hammer",
            {"mass": 1},
            r"\$\.assembly\.keys\.overrides\.60\.hammer\.mass: unknown field",
        ),
        ("keys.hammer", {"v_max_mps": 2.0}, r"\$\.assembly\.keys\.hammer\.v_max_mps: .*touch"),
        ("keys.hammer_gap_m", [0.0, 0.0, 0.006], r"\$\.assembly\.keys\.hammer_gap_m: "),
        ("case.modes", 257, r"\$\.assembly\.case\.modes: "),
        ("case.loss_factor_min", 0.0, r"\$\.assembly\.case\.loss_factor_min: "),
        # Within the scene's limits, refused by the engine: it names the field and the key, or the
        # part, with the scene's fields it is made of.
        ("keys.overrides.60.string", {"tension_n": -1.0}, r"\$\.assembly: .*note 60"),
        ("board.plate.max_freq_hz", 1.0, r"PianoSpec: board is .*must have modes below"),
        ("keys.string", {"length_m": 0.6}, r"PianoSpec: board is .*one length for all keys"),
        ("board.plate.loss_factor", 0.0, r"PianoSpec: fdn is .*loss_factor above 0"),
        ("case.max_freq_hz", 22000.0, r"PianoSpec: case is .*below 0\.45 of the sample rate"),
        ("board.sound_speed_m_s", 1e-9, r"PianoSpec: case_delay is .*more than a second late"),
    ],
)
def test_a_scene_the_engine_refuses_names_the_field(path: str, value: Any, message: str) -> None:
    scene = {"assembly": _assembly(path, value)}
    with pytest.raises(SceneError, match=message):
        R.render_piano(scene, [], FS, 0.01, 2, 1)


# --------------------------------------------------------------------------- a scene's render

EVENTS = [
    SceneEvent(0.0, "control", controller=64, value=127),
    SceneEvent(0.010, "note_on", note=48, velocity=80),
    SceneEvent(0.010, "note_on", note=C4, velocity=90),
    SceneEvent(0.060, "note_off", note=C4, velocity=64),
    SceneEvent(0.080, "note_on", note=C4, velocity=110),
]


def made_up_board(modes: int = 40, seed: int = 3) -> mode_table.ModeTable:
    """A table such as fem.board_table writes, of a board nobody has computed: some modes at random
    up to 21.6 kHz, for the default piano's strings and two microphones."""
    rng = np.random.default_rng(seed)
    spec = bdsmcore.default_piano_spec(float(FS))
    note = np.array([21 + k for k, key in enumerate(spec.keys) for _ in range(key.key.unison)])
    unison = np.array([u for key in spec.keys for u in range(key.key.unison)])
    f = np.sort(rng.uniform(50.0, 21600.0, modes))
    weight = 0.3 * rng.standard_normal((2 * len(note), modes))
    mics = np.array([[0.35, -0.40, 2.5], [0.05, 0.45, 2.5]])
    arrays = {
        "mode.complete_to_hz": np.array([21600.0]),
        "mode.freq_hz": f,
        "mode.decay_per_s": 0.02 * np.pi * f,
        "mode.mass_kg": np.ones(modes),
        "mode.role": np.zeros(modes, dtype=np.uint8),
        "string.note": note.astype(np.uint8),
        "string.unison": unison.astype(np.uint8),
        "port.weight": weight,
        "port.compliance": (weight / (2.0 * np.pi * f) ** 2) @ weight.T,
        "mic.place_m": mics,
        "mic.acceleration": 0.01 * rng.standard_normal((2, modes)),
        "mic.velocity": 0.1 * rng.standard_normal((2, modes)),
    }
    compliance = arrays["port.compliance"]
    arrays["port.compliance"] = 0.5 * (compliance + compliance.T)
    meaning = {name: ("", "made up") for name in arrays}
    return mode_table.ModeTable(arrays=arrays, meaning=meaning, recipe={"seed": seed})


def test_a_piano_on_a_full_board(tmp_path: Path) -> None:
    """FullBoard takes a table's bytes and says what became of them; a piano on it has a place for
    each string and closes its energy books; what neither can be built from is refused by name."""
    mode_table.write(tmp_path / "board.bdsmt", made_up_board())
    raw = (tmp_path / "board.bdsmt").read_bytes()
    board = bdsmcore.FullBoard(raw, 48000.0)
    strings = sum(key.key.unison for key in bdsmcore.default_piano_spec(48000.0).keys)
    assert (board.fs, board.strings, board.report["carried"]) == (48000.0, strings, 40)
    with pytest.raises(ValueError, match="no mode table"):
        bdsmcore.FullBoard(raw[:-8], 48000.0)
    assert bdsmcore.FullBoard(raw, 96000.0).report["carried"] == 40
    lower = made_up_board()
    lower.arrays["mode.complete_to_hz"][0] = 21500.0
    with pytest.raises(ValueError, match=r"up to 21500.* 96000.* up to 21600"):
        bdsmcore.FullBoard(mode_table.to_bytes(lower.arrays), 96000.0)
    other = made_up_board()
    other.arrays["port.compliance"] *= 0.5
    with pytest.raises(ValueError, match=r"port\.compliance is not what its modes give"):
        bdsmcore.FullBoard(mode_table.to_bytes(other.arrays), 48000.0)

    spec = bdsmcore.default_piano_spec(48000.0)
    with pytest.raises(ValueError, match="high_band"):
        bdsmcore.PianoD(spec, board)
    spec.high_band = False
    with pytest.raises(ValueError, match="fdn"):
        bdsmcore.PianoD(spec, board)
    spec.fdn = False
    piano = bdsmcore.PianoD(spec, board)
    places = {piano.segment(21 + k, u) for k in range(88) for u in range(spec.keys[k].key.unison)}
    assert places == set(range(strings))
    assert piano.segment(C4, 3) == -1
    heard = piano.render(600, [(0, on(C4, 100))], audit=True)
    assert np.max(np.abs(heard["out"])) > 0.0
    assert np.max(heard["balance_error"]) < 1e-9
    simple = bdsmcore.PianoD(spec)
    assert simple.segment(C4, 0) == simple.segment(C4, 2)


def test_a_scene_on_the_full_board_of_the_plate(tmp_path: Path, monkeypatch, capsys) -> None:
    """board.model "full" with the body "plate" plays the scene on the table of its plate and
    bridges: computed when it is not there, taken when it is; another plate is another table. A
    render at another rate plays on the same one."""
    made: list[Any] = []

    def compute(recipe: Any) -> mode_table.ModeTable:
        made.append(recipe)
        return made_up_board()

    monkeypatch.setattr(R, "TABLES", tmp_path / "tables")
    monkeypatch.setattr(board_table, "make_table", compute)
    events = [SceneEvent(0.0, "note_on", C4, 90)]
    assembly = {"type": "piano", "board": {"model": "full", "body": "plate"}}
    first, _ = R.render_piano({"assembly": assembly}, events, FS, 0.02, 2, 1)
    assert "computing the full soundboard" in capsys.readouterr().err
    spec = R.build_piano_spec(assembly, FS)
    assert (spec.high_band, spec.fdn) == (False, False)
    path = tmp_path / "tables" / R.full_board_recipe(spec).file_name()
    assert path.exists() and path.with_suffix(".json").exists()
    again, _ = R.render_piano({"assembly": assembly}, events, FS, 0.02, 2, 1)
    assert capsys.readouterr().err == ""
    assert len(made) == 1 and np.array_equal(first, again) and np.max(np.abs(first)) > 0.0
    twice, _ = R.render_piano({"assembly": assembly}, events, 96000, 0.02, 2, 1)
    assert len(made) == 1 and twice.shape == (1920, 2) and np.max(np.abs(twice)) > 0.0

    piano = bdsmcore.PianoD(spec, bdsmcore.FullBoard(path.read_bytes(), float(FS)))
    message = R._events_by_frame(events, FS, 960)
    assert np.array_equal(piano.render(960, message)["out"].T, first)

    thinner = {"type": "piano", "board": {**assembly["board"], "plate": {"thickness_m": 0.008}}}
    recipe = R.full_board_recipe(R.build_piano_spec(thinner, FS))
    assert recipe.board.plate.thickness_m == 0.008 and recipe.file_name() != path.name


@pytest.mark.parametrize("model", ["full", "live"])
def test_a_scene_is_tuned_as_it_sounds(tmp_path: Path, monkeypatch, model: str) -> None:
    """With a tuning, the strings of a scene on a computed board are set beside their pitches by
    what that board pulls them: the render is the one of a piano tuned so by hand. as_it_sounds
    false leaves the pull in, and without a tuning nothing is touched."""
    near = live_board_check.Verdict("1  decay time", "%", (0.5, 2.0), (1.0, 5.0))
    monkeypatch.setattr(R, "TABLES", tmp_path / "tables")
    table = made_up_board if model == "full" else board_to_17k
    monkeypatch.setattr(board_table, "make_table", lambda recipe: table())
    monkeypatch.setattr(live_board_check, "compare", lambda *_, **__: [near])
    events = [SceneEvent(0.0, "note_on", C4, 90)]
    message = R._events_by_frame(events, FS, 960)

    def scene(**assembly: Any) -> dict[str, Any]:
        board = {"model": model, "body": "plate"}
        return {"assembly": {"type": "piano", "board": board, **assembly}}

    tuned = scene(tuning={"stretch": 0.5})
    spec = R.build_piano_spec(tuned["assembly"], FS)
    board = R.computed_board(tuned["assembly"], spec, FS)

    def by_hand(spec: Any) -> np.ndarray:
        return bdsmcore.PianoD(spec, board).render(960, message)["out"].T

    left = by_hand(spec)
    there = bdsmcore.bridge_pull(spec, board)
    before = [key.key.strings[0].mode_freq(1) for key in spec.keys]
    taken = bdsmcore.tune_on_board(spec, board)
    after = [key.key.strings[0].mode_freq(1) for key in spec.keys]
    assert np.allclose(1200.0 * np.log2(np.divide(before, after)), taken, atol=1e-6)
    # The made-up live board has modes right beside the pitch of a few keys. There the pull turns
    # round within a cent, and those keys do not settle: they are left out.
    share = 1.0 if model == "full" else 0.9
    largest = np.max(np.abs(taken))
    assert largest > 0.5 and np.quantile(np.abs(taken - there), share) < 0.2 * largest
    left_over = np.abs(bdsmcore.bridge_pull(spec, board) - taken)
    assert np.quantile(left_over, share) < 0.05
    sound, _ = R.render_piano(tuned, events, FS, 0.02, 2, 1)
    assert np.array_equal(sound, by_hand(spec)) and not np.array_equal(sound, left)

    kept = scene(tuning={"stretch": 0.5, "as_it_sounds": False})
    assert np.array_equal(R.render_piano(kept, events, FS, 0.02, 2, 1)[0], left)
    plain = scene()
    bare = by_hand(R.build_piano_spec(plain["assembly"], FS))
    assert np.array_equal(R.render_piano(plain, events, FS, 0.02, 2, 1)[0], bare)

    other = bdsmcore.default_piano_spec(44100.0)
    with pytest.raises(ValueError, match="another sample rate"):
        bdsmcore.tune_on_board(other, board)


def test_the_simple_board_has_no_pull_to_take_out() -> None:
    """as_it_sounds is refused by its name where nobody would read it."""
    with pytest.raises(SceneError, match=r"tuning\.as_it_sounds: only the board models 'full'"):
        R.build_piano_spec({"type": "piano", "tuning": {"as_it_sounds": True}}, FS)


def own_board(folder: Path, board: mode_table.ModeTable, **other: Any) -> Path:
    """Puts a table into a folder that says of itself that it is grand_211's own soundboard, as the
    tool makes it today, whole (a board is not played by the engine otherwise), with the air under
    an open lid; other: what its recipe has instead."""
    spec = body_table.BodyTableSpec(Piano.read("grand_211").numbers)
    recipe = {**spec.recipe(), "air": {"lid": "open"}, **other}
    path = folder / f"board-grand_211-{mode_table.recipe_hash(recipe)[:12]}.bdsmt"
    folder.mkdir(parents=True, exist_ok=True)
    arrays = {**board.arrays, "mode.complete_to_hz": np.array([21600.0])}
    mode_table.write(path, dataclasses.replace(board, arrays=arrays, recipe=recipe))
    return path


def test_a_scene_on_the_pianos_own_board(tmp_path: Path, monkeypatch, capsys) -> None:
    """Without a board.body a full board is the piano's own. Its table has to lie there: one of
    older numbers, of an older tool, cut off or without air is not taken, and the error says how to
    make it. Nor does one piano take another's. A live board of it is played although it misses a
    limit, and says which."""
    tables = tmp_path / "tables"
    monkeypatch.setattr(R, "TABLES", tables)
    monkeypatch.setattr(board_table, "make_table", None)  # the plate's: not to be called
    events = [SceneEvent(0.0, "note_on", C4, 90)]

    def play(model: str, piano: str = "grand_211") -> Any:
        scene = {"assembly": {"type": "piano", "model": piano, "board": {"model": model}}}
        return R.render_piano(scene, events, FS, 0.02, 2, 1)[0]

    board = board_to_17k()
    older = Piano.read("grand_211").numbers | {"grain_deg": 0.0}
    for other in ({"generator": "older"}, {"piano": older}, {"up_to_hz": 1000.0}, {"air": None}):
        own_board(tables, board, **other)
    with pytest.raises(SceneError, match=r"board\.body: .*bdsmtools\.body\.table .* grand_211"):
        play("full")

    path = own_board(tables, board)
    with pytest.raises(SceneError, match=r"board\.body: .*bdsmtools\.body\.table .* grand_274"):
        play("full", "grand_274")  # the Steinway B's is not the concert grand's
    spec = R.build_piano_spec({"type": "piano", "board": {"model": "full"}}, FS)
    piano = bdsmcore.PianoD(spec, bdsmcore.FullBoard(path.read_bytes(), float(FS)))
    alone = piano.render(960, R._events_by_frame(events, FS, 960))["out"].T
    full = play("full")
    assert np.array_equal(full, alone) and np.max(np.abs(full)) > 0.0

    missed = live_board_check.Verdict("1  decay time", "%", (1.5, 2.0), (1.0, 5.0))
    monkeypatch.setattr(live_board_check, "compare", lambda *_, **__: [missed])
    capsys.readouterr()
    live = play("live")
    said = capsys.readouterr().err
    assert "a first version" in said and "decay time: 1.5 / 2 %" in said
    assert len(list(tables.glob(f"{path.stem}-live-*.bdsmt"))) == 1
    assert np.max(np.abs(live - full)) > 0.0
    assert np.array_equal(play("live"), live) and capsys.readouterr().err == ""


@pytest.mark.parametrize("model", ["live", "full"])
@pytest.mark.parametrize(
    "path,value",
    [
        ("board.plate.thickness_m", 0.008),
        ("board.bridges.margin_m", 0.1),
        ("board.air_density_kg_m3", 1.2),
        ("board.sound_speed_m_s", 340.0),
        ("mics.0.z_m", 2.0),
    ],
)
def test_the_pianos_own_board_refuses_what_only_the_plate_has(
    path: str, value: Any, model: str
) -> None:
    """Its numbers are the model's: a scene's sizes, air and microphones would do nothing."""
    assembly = _assembly(path, value)
    assembly.setdefault("board", {})["model"] = model
    block = path.split(".")[0 if path.startswith("mics") else 1]
    with pytest.raises(SceneError, match=rf"{block}: .*board\.body"):
        R.build_piano_spec(assembly, FS)
    assembly["board"]["body"] = "plate"
    R.build_piano_spec(assembly, FS)


def test_a_scene_on_the_live_board_of_the_plate(tmp_path: Path, monkeypatch, capsys) -> None:
    """board.model "live" plays the scene on ADR-0012's board: its table is made once from the full
    board's, beside it, and held against it with the strings of this scene's piano. On the plate one
    that comes out too far off is not written and not played, and the error names the limit it
    misses."""
    asked: list[Any] = []

    def compare(full: Any, live: Any, piano: Any) -> list[Any]:
        asked.append(piano)
        return [live_board_check.Verdict("1  decay time", "%", (far, 2.0), (1.0, 5.0))]

    monkeypatch.setattr(R, "TABLES", tmp_path / "tables")
    monkeypatch.setattr(board_table, "make_table", lambda recipe: board_to_17k())
    monkeypatch.setattr(live_board_check, "compare", compare)
    scene = {"assembly": {"type": "piano", "board": {"model": "live", "body": "plate"}}}
    events = [SceneEvent(0.0, "note_on", C4, 90)]
    far = 1.5
    with pytest.raises(SceneError, match=r"(?s)board\.model.*too far.*decay time: 1\.5 / 2 %"):
        R.render_piano(scene, events, FS, 0.02, 2, 1)
    assert not list((tmp_path / "tables").glob("*-live-*")) and isinstance(
        asked[0], bdsmcore.PianoSpec
    )

    far = 0.5
    capsys.readouterr()
    first, _ = R.render_piano(scene, events, FS, 0.02, 2, 1)
    assert "making the live board's table" in capsys.readouterr().err
    spec = R.build_piano_spec(scene["assembly"], FS)
    assert (spec.high_band, spec.fdn) == (False, False)
    (path,) = (tmp_path / "tables").glob("*-live-*.bdsmt")
    assert path.name.startswith(R.full_board_recipe(spec).file_name().removesuffix(".bdsmt"))
    again, _ = R.render_piano(scene, events, FS, 0.02, 2, 1)
    assert capsys.readouterr().err == "" and len(asked) == 2
    assert np.array_equal(first, again) and np.max(np.abs(first)) > 0.0

    piano = bdsmcore.PianoD(spec, bdsmcore.FullBoard(path.read_bytes(), float(FS)))
    assert np.array_equal(piano.render(960, R._events_by_frame(events, FS, 960))["out"].T, first)


def test_the_command_line_chooses_the_board(tmp_path: Path, monkeypatch, capsys) -> None:
    """--board takes the place of the scene's board.model and leaves the rest of the board alone; a
    scene without a soundboard refuses it."""
    seen: list[Any] = []

    def render(scene: Any, *_: Any, **__: Any) -> Any:
        seen.append(scene["assembly"]["board"])
        return np.zeros((10, 2)), {}

    monkeypatch.setattr(cli, "render_scene", render)
    path, out = tmp_path / "scene.json", str(tmp_path / "out.wav")
    piano = {"type": "piano", "board": {"model": "full", "plate": {"thickness_m": 0.008}}}
    head = {"schema": "bdsm-scene/2", "name": "board"}
    path.write_text(json.dumps({**head, "assembly": piano}))
    assert cli.main([str(path), "--out", out, "--board", "live"]) == 0
    assert cli.main([str(path), "--out", out]) == 0
    assert [b["model"] for b in seen] == ["live", "full"]
    assert [b["plate"]["thickness_m"] for b in seen] == [0.008, 0.008]
    path.write_text(json.dumps({**head, "assembly": {"type": "piano"}}))
    assert cli.main([str(path), "--out", out, "--board", "standin"]) == 0
    assert seen[-1] == {"model": "standin"}
    capsys.readouterr()
    key = Path(__file__).resolve().parents[2] / "scenes" / "string_key_c4.json"
    with pytest.raises(SystemExit) as stopped:
        cli.main([str(key), "--out", out, "--board", "live"])
    assert stopped.value.code == 2 and "--board" in capsys.readouterr().err


@pytest.mark.parametrize("model", ["live", "full"])
@pytest.mark.parametrize(
    "path,value",
    [
        ("board.plate.max_freq_hz", 2000.0),
        ("board.bridges.treble_segments", 8),
        ("board.bridges.rocking_scale", 0.5),
        ("fdn.level_db", -3.0),
        ("fdn.enabled", True),
    ],
)
def test_a_computed_board_refuses_what_only_the_simple_one_has(
    path: str, value: Any, model: str
) -> None:
    assembly = _assembly(path, value)
    assembly.setdefault("board", {})["model"] = model
    with pytest.raises(SceneError, match=re.escape(path)):
        R.build_piano_spec(assembly, FS)
    assembly["board"]["model"] = "standin"
    R.build_piano_spec(assembly, FS)


@pytest.mark.parametrize("precision,cls", [("double", "PianoD"), ("float", "PianoF")])
def test_a_render_is_the_piano_played(precision: str, cls: str) -> None:
    """render_piano gives the bits of Piano.render over the same events at their frames, in one call
    of another length than its own stretches; precision picks the class.

    The solver never misses its tolerance in double. In float a contact may end just above it by the
    rounding of its own flow, about one running step in 12,000 (test_fuzz.cpp); here at most one."""
    scene = {"assembly": {"type": "piano", "precision": precision, "output_gain_db": -6.0}}
    audio, tel = R.render_piano(scene, EVENTS, FS, 0.125, 2, 1)
    assert audio.shape == (6000, 2) and audio.dtype == np.float64
    spec = R.build_piano_spec(scene["assembly"], FS)
    assert spec.output_gain == pytest.approx(10 ** (-6 / 20), rel=1e-15)
    piano = getattr(bdsmcore, cls)(spec)
    messages = [
        (0, cc(64, 127)),
        (480, on(48, 80)),
        (480, on(C4, 90)),
        (2880, off(C4)),
        (3840, on(C4, 110)),
    ]
    np.testing.assert_array_equal(audio.T, piano.render(6000, messages)["out"].astype(np.float64))
    assert tel["stretch_end_s"].tolist() == [0.1, 0.125]
    assert tel["energy"][-1] == piano.energy and tel["peak"].shape == (2,)
    assert tel["solver_failures"] <= (1 if precision == "float" else 0)
    assert tel["limiter_over_knee"] == 0
    assert tel["limiter_peak_in"] == piano.limiter["peak_in"]


def test_an_audit_changes_no_sample_and_ends_where_it_is_told() -> None:
    """audit_s checks the first stretches only; the audio is the unaudited render's, bit for bit,
    and the books are those of the audited part."""
    scene = {"assembly": {"type": "piano"}}
    plain, tel = R.render_piano(scene, EVENTS, FS, 0.125, 2, 1)
    assert "books_thrown" not in tel
    audio, tel = R.render_piano(scene, EVENTS, FS, 0.125, 2, 1, audit_s=0.05)
    np.testing.assert_array_equal(audio, plain)
    assert tel["audited_s"] == 0.1 and tel["max_step_error"] < 1e-12
    assert tel["books_stored"] == tel["energy"][0]
    assert abs(tel["books_stored"] - tel["books_expected_energy"]) < 1e-12 * tel["books_turnover"]


def test_one_channel_is_the_first_mic() -> None:
    scene = {"assembly": {"type": "piano"}}
    stereo, _ = R.render_piano(scene, EVENTS[:3], FS, 0.03, 2, 1)
    mono, _ = R.render_piano(scene, EVENTS[:3], FS, 0.03, 1, 1)
    np.testing.assert_array_equal(mono, stereo[:, :1])
    assert np.any(stereo[:, 0] != stereo[:, 1])  # the two mics differ


def _chord_file(tmp_path: Path) -> Path:
    path = tmp_path / "chord.mid"
    events = [MidiEvent(0.0, CONTROL, 0, 64, 127)]
    for note in (48, C4, 100):
        events += [MidiEvent(0.02, NOTE_ON, 0, note, 90), MidiEvent(0.10, NOTE_OFF, 0, note, 64)]
    write_midi(path, events)
    return path


def test_bdsmrender_plays_a_midi_file_on_the_piano(tmp_path: Path, capsys) -> None:
    """The command line end to end: scenes/piano.json with a MIDI file to a stereo WAV and its
    telemetry. More than one thread changes nothing but a note on stderr."""
    from bdsmtools.render.wav import read_wav

    scene = Path(__file__).resolve().parents[2] / "scenes" / "piano.json"
    args = [str(scene), "--midi", str(_chord_file(tmp_path)), "--duration", "0.15"]
    out, tel = tmp_path / "chord.wav", tmp_path / "chord.npz"
    assert cli.main([*args, "--out", str(out), "--telemetry", str(tel)]) == 0
    assert "one thread" not in capsys.readouterr().err
    audio, fs = read_wav(out)
    assert audio.shape == (7200, 2) and fs == FS
    # The pedal's landing is all there is before the notes at 20 ms, and far softer.
    before, after = np.max(np.abs(audio[:960])), np.max(np.abs(audio[960:]))
    assert after > 0.01 and before < 0.1 * after
    with np.load(tel) as t:
        assert t["fs"] == FS and t["solver_failures"] == 0 and t["energy"][-1] > 0
    again = tmp_path / "again.wav"
    assert cli.main([*args, "--out", str(again), "--threads", "2"]) == 0
    assert "one thread" in capsys.readouterr().err
    assert again.read_bytes() == out.read_bytes()


def test_an_unstable_piano_is_an_error_not_silence(tmp_path: Path, capsys) -> None:
    """A mic a hair above the board hears an infinite pressure. The limiter makes full scale of that
    and silence of a NaN, so a render has to look before it: exit 1, nothing written."""
    assembly = {"type": "piano", "mics": [{"z_m": 1e-120}]}
    audio, tel = R.render_piano({"assembly": assembly}, EVENTS, FS, 0.5, 2, 1)
    first = int(np.argmax(~np.isfinite(audio[:, 0])))
    assert first < 0.2 * FS and np.isnan(audio[first:]).all()  # from the stretch it began in on
    assert len(tel["energy"]) == first // round(R.STRETCH_S * FS) + 1  # and the render ends there
    path, out = tmp_path / "s.json", tmp_path / "s.wav"
    scene = {"schema": "bdsm-scene/2", "name": "close", "assembly": assembly}
    scene["events"] = [{"time_s": 0.0, "type": "note_on", "note": 60, "velocity": 90}]
    path.write_text(json.dumps(scene))
    for hq in ([], ["--hq"]):
        with pytest.raises(SystemExit) as e:
            cli.main([str(path), "--out", str(out), "--duration", "0.2", *hq])
        assert e.value.code == 1 and "the render is not finite" in capsys.readouterr().err
        assert not out.exists()


def test_the_limiter_runs_last_in_an_hq_render(tmp_path: Path) -> None:
    """Far above full scale, --hq used to decimate what the limiter had bent, and its filter shot
    0.2 dB over: 2,606 samples above 1.0. safety_limit is the limiter a render ends in."""
    chord = [(0, on(n, 127)) for n in (36, 48, 55, C4, 64, 72)]
    spec = bdsmcore.default_piano_spec(float(FS))
    spec.output_gain = 8.0
    raw = bdsmcore.PianoD(spec).render(4800, chord, limiter=False)["out"]
    piano = bdsmcore.PianoD(spec)
    limited, stats = bdsmcore.safety_limit(raw)
    np.testing.assert_array_equal(limited, piano.render(4800, chord)["out"])
    assert stats == {"over_knee": piano.limiter["over_knee"], "nonfinite": 0}
    assert stats["over_knee"] > 100 and limited.shape == raw.shape

    events = [
        {"time_s": 0.0, "type": "note_on", "note": n, "velocity": 127}
        for n in (36, 48, 55, C4, 64, 72)
    ]
    scene = {"assembly": {"type": "piano", "output_gain_db": 12}, "events": events}
    audio, tel = cli.render_scene(scene, None, FS, hq=True, duration_s=0.15)
    assert tel["limiter_peak_in"] > 1.0 and tel["limiter_over_knee"] > 0
    assert np.max(np.abs(audio)) <= 1.0


def test_a_third_mic_is_not_heard_and_said_so(capsys) -> None:
    three = {"type": "piano", "mics": [*(dict(m) for m in P.MICS.default), {"z_m": 1.0}]}
    a, _ = R.render_piano({"assembly": three}, EVENTS, FS, 0.02, 2, 1)
    assert "first two of the scene's 3 mics" in capsys.readouterr().err
    b, _ = R.render_piano({"assembly": {"type": "piano"}}, EVENTS, FS, 0.02, 2, 1)
    np.testing.assert_array_equal(a, b)
    assert capsys.readouterr().err == ""


def test_a_piano_the_engine_cannot_build_is_a_usage_error(tmp_path: Path, capsys) -> None:
    """Exit 2 and nothing written, as for every other bad scene."""
    scene = {
        "schema": "bdsm-scene/2",
        "name": "bad",
        "assembly": _assembly("keys.overrides.60.string", {"tension_n": -1.0}),
        "render": {"duration_s": 0.01},
    }
    path, out = tmp_path / "bad.json", tmp_path / "bad.wav"
    path.write_text(json.dumps(scene))
    with pytest.raises(SystemExit) as e:
        cli.main([str(path), "--out", str(out)])
    assert e.value.code == 2 and "note 60" in capsys.readouterr().err
    assert not out.exists()


# --------------------------------------------------------------------------- random input


def test_random_midi_is_played_or_ignored() -> None:
    """Fuzz of the MIDI input: 4,000 messages, half of them any bytes at all, half notes, pedals and
    channel modes for the piano's three keys, in blocks of random length. Every sample is a number,
    no contact solve fails, every step keeps its energy."""
    rng = np.random.default_rng(11)
    piano = bdsmcore.PianoD(small_spec(36, C4, 100))

    def message() -> bytes:
        kind = rng.integers(6)
        if kind < 3:
            return rng.bytes(int(rng.integers(1, 4)))
        if kind < 5:
            status = 0x80 if kind == 3 else 0x90
            return bytes([status, rng.choice([36, C4, 100]), rng.integers(128)])
        return cc(rng.choice([64, 66, 67, 120, 121, 123]), rng.integers(128))

    for _ in range(40):
        n = int(rng.integers(0, 1200))
        offsets = np.sort(rng.integers(0, max(n, 1), 100))
        r = piano.render(n, [(int(at), message()) for at in offsets], audit=True)
        assert np.all(np.isfinite(r["out"])) and np.all(np.isfinite(r["energy"]))
    books = piano.books
    assert books["thrown"] > 0 and books["cleared"] > 0  # it played, and all sound off was sent
    assert books["max_step_error"] < 1e-9
    assert piano.solver_failures == 0 and piano.limiter["nonfinite"] == 0


def _scale_text(rng: np.random.Generator) -> str:
    """A scale's file. Two in three have twelve notes near the tempered ones, which the piano's
    strings can take; the others up to forty anywhere, which they mostly cannot."""
    if rng.random() < 2 / 3:
        cents = 100.0 * np.arange(1, 13) + rng.uniform(-40.0, 40.0, 12)
    else:
        cents = rng.uniform(-300.0, 2400.0, rng.integers(1, 41))
        cents[-1] = rng.uniform(100.0, 2400.0)  # the last one is the period, which goes up
    return f"drawn\n{len(cents)}\n" + "".join(f" {c:.6f}\n" for c in cents)


def _key_map_text(rng: np.random.Generator) -> str:
    """A key map's file. Two in three take every key and set A4; the others play only between two
    random keys, leave out two steps in ten, and set any key near where a piano has it."""
    if rng.random() < 2 / 3:
        return f"0\n0\n127\n60\n69\n{rng.uniform(380.0, 480.0):.3f}\n12\n"
    size = int(rng.integers(1, 25))
    first, last = np.sort(rng.integers(0, 128, 2))
    middle, reference = rng.integers(0, 128, 2)
    hz = 440.0 * 2.0 ** ((reference - 69 + rng.uniform(-1.0, 1.0)) / 12.0)
    pattern = [str(n) if rng.random() < 0.8 else "x" for n in range(size)]
    at = (reference - middle) % size
    pattern[at] = str(at)  # the key that the map sets has to play
    head = [size, first, last, middle, reference, f"{hz:.6f}", size]
    return "".join(f"{line}\n" for line in [*head, *pattern])


# The two files that a scene can name, by the field that names them.
_FILE_TEXTS = {"scale": _scale_text, "key_map": _key_map_text}


def _draw(field: P.Field, rng: np.random.Generator, name: str = "") -> Any:
    """A random value that field's own check accepts: from its whole range where that has two ends,
    within a factor of 4 of its default otherwise. Of a block, every block in it, or every second
    time where leaving it out has a meaning (the tuning), and three in ten of its other fields. name
    is the field's in its block."""
    if isinstance(field, P.Block):

        def share(f: P.Field) -> float:
            return 0.5 if isinstance(f, P.OptionalBlock) else 1.0 if isinstance(f, P.Block) else 0.3

        return {
            name: _draw(f, rng, name) for name, f in field.fields.items() if rng.random() < share(f)
        }
    if isinstance(field, P.BlockArray):
        count = rng.integers(field.min_items, field.max_items + 1)
        return [_draw(field.item, rng) for _ in range(count)]
    if isinstance(field, P.KeyMap):
        return {str(note): _draw(field.item, rng) for note in rng.integers(21, 109, 3)}
    if isinstance(field, P.Overrides):
        return {}
    if isinstance(field, P.FileText):
        return {"text": _FILE_TEXTS[name](rng)}
    if isinstance(field, P.NoteNumbers):  # small ones for the most part: a string bears 300 cents
        return {
            str(note): float(field.maximum * rng.uniform(-1.0, 1.0) ** 5)
            for note in rng.integers(21, 109, 3)
        }
    if isinstance(field, P.Boolean):
        return bool(rng.integers(2))
    if isinstance(field, P.Choice):
        return field.values[rng.integers(len(field.values))]
    if isinstance(field, P.Unison):
        return int(rng.integers(1, 4))
    if isinstance(field, P.Integer):
        return int(rng.integers(field.minimum, field.maximum + 1))
    if isinstance(field, P.NumberArray):
        low = field.minimum if field.minimum is not None else -5.0
        high = field.maximum if field.maximum is not None else 5.0
        return [float(x) for x in rng.uniform(low, high, field.length)]
    assert isinstance(field, P.Number)
    low = field.exclusive_minimum if field.exclusive_minimum is not None else field.minimum
    if low is not None and field.maximum is not None:
        return float(field.maximum - (field.maximum - low) * rng.random())  # never low itself
    return float((field.default or 1.0) * 4.0 ** rng.uniform(-1.0, 1.0))


@pytest.mark.parametrize("seed", range(8))
def test_a_random_scene_plays_or_says_why_not(seed: int) -> None:
    """Fuzz of the scene: a piano with some of every block's fields at random, each within its
    limits, either renders numbers and keeps its energy, or is refused with a SceneError. (300 such
    scenes, and each number alone at the far ends of its range, on 2026-12-23, and 300 scenes with a
    tuning on 2026-12-26: no other outcome.)"""
    rng = np.random.default_rng([7, seed])
    for _ in range(1000):
        assembly = {"type": "piano", **_draw(P.PIANO, rng), "precision": "double"}
        try:
            P.piano_config(assembly)
        except SceneError:
            continue  # a rule across fields: another draw
        break
    try:
        audio, tel = R.render_piano({"assembly": assembly}, EVENTS, FS, 0.1, 2, 1, audit_s=0.1)
    except SceneError as e:
        assert str(e).startswith(("$.assembly: the piano cannot be built", "$.assembly.tuning: "))
        return
    assert np.all(np.isfinite(audio)) and np.max(np.abs(audio)) <= 1.0
    assert tel["solver_failures"] == 0 and tel["max_step_error"] < 1e-9


# --------------------------------------------------------------------------- the listening takes


def test_a_take_is_measured_from_its_files(tmp_path: Path, monkeypatch) -> None:
    """A take writes its MIDI, WAV, spectrogram and numbers, at the gain it is asked for; measuring
    the files again gives the same numbers, and the index lists them with that gain."""
    events = [MidiEvent(0.01, NOTE_ON, 0, C4, 90), MidiEvent(0.06, NOTE_OFF, 0, C4, 64)]
    monkeypatch.setitem(TAKES, "short", Take(lambda: events, "One note", "nothing", 0.44))
    numbers = render_take("short", tmp_path, level_db=-6.0, audit_s=0.1)
    assert numbers["output_gain_db"] == -6.0 and numbers["notes"] == 1
    assert numbers["worst_step_balance"] < 1e-9 and numbers["books_thrown_j"] > 0
    # No sample reached the limiter, so the file's peak is the piano's, rounded to 24 bits.
    assert numbers["limited_samples"] == 0
    assert numbers["peak_dbfs"] == pytest.approx(numbers["peak_before_limiter_dbfs"], abs=1e-3)
    assert {p.suffix for p in tmp_path.iterdir()} == {".mid", ".wav", ".png", ".json"}
    assert measure_take("short", tmp_path) == numbers
    index = write_index(tmp_path, TAKES).read_text()
    row = next(line for line in index.splitlines() if line.startswith("| [short.wav]"))
    assert "| -6.0 |" in row


def test_a_notes_numbers_are_what_their_columns_say() -> None:
    """note_numbers on a tone made here: 12 cents above the middle of C4's three strings, falling by
    20 dB/s, half as loud on the left."""
    spec = bdsmcore.default_piano_spec(float(FS))
    f1 = np.exp(
        np.mean([np.log(bdsmcore.piano_string(spec, C4, i)["freq_hz"][0]) for i in range(3)])
    )
    t = np.arange(4 * FS) / FS
    tone = 0.5 * 10.0 ** (-t) * np.sin(2 * np.pi * f1 * 2.0 ** (12.0 / 1200.0) * t)
    n = note_numbers(np.stack([0.5 * tone, tone], axis=1), FS, spec, C4, 0.0)
    assert n["cents"] == pytest.approx(12.0, abs=0.05)
    assert n["peak_dbfs"] == pytest.approx(-6.02, abs=0.1)  # the louder channel's
    assert n["early_db_per_s"] == pytest.approx(20.0, abs=0.1)
    assert n["late_db_per_s"] == pytest.approx(20.0, abs=0.1)
    assert n["centroid_hz"] == pytest.approx(f1, rel=0.05)
    noise = np.random.default_rng(1).normal(size=(4 * FS, 1)) * [[1e-3, 1e-3]]
    assert note_numbers(noise, FS, spec, 93, 0.0)["cents"] is None  # no partial, no pitch


@pytest.mark.parametrize("name", sorted(TAKES))
def test_the_demo_takes_are_playable_midi(name: str) -> None:
    """Every take plays on a real piano: notes of the keyboard, no key struck while it is down,
    every key let go, every pedal up at the end."""
    events = sorted(TAKES[name].events())
    down: set[int] = set()
    pedals: dict[int, int] = {}
    for e in events:
        assert e.time_s >= 0.0
        if e.kind == NOTE_ON:
            assert 21 <= e.data1 <= 108 and 1 <= e.data2 <= 127
            assert e.data1 not in down, (name, e)
            down.add(e.data1)
        elif e.kind == NOTE_OFF:
            down.remove(e.data1)
        else:
            assert e.kind == CONTROL and e.data1 in (64, 67) and 0 <= e.data2 <= 127
            pedals[e.data1] = e.data2
    assert not down
    if not name.startswith("t19_"):  # those two hold the pedal to the end on purpose
        assert all(v == 0 for v in pedals.values())
