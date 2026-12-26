# -- Tests / Piano tuning for Python: a piano tuned by hand and by a scene, and played -------------
# OBJECT:    bdsmcore.tune_piano, and the `tuning` block of a scene on its whole way: from the JSON
#            and the files that it names (piano_scene.py, scene.py) to the strings' tensions
#            (piano.py) and to a note.
# INVARIANT: where a key sounds is worked out here from the strings it was given, never taken from
#            what the tuning says about itself; every way to name the same pitches gives the same
#            tensions, bit for bit; a piano that names no tuning is the one it was before.
# ENFORCED:  by themselves. Only one test renders: one second of two keys.
# SEE:       core/include/bdsm/assemblies/piano_tuning.hpp (the steps); tests/cpp/
#            test_piano_tuning.cpp (each of them); test_tuning.py (scales and the stretch by a
#            second way); test_piano_scene.py (the block's fields and limits); ADR-0013.
"""A piano's tuning, from the words of a scene to the sound of a key.

The unit is the cent, a hundredth of a tempered semitone. ``where(spec)`` gives how far each key
lies from equal temperament at 440 Hz: the mean of its strings' first partials, each string with
its own offset in the unison. With that one function the tests can ask the same question of every
way to tune: is the key where the scene wants it?
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

import numpy as np
import pytest

import bdsmcore
from bdsmtools.analysis.features import measure_partial
from bdsmtools.render import cli
from bdsmtools.render import piano as R
from bdsmtools.render.piano_scene import TEMPERAMENTS, TONICS, piano_config
from bdsmtools.render.scene import SceneError, load_scene

FS = 48000
NOTES = np.arange(21, 109)
EQUAL_HZ = 440.0 * 2.0 ** ((NOTES - 69) / 12.0)

# A scale of pure intervals, near enough to the twelve tempered notes for the piano's own strings.
PURE = (
    "! pure.scl\npure\n 12\n!\n 16/15\n 9/8\n 6/5\n 5/4\n 4/3\n 45/32\n 3/2\n 8/5\n 5/3\n"
    " 9/5\n 15/8\n 2/1\n"
)
PURE_RATIOS = [1, 16 / 15, 9 / 8, 6 / 5, 5 / 4, 4 / 3, 45 / 32, 3 / 2, 8 / 5, 5 / 3, 9 / 5, 15 / 8]
# A map of a keyboard on which no D plays, with A4 at 432 Hz.
NO_D = "! no_d.kbm\n12\n0\n127\n60\n69\n432.0\n12\n0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"


def piano(**tuning: Any) -> Any:
    """The spec of a scene's piano with this `tuning` block."""
    return R.build_piano_spec({"type": "piano", "tuning": tuning}, FS)


def tensions(spec: Any) -> list[list[float]]:
    """All strings' tensions [N], key by key."""
    return [[s.tension_n for s in key.key.strings] for key in spec.keys]


def as_built(key: Any) -> list[Any]:
    """The strings that a key uses, each with its own offset in the unison, which the engine puts on
    when it builds them."""
    strings = key.strings[: key.unison]
    for string, cents in zip(strings, key.detune_cents, strict=False):
        string.tension_n = string.tension_for_f1(string.mode_freq(1) * 2.0 ** (cents / 1200.0))
    return strings


def where(spec: Any) -> np.ndarray:
    """How far above equal temperament at 440 Hz each key lies [cent]; NaN for one that is left
    out. A key lies at the mean of its strings' first partials, their detunes counted."""
    cents = np.full(88, np.nan)
    for i, key in enumerate(spec.keys):
        if key.present:
            strings = key.key.strings[: key.key.unison]
            first = np.array([s.mode_freq(1) for s in strings])
            offsets = np.array(key.key.detune_cents[: key.key.unison])
            cents[i] = np.mean(1200.0 * np.log2(first / EQUAL_HZ[i]) + offsets)
    return cents


# -- The strings -----------------------------------------------------------------------------------


@pytest.mark.parametrize("temperament", TEMPERAMENTS)
def test_every_key_lies_where_the_temperament_has_it(temperament: str) -> None:
    """A temperament on D at 415 Hz without a stretch: each key's strings lie around the pitch that
    the tables of test_tuning.py have checked."""
    spec = piano(temperament=temperament, tonic="D", a4_hz=415.0, stretch=0)
    hz = bdsmcore.temperament_pitches(temperament, TONICS.index("D"), 415.0).hz[21:109]
    np.testing.assert_allclose(where(spec), 1200.0 * np.log2(hz / EQUAL_HZ), rtol=0, atol=1e-9)


