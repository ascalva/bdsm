"""bdsmrender: render length with MIDI, late events, strike filtering, telemetry rate, usage
errors, non-finite renders, and the engine's handling of scene overrides."""

from __future__ import annotations

import errno
import json
import os
import re
import stat
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from bdsmtools.analysis import features as F
from bdsmtools.analysis import plots
from bdsmtools.render import cli, engine, midi, wav
from bdsmtools.render.cli import render_scene
from bdsmtools.render.scene import SceneError, load_scene, validate_scene

REPO = Path(__file__).resolve().parents[2]
C4_SCENE = REPO / "scenes" / "string_key_c4.json"  # render.duration_s 4.0, strike at 10 ms
FS = 48000


def first_strikes(force: np.ndarray, fs: int, gap_s: float = 0.005) -> list[float]:
    """Start of each hammer strike (felt chatter within gap_s is one strike)."""
    starts = [s for s, _ in F.contact_intervals(force, fs)]
    return [s for i, s in enumerate(starts) if i == 0 or s - starts[i - 1] > gap_s]


def bdsmrender(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, "-m", "bdsmtools.render.cli", *args],
        capture_output=True,
        text=True,
        check=False,
    )


@pytest.fixture
def late_midi(tmp_path: Path) -> Path:
    """C4 note-ons at 1 s and at 5 s, past the C4 scene's 4 s, and a note-off at 5.5 s."""
    path = tmp_path / "late.mid"
    midi.write_midi(
        path,
        [
            midi.MidiEvent(1.0, midi.NOTE_ON, 0, 60, 100),
            midi.MidiEvent(5.0, midi.NOTE_ON, 0, 60, 100),
            midi.MidiEvent(5.5, midi.NOTE_OFF, 0, 60, 0),
        ],
    )
    return path


def test_midi_past_the_scene_duration_extends_the_render(late_midi: Path, capsys) -> None:
    """The scene's duration_s cut the MIDI off at 4 s without a word; the render now lasts
    to the last MIDI event plus tail_s (3 s by default)."""
    audio, tel = render_scene(load_scene(C4_SCENE), late_midi, FS)
    assert audio.shape[0] == round((5.5 + 3.0) * FS)
    np.testing.assert_allclose(first_strikes(tel["force"], FS), [0.01, 1.0, 5.0], atol=1e-3)
    assert "warning" not in capsys.readouterr().err


def test_a_longer_scene_duration_still_wins(tmp_path: Path) -> None:
    mid = tmp_path / "short.mid"
    midi.write_midi(mid, [midi.MidiEvent(0.2, midi.NOTE_ON, 0, 60, 80)])
    audio, _ = render_scene(load_scene(C4_SCENE), mid, FS)
    assert audio.shape[0] == 4 * FS  # max(4.0, 0.2 + 3.0)


def test_duration_override_caps_the_render_and_warns(late_midi: Path, capsys) -> None:
    audio, tel = render_scene(load_scene(C4_SCENE), late_midi, FS, duration_s=2.0)
    assert audio.shape[0] == 2 * FS
    assert len(first_strikes(tel["force"], FS)) == 2
    err = capsys.readouterr().err
    assert "bdsmrender: warning: 2 event(s) in the last 2 samples or later are dropped" in err, err


def test_scene_events_past_the_end_warn(capsys) -> None:
    scene = {
        "schema": "bdsm-scene/1",
        "name": "late",
        "assembly": {"type": "string_key", "note": 60},
        "events": [
            {"time_s": 0.01, "type": "strike", "velocity": 100},
            {"time_s": 0.25, "type": "strike", "velocity": 100},
        ],
        "render": {"duration_s": 0.25, "channels": 1},
    }
    render_scene(scene, None, FS)
    assert "1 event(s) in the last 2 samples or later" in capsys.readouterr().err


@pytest.mark.parametrize("before_end,dropped", [(1, True), (2, True), (3, False), (4, False)])
def test_late_event_warning_matches_what_can_sound(before_end: int, dropped: bool, capsys) -> None:
    """A strike needs three samples to reach the strings (the hammer starts two samples of
    travel away): one at frames - 2 made no contact either, but went unwarned."""
    frames = round(0.25 * FS)
    scene = {
        "schema": "bdsm-scene/1",
        "name": "late",
        "assembly": {"type": "string_key", "note": 60},
        "events": [{"time_s": (frames - before_end) / FS, "type": "strike", "velocity": 100}],
        "render": {"duration_s": 0.25, "channels": 1},
    }
    _, tel = render_scene(scene, None, FS)
    warned = "warning: 1 event(s)" in capsys.readouterr().err
    assert warned == dropped
    assert (np.max(tel["force"]) > 0.0) == (not dropped), np.flatnonzero(tel["force"])


def test_strike_events_for_another_note_are_ignored(capsys) -> None:
    """Both strike forms obey the note filter (a speed_mps strike for note 72 used to
    strike a C4 key, while a velocity strike for 72 did not), and the dropped strikes are
    reported."""
    scene = {
        "schema": "bdsm-scene/1",
        "name": "filter",
        "assembly": {"type": "string_key", "note": 60},
        "events": [
            {"time_s": 0.01, "type": "strike", "note": 72, "speed_mps": 3.0},
            {"time_s": 0.10, "type": "strike", "note": 72, "velocity": 100},
            {"time_s": 0.15, "type": "note_on", "note": 72, "velocity": 0},  # sounds nothing
            {"time_s": 0.20, "type": "strike", "speed_mps": 3.0},  # note defaults to the key's
            {"time_s": 0.30, "type": "strike", "note": 60, "velocity": 100},
        ],
        "render": {"duration_s": 0.4, "channels": 1},
    }
    validate_scene(scene)
    _, tel = render_scene(scene, None, FS)
    np.testing.assert_allclose(first_strikes(tel["force"], FS), [0.20, 0.30], atol=1e-3)
    err = capsys.readouterr().err
    assert "warning: 2 note(s) for keys other than note 60 are dropped (notes 72)" in err, err


C4_MIDI_SCENE = REPO / "scenes" / "string_key_c4_midi.json"  # no scripted events


