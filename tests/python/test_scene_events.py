"""The render path's MIDI (ADR-0002 B11, B24, B25): control events and CC passthrough, the
order of events at one time, a note-on with velocity 0 as a release at 64, and the
keyboard's rules (omni, notes outside 21-108, restrikes, release velocity, CC88, CC120-127),
mirrored from the control layer's decoder (tests/cpp/test_control.cpp)."""

from __future__ import annotations

import struct
from pathlib import Path

import numpy as np
import pytest

from bdsmtools.render import cli, engine, keyboard, midi
from bdsmtools.render.keyboard import KEY_DOWN, KEY_UP, event_from_message, resolve, velocity14
from bdsmtools.render.scene import SceneEvent, load_scene, scene_events

REPO = Path(__file__).resolve().parents[2]
PIANO = {"schema": "bdsm-scene/2", "name": "p", "assembly": {"type": "piano"}}


def _smf(tracks: list[bytes], fmt: int = 0, tpq: int = 480) -> bytes:
    """A Standard MIDI File of raw track bodies (end-of-track added)."""
    out = b"MThd" + struct.pack(">IHHH", 6, fmt, len(tracks), tpq)
    for body in tracks:
        body += b"\x00\xff\x2f\x00"
        out += b"MTrk" + struct.pack(">I", len(body)) + body
    return out


def _read(tmp_path: Path, *tracks: bytes, fmt: int = 0) -> midi.MidiFile:
    path = tmp_path / "t.mid"
    path.write_bytes(_smf(list(tracks), fmt=fmt))
    return midi.read_midi(path)


def _msgs(*messages: tuple[int, ...]) -> bytes:
    """Track bytes: each message at delta 0 (one tick)."""
    return b"".join(b"\x00" + bytes(m) for m in messages)


def _keys(events) -> list[tuple[str, int, int]]:
    return [(a.kind, a.note, a.velocity14) for a in resolve(events).actions]


# --------------------------------------------------------------------------- the reader


def test_a_note_on_of_velocity_0_reads_as_a_release_at_64(tmp_path: Path) -> None:
    """B11: the reader reported release velocity 0 (the slowest damper fall, 100 ms, where
    MIDI 1.0 means 64: 54.5 ms). Running status included, as keyboards send it."""
    back = _read(tmp_path, _msgs((0x90, 60, 100), (0x90, 60, 0)) + b"\x00" + bytes((62, 0)))
    assert [(e.kind, e.data1, e.data2) for e in back.events] == [
        (midi.NOTE_ON, 60, 100),
        (midi.NOTE_OFF, 60, 64),
        (midi.NOTE_OFF, 62, 64),
    ]
    real_off = _read(tmp_path, _msgs((0x80, 60, 0), (0x83, 61, 127)))
    assert [(e.kind, e.data2, e.channel) for e in real_off.events] == [
        (midi.NOTE_OFF, 0, 0),
        (midi.NOTE_OFF, 127, 3),
    ]


@pytest.mark.parametrize(
    "messages,kept",
    [
        # The prefix a velocity-0 note-on takes without effect is dropped...
        ([(0xB0, 88, 0x20), (0x90, 60, 0)], []),
        # ...with every earlier prefix it overwrote.
        ([(0xB0, 88, 0x20), (0xB0, 64, 127), (0xB0, 88, 0x30), (0x90, 60, 0)], [(64, 127)]),
        # A note-off takes its prefix: kept.
        ([(0xB0, 88, 0x20), (0x80, 60, 16)], [(88, 0x20)]),
        # A note-on takes its prefix: kept.
        ([(0xB0, 88, 0x20), (0x90, 60, 100), (0x90, 60, 0)], [(88, 0x20)]),
        # Another channel's prefix waits for its own note: kept.
        ([(0xB1, 88, 0x10), (0x90, 60, 0)], [(88, 0x10)]),
        # CC121 cleared it before the note: kept (it clears it again when sent).
        ([(0xB0, 88, 0x20), (0xB0, 121, 0), (0x90, 60, 0)], [(88, 0x20), (121, 0)]),
    ],
)
def test_the_prefix_a_velocity_0_note_on_consumes_is_dropped(
    tmp_path: Path, messages: list[tuple[int, ...]], kept: list[tuple[int, int]]
) -> None:
    back = _read(tmp_path, _msgs(*messages))
    assert [(e.data1, e.data2) for e in back.events if e.kind == midi.CONTROL] == kept