def test_without_a_word_the_octaves_are_stretched() -> None:
    """An empty block is a tuner's usual work: A4 at 440 Hz, the treble sharp and the bass flat, by
    what these strings ask for. stretch scales it; octaves of a higher pair are wider."""
    usual = where(piano())
    assert usual[69 - 21] == pytest.approx(0.0, abs=1e-9)
    assert (usual[0], usual[87]) == (pytest.approx(-26.7, abs=0.1), pytest.approx(29.3, abs=0.1))
    np.testing.assert_allclose(where(piano(stretch=0)), 0.0, atol=1e-9)
    np.testing.assert_allclose(where(piano(stretch=0.5)), 0.5 * usual, atol=1e-9)
    narrow, wide = where(piano(octaves="2:1")), where(piano(octaves="6:3"))
    assert wide[0] < narrow[0] < 0.0 < narrow[87] < wide[87]


def test_a_tuning_has_no_memory() -> None:
    """The same tuning over another one gives the same tensions as over the strings as they came."""
    spec = piano(temperament="vallotti", a4_hz=392.0)
    pitches = bdsmcore.temperament_pitches("equal", 0, 440.0)
    fresh = bdsmcore.default_piano_spec(float(FS))
    told = [bdsmcore.tune_piano(s, pitches) for s in (spec, fresh)]
    assert tensions(spec) == tensions(fresh)
    np.testing.assert_array_equal(told[0]["hz"], told[1]["hz"])
    # At the usual pitch what is left of the way is a string's own place in its unison.
    beside = [np.array(k.key.detune_cents[: k.key.unison]) for k in fresh.keys]
    widest = max(np.abs(cents - cents.mean()).max() for cents in beside)
    demand = told[0]["demand"]
    assert demand == told[1]["demand"]
    assert abs(demand["farthest_cents"]) == pytest.approx(widest, abs=1e-9)
    assert demand["strings_stay"] and demand["beyond"] == []


def test_the_function_and_the_block_are_one() -> None:
    """tune_piano by hand, with everything it takes, gives the block's tensions, bit for bit."""
    spec = bdsmcore.default_piano_spec(float(FS))
    pitches = bdsmcore.temperament_pitches("kirnberger_iii", TONICS.index("G"), 442.0)
    offsets = [0.0] * 88
    offsets[60 - 21], offsets[108 - 21] = 3.0, -7.5
    told = bdsmcore.tune_piano(spec, pitches, stretch=1.5, pairs=[2] * 76, key_cents=offsets)
    block = {"temperament": "kirnberger_iii", "tonic": "G", "a4_hz": 442, "stretch": 1.5}
    scene = piano(**block, octaves="4:2", key_cents={"60": 3.0, "108": -7.5})
    assert tensions(spec) == tensions(scene)
    np.testing.assert_allclose(where(spec), 1200.0 * np.log2(told["hz"] / EQUAL_HZ), atol=1e-9)
    # What it tells beside the pitches: the curve, and what the wires bear.
    without = where(piano(**block, octaves="4:2"))
    assert where(spec)[60 - 21] - without[60 - 21] == pytest.approx(3.0, abs=1e-9)
    assert told["stretch"].cents[108 - 21] > told["stretch"].cents[69 - 21]
    share = [max(s.strength_share for s in as_built(key.key)) for key in spec.keys]
    np.testing.assert_allclose(told["strength_share"], share, rtol=1e-12)


def test_what_tune_piano_refuses() -> None:
    """Each refusal names what is wrong, and the piano is as it was."""
    spec = bdsmcore.default_piano_spec(float(FS))
    before = tensions(spec)
    pitches = bdsmcore.temperament_pitches("equal", 0, 440.0)
    for told, said in (
        ({"stretch": 2.5}, "stretch"),
        ({"pairs": [0] * 75}, "each of the 76 octaves"),
        ({"pairs": [5] * 76}, "a pair must be 0 to 4"),
        ({"key_cents": [0.0] * 87}, "each of the 88 keys"),
        ({"key_cents": [0.0] * 87 + [1300.0]}, "key_cents"),
        ({"key_cents": [-400.0] + [0.0] * 87}, "key 21 would lie 400 cents below"),
    ):
        with pytest.raises(ValueError, match=said):
            bdsmcore.tune_piano(spec, pitches, **told)
    assert tensions(spec) == before