def test_midi_notes_for_other_keys_are_reported(tmp_path: Path, capsys) -> None:
    """bdsmrender --midi played only the scene's key and dropped every other note without a
    word: a file of notes 62, 64 and 67 rendered exactly like the scene without MIDI (its
    own strike at 10 ms), exit 0. The dropped note-ons are reported now, with their count
    and notes; note-offs, and note-ons of velocity 0, sound nothing and are not counted.
    The MIDI scene has no strike of its own: only the file's C4 sounds."""
    mid = tmp_path / "chord.mid"
    on, off = midi.NOTE_ON, midi.NOTE_OFF
    midi.write_midi(
        mid,
        [
            midi.MidiEvent(0.20, on, 0, 60, 90),
            midi.MidiEvent(0.30, on, 0, 62, 90),
            midi.MidiEvent(0.40, on, 0, 64, 90),
            midi.MidiEvent(0.50, on, 0, 67, 90),
            midi.MidiEvent(0.55, on, 0, 64, 0),  # velocity 0: a note-off
            midi.MidiEvent(0.60, on, 0, 64, 90),
            midi.MidiEvent(0.70, off, 0, 62, 0),
        ],
    )
    audio, tel = render_scene(load_scene(C4_MIDI_SCENE), mid, FS)
    err = capsys.readouterr().err
    assert err.splitlines() == [
        "bdsmrender: warning: 4 note(s) for keys other than note 60 are dropped "
        "(notes 62, 64, 67): a string_key scene plays only its assembly.note"
    ], err
    np.testing.assert_allclose(first_strikes(tel["force"], FS), [0.20], atol=1e-3)
    assert audio.shape[0] == round((0.70 + 3.0) * FS)  # the last MIDI event plus tail_s
    render_scene(load_scene(REPO / "scenes" / "silence.json"), mid, FS)
    assert capsys.readouterr().err == ""  # silence plays nothing by design: nothing dropped


def test_the_one_key_rule_is_in_the_midi_help_and_the_schema() -> None:
    """Neither --midi's help nor the schema said that a scene plays only its key."""
    from bdsmtools.render.scene import load_schema

    (midi_option,) = [a for a in cli.build_parser()._actions if a.dest == "midi"]
    assert "plays only its assembly.note" in midi_option.help
    schema = load_schema()
    assert "plays only assembly.note" in schema["properties"]["events"]["description"]
    note = schema["properties"]["assembly"]["allOf"][0]["then"]["properties"]["note"]
    assert "plays one key" in note["description"]
    assert "events" not in load_scene(C4_MIDI_SCENE)


def test_hq_telemetry_records_its_sample_rate(tmp_path: Path) -> None:
    """--hq decimates the audio but not the telemetry: the .npz must say it is at 2 fs."""
    out, npz = tmp_path / "hq.wav", tmp_path / "hq.npz"
    proc = bdsmrender(
        str(C4_SCENE), "--hq", "--duration", "0.2", "--telemetry", str(npz), "--out", str(out)
    )
    assert proc.returncode == 0, proc.stderr
    y, fs = wav.read_wav(out)
    tel = np.load(npz)
    assert int(tel["fs"]) == 2 * fs
    assert len(tel["force"]) == 2 * y.shape[0]
    _, tel_1x = render_scene(load_scene(C4_SCENE), None, fs, duration_s=0.2)
    assert int(tel_1x["fs"]) == fs
    contact_hq = F.contact_duration(tel["force"], int(tel["fs"]))
    contact_1x = F.contact_duration(tel_1x["force"], int(tel_1x["fs"]))
    assert contact_hq == pytest.approx(contact_1x, rel=0.05)  # read at fs it was 2x too long


@pytest.mark.parametrize("fs", [8000, 0, 400000])
def test_bdsmrender_rejects_a_sample_rate_outside_the_schema_range(tmp_path: Path, fs: int) -> None:
    proc = bdsmrender(str(C4_SCENE), "--fs", str(fs), "--out", str(tmp_path / "x.wav"))
    assert proc.returncode == 2
    assert f"--fs must be 22050..384000 Hz, got {fs}" in proc.stderr


def test_bdsmrender_reports_an_invalid_scene(tmp_path: Path) -> None:
    scene = json.loads(C4_SCENE.read_text())
    scene["assembly"]["unison"] = 100000
    bad = tmp_path / "bad.json"
    bad.write_text(json.dumps(scene))
    proc = bdsmrender(str(bad), "--out", str(tmp_path / "x.wav"))
    assert proc.returncode == 2
    assert "$.assembly.unison" in proc.stderr


# --------------------------------------------------------------------------- usage errors


def _c4_text(duration_s: float = 0.1, **assembly) -> str:
    scene = json.loads(C4_SCENE.read_text())
    scene["assembly"].update(assembly)
    scene["render"]["duration_s"] = duration_s
    return json.dumps(scene)


BIG = "1" + "0" * 400
FAST_STRIKE = [{"time_s": 0.01, "type": "strike", "speed_mps": 150.0}]


def _smf(track: bytes) -> bytes:
    """A format-0 Standard MIDI File, 480 ticks per quarter, with this track (plus its end)."""
    track += b"\x00\xff\x2f\x00"
    header = b"MThd" + (6).to_bytes(4, "big") + bytes((0, 0, 0, 1, 1, 224))
    return header + b"MTrk" + len(track).to_bytes(4, "big") + track


