"""Scene schema and validation: one packaged schema, a hand fallback with the same limits."""

from __future__ import annotations

import copy
import json
import shutil
import subprocess
import sys
import sysconfig
from pathlib import Path

import pytest

import bdsmtools
from bdsmtools.render import scene as S

REPO = Path(__file__).resolve().parents[2]
PACKAGE_SCHEMA = Path(bdsmtools.__file__).resolve().parent / "render" / "scene.schema.json"
SCENES = sorted((REPO / "scenes").glob("*.json"))


def test_scenes_schema_is_a_copy_of_the_packaged_schema() -> None:
    """The package copy is the source of truth (it ships in the wheel); the scenes/ copy
    must match it byte for byte. Fix a failure by copying the package file over."""
    scenes_copy = REPO / "scenes" / "schema" / "scene.schema.json"
    assert PACKAGE_SCHEMA.read_bytes() == scenes_copy.read_bytes()


def test_packaged_schema_loads_and_is_a_valid_schema() -> None:
    jsonschema = pytest.importorskip("jsonschema")
    schema = S.load_schema()
    jsonschema.Draft202012Validator.check_schema(schema)
    # Versioned (bdsm-scene/1 and /2): the schema's ids are the hand validator's.
    assert tuple(schema["properties"]["schema"]["enum"]) == S.SCHEMA_IDS
    assert S.SCHEMA_ID == S.SCHEMA_IDS[-1]


def test_schema_limits_match_the_hand_validation() -> None:
    schema = S.load_schema()
    then = schema["properties"]["assembly"]["allOf"][0]["then"]["properties"]
    event = schema["properties"]["events"]["items"]["properties"]
    render = schema["properties"]["render"]["properties"]

    def span(p: dict) -> tuple[int, int]:
        return (p["minimum"], p["maximum"])

    assert span(then["note"]) == S.NOTE_RANGE
    assert span(then["unison"]) == S.UNISON_RANGE
    assert tuple(then["precision"]["enum"]) == S.PRECISIONS
    assert tuple(schema["properties"]["assembly"]["properties"]["type"]["enum"]) == S.ASSEMBLY_TYPES
    assert span(event["note"]) == S.MIDI_RANGE
    assert span(event["velocity"]) == S.MIDI_RANGE
    assert tuple(event["type"]["enum"]) == S.EVENT_TYPES
    assert span(render["channels"]) == S.CHANNELS_RANGE
    assert span(render["fs"]) == S.FS_RANGE_HZ
    assert event["speed_mps"]["exclusiveMinimum"] == 0
    assert event["speed_mps"]["maximum"] == S.SPEED_MAX_MPS


def test_unison_default_is_the_one_the_engine_uses() -> None:
    """A scene without unison renders UNISON_DEFAULT (1) strings, not the piano table's
    count that default_piano_key fills in (3 for C4); the schema states that default."""
    import bdsmcore
    from bdsmtools.render import engine

    unison = S.load_schema()["properties"]["assembly"]["allOf"][0]["then"]["properties"]["unison"]
    assert unison["default"] == S.UNISON_DEFAULT == 1
    assert "1 string" in unison["description"]
    assert bdsmcore.default_piano_key(60, 48000.0).unison == 3
    spec = engine.build_string_key_spec({"type": "string_key", "note": 60}, 48000)
    assert spec.unison == S.UNISON_DEFAULT


@pytest.mark.parametrize("key_cls", ["StringKeyF", "StringKeyD"])
def test_strike_speed_limit_is_the_one_the_key_takes(key_cls: str) -> None:
    """SPEED_MAX_MPS (and the schema's maximum) is HammerSpec::kMaxSpeedMps: a scene strike
    the validators pass is one the key takes."""
    import math

    import bdsmcore

    cls = getattr(bdsmcore, key_cls)
    assert cls(bdsmcore.default_piano_key(60, 48000.0)).strike(S.SPEED_MAX_MPS) is True
    faster = math.nextafter(S.SPEED_MAX_MPS, math.inf)
    assert cls(bdsmcore.default_piano_key(60, 48000.0)).strike(faster) is False


