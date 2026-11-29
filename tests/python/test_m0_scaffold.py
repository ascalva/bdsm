"""M0: the module imports, the WAV and MIDI round trips work, pmrender writes a silent WAV."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from pmtools.render import midi, wav
from pmtools.render.scene import load_scene, validate_scene

REPO = Path(__file__).resolve().parents[2]


def test_pmcore_imports() -> None:
    import pmcore

    assert pmcore.version()
    assert pmcore.sample_type() in ("float", "double")
    assert pmcore.CONTROL_PERIOD == 32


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


def test_silence_scene_validates() -> None:
    scene = load_scene(REPO / "scenes" / "silence.json")
    assert scene["assembly"]["type"] == "silence"
    bad = json.loads((REPO / "scenes" / "silence.json").read_text())
    bad["schema"] = "nope"
    with pytest.raises(Exception):  # noqa: B017  (jsonschema.ValidationError or ValueError)
        validate_scene(bad)


def test_pmrender_writes_silent_wav(tmp_path: Path) -> None:
    out = tmp_path / "silence.wav"
    proc = subprocess.run(
        [
            sys.executable,
            "-m",
            "pmtools.render.cli",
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
