"""M0: the module imports, the WAV and MIDI round trips work, bdsmrender writes a silent WAV."""

from __future__ import annotations

import json
import math
import re
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from bdsmtools.render import midi, wav
from bdsmtools.render.scene import SceneError, load_scene, validate_scene

REPO = Path(__file__).resolve().parents[2]


def test_bdsmcore_imports() -> None:
    import bdsmcore

    assert bdsmcore.version()
    # "double" by default, "float" when bdsmcore is the float configuration (BDSM_FLOAT); CI checks
    # which one each job built.
    assert bdsmcore.sample_type() in ("float", "double")
    assert bdsmcore.CONTROL_PERIOD == 32
    # Every build has the float (F) and double (D) classes; the plain name is the audio path's,
    # one class under both names.
    suffix = "D" if bdsmcore.sample_type() == "double" else "F"
    for name in ("StringKey", "BridgeKey", "CaseNoise"):
        assert getattr(bdsmcore, name + "F") is not getattr(bdsmcore, name + "D")
        assert getattr(bdsmcore, name) is getattr(bdsmcore, name + suffix)


@pytest.mark.parametrize("bits", [16, 24, 32])
def test_wav_round_trip(tmp_path: Path, bits: int) -> None:
    x = np.stack([np.sin(np.linspace(0, 20, 1000)), 0.5 * np.cos(np.linspace(0, 7, 1000))], axis=1)
    path = tmp_path / f"t{bits}.wav"
    wav.write_wav(path, 0.9 * x, 48000, bits=bits)
    y, fs = wav.read_wav(path)
    assert fs == 48000
    assert y.shape == x.shape
    tol = {16: 1e-4, 24: 1e-6, 32: 1e-7}[bits]
    assert np.max(np.abs(y - 0.9 * x)) < tol


def test_midi_round_trip(tmp_path: Path) -> None:
    events = [
        midi.MidiEvent(0.0, midi.NOTE_ON, 0, 60, 100),
        midi.MidiEvent(0.5, midi.CONTROL, 0, 64, 127),
        midi.MidiEvent(1.0, midi.NOTE_OFF, 0, 60, 40),
        midi.MidiEvent(1.25, midi.PITCH_BEND, 0, 8192 + 100, 0),
    ]
    path = tmp_path / "t.mid"
    midi.write_midi(path, events)
    back = midi.read_midi(path)
    assert [(e.kind, e.data1, e.data2) for e in back.events] == [
        (e.kind, e.data1, e.data2) for e in events
    ]
    for a, b in zip(back.events, events, strict=True):
        assert abs(a.time_s - b.time_s) < 1e-3


@pytest.mark.parametrize("tempo_us", [250_000, 400_000, 500_000, 750_000, 1_000_000])
def test_midi_round_trip_at_tempo(tmp_path: Path, tempo_us: int) -> None:
    """Times survive a round trip at tempos faster and slower than the 120 BPM default."""
    events = [
        midi.MidiEvent(0.25, midi.NOTE_ON, 0, 60, 100),
        midi.MidiEvent(1.0, midi.NOTE_OFF, 0, 60, 0),
        midi.MidiEvent(2.5, midi.NOTE_ON, 0, 62, 90),
    ]
    path = tmp_path / "t.mid"
    midi.write_midi(path, events, tempo_us=tempo_us)
    back = midi.read_midi(path)
    tick_s = tempo_us / (1e6 * 960)
    assert [e.kind for e in back.events] == [e.kind for e in events]
    for a, b in zip(back.events, events, strict=True):
        assert abs(a.time_s - b.time_s) <= tick_s, (tempo_us, a, b)
    assert back.duration_s == pytest.approx(2.5, abs=tick_s)