def test_coupling_fields_match_the_schema_and_the_spec() -> None:
    """The schema, the hand validator and the engine take the same coupling fields, each a
    settable StringKeySpec field of the type the schema names."""
    import bdsmcore
    from bdsmtools.render import overrides

    schema = S.load_schema()
    coupling = schema["properties"]["assembly"]["allOf"][0]["then"]["properties"]["coupling"]
    assert coupling["additionalProperties"] is False
    props = coupling["properties"]
    assert set(props) == set(S.COUPLING_FIELDS)
    spec = bdsmcore.default_piano_key(60, 48000.0)
    assert set(S.COUPLING_FIELDS) <= set(overrides.spec_fields(spec))
    for name, kind in S.COUPLING_FIELDS.items():
        if kind == "array of 3 numbers":
            assert props[name]["type"] == "array" and props[name]["items"] == {"type": "number"}
            assert props[name]["minItems"] == props[name]["maxItems"] == 3
            assert len(getattr(spec, name)) == 3
        else:
            assert props[name] == {"type": kind}
            assert isinstance(getattr(spec, name), bool if kind == "boolean" else float)


def test_fs_floor_keeps_every_fundamental_below_the_mode_limit() -> None:
    """crit02: at the lowest schema rate every key still has its first mode below
    0.45 fs, where T1 holds (and below Nyquist, so the key builds)."""
    import bdsmcore

    fs = float(S.FS_RANGE_HZ[0])
    for note in range(S.NOTE_RANGE[0], S.NOTE_RANGE[1] + 1):
        spec = bdsmcore.default_piano_key(note, fs)
        assert spec.strings[0].mode_freq(1) < 0.45 * fs, note
        bdsmcore.StringKey(spec)  # builds (C8 did not at the old 8000 Hz floor)


@pytest.mark.parametrize("path", SCENES, ids=lambda p: p.name)
def test_reference_scenes_validate(path: Path) -> None:
    scene = S.load_scene(path)
    S.validate_scene_basic(scene)


def _c4() -> dict:
    return json.loads((REPO / "scenes" / "string_key_c4.json").read_text())


def _with(path: str, value, base: dict | None = None) -> dict:
    """A copy of base (default: the C4 scene) with the dotted path set (DELETE removes)."""
    scene = copy.deepcopy(base if base is not None else _c4())
    *parents, last = path.split(".")
    obj = scene
    for p in parents:
        obj = obj[int(p)] if isinstance(obj, list) else obj.setdefault(p, {})
    if value is DELETE:
        del obj[last]
    elif isinstance(obj, list):
        obj[int(last)] = value
    else:
        obj[last] = value
    return scene


DELETE = object()
STRIKE = {"time_s": 0.0, "type": "strike"}
COUPLING = {
    "horizontal_admittance_factor": 0.2,
    "polarization_detune_cents": 0.3,
    "pickup_position": 0.3,
    "attach_to_board": False,
    "detune_cents": [0.0, 1.0, -1.0],
}

GOOD = {
    "c4": _c4(),
    "minimal string_key": {
        "schema": "bdsm-scene/1",
        "name": "k",
        "assembly": {"type": "string_key", "note": 21},
    },
    "unison 3, double, overrides": _with(
        "assembly",
        {
            "type": "string_key",
            "note": 108,
            "unison": 3,
            "precision": "double",
            "output_gain": 2.0,
            "hammer": {"mass_kg": 0.01},
        },
    ),
    "strike by speed": _with("events", [{**STRIKE, "speed_mps": 2.0}]),
    "strike at the fastest speed": _with("events", [{**STRIKE, "speed_mps": 100}]),
    "strike at velocity 1": _with("events", [{**STRIKE, "velocity": 1}]),
    "note_on velocity 0": _with("events", [{"time_s": 1.0, "type": "note_on", "velocity": 0}]),
    "note_off, other note": _with("events", [{"time_s": 1, "type": "note_off", "note": 127}]),
    "integral float note": _with("assembly.note", 60.0),
    "sub-steps": _with("assembly.substeps", 4),
    "fs floor": _with("render.fs", 22050),
    "fs ceiling": _with("render.fs", 384000),
    "mono, no tail": _with("render", {"channels": 1, "tail_s": 0}),
    "silence with extra assembly fields": {
        "schema": "bdsm-scene/1",
        "name": "s",
        "assembly": {"type": "silence", "anything": 1},
    },
    "every coupling field": _with("assembly.coupling", COUPLING),
    "integral coupling numbers": _with(
        "assembly.coupling",
        {
            "horizontal_admittance_factor": 0,
            "polarization_detune_cents": 1,
            "detune_cents": [0, 1, -1],
        },
    ),
}