# name: (scene file content, None for a missing file; extra arguments; stderr fragment)
USAGE_ERRORS = {
    "missing scene": (None, [], "No such file"),
    "not JSON": (b"{ this is not json", [], "not valid JSON"),
    "empty file": (b"", [], "not valid JSON"),
    "not UTF-8": (b"\xff\xfe{}", [], "not UTF-8"),
    "integer past the double range": (
        _c4_text().replace('"duration_s": 0.1', f'"duration_s": {BIG}'),
        [],
        "does not fit a double",
    ),
    "coupling.fs": (_c4_text(coupling={"fs": 24000.0}), [], "$.assembly.coupling"),
    "unknown hammer field": (
        _c4_text(hammer={"bogus": 1}),
        [],
        "$.assembly.hammer.bogus: unknown field",
    ),
    "hammer method": (_c4_text(hammer={"speed_for_velocity": 1}), [], "unknown field"),
    "hammer field of the wrong type": (
        _c4_text(hammer={"mass_kg": "heavy"}),
        [],
        "$.assembly.hammer.mass_kg: must be of type number",
    ),
    "string the core rejects": (
        _c4_text(string={"tension_n": -1.0}),
        [],
        "$.assembly: the key cannot be built: StringKeySpec.strings is out of range",
    ),
    "--duration -1": (_c4_text(), ["--duration", "-1"], "argument --duration"),
    "--duration 0": (_c4_text(), ["--duration", "0"], "argument --duration"),
    "--duration nan": (_c4_text(), ["--duration", "nan"], "argument --duration"),
    "--duration inf": (_c4_text(), ["--duration", "inf"], "argument --duration"),
    "--duration text": (_c4_text(), ["--duration", "long"], "argument --duration"),
    "--threads 0": (_c4_text(), ["--threads", "0"], "argument --threads: must be an integer in 1"),
    "--threads -1": (_c4_text(), ["--threads", "-1"], "argument --threads"),
    "--threads 65": (_c4_text(), ["--threads", "65"], "argument --threads"),
    "--threads text": (_c4_text(), ["--threads", "all"], "argument --threads"),
    "--midi missing": (_c4_text(), ["--midi", "MISSING"], "--midi: [Errno"),
    "--midi not a MIDI file": (_c4_text(), ["--midi", "NOTSMF"], "not a Standard MIDI File"),
    "--midi truncated": (_c4_text(), ["--midi", "TRUNCATED"], "truncated or malformed"),
    # A 161-byte delta time: OverflowError (int too large to convert to float), exit 1.
    "--midi delta time past 4 bytes": (_c4_text(), ["--midi", "LONGDELTA"], "longer than 4 bytes"),
    # Exit 0: the meta event swallowed the rest of the track, and its notes were dropped.
    "--midi meta length past its track": (
        _c4_text(),
        ["--midi", "METAPAST"],
        "a meta event of 268435455 bytes at byte 26 runs past the end of its track",
    ),
    # RecursionError from json, exit 1 (about 10000 levels and up with Python 3.12). Python
    # 3.14 parses 5e4 levels and 3.15 1e5; 1e6 is past every supported Python's json.
    "arrays nested 1e6 deep": (b"[" * 10**6 + b"]" * 10**6, [], "nested too deeply"),
    "objects nested 1e6 deep": (b'{"a":' * 10**6 + b"1" + b"}" * 10**6, [], "nested too deeply"),
    # The key refused it at render time; the validators name the field now.
    "strike faster than the key takes": (
        json.dumps({**json.loads(_c4_text()), "events": FAST_STRIKE}),
        [],
        "$.events[0].speed_mps",
    ),
    "events past the render limit": (
        json.dumps(
            {
                "schema": "bdsm-scene/1",
                "name": "far",
                "assembly": {"type": "string_key", "note": 60},
                "events": [{"time_s": 1e300, "type": "strike", "velocity": 9}],
            }
        ),
        [],
        "frames long",
    ),
}


@pytest.mark.parametrize(("scene", "args", "message"), USAGE_ERRORS.values(), ids=USAGE_ERRORS)
def test_bdsmrender_usage_errors_exit_2_and_write_nothing(
    tmp_path: Path, capsys, scene, args, message
) -> None:
    """Each of these ended in a Python traceback with exit status 1 (JSONDecodeError,
    FileNotFoundError, the engine's ValueError or TypeError for an override, numpy's
    ValueError for --duration -1, OverflowError for inf). They are usage errors: exit 2,
    the reason on stderr, no WAV."""
    path = tmp_path / "scene.json"
    if scene is None:
        path = tmp_path / "missing.json"
    elif isinstance(scene, bytes):
        path.write_bytes(scene)
    else:
        path.write_text(scene)
    good_midi = tmp_path / "good.mid"
    midi.write_midi(good_midi, [midi.MidiEvent(0.05, midi.NOTE_ON, 0, 60, 80)])
    (tmp_path / "notsmf.mid").write_bytes(b"this is not MIDI")
    (tmp_path / "truncated.mid").write_bytes(good_midi.read_bytes()[:-6])
    (tmp_path / "longdelta.mid").write_bytes(_smf(b"\xff" * 160 + b"\x7f" + b"\x90\x3c\x40"))
    # A C4 note-on, a text meta event whose length (0x0FFFFFFF) runs past the track, and a
    # second note-on 0.5 s later.
    meta_past = b"\x00\x90\x3c\x40" + b"\x00\xff\x01\xff\xff\xff\x7f" + b"\x83\x60\x90\x40\x40"
    (tmp_path / "metapast.mid").write_bytes(_smf(meta_past))
    named = {
        "MISSING": tmp_path / "missing.mid",
        "NOTSMF": tmp_path / "notsmf.mid",
        "TRUNCATED": tmp_path / "truncated.mid",
        "LONGDELTA": tmp_path / "longdelta.mid",
        "METAPAST": tmp_path / "metapast.mid",
    }
    out = tmp_path / "x.wav"
    argv = [str(path), "--out", str(out), *(str(named.get(a, a)) for a in args)]
    with pytest.raises(SystemExit) as exit_info:
        cli.main(argv)
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert message in err, err
    assert not out.exists()


def test_bdsmrender_usage_error_has_no_traceback(tmp_path: Path) -> None:
    """End to end through the console entry point: a malformed scene is one error line."""
    bad = tmp_path / "bad.json"
    bad.write_text("{ this is not json")
    proc = bdsmrender(str(bad), "--out", str(tmp_path / "x.wav"))
    assert proc.returncode == 2
    assert "Traceback" not in proc.stderr
    assert proc.stderr.strip().splitlines()[-1].startswith("bdsmrender: error: ")


# --------------------------------------------------------------------------- output files


def _tree(root: Path) -> dict[str, object]:
    """Every path under root: a symbolic link's target, a file's bytes, or "dir"."""
    tree: dict[str, object] = {}
    for p in sorted(root.rglob("*")):
        key = p.relative_to(root).as_posix()
        if p.is_symlink():
            tree[key] = ("link", os.readlink(p))
        elif p.is_dir():
            tree[key] = "dir"
        else:
            tree[key] = p.read_bytes()
    return tree