def _smf(fmt: int, tpq: int, tracks: list[bytes]) -> bytes:
    def track(body: bytes) -> bytes:
        body += midi._varlen(0) + b"\xff\x2f\x00"  # end of track
        return b"MTrk" + len(body).to_bytes(4, "big") + body

    header = b"MThd" + (6).to_bytes(4, "big")
    header += fmt.to_bytes(2, "big") + len(tracks).to_bytes(2, "big") + tpq.to_bytes(2, "big")
    return header + b"".join(track(t) for t in tracks)


def _tempo(delta: int, us_per_quarter: int) -> bytes:
    return midi._varlen(delta) + b"\xff\x51\x03" + us_per_quarter.to_bytes(3, "big")


def test_midi_format1_tempo_track(tmp_path: Path) -> None:
    """Format 1: the tempo map lives in track 0 and applies to the note track."""
    tpq = 480
    # Track 0: 150 BPM from tick 0, 100 BPM from tick 960 (two quarters = 0.8 s).
    tempo_track = _tempo(0, 400_000) + _tempo(960, 600_000)
    notes = b"".join(
        midi._varlen(d) + bytes(msg)
        for d, msg in ((480, (0x90, 60, 100)), (1440, (0x80, 60, 0)), (960, (0x90, 64, 80)))
    )
    path = tmp_path / "fmt1.mid"
    path.write_bytes(_smf(1, tpq, [tempo_track, notes]))
    back = midi.read_midi(path)
    # Tick 480 -> 0.4 s; tick 1920 -> 0.8 + 2 x 0.6 = 2.0 s; tick 2880 -> 0.8 + 4 x 0.6 = 3.2 s.
    assert [(e.kind, e.data1) for e in back.events] == [
        (midi.NOTE_ON, 60),
        (midi.NOTE_OFF, 60),
        (midi.NOTE_ON, 64),
    ]
    np.testing.assert_allclose([e.time_s for e in back.events], [0.4, 2.0, 3.2], atol=1e-12)


def test_midi_same_tick_tempos_follow_file_order(tmp_path: Path) -> None:
    """Two tempos at one tick: the later one in the file wins, whatever their values."""
    tpq = 480
    for first, second in ((400_000, 300_000), (300_000, 700_000)):
        track = _tempo(0, first) + _tempo(0, second) + midi._varlen(480) + bytes((0x90, 60, 100))
        path = tmp_path / f"same_{first}_{second}.mid"
        path.write_bytes(_smf(0, tpq, [track]))
        back = midi.read_midi(path)
        assert back.events[0].time_s == pytest.approx(second / 1e6, abs=1e-12)


NOTE_ON_C4 = bytes((0x90, 60, 100))


def test_midi_variable_length_quantities_have_at_most_4_bytes(tmp_path: Path) -> None:
    """SMF caps a variable-length quantity at 4 bytes (0x0FFFFFFF). A delta time of 160
    bytes >= 0x80 read as a tick past the double range: converting it to seconds raised
    OverflowError, and bdsmrender exited 1 with a traceback. Past 4 bytes is a MidiError."""
    longest = tmp_path / "longest.mid"
    longest.write_bytes(_smf(0, 480, [b"\xff\xff\xff\x7f" + NOTE_ON_C4]))
    assert midi.read_midi(longest).events[0].time_s == pytest.approx(midi.VARLEN_MAX / 960)
    too_long = {
        "zero in 5 bytes": b"\x80\x80\x80\x80\x00",
        "161 bytes": b"\xff" * 160 + b"\x7f",
    }
    for name, delta in too_long.items():
        path = tmp_path / f"{name}.mid"
        path.write_bytes(_smf(0, 480, [delta + NOTE_ON_C4]))
        with pytest.raises(midi.MidiError, match=r"\.mid: variable-length quantity at byte 22 is"):
            midi.read_midi(path)
    # A meta event's length is one too.
    path = tmp_path / "meta.mid"
    path.write_bytes(_smf(0, 480, [b"\x00\xff\x01\x80\x80\x80\x80\x00" + b"\x00" + NOTE_ON_C4]))
    with pytest.raises(midi.MidiError, match="longer than 4 bytes"):
        midi.read_midi(path)