BAD = {
    "schema id": _with("schema", "nope"),
    "no name": _with("name", DELETE),
    "empty name": _with("name", ""),
    "unknown top-level field": _with("extra", 1),
    "unknown assembly type": _with("assembly.type", "piano"),
    "no note": _with("assembly.note", DELETE),
    "note 20": _with("assembly.note", 20),
    "note 109": _with("assembly.note", 109),
    "note as text": _with("assembly.note", "60"),
    "note as bool": _with("assembly.note", True),
    "unison 0": _with("assembly.unison", 0),
    "unison 4": _with("assembly.unison", 4),
    "unison 100000": _with("assembly.unison", 100000),
    "unison 1.5": _with("assembly.unison", 1.5),
    "precision": _with("assembly.precision", "half"),
    "output_gain 0": _with("assembly.output_gain", 0),
    "sub-steps 17": _with("assembly.substeps", 17),
    "sub-steps 1.5": _with("assembly.substeps", 1.5),
    "unknown assembly field": _with("assembly.notes", 60),
    "string group not an object": _with("assembly.string", [1]),
    "events not a list": _with("events", {"time_s": 0}),
    "event without time": _with("events", [{"type": "note_on", "velocity": 10}]),
    "negative time": _with("events", [{"time_s": -1, "type": "note_on", "velocity": 10}]),
    "event type": _with("events", [{"time_s": 0, "type": "hit", "velocity": 10}]),
    "event note 128": _with("events", [{**STRIKE, "velocity": 9, "note": 128}]),
    "velocity 128": _with("events", [{"time_s": 0, "type": "note_on", "velocity": 128}]),
    "speed 0": _with("events", [{**STRIKE, "speed_mps": 0}]),
    "speed past the key's 100 m/s": _with("events", [{**STRIKE, "speed_mps": 100.5}]),
    "speed 150 m/s": _with("events", [{**STRIKE, "speed_mps": 150.0}]),
    "unknown event field": _with("events", [{**STRIKE, "velocity": 9, "gain": 1}]),
    "strike with neither": _with("events", [STRIKE]),
    "strike at velocity 0": _with("events", [{**STRIKE, "velocity": 0}]),
    "duration 0": _with("render.duration_s", 0),
    "negative tail": _with("render.tail_s", -1),
    "3 channels": _with("render.channels", 3),
    "fs 8000": _with("render.fs", 8000),
    "fs 22049": _with("render.fs", 22049),
    "fs 384001": _with("render.fs", 384001),
    "fractional fs": _with("render.fs", 44100.5),
    "unknown render field": _with("render.gain", 1),
    # coupling took any StringKeySpec field: fs ran the key at another rate than the WAV
    # (an octave sharp at 24000 Hz), unison and midi_note bypassed their own limits.
    "coupling.fs": _with("assembly.coupling", {"fs": 24000.0}),
    "coupling.unison": _with("assembly.coupling", {"unison": 3}),
    "coupling.midi_note": _with("assembly.coupling", {"midi_note": 72}),
    "coupling.output_gain": _with("assembly.coupling", {"output_gain": 2.0}),
    "coupling.strings": _with("assembly.coupling", {"strings": []}),
    "coupling.hammer": _with("assembly.coupling", {"hammer": {}}),
    "coupling.board": _with("assembly.coupling", {"board": {}}),
    "coupling not an object": _with("assembly.coupling", [0.3]),
    "coupling number as text": _with("assembly.coupling", {"pickup_position": "0.3"}),
    "coupling number as bool": _with("assembly.coupling", {"pickup_position": True}),
    "coupling bool as number": _with("assembly.coupling", {"attach_to_board": 0}),
    "coupling detune of 2": _with("assembly.coupling", {"detune_cents": [0.0, 1.0]}),
    "coupling detune of 4": _with("assembly.coupling", {"detune_cents": [0, 1, 2, 3]}),
    "coupling detune text": _with("assembly.coupling", {"detune_cents": [0, "1", 2]}),
    "coupling detune bools": _with("assembly.coupling", {"detune_cents": [True, False, True]}),
}