# -- A scene's block -------------------------------------------------------------------------------


def test_a_scale_and_a_temperament_meet() -> None:
    """The twelve tempered notes as a scale's text are the temperament, bit for bit. The scale's
    first note lies on middle C at 261.63 Hz, or on `tonic`, or where `a4_hz` puts A4."""
    steps = "".join(f" {100 * n}.0\n" for n in range(1, 13))
    scale = {"text": f"equal\n12\n{steps}"}
    np.testing.assert_allclose(where(piano(scale=scale)), where(piano()), rtol=0, atol=1e-9)
    assert tensions(piano(scale=scale, a4_hz=432.0)) == tensions(piano(a4_hz=432.0))

    pure = {"text": PURE}
    flat = where(piano(scale=pure, stretch=0))
    for note, ratio in enumerate(PURE_RATIOS):
        assert flat[60 + note - 21] == pytest.approx(1200 * np.log2(ratio) - 100 * note, abs=1e-9)
    # On D with A4 at 440 Hz: a pure fifth from D to A, and A where it was.
    on_d = where(piano(scale=pure, tonic="D", a4_hz=440.0, stretch=0))
    assert on_d[69 - 21] == pytest.approx(0.0, abs=1e-9)
    assert on_d[62 - 21] == pytest.approx(700 - 1200 * np.log2(3 / 2), abs=1e-9)


def test_a_map_leaves_keys_out(capsys: pytest.CaptureFixture[str]) -> None:
    """A map with an x on every D: these keys are gone, the others lie at 432 Hz, and the user is
    told. The piano plays on without them."""
    spec = piano(key_map={"text": NO_D}, stretch=0)
    found = where(spec)
    is_d = NOTES % 12 == 2
    np.testing.assert_array_equal(np.isnan(found), is_d)
    np.testing.assert_allclose(found[~is_d], 1200 * np.log2(432 / 440), rtol=0, atol=1e-9)
    assert "no pitch for the keys 26, 38, 50, 62, 74, 86, 98\n" in capsys.readouterr().err
    out = bdsmcore.Piano(spec).render(480, [(0, bytes([0x90, n, 90])) for n in (61, 62, 63)])
    assert np.any(out["out"] != 0.0)


def test_a_far_scale_is_refused_unless_the_strings_are_kept(
    capsys: pytest.CaptureFixture[str],
) -> None:
    """Nineteen steps to the octave, one for each key: far from these strings. keep_strings pulls
    them there, and the user hears which of them no real wire would bear."""
    steps = "".join(f" {1200 * n / 19:.6f}\n" for n in range(1, 20))
    scale = {"text": f"nineteen\n19\n{steps}"}
    with pytest.raises(
        SceneError, match=r"^\$\.assembly\.tuning: key 108 would lie 1769 cents below"
    ):
        piano(scale=scale)
    assert capsys.readouterr().err == ""
    kept = where(piano(scale=scale, keep_strings=True, stretch=0))
    middle_c = 60 - 21
    np.testing.assert_allclose(kept, (1200 / 19 - 100) * (NOTES - 60), rtol=0, atol=1e-3)
    assert kept[middle_c] == pytest.approx(0.0, abs=1e-9)
    err = capsys.readouterr().err
    assert "note: the strings of the keys 21, 22, " in err and "real ones would soon break" in err


def test_a_string_far_from_its_unison_counts_too(capsys: pytest.CaptureFixture[str]) -> None:
    """One string of middle C two octaves above the others' mean: as far from what it is made for as
    if the scale had asked for it. Kept, it would bear seven times what its wire can."""
    spread = {
        "type": "piano",
        "keys": {"overrides": {"60": {"detune_cents": [2400, -1200, -1200]}}},
    }
    with pytest.raises(SceneError, match="key 60 would lie 2400 cents above"):
        R.build_piano_spec({**spread, "tuning": {}}, FS)
    assert R.build_piano_spec({**spread, "tuning": {"keep_strings": True}}, FS).keys[39].present
    assert "of the keys 60 are pulled with more than 80%" in capsys.readouterr().err