def test_the_events_read_decode_as_the_files_own_messages(tmp_path: Path) -> None:
    """Sent as MIDI 1.0 messages (a NOTE_OFF as 0x80), the reader's events give the keyboard
    the same actions as the file's own messages, CC88 and velocity-0 note-ons included, in
    a format-1 file whose tracks interleave at one tick."""
    track1 = _msgs((0xB0, 88, 0x20), (0x90, 60, 100), (0xB0, 88, 0x11))
    track2 = _msgs((0x90, 62, 90), (0xB0, 88, 0x7F), (0x90, 60, 0), (0xB0, 88, 5), (0x80, 62, 40))
    raw = [event_from_message(m) for m in [
        (0xB0, 88, 0x20), (0x90, 60, 100), (0xB0, 88, 0x11),
        (0x90, 62, 90), (0xB0, 88, 0x7F), (0x90, 60, 0), (0xB0, 88, 5), (0x80, 62, 40),
    ]]  # fmt: skip
    back = _read(tmp_path, track1, track2, fmt=1)
    events = scene_events(PIANO, back)
    assert (
        _keys(events)
        == _keys(raw)
        == [
            (KEY_DOWN, 60, velocity14(100, 0x20)),
            (KEY_DOWN, 62, velocity14(90, 0x11)),  # track 1's last prefix, at the same tick
            (KEY_UP, 60, velocity14(64)),  # the 0x7F prefix is consumed without effect
            (KEY_UP, 62, velocity14(40, 5)),
        ]
    )
    assert [e.value for e in events if e.kind == "control"] == [0x20, 0x11, 5]  # 0x7F dropped
    sent = [event_from_message(keyboard.message(e)) for e in events]
    assert _keys(sent) == _keys(raw)


# --------------------------------------------------------------------------- scene events


def test_midi_control_changes_and_channels_pass_through(tmp_path: Path) -> None:
    """scene_events dropped every CC (B25); now each is a control event with its channel,
    and notes keep theirs. Pitch bend and aftertouch still have no scene event."""
    back = _read(
        tmp_path,
        _msgs((0xB0, 64, 127), (0x95, 60, 90), (0xB2, 88, 7), (0xE0, 0, 64), (0xD0, 9))
        + _msgs((0xB0, 64, 63), (0x85, 60, 20), (0xBF, 123, 0)),
    )
    events = scene_events(PIANO, back)
    assert [(e.kind, e.channel, e.note, e.velocity, e.controller, e.value) for e in events] == [
        ("control", 0, 60, 0, 64, 127),
        ("note_on", 5, 60, 90, 0, 0),
        ("control", 2, 60, 0, 88, 7),
        ("control", 0, 60, 0, 64, 63),
        ("note_off", 5, 60, 20, 0, 0),
        ("control", 15, 60, 0, 123, 0),
    ]


def test_scripted_control_events_and_channels() -> None:
    scene = {
        **PIANO,
        "events": [
            {"time_s": 0.5, "type": "note_off", "note": 60, "velocity": 30, "channel": 1},
            {"time_s": 0.0, "type": "control", "controller": 64, "value": 100, "channel": 9},
            {"time_s": 0.1, "type": "note_on", "note": 60, "velocity": 80},
        ],
    }
    assert scene_events(scene) == [
        SceneEvent(0.0, "control", channel=9, controller=64, value=100),
        SceneEvent(0.1, "note_on", 60, 80),
        SceneEvent(0.5, "note_off", 60, 30, channel=1),
    ]