@pytest.mark.parametrize("scene", GOOD.values(), ids=GOOD.keys())
def test_good_scenes_pass_both_validators(scene: dict) -> None:
    jsonschema = pytest.importorskip("jsonschema")
    jsonschema.validate(scene, S.load_schema())
    S.validate_scene_basic(scene)


@pytest.mark.parametrize("scene", BAD.values(), ids=BAD.keys())
def test_bad_scenes_fail_both_validators(scene: dict) -> None:
    jsonschema = pytest.importorskip("jsonschema")
    with pytest.raises(jsonschema.ValidationError):
        jsonschema.validate(scene, S.load_schema())
    with pytest.raises(S.SceneError):
        S.validate_scene_basic(scene)
    with pytest.raises(S.SceneError):
        S.validate_scene(scene)


def test_a_strike_too_fast_for_the_key_names_its_field() -> None:
    """A 150 m/s scene strike passed both validators, and the key refused it at render time
    with no field path. Both validators name the event's speed_mps now."""
    pytest.importorskip("jsonschema")
    scene = BAD["speed 150 m/s"]
    with pytest.raises(S.SceneError, match=r"^\$\.events\[0\]\.speed_mps: .*maximum of 100"):
        S.validate_scene(scene)
    with pytest.raises(S.SceneError, match=r"^\$\.events\[0\]\.speed_mps: .*<= 100\.0, got 150"):
        S.validate_scene_basic(scene)


def test_a_name_that_stands_twice_in_an_object_is_refused(tmp_path: Path) -> None:
    """json.loads keeps the last of two members with one name, so a key's second block of overrides
    replaced its first without a word."""
    path = tmp_path / "twice.json"
    keys = '{"overrides": {"60": {"unison": 1}, "60": {"unison": 2}}}'
    path.write_text(
        '{"schema": "bdsm-scene/2", "name": "n", '
        f'"assembly": {{"type": "piano", "keys": {keys}}}}}'
    )
    with pytest.raises(S.SceneError, match="'60' stands twice in one object"):
        S.load_scene(path)


def test_validate_scene_falls_back_without_jsonschema(monkeypatch) -> None:
    """Without jsonschema (it is only a dev dependency) validate_scene still rejects what
    the engine cannot take: a unison of 100000 used to reach the out-of-bounds read."""
    monkeypatch.setitem(sys.modules, "jsonschema", None)  # import jsonschema -> ImportError
    S.validate_scene(_c4())
    for name in ("unison 100000", "note 109", "fs 8000", "strike with neither", "duration 0"):
        with pytest.raises(S.SceneError):
            S.validate_scene(BAD[name])


def test_load_scene_rejects_non_finite_numbers(tmp_path: Path) -> None:
    for literal in ("NaN", "Infinity", "-Infinity", "1e999"):
        path = tmp_path / "bad.json"
        path.write_text(json.dumps(_c4()).replace('"duration_s": 4.0', f'"duration_s": {literal}'))
        with pytest.raises(S.SceneError):
            S.load_scene(path)


BIG = "1" + "0" * 400  # an integer literal past the double range (1e400 is a float one)


