"""bdsm-scene/2: the piano assembly, control events and channels (ADR-0002 step I4).

One table (bdsmtools.render.piano_scene) gives the schema fragment, the hand validation and
the defaults; these tests hold the packaged schema to it, run both validators on the same
good and bad scenes, and check the defaults against the core's own."""

from __future__ import annotations

import copy
import json
import re
from pathlib import Path

import pytest

from bdsmtools.render import piano_scene as P
from bdsmtools.render import scene as S

REPO = Path(__file__).resolve().parents[2]
CORE = REPO / "core" / "include" / "bdsm"


def _strip(node):
    """node without its descriptions and comments (the table has none)."""
    if isinstance(node, dict):
        return {k: _strip(v) for k, v in node.items() if k not in ("description", "$comment")}
    if isinstance(node, list):
        return [_strip(v) for v in node]
    return node


def _schema_then(kind: str) -> dict:
    for branch in S.load_schema()["properties"]["assembly"]["allOf"]:
        if branch["if"]["properties"]["type"]["const"] == kind:
            return branch["then"]
    raise AssertionError(kind)


def test_the_schema_holds_the_piano_table() -> None:
    """The packaged schema's piano branch is the table's fragment, descriptions aside: the
    schema and the hand validation cannot drift apart. string_key stays the first branch."""
    assert S.load_schema()["properties"]["assembly"]["allOf"][0]["if"]["properties"]["type"] == {
        "const": "string_key"
    }
    assert _strip(_schema_then("piano")) == P.piano_assembly_schema()


def test_every_piano_field_is_described() -> None:
    def walk(node: dict, path: str) -> None:
        for name, prop in node.get("properties", {}).items():
            if prop is True:
                continue
            assert prop.get("description"), f"{path}.{name}"
            walk(prop, f"{path}.{name}")
            for key in ("items", "additionalProperties"):
                if isinstance(prop.get(key), dict):
                    walk(prop[key], f"{path}.{name}[]")

    then = _schema_then("piano")
    assert then["description"]
    walk(then, "$.assembly")


def test_version_and_event_rules_match_the_hand_validation() -> None:
    schema = S.load_schema()
    event = schema["properties"]["events"]["items"]
    props = event["properties"]
    assert tuple(props) == S.EVENT_FIELDS
    assert (props["channel"]["minimum"], props["channel"]["maximum"]) == S.CHANNEL_RANGE
    for name in ("controller", "value"):
        assert (props[name]["minimum"], props[name]["maximum"]) == S.MIDI_RANGE
    v1, by_assembly = schema["allOf"]
    assert v1["if"]["properties"]["schema"]["const"] == S.SCHEMA_V1
    v1_then = v1["then"]["properties"]
    assert tuple(v1_then["assembly"]["properties"]["type"]["enum"]) == S.ASSEMBLY_TYPES_V1
    forbidden = {k for k, v in v1_then["events"]["items"]["properties"].items() if v is False}
    assert forbidden == set(S.EVENT_FIELDS) - set(S.EVENT_FIELDS_V1)
    piano_items = by_assembly["then"]["properties"]["events"]["items"]
    assert tuple(piano_items["properties"]["type"]["enum"]) == S.PIANO_EVENT_TYPES
    other = by_assembly["else"]["properties"]["events"]["items"]["properties"]["type"]["enum"]
    assert tuple(other) == S.EVENT_TYPES_NO_PIANO


# --------------------------------------------------------------------------- defaults