def test_a_note_off_without_a_velocity_releases_at_midis_default() -> None:
    """64 on a piano, whose dampers fall as fast as the key comes up; a single key has none, and its
    event reads as it always has."""
    off = {"time_s": 0.5, "type": "note_off", "note": 60}
    assert scene_events({**PIANO, "events": [off]}) == [SceneEvent(0.5, "note_off", 60, 64)]
    key = {"assembly": {"type": "string_key", "note": 60}, "events": [off]}
    assert scene_events(key) == [SceneEvent(0.5, "note_off", 60, 0)]


def test_events_at_one_time_keep_the_given_order(tmp_path: Path) -> None:
    """Note-offs used to move ahead of everything at their time, which handed a note-off's
    CC88 prefix to the next note. Now the scene's events keep their listed order, then the
    file's follow in file order (B24: the engine applies one sample's events in push order)."""
    scene = {
        **PIANO,
        "events": [
            {"time_s": 0.0, "type": "control", "controller": 88, "value": 9},
            {"time_s": 0.0, "type": "note_off", "note": 60, "velocity": 50},
            {"time_s": 0.0, "type": "note_on", "note": 61, "velocity": 50},
        ],
    }
    back = _read(tmp_path, _msgs((0x90, 62, 70), (0xB0, 88, 3), (0x80, 61, 10)))
    events = scene_events(scene, back)
    assert [(e.kind, e.note if e.kind != "control" else e.value) for e in events] == [
        ("control", 9),
        ("note_off", 60),
        ("note_on", 61),
        ("note_on", 62),
        ("control", 3),
        ("note_off", 61),
    ]
    actions = resolve(events).actions
    assert [(a.kind, a.note, a.velocity14) for a in actions] == [
        (KEY_DOWN, 61, velocity14(50)),
        (KEY_DOWN, 62, velocity14(70)),
        (KEY_UP, 61, velocity14(10, 3)),
    ]
    assert resolve(events).report.releases_of_keys_up == 1  # note 60 was never down


# --------------------------------------------------------------------------- the keyboard


def _ev(*m: int, t: float = 0.0) -> SceneEvent:
    e = event_from_message(bytes(m), t)
    assert e is not None
    return e


DECODER_TABLE = [
    # (message, (kind, note, velocity14)) as test_control.cpp's decoder table
    ((0x90, 60, 100), (KEY_DOWN, 60, 100 << 7)),
    ((0x9F, 61, 1), (KEY_DOWN, 61, 1 << 7)),  # channel 16: omni
    ((0x90, 21, 127), (KEY_DOWN, 21, 127 << 7)),
    ((0x90, 108, 64), (KEY_DOWN, 108, 64 << 7)),
    ((0x90, 20, 100), None),  # below A0
    ((0x90, 109, 100), None),  # above C8
    ((0xB0, 64, 127), (keyboard.CONTROL, -1, 0)),
    ((0xB0, 1, 10), (keyboard.CONTROL, -1, 0)),  # any other controller passes through
    ((0xB0, 88, 5), None),  # a prefix alone does nothing yet
    ((0xB0, 120, 0), (keyboard.ALL_SOUND_OFF, -1, 0)),
    ((0xB0, 121, 0), (keyboard.RESET_CONTROLLERS, -1, 0)),
    ((0xB0, 122, 0), None),  # local control
]


@pytest.mark.parametrize("message,expected", DECODER_TABLE)
def test_one_message(message: tuple[int, ...], expected) -> None:
    actions = resolve([_ev(*message)]).actions
    assert [(a.kind, a.note, a.velocity14) for a in actions] == ([expected] if expected else [])


def test_releases_restrikes_and_release_velocity() -> None:
    """B25: a note-on on a key down restrikes; the first note-off releases; release velocity
    is carried through (a note-on of velocity 0 releases at 64)."""
    k = resolve(
        [
            _ev(0x90, 60, 100),
            _ev(0x90, 60, 50),  # restrike
            _ev(0x80, 60, 16),  # releases
            _ev(0x80, 60, 30),  # the key is up: nothing
            _ev(0x92, 62, 70),
            _ev(0x92, 62, 0),  # velocity 0: release at 64
            _ev(0x90, 64, 90),
        ]
    )
    assert [(a.kind, a.note, a.velocity14, a.restrike) for a in k.actions] == [
        (KEY_DOWN, 60, 100 << 7, False),
        (KEY_DOWN, 60, 50 << 7, True),
        (KEY_UP, 60, 16 << 7, False),
        (KEY_DOWN, 62, 70 << 7, False),
        (KEY_UP, 62, 64 << 7, False),
        (KEY_DOWN, 64, 90 << 7, False),
    ]
    r = k.report
    assert (r.key_downs, r.restrikes, r.releases, r.releases_of_keys_up) == (4, 1, 2, 1)
    assert r.keys_down_at_end == (64,)