def _read_only(path: Path) -> bool:
    """Make path read-only; False (and path left writable) where the mode does not stop
    this process from writing (running as root)."""
    path.chmod(0o500 if path.is_dir() else 0o400)
    if os.access(path, os.W_OK):
        path.chmod(0o700)
        return False
    return True


def _not_searchable(path: Path) -> bool:
    """Make the directory path writable but not searchable (rw-); False (and path left
    searchable) where the mode does not stop this process (running as root)."""
    path.chmod(0o600)
    if os.access(path, os.X_OK):
        path.chmod(0o700)
        return False
    return True


# name: (option, path under tmp_path, why bdsmrender cannot write it). "adir", "t.npz" and
# "s.png" are directories, "afile" is a file, "ro" a read-only directory, "ro.wav" a
# read-only file, "nox" a directory it may write but not search, and "dangling" a symbolic
# link to a directory that does not exist.
OUTPUT_ERRORS = {
    "--out is a directory": ("--out", "adir", "it is a directory"),
    "--out under a file": ("--out", "afile/x.wav", "afile is not a directory"),
    "--out is a read-only file": ("--out", "ro.wav", "ro.wav: permission denied"),
    "--out with a NUL": ("--out", "x\0.wav", "the path holds a NUL character"),
    # os.access(W_OK) alone passed it, and the write failed after the render.
    "--out in a directory it may not search": ("--out", "nox/x.wav", "permission denied in"),
    "--telemetry in a read-only directory": ("--telemetry", "ro/t.npz", "permission denied in"),
    "--telemetry in a new directory there": ("--telemetry", "ro/new/t", "permission denied in"),
    "--telemetry is a directory": ("--telemetry", "t.npz", "it is a directory"),
    "--telemetry gets .npz, a directory": ("--telemetry", "t", "t.npz: it is a directory"),
    # The check walked past it, and the writer's mkdir raised FileExistsError after the render.
    "--telemetry under a broken link": (
        "--telemetry",
        "dangling/t.npz",
        "dangling is a broken symbolic link",
    ),
    "--spectrogram in a read-only directory": ("--spectrogram", "ro/s.png", "permission denied in"),
    "--spectrogram gets .png, a directory": ("--spectrogram", "s", "s.png: it is a directory"),
    "--spectrogram format": ("--spectrogram", "s.wav", "no image format '.wav'"),
    # Its writer runs xelatex, which stock CI runners lack: exit 1 after the WAV was written.
    "--spectrogram pgf": ("--spectrogram", "s.pgf", "'.pgf' needs a TeX installation"),
}


@pytest.mark.parametrize(("option", "name", "reason"), OUTPUT_ERRORS.values(), ids=OUTPUT_ERRORS)
def test_unwritable_outputs_are_usage_errors_before_the_render(
    tmp_path: Path, capsys, monkeypatch, option: str, name: str, reason: str
) -> None:
    """--out naming a directory and --telemetry in a read-only directory ended in a
    traceback (IsADirectoryError, PermissionError) after the whole render, the second with
    the WAV already written; an unknown --spectrogram extension in matplotlib's ValueError.
    Every output is now checked first: exit 2, nothing rendered, nothing written."""
    for directory in ("adir", "t.npz", "s.png"):
        (tmp_path / directory).mkdir()
    (tmp_path / "afile").write_text("a file, not a directory")
    (tmp_path / "dangling").symlink_to(tmp_path / "gone")
    if name.startswith("ro"):
        (tmp_path / "ro").mkdir()
        (tmp_path / "ro.wav").write_bytes(b"")
        if not _read_only(tmp_path / name.split("/")[0]):
            pytest.skip("this process writes read-only files (root)")
    if name.startswith("nox"):
        (tmp_path / "nox").mkdir()
        if not _not_searchable(tmp_path / "nox"):
            pytest.skip("this process searches any directory (root)")

    def render(*args, **options):
        raise AssertionError("bdsmrender rendered before it checked its outputs")

    monkeypatch.setattr(engine, "render", render)
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    before = sorted(tmp_path.rglob("*"))
    try:
        with pytest.raises(SystemExit) as exit_info:
            cli.main([str(scene), "--out", str(tmp_path / "x.wav"), option, str(tmp_path / name)])
    finally:
        if (tmp_path / "nox").exists():
            (tmp_path / "nox").chmod(0o700)
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert f"argument {option}: cannot write {tmp_path}" in err and reason in err, err
    assert sorted(tmp_path.rglob("*")) == before  # nothing written, no directory made


# name: (arguments, the option refused, the file both name). "real.npz" exists, "link.npz"
# is a symbolic link to it, and "hard.npz" a second name (hard link) of "a.wav".
SAME_FILE = {
    "--out x.npz --telemetry x": (["--out", "x.npz", "--telemetry", "x"], "--telemetry", "x.npz"),
    "--out s.png --spectrogram s": (
        ["--out", "s.png", "--spectrogram", "s"],
        "--spectrogram",
        "s.png",
    ),
    "a symbolic link to the other": (
        ["--out", "link.npz", "--telemetry", "real"],
        "--telemetry",
        "real.npz",
    ),
    "a hard link to the other": (
        ["--out", "a.wav", "--telemetry", "hard"],
        "--telemetry",
        "hard.npz",
    ),
    # One file on macOS and Windows; refused everywhere, as a mistake on Linux too.
    "names that differ in case": (["--out", "X.npz", "--telemetry", "x"], "--telemetry", "x.npz"),
}