def _header(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def _cpp_double(text: str, name: str) -> float:
    """The initializer of `double name = X;` in a C++ header."""
    (value,) = re.findall(rf"\bdouble {name} = ([-0-9.eE]+);", text)
    return float(value)


def _host_defaults() -> dict[str, float]:
    """id -> .def of the piano's host parameter table (bdsm/engine/piano_params.hpp)."""
    text = _header(CORE / "engine" / "piano_params.hpp")
    pairs = re.findall(r'\{\.id = "(\w+)",[^}]*?\.def = ([-0-9.eE]+)F', text, re.S)
    return {k: float(v) for k, v in pairs}


def test_piano_defaults_are_the_control_layers_and_the_host_parameters() -> None:
    """The scene's defaults for touch, dampers, pedals and levels are the core's: the
    control layer's curves and pedal map, and the host parameter table."""
    d = P.piano_defaults()
    curves = _header(CORE / "control" / "curves.hpp")
    spec = _header(CORE / "control" / "control_spec.hpp")
    midi = _header(CORE / "control" / "midi.hpp")
    host = _host_defaults()

    assert d["touch"] == {
        "gamma": _cpp_double(curves, "gamma"),
        "v_min_mps": _cpp_double(curves, "v_min_mps"),
        "v_max_mps": _cpp_double(curves, "v_max_mps"),
    }
    assert (d["touch"]["gamma"], d["touch"]["v_min_mps"], d["touch"]["v_max_mps"]) == (
        host["touch_gamma"],
        host["hammer_speed_min_mps"],
        host["hammer_speed_max_mps"],
    )
    assert d["dampers"]["release_slow_s"] == _cpp_double(curves, "slow_s")
    assert d["dampers"]["release_fast_s"] == _cpp_double(curves, "fast_s")
    assert d["dampers"]["release_slow_s"] == pytest.approx(host["damper_ramp_max_s"])
    assert d["dampers"]["release_fast_s"] == pytest.approx(host["damper_ramp_min_s"])
    assert d["dampers"]["strength_scale"] == host["damper_strength_scale"]
    (damped,) = re.findall(r"int highest_damped_note = (\d+)", spec)
    assert d["dampers"]["highest_damped_note"] == int(damped) == 89

    sustain, sostenuto, una_corda = (d["pedals"][k] for k in ("sustain", "sostenuto", "una_corda"))
    assert sustain["bite"] == _cpp_double(curves, "bite") == host["half_pedal_bite"]
    assert sustain["width"] == _cpp_double(curves, "width") == host["half_pedal_width"]
    assert sustain["smoothing_s"] == _cpp_double(spec, "smoothing_s")
    assert sostenuto["catch_lift"] == _cpp_double(spec, "sostenuto_catch_lift")
    assert sostenuto["mode"] == "mechanical" and host["sostenuto_mode"] == 0.0
    assert una_corda["felt_scale"] == pytest.approx(host["una_corda_felt_scale"])
    (on_value,) = re.findall(r"std::uint8_t on_value = (\d+);", spec)
    assert sostenuto["on_value"] == una_corda["on_value"] == int(on_value)
    assert sostenuto["release_velocity"] == 64  # sostenuto_release_velocity14 = velocity14(64)
    assert "sostenuto_release_velocity14 = velocity14(64)" in spec
    for pedal, name in ((sustain, "kSustain"), (sostenuto, "kSostenuto"), (una_corda, "kSoft")):
        (cc,) = re.findall(rf"{name} = (\d+);", midi)
        assert pedal["controller"] == int(cc)

    assert d["output_gain_db"] == host["output_gain_db"]
    assert d["case"]["level_db"] == host["case_noise_level_db"]
    assert d["fdn"]["level_db"] == host["high_band_level_db"]
    assert P.LEVEL_DB == (-60.0, 12.0)
    params = _header(CORE / "engine" / "piano_params.hpp")
    for pid in ("output_gain_db", "case_noise_level_db", "high_band_level_db"):
        pattern = rf'\.id = "{pid}",[^}}]*?\.min = ([-0-9.]+)F, \.max = ([-0-9.]+)F'
        ((lo, hi),) = re.findall(pattern, params, re.S)
        assert (float(lo), float(hi)) == P.LEVEL_DB


def test_board_defaults_are_the_stand_ins() -> None:
    """The board and mic defaults are BoardStandinSpec's, through bdsmcore."""
    import bdsmcore

    d = P.piano_defaults()
    spec = bdsmcore.BoardStandinSpec()
    for name, value in d["board"]["plate"].items():
        assert getattr(spec.plate, name) == value, name
    bridges = dict(d["board"]["bridges"])
    assert bridges.pop("string_dir") == [spec.bridges.string_dir_x, spec.bridges.string_dir_y]
    for name, value in bridges.items():
        assert getattr(spec.bridges, name) == value, name
    assert d["board"]["sound_speed_m_s"] == spec.sound_speed_m_s
    assert d["board"]["air_density_kg_m3"] == spec.air_density_kg_m3
    assert len(d["mics"]) == spec.mic_count
    for mic, ref in zip(d["mics"], spec.mics, strict=False):
        assert (mic["dx_m"], mic["dy_m"], mic["z_m"]) == (ref.dx_m, ref.dy_m, ref.z_m)
    standin = _header(CORE / "assemblies" / "board_standin.hpp")
    assert re.findall(r"kMaxMics = (\d+);", standin) == [str(P.MAX_MICS)]


def test_piano_config_fills_in_every_default() -> None:
    cfg = P.piano_config(
        {
            "type": "piano",
            "pedals": {"sustain": {"bite": 0.4}},
            "keys": {"overrides": {"60": {"unison": 1}, "21": {"detune_cents": [0, 1, -1]}}},
            "mics": [{"z_m": -1.0}],
        }
    )
    assert cfg["pedals"]["sustain"] == {
        "controller": 64,
        "bite": 0.4,
        "width": 0.25,
        "smoothing_s": 0.010,
    }
    assert cfg["pedals"]["una_corda"] == P.piano_defaults()["pedals"]["una_corda"]
    assert cfg["keys"]["overrides"] == {
        21: {"detune_cents": [0.0, 1.0, -1.0], "string": {}, "hammer": {}},
        60: {"unison": 1, "string": {}, "hammer": {}},
    }
    assert list(cfg["keys"]["overrides"]) == [21, 60]
    assert cfg["mics"] == [{"dx_m": 0.0, "dy_m": 0.0, "z_m": -1.0}]
    assert cfg["keys"]["unison"] == "table"
    assert cfg["precision"] == "double"  # the audio path (decided 2026-12-07); float on request
    assert cfg["model"] == "grand_211"
    # Every block is there but the tuning, whose absence says that the strings keep their tensions.
    assert set(cfg) == {"type", *P.PIANO.fields} - {"tuning"}


@pytest.mark.parametrize("tuning", [None, {}, {"scale": {"text": "x"}, "key_cents": {"60": 1}}])
def test_the_resolved_piano_is_a_valid_assembly(tuning: dict | None) -> None:
    """Writing piano_config's output back as a scene validates (with the note keys as text), and
    resolves to itself."""
    cfg = P.piano_config({"type": "piano"} | ({} if tuning is None else {"tuning": tuning}))
    scene = {"schema": "bdsm-scene/2", "name": "p", "assembly": json.loads(json.dumps(cfg))}
    S.validate_scene_basic(scene)
    jsonschema = pytest.importorskip("jsonschema")
    jsonschema.validate(scene, S.load_schema())
    assert P.piano_config(scene["assembly"]) == cfg


@pytest.mark.parametrize(
    "where,value,field",
    [
        ("board.bridges", {"bass_segments": 7, "treble_segments": 10}, "bridges"),
        ("board.bridges", {"margin_m": 0.75}, "bridges.margin_m"),
        ("board.bridges", {"string_dir": [1.0, 1.0]}, "bridges.string_dir"),
        ("board.plate", {"youngs_y_pa": 77.0e9, "poisson_xy": 1.0}, "plate.poisson_xy"),
        ("case", {"min_freq_hz": 4000.0}, "case.min_freq_hz"),
        ("case", {"loss_factor_min": 0.06}, "case.loss_factor_min"),
        ("tuning", {"scale": {"text": ""}, "temperament": "equal"}, "tuning.temperament"),
        ("tuning", {"key_map": {"text": ""}, "a4_hz": 440.0}, "tuning.a4_hz"),
        ("tuning", {"key_map": {"text": ""}, "tonic": "C"}, "tuning.tonic"),
    ],
)
def test_piano_config_checks_across_fields(where: str, value: dict, field: str) -> None:
    """What a JSON Schema cannot state: both validators pass these, piano_config names the
    field (the stand-in's own validate() refuses the board's, without a name; a field of a tuning
    that another one makes void would go unread)."""
    assembly: dict = {"type": "piano"}
    node = assembly
    for part in where.split("."):
        node = node.setdefault(part, {})
    node.update(value)
    scene = {"schema": "bdsm-scene/2", "name": "p", "assembly": assembly}
    S.validate_scene_basic(scene)
    with pytest.raises(S.SceneError, match=rf"^\$\.assembly\.(board\.)?{re.escape(field)}: "):
        P.piano_config(assembly)


@pytest.mark.parametrize("off,taken", [(4.9e-10, True), (5.1e-10, False)], ids=["in", "out"])
def test_the_string_dir_tolerance_is_the_stand_ins(off: float, taken: bool) -> None:
    """How far a direction may be off unit length is the same here and in the engine: its square by
    1e-9, so its length by half of that."""
    import bdsmcore

    assembly = {"type": "piano", "board": {"bridges": {"string_dir": [1.0 + off, 0.0]}}}
    board = bdsmcore.default_board_standin()
    board.bridges.string_dir_x = 1.0 + off
    if taken:
        P.piano_config(assembly)
        bdsmcore.board_standin(board)
    else:
        with pytest.raises(S.SceneError, match="string_dir"):
            P.piano_config(assembly)
        with pytest.raises(RuntimeError, match="invalid_argument"):
            bdsmcore.board_standin(board)


# --------------------------------------------------------------------------- validation

PIANO = {"schema": "bdsm-scene/2", "name": "p", "assembly": {"type": "piano"}}
C4 = json.loads((REPO / "scenes" / "string_key_c4.json").read_text())
DELETE = object()


def _with(path: str, value, base: dict | None = None) -> dict:
    """A copy of base (default: the minimal piano) with the dotted path set."""
    scene = copy.deepcopy(base if base is not None else PIANO)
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


def _v2(scene: dict) -> dict:
    return _with("schema", "bdsm-scene/2", scene)


CC = {"time_s": 0.0, "type": "control", "controller": 64, "value": 127}
ON = {"time_s": 0.0, "type": "note_on", "note": 60, "velocity": 90}

GOOD = {
    "minimal piano": PIANO,
    "reference piano scene": json.loads((REPO / "scenes" / "piano.json").read_text()),
    "unison 1": _with("assembly.keys", {"unison": 1}),
    "unison 3": _with("assembly.keys", {"unison": 3}),
    "unison table": _with("assembly.keys", {"unison": "table"}),
    "integral unison": _with("assembly.keys", {"unison": 2.0}),
    "key overrides": _with(
        "assembly.keys.overrides",
        {
            "21": {"unison": 1},
            "60": {"detune_cents": [0, 1, -1], "string": {"tension_n": 700.0}},
            "108": {"hammer": {"mass_kg": 0.005}},
        },
    ),
    "global overrides": _with("assembly.keys", {"string": {"a": 1}, "hammer": {}}),
    "no dampers": _with("assembly.dampers", {"highest_damped_note": 20}),
    "every key damped": _with("assembly.dampers", {"highest_damped_note": 108}),
    "controllers 0 and 119": _with(
        "assembly.pedals", {"sustain": {"controller": 0}, "sostenuto": {"controller": 119}}
    ),
    "keys_down sostenuto": _with("assembly.pedals.sostenuto", {"mode": "keys_down"}),
    "switch sustain": _with("assembly.pedals.sustain", {"width": 0, "smoothing_s": 0}),
    "one mic over the board": _with("assembly.mics", [{"dx_m": 0, "dy_m": 0, "z_m": -2.0}]),
    "four mics": _with("assembly.mics", [{}, {"z_m": 1}, {"z_m": 2}, {"z_m": 3}]),
    "case off": _with("assembly.case", {"enabled": False, "level_db": -60}),
    "fdn seed": _with("assembly.fdn", {"seed": 2**53 - 1, "level_db": 12}),
    "sleep off": _with("assembly.sleep", {"enabled": False}),
    "double": _with("assembly.precision", "double"),
    "a piano by its name": _with("assembly.model", "grand_211"),
    "the concert grand by its name": _with("assembly.model", "grand_274"),
    "a tuner's usual work": _with("assembly.tuning", {}),
    "an old temperament": _with(
        "assembly.tuning",
        {"a4_hz": 415, "temperament": "werckmeister_iii", "tonic": "Bb", "stretch": 0},
    ),
    "a scale and a map": _with(
        "assembly.tuning", {"scale": {"file": "a.scl"}, "key_map": {"text": "of a map"}}
    ),
    "keys off their pitch": _with(
        "assembly.tuning",
        {"key_cents": {"21": -3, "108": 1200}, "octaves": "4:2", "keep_strings": True},
    ),
    "flat plate": _with("assembly.board.plate", {"crown_radius_m": 0, "loss_factor": 0}),
    "pedals and notes": _with(
        "events",
        [
            CC,
            {**CC, "controller": 64, "value": 70, "channel": 15},  # half pedal
            {**CC, "controller": 66, "time_s": 0.5},
            {**CC, "controller": 67, "value": 0},
            {**CC, "controller": 88, "value": 37},  # the next note's lower velocity bits
            ON,
            {"time_s": 1.0, "type": "note_on", "note": 60, "velocity": 0},  # a release
            {"time_s": 1.0, "type": "note_off", "note": 62, "velocity": 30, "channel": 3},
            {"time_s": 1.0, "type": "note_off", "note": 63},  # at MIDI's default, 64
            {"time_s": 1.0, "type": "note_on", "note": 5, "velocity": 100},  # ignored
            {**CC, "controller": 120, "value": 0},
            {**CC, "controller": 121, "value": 0},
            {**CC, "controller": 123, "value": 0},
            {**CC, "controller": 127, "value": 0},
            {**CC, "controller": 1, "value": 10},  # any other passes through
        ],
    ),
    "v2 string_key with a channel": _v2(
        _with("events", [{"time_s": 0.01, "type": "strike", "velocity": 9, "channel": 2}], C4)
    ),
    "v2 silence": {"schema": "bdsm-scene/2", "name": "s", "assembly": {"type": "silence"}},
}

BAD = {
    "v1 piano": _with("schema", "bdsm-scene/1"),
    "v1 channel": _with(
        "events", [{"time_s": 0, "type": "note_on", "velocity": 9, "channel": 0}], C4
    ),
    "v1 control": _with("events", [CC], C4),
    "v2 string_key control": _v2(_with("events", [CC], C4)),
    "v2 silence control": {**GOOD["v2 silence"], "events": [CC]},
    "piano strike": _with("events", [{"time_s": 0, "type": "strike", "note": 60, "speed_mps": 2}]),
    "piano note_on without note": _with(
        "events", [{"time_s": 0, "type": "note_on", "velocity": 9}]
    ),
    "piano note_off without note": _with("events", [{"time_s": 0, "type": "note_off"}]),
    "piano note_on without velocity": _with(
        "events", [{"time_s": 0, "type": "note_on", "note": 60}]
    ),
    "piano speed_mps": _with("events", [{**ON, "speed_mps": 2.0}]),
    "control without controller": _with("events", [{"time_s": 0, "type": "control", "value": 1}]),
    "control without value": _with("events", [{"time_s": 0, "type": "control", "controller": 64}]),
    "control with a note": _with("events", [{**CC, "note": 60}]),
    "control with a velocity": _with("events", [{**CC, "velocity": 1}]),
    "controller 128": _with("events", [{**CC, "controller": 128}]),
    "value 128": _with("events", [{**CC, "value": 128}]),
    "value -1": _with("events", [{**CC, "value": -1}]),
    "channel 16": _with("events", [{**CC, "channel": 16}]),
    "channel -1": _with("events", [{**ON, "channel": -1}]),
    "channel 1.5": _with("events", [{**ON, "channel": 1.5}]),
    "note_on with a controller": _with("events", [{**ON, "controller": 64}]),
    "note_off with a value": _with(
        "events", [{"time_s": 0, "type": "note_off", "note": 1, "value": 1}]
    ),
    "unknown piano field": _with("assembly.note", 60),
    "precision": _with("assembly.precision", "half"),
    "a piano nobody has": _with("assembly.model", "grand_212"),
    "output_gain_db 13": _with("assembly.output_gain_db", 13),
    "unison 0": _with("assembly.keys.unison", 0),
    "unison 4": _with("assembly.keys.unison", 4),
    "unison text": _with("assembly.keys.unison", "tables"),
    "unison 1.5": _with("assembly.keys.unison", 1.5),
    "unison true": _with("assembly.keys.unison", True),
    "override of note 20": _with("assembly.keys.overrides", {"20": {}}),
    "override of note 109": _with("assembly.keys.overrides", {"109": {}}),
    "override key 060": _with("assembly.keys.overrides", {"060": {}}),
    "override key C4": _with("assembly.keys.overrides", {"C4": {}}),
    "override key 60 newline": _with("assembly.keys.overrides", {"60\n": {}}),
    "overrides 60 and 60 newline": _with(
        "assembly.keys.overrides", {"60": {"unison": 1}, "60\n": {"unison": 3}}
    ),
    "override not an object": _with("assembly.keys.overrides", {"60": 1}),
    "override unknown field": _with("assembly.keys.overrides", {"60": {"strings": 1}}),
    "override unison 4": _with("assembly.keys.overrides", {"60": {"unison": 4}}),
    "override detune of 2": _with("assembly.keys.overrides", {"60": {"detune_cents": [0, 1]}}),
    "keys.string not an object": _with("assembly.keys.string", [1]),
    "unknown keys field": _with("assembly.keys.unisons", 1),
    "tuning not an object": _with("assembly.tuning", 440),
    "A4 at 379 Hz": _with("assembly.tuning.a4_hz", 379),
    "A4 at 481 Hz": _with("assembly.tuning.a4_hz", 481),
    "a temperament nobody knows": _with("assembly.tuning.temperament", "meantone"),
    "tonic H": _with("assembly.tuning.tonic", "H"),
    "a scale by its name alone": _with("assembly.tuning.scale", "a.scl"),
    "a scale from nowhere": _with("assembly.tuning.scale", {}),
    "a scale from two places": _with("assembly.tuning.scale", {"file": "a.scl", "text": "a"}),
    "a scale with a remark": _with("assembly.tuning.scale", {"text": "a", "name": "b"}),
    "a file without a name": _with("assembly.tuning.key_map", {"file": ""}),
    "a map that is a number": _with("assembly.tuning.key_map", {"text": 12}),
    "stretch 2.1": _with("assembly.tuning.stretch", 2.1),
    "octaves 3:1": _with("assembly.tuning.octaves", "3:1"),
    "an offset of key 20": _with("assembly.tuning.key_cents", {"20": 1.0}),
    "an offset of 1201 cents": _with("assembly.tuning.key_cents", {"60": 1201}),
    "an offset in words": _with("assembly.tuning.key_cents", {"60": "1"}),
    "offsets in a row": _with("assembly.tuning.key_cents", [1.0]),
    "keep_strings 1": _with("assembly.tuning.keep_strings", 1),
    "as it sounds, in words": _with("assembly.tuning.as_it_sounds", "yes"),
    "gamma 0": _with("assembly.touch.gamma", 0),
    "v_min 0": _with("assembly.touch.v_min_mps", 0),
    "v_max 101": _with("assembly.touch.v_max_mps", 101),
    "highest damped 19": _with("assembly.dampers.highest_damped_note", 19),
    "highest damped 109": _with("assembly.dampers.highest_damped_note", 109),
    "strength 5": _with("assembly.dampers.strength_scale", 5),
    "release 0 s": _with("assembly.dampers.release_slow_s", 0),
    "release 61 s": _with("assembly.dampers.release_fast_s", 61),
    "sustain on CC88": _with("assembly.pedals.sustain.controller", 88),
    "sustain on CC120": _with("assembly.pedals.sustain.controller", 120),
    "sostenuto on CC127": _with("assembly.pedals.sostenuto.controller", 127),
    "controller -1": _with("assembly.pedals.una_corda.controller", -1),
    "bite 1.5": _with("assembly.pedals.sustain.bite", 1.5),
    "width 2.5": _with("assembly.pedals.sustain.width", 2.5),
    "smoothing 2 s": _with("assembly.pedals.sustain.smoothing_s", 2),
    "sostenuto mode": _with("assembly.pedals.sostenuto.mode", "both"),
    "catch lift 0": _with("assembly.pedals.sostenuto.catch_lift", 0),
    "on_value 128": _with("assembly.pedals.sostenuto.on_value", 128),
    "on_value 0": _with("assembly.pedals.una_corda.on_value", 0),  # down for ever
    "sostenuto release velocity 128": _with("assembly.pedals.sostenuto.release_velocity", 128),
    "felt 0": _with("assembly.pedals.una_corda.felt_scale", 0),
    "felt 1.5": _with("assembly.pedals.una_corda.felt_scale", 1.5),
    "unknown pedal": _with("assembly.pedals.soft", {}),
    "thickness 0": _with("assembly.board.plate.thickness_m", 0),
    "negative poisson": _with("assembly.board.plate.poisson_xy", -0.1),
    "negative crown": _with("assembly.board.plate.crown_radius_m", -1),
    "negative loss": _with("assembly.board.plate.loss_factor", -0.01),
    "unknown plate field": _with("assembly.board.plate.mass_kg", 1),
    "first treble note 22": _with("assembly.board.bridges.first_treble_note", 22),
    "first treble note 108": _with("assembly.board.bridges.first_treble_note", 108),
    "no bass segments": _with("assembly.board.bridges.bass_segments", 0),
    "16 treble segments": _with("assembly.board.bridges.treble_segments", 16),
    "string_dir of 1": _with("assembly.board.bridges.string_dir", [1]),
    "string_dir of 3": _with("assembly.board.bridges.string_dir", [1, 0, 0]),
    "string_dir text": _with("assembly.board.bridges.string_dir", ["1", 0]),
    "no mics": _with("assembly.mics", []),
    "five mics": _with("assembly.mics", [{}] * 5),
    "mic in the plane": _with("assembly.mics", [{"z_m": 0}]),
    "mic in the plane, float": _with("assembly.mics", [{"z_m": 0.0}]),
    "unknown mic field": _with("assembly.mics", [{"x_m": 1}]),
    "mics not an array": _with("assembly.mics", {"z_m": 1}),
    "case modes 0": _with("assembly.case.modes", 0),
    "case level 13": _with("assembly.case.level_db", 13),
    "case enabled text": _with("assembly.case.enabled", "yes"),
    "fdn seed -1": _with("assembly.fdn.seed", -1),
    "fdn seed 2^53": _with("assembly.fdn.seed", 2**53),
    "fdn level -61": _with("assembly.fdn.level_db", -61),
    "sleep enabled 1": _with("assembly.sleep.enabled", 1),
    "board not an object": _with("assembly.board", [1]),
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


@pytest.mark.parametrize(
    "name,path",
    [
        ("sustain on CC88", r"\$\.assembly\.pedals\.sustain\.controller"),
        ("mic in the plane", r"\$\.assembly\.mics\[0\]\.z_m"),
        ("override key 060", r"\$\.assembly\.keys\.overrides"),
        ("overrides 60 and 60 newline", r"\$\.assembly\.keys\.overrides"),
        ("thickness 0", r"\$\.assembly\.board\.plate\.thickness_m"),
        ("control without value", r"\$\.events\[0\]"),
        ("v1 channel", r"\$\.events\[0\]"),
    ],
)
def test_the_hand_validation_names_the_field(name: str, path: str) -> None:
    with pytest.raises(S.SceneError, match=rf"^{path}: "):
        S.validate_scene_basic(BAD[name])


def test_the_note_key_pattern_finds_the_88_keys_only() -> None:
    """re.search, as python-jsonschema applies a pattern, finds the 88 note keys and no other
    text: not a key with a newline after it, which "$" alone lets through in Python's re (it
    also matches before a final newline; ECMA-262's does not), nor a leading zero or sign."""
    keys = {str(n) for n in range(P.NOTE_RANGE[0], P.NOTE_RANGE[1] + 1)}
    assert len(keys) == 88
    texts = {str(n) for n in range(-1, 1000)} | {
        t for k in keys for t in (k + "\n", "\n" + k, k + "\r", "0" + k, "+" + k, k + " ")
    }
    assert {t for t in texts if re.search(P.NOTE_KEY_PATTERN, t)} == keys


# Texts int() reads as 60, besides "60" (the last is Arabic-Indic six and zero). "60\n" passed
# both validators and replaced the "60" override when piano_config turned keys into notes.
SPELLINGS_OF_60 = ("60\n", "60\r", " 60", "60 ", "\t60", "+60", "6_0", "\u0666\u0660")


@pytest.mark.parametrize("key", SPELLINGS_OF_60, ids=ascii)
def test_only_the_notes_own_key_names_it(key: str) -> None:
    """Both validators and piano_config refuse another text int() reads as 60 next to "60",
    and resolving such keys unchecked refuses too: no key can replace another's override."""
    assert int(key) == 60
    overrides = {"60": {"unison": 1}, key: {"unison": 3}}
    scene = _with("assembly.keys.overrides", overrides)
    with pytest.raises(S.SceneError, match=r"^\$\.assembly\.keys\.overrides: key .+ is not a"):
        S.validate_scene_basic(scene)
    with pytest.raises(S.SceneError, match="is not a note of the keyboard"):
        P.piano_config(scene["assembly"])
    with pytest.raises(S.SceneError, match="is not a note of the keyboard"):
        P.KEYS.fields["overrides"].resolve(overrides)
    jsonschema = pytest.importorskip("jsonschema")
    with pytest.raises(jsonschema.ValidationError):
        jsonschema.validate(scene, S.load_schema())