@pytest.mark.parametrize(
    "old,new",
    [
        ('"duration_s": 4.0', f'"duration_s": {BIG}'),
        ('"duration_s": 4.0', f'"duration_s": 1.0, "tail_s": {BIG}'),
        ('"duration_s": 4.0', f'"duration_s": -{BIG}'),
        ('"time_s": 0.01', f'"time_s": {BIG}'),
        ('"velocity": 100', f'"velocity": {BIG}'),
        ('"note": 60', f'"note": {"9" * 5000}'),  # past int()'s 4300-digit limit too
    ],
    ids=["duration_s", "tail_s", "negative", "time_s", "velocity", "5000 digits"],
)
def test_load_scene_rejects_integers_past_the_double_range(tmp_path: Path, old, new) -> None:
    """An integer literal is parsed as a Python int, so 1 followed by 400 zeros passed the
    float check: jsonschema accepted it as a number, validate_scene_basic raised
    OverflowError, and bdsmrender died with a traceback. It is now a SceneError while
    parsing, so both validators (and bdsmrender) agree."""
    text = json.dumps(_c4())
    assert old in text
    path = tmp_path / "big.json"
    path.write_text(text.replace(old, new))
    with pytest.raises(S.SceneError, match="does not fit a double"):
        S.load_scene(path)


def test_hand_validation_rejects_huge_integers_without_overflow() -> None:
    """validate_scene_basic called on a dict (no load_scene) raised OverflowError from
    math.isfinite; a huge int is now just not a finite number."""
    for path in ("render.duration_s", "render.tail_s", "events.0.time_s", "assembly.note"):
        with pytest.raises(S.SceneError):
            S.validate_scene_basic(_with(path, 10**400))
    with pytest.raises(S.SceneError):
        S.validate_scene_basic(_with("assembly.coupling", {"pickup_position": 10**400}))


@pytest.mark.parametrize(
    "content",
    [b"{ this is not json", b"", b"[1, 2", b"\xff\xfe{}"],
    ids=["not JSON", "empty", "truncated", "not UTF-8"],
)
def test_load_scene_reports_unparsable_files_as_scene_errors(tmp_path: Path, content) -> None:
    path = tmp_path / "bad.json"
    path.write_bytes(content)
    with pytest.raises(S.SceneError, match=r"^(not valid JSON|not UTF-8)"):
        S.load_scene(path)


DEEP = 10**6  # levels: json refuses this on every supported Python (3.15 parses 1e5)


@pytest.mark.parametrize(
    "content",
    [b"[" * DEEP + b"]" * DEEP, b'{"a":' * DEEP + b"1" + b"}" * DEEP],
    ids=["arrays 1e6 deep", "objects 1e6 deep"],
)
def test_load_scene_reports_deep_nesting_as_a_scene_error(tmp_path: Path, content) -> None:
    """json.loads raised RecursionError on a scene nested about 10^4 levels deep or more
    (Python 3.12 and 3.13), and bdsmrender exited 1 with a traceback. Python 3.14 bounds
    recursion by the C stack: its json parses 5e4 levels (3.15: 1e5), so objects 5e4 deep
    reached validation there ("'schema' is a required property"). 1e6 levels are past
    every supported Python's json with an 8 MB stack."""
    try:
        json.loads(content)
    except RecursionError:
        pass
    else:  # pragma: no cover - a Python whose json parses 1e6 levels
        pytest.skip(f"this Python's json parses {DEEP} levels")
    path = tmp_path / "deep.json"
    path.write_bytes(content)
    with pytest.raises(S.SceneError, match=r"^arrays or objects nested too deeply to read$"):
        S.load_scene(path)


def _deep_strike(depth: int) -> bytes:
    """The C4 scene with a strike whose speed_mps is an array nested depth levels deep.
    Both validators show the bad value in their message, and its repr recurses once per
    level, more deeply than json's parser does."""
    text = json.dumps(_with("events", [{**STRIKE, "speed_mps": "@"}]))
    return text.replace('"@"', "[" * depth + "]" * depth).encode()