LATER_C4 = midi._varlen(960) + NOTE_ON_C4  # a note-on 1 s (960 ticks at 480) later


def _chunk(kind: bytes, body: bytes, extra: int = 0) -> bytes:
    """A chunk whose length field says len(body) + extra bytes."""
    return kind + (len(body) + extra).to_bytes(4, "big") + body


# name: (file content, what the error says). Before, each read without an error and
# dropped the events after the bad length (or read a byte of the next chunk as data).
LENGTHS_PAST_THE_END = {
    "meta length past its track": (
        _smf(0, 480, [b"\x00" + NOTE_ON_C4 + b"\x00\xff\x01\xff\xff\xff\x7f" + LATER_C4]),
        "a meta event of 268435455 bytes at byte 26 runs past the end of its track",
    ),
    "sysex length past its track": (
        _smf(0, 480, [b"\x00" + NOTE_ON_C4 + b"\x00\xf0\x83\x60\x7e" + LATER_C4]),
        "a sysex event of 480 bytes at byte 26 runs past the end of its track",
    ),
    # Track 0's text event ends inside track 1: track 1 was read on as if it were whole.
    "meta length into the next track": (
        _smf(1, 480, [b"\x00\xff\x01\x10abc", b"\x00" + NOTE_ON_C4]),
        "a meta event of 16 bytes at byte 22 runs past the end of its track",
    ),
    # The last note-on of track 0 lacks its velocity, which was read from track 1's 'M'.
    "note-on past its track": (
        _chunk(b"MThd", (1).to_bytes(2, "big") + (2).to_bytes(2, "big") + (480).to_bytes(2, "big"))
        + _chunk(b"MTrk", b"\x00\x90\x3c")
        + _chunk(b"MTrk", b"\x00" + NOTE_ON_C4 + b"\x00\xff\x2f\x00"),
        "the event at byte 22 runs past the end of its track",
    ),
    "track length past the file": (
        _chunk(b"MThd", (0).to_bytes(2, "big") + (1).to_bytes(2, "big") + (480).to_bytes(2, "big"))
        + _chunk(b"MTrk", b"\x00" + NOTE_ON_C4 + b"\x00\xff\x2f\x00", extra=100),
        "track 0 (108 bytes) at byte 14 runs past the end of the file",
    ),
    "header shorter than its fields": (
        _chunk(b"MThd", (0).to_bytes(2, "big") + (1).to_bytes(2, "big"))
        + _chunk(b"MTrk", b"\x00" + NOTE_ON_C4 + b"\x00\xff\x2f\x00"),
        "header length 4 is shorter than its 6 bytes of fields",
    ),
    # Track 0 ends with a delta time and no event: its status byte would be track 1's 'M'.
    "delta time at the end of its track": (
        _chunk(b"MThd", (1).to_bytes(2, "big") + (2).to_bytes(2, "big") + (480).to_bytes(2, "big"))
        + _chunk(b"MTrk", b"\x00\xff\x01\x00" + b"\x00")
        + _chunk(b"MTrk", b"\x00" + NOTE_ON_C4 + b"\x00\xff\x2f\x00"),
        "the event at byte 26 runs past the end of its track",
    ),
}


@pytest.mark.parametrize(
    ("content", "message"), LENGTHS_PAST_THE_END.values(), ids=LENGTHS_PAST_THE_END
)
def test_midi_lengths_past_their_track_or_file_are_errors(
    tmp_path: Path, content: bytes, message: str
) -> None:
    """A meta event whose 4-byte length ran past its track swallowed the rest of the track:
    read_midi returned the notes before it, and bdsmrender rendered the file without the
    later ones, exit 0. A meta, sysex, event or track length that runs past its track or
    the file is a MidiError now."""
    path = tmp_path / "bad.mid"
    path.write_bytes(content)
    with pytest.raises(
        midi.MidiError, match=re.escape(f"bad.mid: truncated or malformed MIDI file: {message}")
    ):
        midi.read_midi(path)