def test_cc88_sections_of_the_decoder() -> None:
    """test_control.cpp's CC88 sections, on the render path."""
    # The next note-on takes it, then it returns to 0.
    assert _keys([_ev(0xB0, 88, 0x20), _ev(0x90, 60, 100), _ev(0x90, 61, 100)]) == [
        (KEY_DOWN, 60, (100 << 7) | 0x20),
        (KEY_DOWN, 61, 100 << 7),
    ]
    # Each channel has its own prefix.
    assert _keys(
        [_ev(0xB0, 88, 0x20), _ev(0xB1, 88, 0x10), _ev(0x91, 60, 100), _ev(0x90, 61, 100)]
    ) == [(KEY_DOWN, 60, (100 << 7) | 0x10), (KEY_DOWN, 61, (100 << 7) | 0x20)]
    # Other messages may come in between, and the latest prefix wins.
    seq = [_ev(0xB0, 88, 0x20), _ev(0xB0, 64, 127), _ev(0xB0, 88, 0x30), _ev(0x90, 60, 100)]
    assert _keys(seq)[-1] == (KEY_DOWN, 60, (100 << 7) | 0x30)
    # A note-off takes it as release velocity.
    assert _keys([_ev(0x90, 60, 1), _ev(0xB0, 88, 0x20), _ev(0x80, 60, 16)])[-1] == (
        KEY_UP,
        60,
        (16 << 7) | 0x20,
    )
    # A note-on with velocity 0 is a note-off the prefix does not touch, and consumes it.
    seq = [_ev(0x90, 60, 1), _ev(0xB0, 88, 0x20), _ev(0x90, 60, 0), _ev(0x90, 61, 100)]
    assert _keys(seq)[1:] == [(KEY_UP, 60, 64 << 7), (KEY_DOWN, 61, 100 << 7)]
    # A note outside the keyboard consumes it too.
    assert _keys([_ev(0xB0, 88, 0x20), _ev(0x90, 10, 100), _ev(0x90, 60, 100)]) == [
        (KEY_DOWN, 60, 100 << 7)
    ]
    # CC121 clears it.
    assert _keys([_ev(0xB0, 88, 0x20), _ev(0xB0, 121, 0), _ev(0x90, 60, 100)])[-1] == (
        KEY_DOWN,
        60,
        100 << 7,
    )
    # The largest 14-bit velocity.
    assert _keys([_ev(0xB0, 88, 127), _ev(0x90, 108, 127)]) == [(KEY_DOWN, 108, 16383)]
    assert keyboard.velocity_fraction(16383) == 1.0 == keyboard.velocity_fraction(127 << 7)


@pytest.mark.parametrize("cc", [123, 124, 125, 126, 127])
def test_all_notes_off_releases_every_key_at_64(cc: int) -> None:
    """CC123 and the mode messages release every key down, lowest first, at release
    velocity 64; CC120 changes no key."""
    k = resolve(
        [
            _ev(0x90, 72, 90),
            _ev(0x91, 30, 90),
            _ev(0xB0, 120, 0),
            _ev(0xB5, cc, 0),
            _ev(0xB0, cc, 0),
        ]
    )
    assert [(a.kind, a.note, a.velocity14) for a in k.actions[2:]] == [
        (keyboard.ALL_SOUND_OFF, -1, 0),
        (KEY_UP, 30, 64 << 7),
        (KEY_UP, 72, 64 << 7),
    ]
    assert (k.report.notes_offs, k.report.releases, k.report.keys_down_at_end) == (2, 2, ())


