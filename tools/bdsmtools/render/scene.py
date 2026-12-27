"""Scene files: load, validate against the scene schema, merge events.

The schema ships inside this package (``bdsmtools/render/scene.schema.json``, read with
importlib.resources), so validation works the same from an installed wheel and from a
source checkout. ``scenes/schema/scene.schema.json`` is a byte-identical copy for people
and editors; tests/python/test_scene.py checks that the two agree.

jsonschema is a dev dependency. Without it, :func:`validate_scene_basic` checks by hand
every field the engine relies on, with the same limits as the schema (the tests run both
on the same good and bad scenes).

Versions (the scene's ``schema`` field):

- ``bdsm-scene/1``: the silence and string_key assemblies; events note_on, note_off and strike.
  Frozen: a bdsm-scene/1 scene validates and renders as it always has.
- ``bdsm-scene/2`` (ADR-0002 step I4) adds the piano assembly (piano_scene.py), ``control``
  events (MIDI control changes: pedals, the CC88 velocity prefix, CC120-127 and any other
  controller) and a ``channel`` (0-15) on events. Control events need a piano; a piano's
  note events name their note, and it takes no strike (a hammer speed has no MIDI message).
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass
from importlib import resources
from pathlib import Path
from typing import Any

from .midi import CONTROL, NOTE_OFF, NOTE_ON, RELEASE_VELOCITY_DEFAULT, MidiFile

SCHEMA_V1 = "bdsm-scene/1"
SCHEMA_IDS = (SCHEMA_V1, "bdsm-scene/2")  # every version the schema accepts, oldest first
SCHEMA_ID = SCHEMA_IDS[-1]  # the current version, for new scenes
SCHEMA_RESOURCE = "scene.schema.json"

# Limits the engine relies on, mirrored from the schema (tests check that they agree).
NOTE_RANGE = (21, 108)  # A0 ... C8
UNISON_RANGE = (1, 3)  # StringKeySpec::kMaxUnison
UNISON_DEFAULT = 1  # strings per key when a scene gives no unison (the schema's default)
SUBSTEPS_RANGE = (0, 16)  # a string_key's: 0 is the host rate, 16 SubstepGroup::kMaxSubsteps
MIDI_RANGE = (0, 127)
CHANNELS_RANGE = (1, 2)
# Strings keep modes below 0.45 fs: 0.45 fs must stay above the highest table
# fundamental (C8, about 4.2 kHz) or the key has no mode to keep and cannot build.
FS_RANGE_HZ = (22050, 384000)
# The fastest strike speed_mps the key takes (HammerSpec::kMaxSpeedMps). The validators name
# the event field of a faster one, which the key would only refuse at render time.
SPEED_MAX_MPS = 100.0
ASSEMBLY_TYPES = ("silence", "string_key", "piano")
ASSEMBLY_TYPES_V1 = ("silence", "string_key")
EVENT_TYPES = ("note_on", "note_off", "strike", "control")
EVENT_TYPES_NO_PIANO = ("note_on", "note_off", "strike")  # silence and string_key scenes
PIANO_EVENT_TYPES = ("note_on", "note_off", "control")
EVENT_FIELDS_V1 = ("time_s", "type", "note", "velocity", "speed_mps")
EVENT_FIELDS = (*EVENT_FIELDS_V1, "channel", "controller", "value")
CHANNEL_RANGE = (0, 15)  # MIDI channels 1-16; every channel plays the one keyboard (omni)
PRECISIONS = ("float", "double")
# assembly.coupling: the StringKeySpec fields without a scene field of their own (board
# coupling, pickup, unison detuning), and nothing else. fs, unison, midi_note, output_gain,
# strings, hammer and board have their own scene fields; set through coupling they bypassed
# the schema (a coupling.fs made the key run at another rate than the WAV). JSON type of
# each; the core checks the ranges.
COUPLING_FIELDS: dict[str, str] = {
    "horizontal_admittance_factor": "number",
    "polarization_detune_cents": "number",
    "pickup_position": "number",
    "attach_to_board": "boolean",
    "detune_cents": "array of 3 numbers",  # one per unison string, as StringKeySpec has
}


class SceneError(ValueError):
    """The scene is invalid: it does not match the schema, or the engine rejects one of
    its values (a parameter override, or a key the core cannot build)."""


def load_schema() -> dict[str, Any]:
    """The scene JSON Schema shipped with the package."""
    text = resources.files("bdsmtools.render").joinpath(SCHEMA_RESOURCE).read_text(encoding="utf-8")
    return json.loads(text)


def validate_scene(scene: dict[str, Any]) -> None:
    """Validate with jsonschema against the packaged schema when jsonschema is installed,
    else with :func:`validate_scene_basic`. Raises SceneError."""
    try:
        import jsonschema
    except ImportError:
        validate_scene_basic(scene)
        return
    try:
        jsonschema.validate(scene, load_schema())
    except jsonschema.ValidationError as e:
        raise SceneError(f"{e.json_path}: {e.message}") from e


# --------------------------------------------------------------------------- by hand


def _fail(path: str, message: str) -> None:
    raise SceneError(f"{path}: {message}")


def _is_int(v: Any) -> bool:  # JSON Schema "integer": 3 and 3.0, not true/false
    return (isinstance(v, int) and not isinstance(v, bool)) or (
        isinstance(v, float) and v.is_integer()
    )


def _is_number(v: Any) -> bool:
    """A finite JSON number that fits a double (an int past the double range is not one:
    math.isfinite raised OverflowError on it)."""
    if not isinstance(v, int | float) or isinstance(v, bool):
        return False
    try:
        return math.isfinite(v)
    except OverflowError:
        return False


def _object(
    value: Any, path: str, required: tuple[str, ...], allowed: tuple[str, ...] | None
) -> dict[str, Any]:
    if not isinstance(value, dict):
        _fail(path, "must be an object")
    for name in required:
        if name not in value:
            _fail(path, f"'{name}' is required")
    if allowed is not None:
        extra = sorted(set(value) - set(allowed))
        if extra:
            _fail(path, f"unknown field(s) {extra}")
    return value


def _int(obj: dict[str, Any], name: str, path: str, lo: int, hi: int) -> None:
    if name in obj and not (_is_int(obj[name]) and lo <= obj[name] <= hi):
        _fail(f"{path}.{name}", f"must be an integer in {lo}..{hi}, got {obj[name]!r}")


def _number(
    obj: dict[str, Any],
    name: str,
    path: str,
    minimum: float,
    exclusive: bool = False,
    maximum: float | None = None,
) -> None:
    if name not in obj:
        return
    v = obj[name]
    if (
        not _is_number(v)
        or v < minimum
        or (exclusive and v == minimum)
        or (maximum is not None and v > maximum)
    ):
        bound = f"> {minimum}" if exclusive else f">= {minimum}"
        if maximum is not None:
            bound += f" and <= {maximum}"
        _fail(f"{path}.{name}", f"must be a finite number {bound}, got {v!r}")


def _enum(obj: dict[str, Any], name: str, path: str, values: tuple[str, ...]) -> None:
    if name in obj and obj[name] not in values:
        _fail(f"{path}.{name}", f"must be one of {list(values)}, got {obj[name]!r}")


def _coupling(value: Any, path: str) -> None:
    """assembly.coupling: only COUPLING_FIELDS, each of its JSON type."""
    coupling = _object(value, path, required=(), allowed=tuple(COUPLING_FIELDS))
    for name, v in coupling.items():
        kind = COUPLING_FIELDS[name]
        if kind == "boolean":
            ok = isinstance(v, bool)
        elif kind == "number":
            ok = _is_number(v)
        else:  # array of 3 numbers
            ok = isinstance(v, list) and len(v) == 3 and all(_is_number(x) for x in v)
        if not ok:
            _fail(f"{path}.{name}", f"expected {kind}, got {v!r}")


def validate_scene_basic(scene: Any) -> None:
    """Check by hand, without jsonschema, the structure and every field the engine relies
    on: note range, unison, sample rate, event fields, the piano's fields. Same limits as
    the schema."""
    top = _object(
        scene,
        "$",
        required=("schema", "name", "assembly"),
        allowed=("schema", "name", "description", "assembly", "events", "render"),
    )
    if top["schema"] not in SCHEMA_IDS:
        _fail("$.schema", f"must be one of {list(SCHEMA_IDS)}, got {top['schema']!r}")
    v1 = top["schema"] == SCHEMA_V1
    if not isinstance(top["name"], str) or not top["name"]:
        _fail("$.name", "must be a non-empty string")
    if "description" in top and not isinstance(top["description"], str):
        _fail("$.description", "must be a string")

    asm = _object(top["assembly"], "$.assembly", required=("type",), allowed=None)
    _enum(asm, "type", "$.assembly", ASSEMBLY_TYPES_V1 if v1 else ASSEMBLY_TYPES)
    if asm["type"] == "string_key":
        groups = ("string", "hammer", "board", "coupling")
        fields = ("type", "note", "unison", "precision", "output_gain", "substeps", *groups)
        _object(asm, "$.assembly", required=("note",), allowed=fields)
        _int(asm, "note", "$.assembly", *NOTE_RANGE)
        _int(asm, "unison", "$.assembly", *UNISON_RANGE)
        _int(asm, "substeps", "$.assembly", *SUBSTEPS_RANGE)
        _enum(asm, "precision", "$.assembly", PRECISIONS)
        _number(asm, "output_gain", "$.assembly", 0.0, exclusive=True)
        for group in groups:
            if group in asm and not isinstance(asm[group], dict):
                _fail(f"$.assembly.{group}", "must be an object")
        if "coupling" in asm:
            _coupling(asm["coupling"], "$.assembly.coupling")
    elif asm["type"] == "piano":
        from .piano_scene import check_piano_assembly  # piano_scene imports this module

        check_piano_assembly(asm, "$.assembly")
    piano = asm["type"] == "piano"

    events = top.get("events", [])
    if not isinstance(events, list):
        _fail("$.events", "must be an array")
    for i, item in enumerate(events):
        path = f"$.events[{i}]"
        ev = _object(
            item,
            path,
            required=("time_s", "type"),
            allowed=EVENT_FIELDS_V1 if v1 else EVENT_FIELDS,
        )
        _number(ev, "time_s", path, 0.0)
        _enum(ev, "type", path, PIANO_EVENT_TYPES if piano else EVENT_TYPES_NO_PIANO)
        _int(ev, "note", path, *MIDI_RANGE)
        _int(ev, "velocity", path, *MIDI_RANGE)
        _number(ev, "speed_mps", path, 0.0, exclusive=True, maximum=SPEED_MAX_MPS)
        _int(ev, "channel", path, *CHANNEL_RANGE)
        _int(ev, "controller", path, *MIDI_RANGE)
        _int(ev, "value", path, *MIDI_RANGE)
        if ev["type"] == "strike" and "speed_mps" not in ev and ev.get("velocity", 0) < 1:
            _fail(path, "a strike needs speed_mps or a velocity of at least 1")
        if ev["type"] == "control":
            for name in ("controller", "value"):
                if name not in ev:
                    _fail(path, f"a control event needs '{name}'")
            for name in ("note", "velocity", "speed_mps"):
                if name in ev:
                    _fail(path, f"a control event takes no '{name}'")
        else:
            for name in ("controller", "value"):
                if name in ev:
                    _fail(path, f"only a control event takes '{name}'")
            if piano and "note" not in ev:
                _fail(path, "a piano's note event needs 'note'")
            if piano and "speed_mps" in ev:
                _fail(path, "a piano takes no speed_mps: a hammer speed has no MIDI message")
            if piano and ev["type"] == "note_on" and "velocity" not in ev:
                _fail(path, "a piano's note_on needs 'velocity' (0 is a release)")

    if "render" in top:
        render = _object(
            top["render"],
            "$.render",
            required=(),
            allowed=("duration_s", "tail_s", "channels", "fs"),
        )
        _number(render, "duration_s", "$.render", 0.0, exclusive=True)
        _number(render, "tail_s", "$.render", 0.0)
        _int(render, "channels", "$.render", *CHANNELS_RANGE)
        _int(render, "fs", "$.render", *FS_RANGE_HZ)


# --------------------------------------------------------------------------- events


@dataclass(frozen=True)
class SceneEvent:
    """One event: a MIDI 1.0 note or control message (with its channel), or a strike.

    note_on: velocity 1-127 strikes; velocity 0 is a release at release velocity 64 (the
    MIDI file reader reports one as a note_off with velocity 64). note_off: velocity is the
    release velocity. control: controller and value; its note and velocity are unused."""

    time_s: float
    kind: str  # "note_on", "note_off", "strike", "control"
    note: int = 60
    velocity: int = 0
    speed_mps: float | None = None
    channel: int = 0  # 0-15
    controller: int = 0
    value: int = 0


_FAR_FRAME = 2**62  # past any render: engine.MAX_FRAMES is 2**31 - 1


def frame_index(time_s: float, fs: float) -> int:
    """The frame an event at time_s lands on, round(time_s fs), saturated far past any
    render so that a huge time (1e305 s times fs overflows to inf) cannot raise."""
    x = time_s * fs
    return round(x) if x < _FAR_FRAME else _FAR_FRAME


def _unique_names(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    """An object's members as a dict. json.loads keeps the last of two with one name without a
    word, so a second block for a key would replace the first."""
    members = dict(pairs)
    if len(members) != len(pairs):
        names = [name for name, _ in pairs]
        twice = next(name for name in names if names.count(name) > 1)
        raise SceneError(f"{twice!r} stands twice in one object")
    return members


def _reject_constant(name: str) -> Any:
    raise SceneError(f"{name} is not a JSON number")


def _finite_float(text: str) -> float:
    value = float(text)
    if not math.isfinite(value):
        raise SceneError(f"{text} does not fit a double")
    return value


def _double_int(text: str) -> int:
    """An integer literal (json.loads hands each literal without a fraction or exponent
    here), kept as an int when a double can hold it. 1 followed by 400 zeros used to pass
    as a Python int: jsonschema took it as a number, and validate_scene_basic raised
    OverflowError on it."""
    shown = text if len(text) <= 24 else f"{text[:12]}...({len(text)} digits)"
    try:
        value = int(text)
        float(value)
    except (OverflowError, ValueError):  # ValueError: past int's digit limit for str
        raise SceneError(f"integer {shown} does not fit a double") from None
    return value


def load_scene(path: str | Path) -> dict[str, Any]:
    """Read and validate a scene file. Strict JSON: NaN, Infinity, numbers that overflow a double
    (float or integer literals) and a name that stands twice in one object are rejected while
    parsing, so neither validator ever sees them. Raises SceneError for text that is not such JSON,
    is nested too deeply to read, or does not match the schema, and OSError when the file cannot be
    read. A file that a piano names (a scale's) is read too, and its text stands in the scene that
    comes back, in place of its path from the scene's folder: SceneError when it cannot be."""
    raw = Path(path).read_bytes()
    try:
        text = raw.decode("utf-8")
        scene = json.loads(
            text,
            object_pairs_hook=_unique_names,
            parse_constant=_reject_constant,
            parse_float=_finite_float,
            parse_int=_double_int,
        )
        validate_scene(scene)
    except UnicodeDecodeError as e:
        raise SceneError(f"not UTF-8 text (byte {e.start}: {e.reason})") from None
    except json.JSONDecodeError as e:
        raise SceneError(f"not valid JSON: {e.msg} at line {e.lineno} column {e.colno}") from None
    except RecursionError:  # json and the validators recurse once per level of nesting
        raise SceneError("arrays or objects nested too deeply to read") from None
    if scene["assembly"]["type"] == "piano":
        from .piano_scene import with_file_texts  # piano_scene imports this module

        scene["assembly"] = with_file_texts(scene["assembly"], Path(path).parent)
    return scene


def scene_events(scene: dict[str, Any], midi: MidiFile | None = None) -> list[SceneEvent]:
    """Scripted scene events plus the MIDI file's notes and control changes, in time order.

    Events at one time keep the order they were given in: the scene's own as listed, then
    the file's in file order, as the engine applies the events of one sample in push order.
    So a CC88 prefix stays before the note message it belongs to (sorting note-offs first
    handed a note-off's prefix to the next note). Nothing is dropped here: the assembly
    decides what it plays (a string_key scene plays its own note and ignores control events;
    a piano ignores notes outside 21-108, see keyboard.py)."""
    default_note = int(scene["assembly"].get("note", 60))
    # A piano's note_off without a velocity releases at MIDI's default; a single key has no damper.
    piano = scene["assembly"]["type"] == "piano"
    default_velocity = {NOTE_OFF: RELEASE_VELOCITY_DEFAULT if piano else 0}
    events: list[SceneEvent] = []
    for ev in scene.get("events", []):
        if ev["type"] == "control":
            events.append(
                SceneEvent(
                    time_s=float(ev["time_s"]),
                    kind="control",
                    channel=int(ev.get("channel", 0)),
                    controller=int(ev["controller"]),
                    value=int(ev["value"]),
                )
            )
            continue
        events.append(
            SceneEvent(
                time_s=float(ev["time_s"]),
                kind=ev["type"],
                note=int(ev.get("note", default_note)),
                velocity=int(ev.get("velocity", default_velocity.get(ev["type"], 0))),
                speed_mps=ev.get("speed_mps"),
                channel=int(ev.get("channel", 0)),
            )
        )
    if midi is not None:
        for ev in midi.events:
            if ev.kind in (NOTE_ON, NOTE_OFF):
                events.append(
                    SceneEvent(ev.time_s, ev.kind, ev.data1, ev.data2, channel=ev.channel)
                )
            elif ev.kind == CONTROL:
                events.append(
                    SceneEvent(
                        ev.time_s,
                        "control",
                        channel=ev.channel,
                        controller=ev.data1,
                        value=ev.data2,
                    )
                )
    events.sort(key=lambda e: e.time_s)  # stable: events at one time keep the given order
    return events