@pytest.mark.parametrize(("args", "option", "name"), SAME_FILE.values(), ids=SAME_FILE)
def test_two_outputs_that_are_one_file_are_a_usage_error(
    tmp_path: Path, capsys, monkeypatch, args: list[str], option: str, name: str
) -> None:
    """--out x.npz --telemetry x exited 0 and named x.npz as its WAV, but the telemetry had
    replaced the WAV (and a PNG did with --spectrogram). Two outputs that resolve to one
    file are refused before the render: exit 2, nothing written."""
    (tmp_path / "real.npz").write_bytes(b"real")
    (tmp_path / "link.npz").symlink_to(tmp_path / "real.npz")
    (tmp_path / "a.wav").write_bytes(b"a")
    os.link(tmp_path / "a.wav", tmp_path / "hard.npz")

    def render(*args, **options):
        raise AssertionError("bdsmrender rendered before it checked its outputs")

    monkeypatch.setattr(engine, "render", render)
    monkeypatch.chdir(tmp_path)
    Path("scene.json").write_text(_c4_text(duration_s=0.05))
    before = _tree(tmp_path)
    with pytest.raises(SystemExit) as exit_info:
        cli.main(["scene.json", *args])
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert f"argument {option}: cannot write {name}: it is the file --out writes" in err, err
    assert _tree(tmp_path) == before


# (option, name given, file written, its first bytes)
WRITER_NAMES = {
    "--telemetry gets .npz": ("--telemetry", "b/c/tel", "b/c/tel.npz", b"PK\x03\x04"),
    # numpy appends .npz unless the name ends in .npz, in that case.
    "--telemetry T.NPZ": ("--telemetry", "T.NPZ", "T.NPZ.npz", b"PK\x03\x04"),
    "--spectrogram gets .png": ("--spectrogram", "spec", "spec.png", b"\x89PNG"),
    # savefig drops the trailing dot before it appends .png.
    "--spectrogram 'spec.'": ("--spectrogram", "spec.", "spec.png", b"\x89PNG"),
    # matplotlib takes the extension in any case, and so does the format check.
    "--spectrogram s.PNG": ("--spectrogram", "s.PNG", "s.PNG", b"\x89PNG"),
    "--spectrogram s.Jpg": ("--spectrogram", "s.Jpg", "s.Jpg", b"\xff\xd8\xff"),
}


@pytest.mark.parametrize(
    ("option", "name", "written", "magic"), WRITER_NAMES.values(), ids=WRITER_NAMES
)
def test_outputs_have_the_names_their_writers_give_them(
    tmp_path: Path, option: str, name: str, written: str, magic: bytes
) -> None:
    """numpy appends .npz to a --telemetry name without it, and matplotlib .png to a
    --spectrogram name without an extension; those are the files bdsmrender checks and
    writes. Missing parent directories are created, so they pass the check."""
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out = tmp_path / "a" / "x.wav"
    assert cli.main([str(scene), "--out", str(out), option, str(tmp_path / name)]) == 0
    files = {p.relative_to(tmp_path).as_posix() for p in tmp_path.rglob("*") if p.is_file()}
    assert files == {"scene.json", "a/x.wav", written}
    assert (tmp_path / written).read_bytes().startswith(magic)
    assert out.read_bytes().startswith(b"RIFF")


def _partial_wav(path, audio, fs, bits=32):
    Path(path).write_bytes(b"RIFF" + bytes(4000))  # part of the WAV, then the disk is full
    raise OSError(errno.ENOSPC, "No space left on device")


def _partial_npz(file, **arrays):
    data = b"PK\x03\x04" + bytes(4000)
    if hasattr(file, "write"):
        file.write(data)
    else:
        Path(file).write_bytes(data)
    raise OSError(errno.ENOSPC, "No space left on device")


def _partial_png(path, *args, **kwargs):
    Path(path).write_bytes(b"\x89PNG" + bytes(4000))
    raise RuntimeError("the image writer failed")  # matplotlib raises more than OSError


# The writer that fails after writing part of its file: (option, module, name, writer,
# the reason bdsmrender gives).
PARTIAL_WRITES = {
    "--out": ("--out", cli, "write_wav", _partial_wav, f"[Errno {errno.ENOSPC}]"),
    "--telemetry": ("--telemetry", np, "savez_compressed", _partial_npz, f"[Errno {errno.ENOSPC}]"),
    "--spectrogram": (
        "--spectrogram",
        plots,
        "save_spectrogram",
        _partial_png,
        "RuntimeError: the image writer failed",
    ),
}


@pytest.mark.parametrize(
    ("option", "module", "name", "writer", "reason"), PARTIAL_WRITES.values(), ids=PARTIAL_WRITES
)
def test_a_write_that_fails_part_way_changes_no_file(
    tmp_path: Path, capsys, monkeypatch, option, module, name, writer, reason
) -> None:
    """A write can still fail after the check (a full disk, a path changed meanwhile, any
    error from matplotlib). The old backstop unlinked every output already written, the
    user's own files among them, left the failing output's partial file, and let a
    spectrogram error other than OSError escape as a traceback (exit 1). Now bdsmrender exits
    2 and changes nothing: an existing output keeps its content, and no partial file,
    temporary file or new directory is left."""
    monkeypatch.setattr(module, name, writer)
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out = tmp_path / "x.wav"
    out.write_bytes(b"an older render, not to be lost")
    paths = {
        "--out": out,
        "--telemetry": tmp_path / "new" / "dir" / "x.npz",
        "--spectrogram": tmp_path / "x.png",
    }
    before = _tree(tmp_path)
    argv = [str(scene), *(a for option_, path in paths.items() for a in (option_, str(path)))]
    with pytest.raises(SystemExit) as exit_info:
        cli.main(argv)
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert f"argument {option}: cannot write {paths[option]}: {reason}" in err, err
    assert _tree(tmp_path) == before


def _savez_then(change):
    """np.savez_compressed that writes its file, then changes a path as another process
    could while bdsmrender renders."""
    real = np.savez_compressed

    def savez(file, **arrays):
        real(file, **arrays)
        change()

    return savez


def test_a_destination_that_changes_meanwhile_leaves_every_output_unrenamed(
    tmp_path: Path, capsys, monkeypatch
) -> None:
    """t.npz turned into a directory during a render: the WAV was renamed into place, and
    only then did the telemetry's rename fail. Every destination is checked again before
    the first rename, so nothing is written."""
    npz = tmp_path / "t.npz"
    monkeypatch.setattr(np, "savez_compressed", _savez_then(npz.mkdir))
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out = tmp_path / "x.wav"
    with pytest.raises(SystemExit) as exit_info:
        cli.main([str(scene), "--out", str(out), "--telemetry", str(npz)])
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    reason = f"[Errno {errno.EISDIR}] it is now a directory"
    assert f"argument --telemetry: cannot write {npz}: {reason}" in err, err
    assert "was written" not in err
    assert sorted(_tree(tmp_path)) == ["scene.json", "t.npz"]