def test_a_pitch_that_no_tension_gives(capsys: pytest.CaptureFixture[str]) -> None:
    """Three octaves down the stiffness of the highest strings alone lies above their pitch. The
    keys are left out, and the note does not say that the map has no pitch for them."""
    down = {"text": "0\n0\n127\n60\n69\n55.0\n12\n"}
    spec = piano(key_map=down, keep_strings=True, stretch=0)
    silent = [21 + i for i, key in enumerate(spec.keys) if not key.present]
    assert silent and silent == list(range(silent[0], 109))
    err = capsys.readouterr().err
    assert f"the keys {', '.join(map(str, silent))} are left out: their strings cannot" in err
    assert "no pitch" not in err


def test_a_scenes_files_are_read_from_its_folder(tmp_path: Path) -> None:
    """load_scene puts the text of a file in the place of its path, which begins at the scene's
    folder. An old file with an accent in an old alphabet is read like any other."""
    (tmp_path / "scales").mkdir()
    (tmp_path / "scales" / "pure.scl").write_bytes(
        PURE.replace("\npure", "\npuré").encode("latin-1")
    )
    (tmp_path / "no_d.kbm").write_text(NO_D)
    tuning = {"scale": {"file": "scales/pure.scl"}, "key_map": {"file": "no_d.kbm"}}
    assembly = {"type": "piano", "tuning": tuning}
    path = tmp_path / "scene.json"
    path.write_text(json.dumps({"schema": "bdsm-scene/2", "name": "p", "assembly": assembly}))
    scene = load_scene(path)
    read = scene["assembly"]["tuning"]
    assert read == {"scale": {"text": PURE.replace("\npure", "\npuré")}, "key_map": {"text": NO_D}}
    spec = R.build_piano_spec(scene["assembly"], FS)
    assert tensions(spec) == tensions(piano(scale={"text": PURE}, key_map={"text": NO_D}))
    # A scene that was made by hand has no folder.
    with pytest.raises(SceneError, match=r"tuning\.scale\.file: only load_scene reads"):
        R.build_piano_spec(assembly, FS)


@pytest.mark.parametrize(
    "tuning,said",
    [
        ({"scale": {"file": "none.scl"}}, r"tuning\.scale\.file: cannot read 'none.scl': No such"),
        ({"key_map": {"file": "."}}, r"tuning\.key_map\.file: cannot read '.': Is a directory"),
        ({"scale": {"file": "a\0b"}}, r"tuning\.scale\.file: cannot read .*null"),
        ({"scale": {"file": "long.scl"}}, r"tuning\.scale\.file: 'long.scl' has more than 1000000"),
    ],
)
def test_a_file_that_cannot_be_read(tmp_path: Path, tuning: dict, said: str) -> None:
    """The scene is refused with the field, the path and the reason."""
    (tmp_path / "long.scl").write_bytes(b"!" * 1_000_001)
    assembly = {"type": "piano", "tuning": tuning}
    path = tmp_path / "scene.json"
    path.write_text(json.dumps({"schema": "bdsm-scene/2", "name": "p", "assembly": assembly}))
    with pytest.raises(SceneError, match=r"^\$\.assembly\." + said):
        load_scene(path)


@pytest.mark.parametrize(
    "tuning,said",
    [
        ({"scale": {"text": "pure\n2\n 3/0\n 2/1\n"}}, "line 3"),
        ({"key_map": {"text": "12\n0\n127\n"}}, "key map|kbm|line"),
        ({"scale": {"text": "\ud800"}}, "utf-8"),
    ],
)
def test_a_damaged_text_is_refused_with_its_line(tuning: dict, said: str) -> None:
    with pytest.raises(SceneError, match=r"^\$\.assembly\.tuning: .*(" + said + ")"):
        piano(**tuning)


@pytest.mark.parametrize(
    "tuning",
    [
        {},
        {"scale": {"text": PURE}, "tonic": "D"},
        {"key_map": {"text": NO_D}, "key_cents": {"60": 1}},
    ],
)
def test_the_resolved_block_is_the_same_tuning(tuning: dict) -> None:
    """piano_config's answer, written back as a scene, resolves to itself: beside a scale or a map
    it holds no default that would then be refused."""
    cfg = piano_config({"type": "piano", "tuning": tuning})
    again = piano_config(json.loads(json.dumps(cfg)))
    assert again == cfg
    assert tensions(piano(**json.loads(json.dumps(cfg["tuning"])))) == tensions(piano(**tuning))