@pytest.mark.parametrize("event", [b"\x90\xc8\x40", b"\x90\x3c\xff", b"\xb0\x40\x80", b"\xd0\x81"])
def test_midi_data_bytes_above_127_are_errors(tmp_path: Path, event: bytes) -> None:
    """A byte with its top bit set is a status byte, never data. Note 200 used to be read, reported
    as outside the keyboard, and played as note 72, its lower seven bits."""
    track = b"\x00" + event + b"\x00\xff\x2f\x00"
    path = tmp_path / "bad.mid"
    header = b"MThd" + struct.pack(">IHHH", 6, 0, 1, 96)
    path.write_bytes(header + b"MTrk" + struct.pack(">I", len(track)) + track)
    with pytest.raises(midi.MidiError, match="data byte above 127 in the event at byte 22"):
        midi.read_midi(path)


def test_midi_meta_and_sysex_events_that_fit_are_read_past(tmp_path: Path) -> None:
    """The events after a meta or sysex event that ends inside its track are read."""
    path = tmp_path / "fits.mid"
    track = b"\x00\xff\x01\x03abc" + b"\x00\xf0\x02\x7e\xf7" + b"\x00" + NOTE_ON_C4 + LATER_C4
    path.write_bytes(_smf(0, 480, [track]))
    back = midi.read_midi(path)
    assert [(e.kind, e.data1) for e in back.events] == [(midi.NOTE_ON, 60)] * 2
    np.testing.assert_allclose([e.time_s for e in back.events], [0.0, 1.0])


def test_midi_writer_refuses_what_the_reader_cannot_read(tmp_path: Path) -> None:
    """write_midi wrote any delta as a variable-length quantity, also one of more than 4
    bytes the reader refuses, and a negative one (an event before 0 s) looped forever. A
    time that is not finite raised OverflowError (inf), not the ValueError documented."""
    assert midi._varlen(midi.VARLEN_MAX) == b"\xff\xff\xff\x7f"
    for value in (midi.VARLEN_MAX + 1, -1):
        with pytest.raises(ValueError, match="variable-length range"):
            midi._varlen(value)
    with pytest.raises(ValueError, match="variable-length range"):
        midi.write_midi(tmp_path / "early.mid", [midi.MidiEvent(-0.5, midi.NOTE_ON, 0, 60, 100)])
    assert not (tmp_path / "early.mid").exists()
    for time_s in (math.inf, -math.inf, math.nan):
        events = [midi.MidiEvent(0.0, midi.NOTE_ON, 0, 60, 100)]
        events.append(midi.MidiEvent(time_s, midi.NOTE_OFF, 0, 60, 0))
        with pytest.raises(ValueError, match="is not finite"):
            midi.write_midi(tmp_path / "never.mid", events)
        assert not (tmp_path / "never.mid").exists()


def test_silence_scene_validates() -> None:
    scene = load_scene(REPO / "scenes" / "silence.json")
    assert scene["assembly"]["type"] == "silence"
    bad = json.loads((REPO / "scenes" / "silence.json").read_text())
    bad["schema"] = "nope"
    with pytest.raises(SceneError):  # with or without jsonschema
        validate_scene(bad)


def test_bdsmrender_writes_silent_wav(tmp_path: Path) -> None:
    out = tmp_path / "silence.wav"
    proc = subprocess.run(
        [
            sys.executable,
            "-m",
            "bdsmtools.render.cli",
            str(REPO / "scenes" / "silence.json"),
            "--out",
            str(out),
            "--fs",
            "48000",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, proc.stderr
    y, fs = wav.read_wav(out)
    assert fs == 48000
    assert y.shape == (48000, 2)
    assert not np.any(y)