def test_temporary_files_that_cannot_be_removed_are_named(
    tmp_path: Path, capsys, monkeypatch
) -> None:
    """A directory that turns read-only during the render keeps bdsmrender from renaming its
    temporary files into place, and from removing them: the message names them."""
    sub = tmp_path / "sub"
    sub.mkdir()
    if not _read_only(sub):
        pytest.skip("this process writes in read-only directories (root)")
    sub.chmod(0o700)
    monkeypatch.setattr(np, "savez_compressed", _savez_then(lambda: sub.chmod(0o500)))
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out, npz = sub / "x.wav", sub / "x.npz"
    try:
        with pytest.raises(SystemExit) as exit_info:
            cli.main([str(scene), "--out", str(out), "--telemetry", str(npz)])
    finally:
        sub.chmod(0o700)
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert f"argument --out: cannot write {out}: [Errno {errno.EACCES}] permission denied" in err
    left = sorted(p for p in sub.iterdir())
    assert len(left) == 2 and all(p.name.endswith(".bdsmrender-tmp") for p in left), left
    assert all(f"; {p} could not be removed" in err for p in left), err


def test_a_symbolic_link_output_is_followed_and_kept(tmp_path: Path, monkeypatch) -> None:
    """--out naming a symbolic link (latest.wav -> renders/r1.wav): the link stays and the
    file it points to gets the render. When the telemetry write failed, the old backstop
    removed the link and left r1.wav overwritten with the new render."""
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    target = tmp_path / "renders" / "r1.wav"
    target.parent.mkdir()
    target.write_bytes(b"an older render")
    link = tmp_path / "latest.wav"
    link.symlink_to(Path("renders") / "r1.wav")  # relative, as ln -s makes it
    argv = [str(scene), "--out", str(link), "--telemetry", str(tmp_path / "t.npz")]
    with monkeypatch.context() as m:
        m.setattr(np, "savez_compressed", _partial_npz)
        with pytest.raises(SystemExit) as exit_info:
            cli.main(argv)
        assert exit_info.value.code == 2
    assert link.is_symlink() and target.read_bytes() == b"an older render"
    assert sorted(_tree(tmp_path)) == ["latest.wav", "renders", "renders/r1.wav", "scene.json"]
    assert cli.main(argv) == 0
    assert link.is_symlink() and os.readlink(link) == os.path.join("renders", "r1.wav")
    y, fs = wav.read_wav(target)
    assert fs == FS and y.shape == (round(0.05 * FS), 2)


@pytest.mark.skipif(not os.path.exists(os.devnull), reason="no null device")
def test_dev_null_as_out_is_written_in_place_and_never_removed(
    tmp_path: Path, capsys, monkeypatch
) -> None:
    """--out /dev/null is the natural sink when only telemetry is wanted. When the
    telemetry write failed, the old backstop called unlink('/dev/null'): PermissionError
    and a traceback (exit 1) as a user, and as root it deleted /dev/null. A device is
    written in place, and bdsmrender removes only the temporary files it made."""
    removed: list[str] = []
    real_unlink, real_rmdir = os.unlink, os.rmdir

    def spy_unlink(path, *args, **kwargs):
        removed.append(os.fspath(path))
        return real_unlink(path, *args, **kwargs)

    def spy_rmdir(path, *args, **kwargs):
        removed.append(os.fspath(path))
        return real_rmdir(path, *args, **kwargs)

    monkeypatch.setattr(os, "unlink", spy_unlink)
    monkeypatch.setattr(os, "remove", spy_unlink)
    monkeypatch.setattr(os, "rmdir", spy_rmdir)
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    npz = tmp_path / "t.npz"
    argv = [str(scene), "--out", os.devnull, "--telemetry", str(npz)]
    assert cli.main(argv) == 0
    assert np.load(npz)["force"].shape == (round(0.05 * FS),)
    assert removed == []
    npz.unlink()
    removed.clear()
    monkeypatch.setattr(np, "savez_compressed", _partial_npz)
    with pytest.raises(SystemExit) as exit_info:
        cli.main(argv)
    assert exit_info.value.code == 2
    assert f"argument --telemetry: cannot write {npz}: [Errno {errno.ENOSPC}]" in (
        capsys.readouterr().err
    )
    assert os.devnull not in removed
    assert removed and all(Path(p).parent == tmp_path for p in removed), removed  # its own
    assert sorted(p.name for p in tmp_path.iterdir()) == ["scene.json"]
    assert stat.S_ISCHR(os.stat(os.devnull).st_mode)


@pytest.mark.parametrize("name", ["C4 $\\notacommand$", "C4 ${$", "C4 $v_max_2$ sweep"])
def test_a_scene_name_is_a_plain_spectrogram_title(tmp_path: Path, name: str) -> None:
    """The scene name titles the spectrogram, and matplotlib read a '$' in it as mathtext:
    'C4 $\\notacommand$' raised ParseFatalException after the WAV and telemetry were
    written (exit 1, a traceback). The title is plain text now."""
    scene = tmp_path / "scene.json"
    scene.write_text(json.dumps({**json.loads(_c4_text(duration_s=0.05)), "name": name}))
    out, png = tmp_path / "m.wav", tmp_path / "m.png"
    assert cli.main([str(scene), "--out", str(out), "--spectrogram", str(png)]) == 0
    assert png.read_bytes().startswith(b"\x89PNG") and out.is_file()


# --------------------------------------------------------------------------- non-finite renders


def _render_nan_from(t_s: float):
    """engine.render, with the audio turned to NaN from t_s on, as an unstable key does."""
    real = engine.render

    def render(scene, events, fs, duration_s, channels, threads, limiter=True):
        audio, telemetry = real(scene, events, fs, duration_s, channels, threads, limiter)
        audio[round(t_s * fs) :] = np.nan
        return audio, telemetry

    return render