def test_a_tension_beside_a_tuning_is_refused() -> None:
    """A tuning gives every string its tension, so one that the scene names would be lost. Other
    fields of a string count: a string that is twice as long is pulled harder to the same pitch."""
    for keys, path in (
        ({"string": {"tension_n": 700.0}}, "keys.string.tension_n"),
        (
            {"overrides": {"60": {"string": {"tension_n": 700.0}}}},
            "keys.overrides.60.string.tension_n",
        ),
    ):
        with pytest.raises(SceneError, match=rf"^\$\.assembly\.{path}: not read beside"):
            R.build_piano_spec({"type": "piano", "keys": keys, "tuning": {}}, FS)
    keys = {"overrides": {"60": {"string": {"core_diameter_m": 1.2e-3}}}}
    thick = R.build_piano_spec({"type": "piano", "keys": keys, "tuning": {"stretch": 0}}, FS)
    assert where(thick)[60 - 21] == pytest.approx(0.0, abs=1e-9)
    assert thick.keys[39].key.strings[0].tension_n > piano().keys[39].key.strings[0].tension_n


# -- The sound -------------------------------------------------------------------------------------


def test_a_tuned_key_sounds_at_its_pitch() -> None:
    """A1, a wound string, and A4 on the piano's board, tuned to 415 and to 440 Hz: the step between
    the two sounds is the step between the two strings.

    A board moves the partials of a string that it holds. Low down it does so by up to 25 cents,
    where a mode of its own lies near (measured on A2), and by another amount in each tuning. From
    the ninth partial on its modes lie close together, and it moves each partial by about a cent, in
    both tunings alike. So the step is read there, as the median of eight partials."""
    ninth_on = np.arange(9, 17)

    def heard(a4_hz: float, note: int) -> tuple[np.ndarray, np.ndarray]:
        """Partials 9 to 16 of a key that is played alone, from 0.1 s to 1 s, and those of its
        string on two fixed ends [Hz]."""
        spec = piano(a4_hz=a4_hz, stretch=0)
        for i, key in enumerate(spec.keys):
            key.present = 21 + i == note
        out = bdsmcore.Piano(spec).render(FS, [(0, bytes([0x90, note, 70]))])["out"][0]
        alone = [spec.keys[note - 21].key.strings[0].mode_freq(int(n)) for n in ninth_on]
        band = min(40.0, 0.25 * alone[0] / 9)
        played = [measure_partial(out, FS, f, bandwidth_hz=band, t0=0.1).freq_hz for f in alone]
        return np.array(played), np.array(alone)

    for note in (33, 69):
        (low, low_alone), (high, high_alone) = heard(415.0, note), heard(440.0, note)
        off = 1200.0 * np.log2(high / low) - 1200.0 * np.log2(high_alone / low_alone)
        assert abs(np.median(off)) < 0.25, (note, off)  # -0.04 and -0.09 on 2026-12-26


def test_bdsmrender_plays_a_tuned_scene(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    """The command line, from a scene with a scale's file to a WAV, and a damaged file refused in
    one line."""
    (tmp_path / "pure.scl").write_text(PURE)
    scene = {
        "schema": "bdsm-scene/2",
        "name": "p",
        "assembly": {"type": "piano", "tuning": {"scale": {"file": "pure.scl"}}},
        "events": [{"time_s": 0.0, "type": "note_on", "note": 60, "velocity": 90}],
        "render": {"duration_s": 0.02},
    }
    path = tmp_path / "scene.json"
    path.write_text(json.dumps(scene))
    assert cli.main([str(path), "--out", str(tmp_path / "a.wav")]) == 0
    assert (tmp_path / "a.wav").exists()
    (tmp_path / "pure.scl").write_text("pure\n12\n")
    with pytest.raises(SystemExit) as e:
        cli.main([str(path), "--out", str(tmp_path / "b.wav")])
    assert e.value.code == 2 and "$.assembly.tuning: " in capsys.readouterr().err
    assert not (tmp_path / "b.wav").exists()