def test_notes_outside_the_keyboard_are_ignored_and_reported() -> None:
    events = [_ev(0x90, 20, 90), _ev(0x90, 109, 90), _ev(0x80, 109, 0), _ev(0x90, 20, 5)]
    k = resolve(events)
    assert k.actions == []
    assert dict(k.report.ignored_notes) == {20: 2, 109: 1}
    assert k.report.ignored_note_offs == 1
    assert engine.unplayed_notes(PIANO, events) == [events[0], events[1], events[3]]


def test_bdsmrender_reports_notes_outside_the_keyboard(capsys) -> None:
    events = [_ev(0x90, 20, 90), _ev(0x90, 60, 90), _ev(0x90, 120, 90), _ev(0x90, 20, 0)]
    cli._warn_unplayed_notes(PIANO, events)
    assert capsys.readouterr().err.splitlines() == [
        "bdsmrender: warning: 2 note(s) outside the keyboard are ignored (notes 20, 120): "
        "a piano plays notes 21-108"
    ]


def test_strikes_are_not_midi() -> None:
    strike = SceneEvent(0.0, "strike", 60, 90)
    assert resolve([strike]).report.not_midi == 1 and resolve([strike]).actions == []
    with pytest.raises(ValueError, match="no MIDI message"):
        keyboard.message(strike)
    assert event_from_message(bytes((0xE0, 0, 64))) is None  # pitch bend
    assert event_from_message(bytes((0x90, 60))) is None  # short


def test_messages_round_trip() -> None:
    for m in [(0x93, 60, 0), (0x8F, 1, 127), (0xB4, 64, 63), (0xB0, 88, 1)]:
        assert keyboard.message(_ev(*m)) == bytes(m)


# --------------------------------------------------------------------------- string_key


FS = 48000


def test_string_key_renders_ignore_control_events_bit_for_bit() -> None:
    """A string_key scene has no pedals: control events in its event list change nothing,
    not even how the key's render is split (they are skipped before it advances)."""
    scene = load_scene(REPO / "scenes" / "string_key_c4.json")
    plain = scene_events(scene)
    ccs = [SceneEvent(t, "control", controller=64, value=v) for t, v in ((0.002, 127), (0.1, 0))]
    mixed = sorted([*plain, *ccs], key=lambda e: e.time_s)
    a, tel_a = engine.render(scene, plain, FS, 0.3, 1)
    b, tel_b = engine.render(scene, mixed, FS, 0.3, 1)
    assert np.array_equal(a, b)
    assert all(np.array_equal(tel_a[k], tel_b[k]) for k in tel_a)


def test_a_midi_files_control_changes_leave_a_string_key_render_as_it_was(
    tmp_path: Path, capsys
) -> None:
    """With --midi, a string_key render's length and warnings ignore control changes: a
    pedal release after the last note neither lengthens the render nor counts as late."""
    with_cc, without = tmp_path / "cc.mid", tmp_path / "plain.mid"
    notes = [
        midi.MidiEvent(0.1, midi.NOTE_ON, 0, 60, 90),
        midi.MidiEvent(0.4, midi.NOTE_ON, 0, 60, 0),
    ]
    midi.write_midi(without, notes)
    midi.write_midi(
        with_cc,
        [
            *notes,
            midi.MidiEvent(0.05, midi.CONTROL, 0, 64, 127),
            midi.MidiEvent(1.5, midi.CONTROL, 0, 64, 0),
        ],
    )
    scene = load_scene(REPO / "scenes" / "string_key_c4_midi.json")
    a, tel_a = cli.render_scene(scene, without, FS, duration_s=None)
    b, tel_b = cli.render_scene(scene, with_cc, FS, duration_s=None)
    assert a.shape[0] == round((0.4 + 3.0) * FS)
    assert np.array_equal(a, b) and np.array_equal(tel_a["force"], tel_b["force"])
    cli.render_scene(scene, with_cc, FS, duration_s=1.0)  # the CC at 1.5 s is not "late"
    assert capsys.readouterr().err == ""