@pytest.mark.parametrize("validator", ["jsonschema", "by hand"])
def test_a_scene_json_reads_but_validation_cannot_is_a_scene_error(
    tmp_path: Path, monkeypatch, validator: str
) -> None:
    """Where json parses a deeply nested scene (Python 3.14 parses 5e4 levels, 3.15 1e5),
    validation can still raise RecursionError, which load_scene must report as well. The
    depth is the first that this Python's json parses and its validation cannot; where json
    refuses every such depth (3.12 and 3.13), the case above covers it and this one skips."""
    if validator == "jsonschema":
        pytest.importorskip("jsonschema")
    else:
        monkeypatch.setitem(sys.modules, "jsonschema", None)  # import jsonschema -> ImportError
    for depth in (20_000, 35_000, 50_000, 75_000, 100_000, 125_000):
        content = _deep_strike(depth)
        try:
            scene = json.loads(content)
        except RecursionError:
            continue  # json refuses it here: the case above
        try:
            S.validate_scene(scene)
        except RecursionError:
            break  # json reads it, and validation recurses too deeply: this case
        except S.SceneError:
            continue  # validation reported the bad speed_mps at this depth
    else:
        pytest.skip(f"Python {sys.version.split()[0]}: no depth json parses but validation cannot")
    path = tmp_path / "deep.json"
    path.write_bytes(content)
    with pytest.raises(S.SceneError, match=r"^arrays or objects nested too deeply to read$"):
        S.load_scene(path)


def test_load_scene_reports_recursion_in_validation_as_a_scene_error(
    tmp_path: Path, monkeypatch
) -> None:
    """load_scene must catch a RecursionError from validation too, not only from json. On
    Python 3.12 and 3.13 json always refuses first, so a load_scene that validated outside
    its try passed the whole suite there; this case fails it on every Python."""

    def recursing(scene):
        raise RecursionError("maximum recursion depth exceeded")

    monkeypatch.setattr(S, "validate_scene", recursing)
    path = tmp_path / "c4.json"
    path.write_text(json.dumps(_c4()))
    with pytest.raises(S.SceneError, match=r"^arrays or objects nested too deeply to read$"):
        S.load_scene(path)


def test_load_scene_raises_os_error_for_a_missing_file(tmp_path: Path) -> None:
    with pytest.raises(FileNotFoundError):
        S.load_scene(tmp_path / "missing.json")


def test_scene_validation_works_outside_the_source_tree(tmp_path: Path) -> None:
    """Only the bdsmtools package is installed (what the wheel ships), far from scenes/:
    loading a scene must find the packaged schema (it looked for scenes/schema by walking
    up from the module and raised FileNotFoundError)."""
    pytest.importorskip("jsonschema")
    site = tmp_path / "site"
    src = Path(bdsmtools.__file__).resolve().parent
    shutil.copytree(src, site / "bdsmtools", ignore=shutil.ignore_patterns("__pycache__"))
    scene_file = tmp_path / "c4.json"
    scene_file.write_text(json.dumps(_c4()))
    bad_file = tmp_path / "bad.json"
    bad_file.write_text(json.dumps(BAD["unison 100000"]))
    code = "\n".join(
        [
            "import sys",
            f"sys.path.insert(0, {str(site)!r})",
            # -S: no site module, so the editable install's path hook is not loaded;
            # site-packages goes last for jsonschema and its dependencies only.
            f"sys.path.append({sysconfig.get_paths()['purelib']!r})",
            "import jsonschema",
            "from bdsmtools.render import scene",
            f"assert scene.__file__.startswith({str(site)!r}), scene.__file__",
            f"print(scene.load_scene({str(scene_file)!r})['name'])",
            "try:",
            f"    scene.load_scene({str(bad_file)!r})",
            "except scene.SceneError as e:",
            "    print('rejected', e)",
        ]
    )
    proc = subprocess.run(
        [sys.executable, "-S", "-c", code], capture_output=True, text=True, check=False
    )
    assert proc.returncode == 0, proc.stderr
    lines = proc.stdout.splitlines()
    assert lines[0] == "string_key_c4"
    assert lines[1].startswith("rejected $.assembly.unison"), lines