@pytest.mark.parametrize("hq", [False, True], ids=["1x", "hq"])
def test_bdsmrender_refuses_a_non_finite_render(tmp_path: Path, capsys, monkeypatch, hq) -> None:
    """bdsmrender wrote a WAV that was 98% NaN, printed 'peak -inf dBFS' and exited 0. Now it
    exits 1 and writes nothing. The first bad sample is reported where the key went
    unstable, also with --hq, whose zero-phase filter would have smeared the NaN to 0 s."""
    monkeypatch.setattr(engine, "render", _render_nan_from(0.0101))
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out, npz = tmp_path / "x.wav", tmp_path / "x.npz"
    argv = [str(scene), "--out", str(out), "--telemetry", str(npz), *(["--hq"] if hq else [])]
    with pytest.raises(SystemExit) as exit_info:
        cli.main(argv)
    assert exit_info.value.code == 1
    err = capsys.readouterr().err
    assert "bdsmrender: error: the render is not finite" in err, err
    found = re.search(r"the first at (\S+) s", err)
    assert found is not None and float(found.group(1)) == pytest.approx(0.0101, abs=2e-5), err
    assert not out.exists() and not npz.exists()


# The verifier's scenes (assembly D3): finite, positive values far outside physics. On a
# 3-string C4 at 48 kHz each turned the output to NaN 0.1 ms after the strike at 10 ms.
UNSTABLE = {
    "board mass 1e-30 kg": {"unison": 3, "board": {"mass_kg": 1e-30}},
    "admittance 1e100": {"unison": 3, "coupling": {"horizontal_admittance_factor": 1e100}},
}


@pytest.mark.parametrize("assembly", UNSTABLE.values(), ids=UNSTABLE)
def test_bdsmrender_never_writes_an_unstable_scene(tmp_path: Path, capsys, assembly) -> None:
    """Whichever layer catches it: a core that takes the value renders NaN, which bdsmrender
    refuses (exit 1); a core that bounds the magnitude cannot build the key (exit 2)."""
    scene = tmp_path / "unstable.json"
    scene.write_text(_c4_text(duration_s=0.05, **assembly))
    out, npz = tmp_path / "x.wav", tmp_path / "x.npz"
    with pytest.raises(SystemExit) as exit_info:
        cli.main([str(scene), "--out", str(out), "--telemetry", str(npz)])
    err = capsys.readouterr().err
    if exit_info.value.code == 2:
        assert "the key cannot be built" in err and "out of range" in err, err
    else:
        assert exit_info.value.code == 1 and "the render is not finite" in err, err
    assert not out.exists() and not npz.exists()


NAN_DRIVER = """
import sys
import numpy as np
from bdsmtools.render import cli, engine
real = engine.render
def render(*args, **options):
    audio, telemetry = real(*args, **options)
    audio[len(audio) // 2 :] = np.nan
    return audio, telemetry
engine.render = render
sys.exit(cli.main(sys.argv[1:]))
"""


def test_bdsmrender_non_finite_render_has_no_traceback(tmp_path: Path) -> None:
    """In a process of its own (cli.main as __main__ runs it): exit status 1, one error
    line, no WAV."""
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.05))
    out = tmp_path / "x.wav"
    proc = subprocess.run(
        [sys.executable, "-c", NAN_DRIVER, str(scene), "--out", str(out)],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 1, proc.stderr
    assert "Traceback" not in proc.stderr
    last = proc.stderr.strip().splitlines()[-1]
    assert last.startswith("bdsmrender: error: the render is not finite"), proc.stderr
    assert last.endswith("Nothing was written."), proc.stderr
    assert not out.exists()


@pytest.mark.parametrize("value", [np.nan, np.inf, -np.inf, 1e39])
def test_check_finite_names_the_first_bad_frame(value: float) -> None:
    """NaN, +-inf, and a sample past the float32 range, which a float WAV would store as
    inf, in any channel."""
    audio = np.zeros((10, 2))
    cli.check_finite(audio, 1000)
    audio[7, 1] = value
    audio[9, 0] = value
    with pytest.raises(cli.NonFiniteRenderError, match=r"2 of 10 frames .* first at 0\.007 s"):
        cli.check_finite(audio, 1000)


def test_hq_audio_is_checked_after_decimation(monkeypatch) -> None:
    """The first check sees the internal render; the decimated audio, which is what gets
    written, is checked too."""
    monkeypatch.setattr(engine, "decimate_by_two", lambda audio: np.full_like(audio[::2], 1e39))
    with pytest.raises(cli.NonFiniteRenderError, match="first at 0 s"):
        render_scene(json.loads(_c4_text(duration_s=0.05)), None, FS, hq=True)


# --------------------------------------------------------------------------- engine


def test_coupling_overrides_set_only_coupling_fields() -> None:
    """The engine applies only COUPLING_FIELDS from assembly.coupling, even for a scene no
    validator has seen (coupling.fs used to reach StringKeySpec.fs)."""
    base = {"type": "string_key", "note": 60, "unison": 3}
    coupling = {
        "horizontal_admittance_factor": 0.2,
        "polarization_detune_cents": 0.3,
        "pickup_position": 0.3,
        "attach_to_board": False,
        "detune_cents": [0.0, 1.0, -1.0],
    }
    spec = engine.build_string_key_spec({**base, "coupling": coupling}, FS)
    for name, value in coupling.items():
        assert getattr(spec, name) == value, name
    for bad in ({"fs": 24000.0}, {"unison": 1}, {"midi_note": 72}, {"output_gain": 2.0}):
        with pytest.raises(SceneError, match=r"\$\.assembly\.coupling\..*unknown field"):
            engine.build_string_key_spec({**base, "coupling": bad}, FS)


def test_override_values_must_match_the_field_type() -> None:
    base = {"type": "string_key", "note": 60}

    def build(**groups):
        return engine.build_string_key_spec({**base, **groups}, FS)

    with pytest.raises(SceneError, match="mass_kg: must be of type number, got True"):
        build(hammer={"mass_kg": True})  # the binding took it as 1 kg
    with pytest.raises(SceneError, match="attach_to_board: must be of type boolean"):
        build(coupling={"attach_to_board": 1})
    with pytest.raises(SceneError, match="max_modes: must be an integer"):
        build(string={"max_modes": 3.5})
    assert build(string={"max_modes": 3.0}).strings[0].max_modes == 3
    with pytest.raises(SceneError, match=r"detune_cents: \[1.0\] is not accepted"):
        build(coupling={"detune_cents": [1.0]})
    with pytest.raises(SceneError, match="detune_cents: must be of type array of numbers"):
        build(coupling={"detune_cents": [True, False, True]})  # the binding took 1, 0, 1
    with pytest.raises(SceneError, match=r"\$\.assembly\.board: must be an object"):
        build(board=[1.0])


def test_a_strike_the_key_rejects_is_a_scene_error(monkeypatch) -> None:
    """strike and strike_velocity return False when the core ignores the strike; the engine
    used to drop it and render silence."""
    import bdsmcore

    class RefusingKey(bdsmcore.StringKey):
        def strike(self, speed_mps):
            return False

        def strike_velocity(self, midi_velocity):
            return False

    scene = json.loads(_c4_text())
    monkeypatch.setattr(bdsmcore, "StringKey", RefusingKey)
    with pytest.raises(SceneError, match=r"strike at 0\.01 s: .* \(check the velocity map in"):
        render_scene(scene, None, FS)
    speed_scene = {**scene, "events": [{"time_s": 0.02, "type": "strike", "speed_mps": 3.0}]}
    with pytest.raises(SceneError, match=r"0\.02 s: .* of 3\.0 m/s \(check the event's speed_mps"):
        render_scene(speed_scene, None, FS)
    monkeypatch.undo()
    # A hammer whose velocity map overflows: v_max / v_min is inf, so is every speed. The
    # core rejects the spec or the strike; either is a SceneError, never a silent render.
    scene["assembly"]["hammer"] = {"v_min_mps": 1e-300, "v_max_mps": 1e300}
    with pytest.raises(SceneError):
        render_scene(scene, None, FS)


def test_the_scene_precision_picks_the_key() -> None:
    """A string_key scene's precision picks bdsmcore's float or double key, in every build;
    without one the scene renders in the audio path's type (bdsmcore.StringKey: double, or
    float when bdsmcore is the float configuration). Before the switch to double, "float"
    meant StringKey, which a double bdsmcore aliased to the double key."""
    import bdsmcore

    assert engine.key_class(bdsmcore, None) is bdsmcore.StringKey
    assert engine.key_class(bdsmcore, "float") is bdsmcore.StringKeyF
    assert engine.key_class(bdsmcore, "double") is bdsmcore.StringKeyD
    renders = {}
    for precision in (None, "float", "double"):
        extra = {} if precision is None else {"precision": precision}
        renders[precision], _ = render_scene(json.loads(_c4_text(0.05, **extra)), None, FS)
    assert np.max(np.abs(renders["double"])) > 0.0  # the strike at 10 ms sounds
    assert not np.array_equal(renders["float"], renders["double"])
    np.testing.assert_array_equal(renders[None], renders[bdsmcore.sample_type()])


def test_the_number_of_threads_changes_no_byte_of_a_render(tmp_path: Path, monkeypatch) -> None:
    """--threads N reaches the key, which shares its work among N threads, and the WAV and every
    telemetry array are the same at 1, 2, 4 and 8."""
    import bdsmcore

    assert cli.MAX_THREADS == bdsmcore.MAX_THREADS
    key_class, asked = engine.key_class, []

    def counting(module, precision):
        def make(spec, threads):
            asked.append(threads)
            return key_class(module, precision)(spec, threads=threads)

        return make

    monkeypatch.setattr(engine, "key_class", counting)
    scene = tmp_path / "scene.json"
    scene.write_text(_c4_text(duration_s=0.1, unison=3, substeps=4))
    files = {}
    for n in (None, 1, 2, 4, 8):
        wav, npz = tmp_path / f"{n}.wav", tmp_path / f"{n}.npz"
        options = [] if n is None else ["--threads", str(n)]
        assert cli.main([str(scene), "--out", str(wav), "--telemetry", str(npz), *options]) == 0
        with np.load(npz) as telemetry:
            files[n] = (wav.read_bytes(), {k: telemetry[k].tobytes() for k in telemetry.files})
    assert asked == [1, 1, 2, 4, 8], "the default is one thread"
    assert set(files[1][1]) >= {"force", "energy", "fs"}
    assert files[None] == files[1] == files[2] == files[4] == files[8]


@pytest.mark.parametrize("time_s", [1e300, 1e306])
def test_a_render_past_the_engine_limit_is_a_scene_error(time_s: float, capsys) -> None:
    """A valid event time of 1e300 s asked numpy for an impossible array, and 1e306 s times
    fs overflowed to inf (OverflowError in the late-event check). The length is checked
    first: no late-event warning before the error."""
    scene = {
        "schema": "bdsm-scene/1",
        "name": "far",
        "assembly": {"type": "string_key", "note": 60},
        "events": [{"time_s": time_s, "type": "strike", "velocity": 9}],
        "render": {"channels": 1},
    }
    validate_scene(scene)
    with pytest.raises(SceneError, match="frames long"):
        render_scene(scene, None, FS)
    assert "warning" not in capsys.readouterr().err


def test_an_event_far_past_a_short_render_is_only_warned(capsys) -> None:
    """1e306 s times fs is inf: round() of it raised OverflowError, in the renderer and in
    the late-event check. It is a late event like any other."""
    scene = {
        "schema": "bdsm-scene/1",
        "name": "far",
        "assembly": {"type": "string_key", "note": 60},
        "events": [
            {"time_s": 0.01, "type": "strike", "velocity": 100},
            {"time_s": 1e306, "type": "strike", "velocity": 9},
        ],
        "render": {"duration_s": 0.25, "channels": 1},
    }
    validate_scene(scene)
    audio, tel = render_scene(scene, None, FS)
    assert audio.shape[0] == round(0.25 * FS)
    np.testing.assert_allclose(first_strikes(tel["force"], FS), [0.01], atol=1e-3)
    assert "bdsmrender: warning: 1 event(s)" in capsys.readouterr().err
