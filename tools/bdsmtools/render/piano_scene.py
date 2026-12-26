"""The piano assembly of a scene (bdsm-scene/2; ADR-0002 step I4): its fields, their limits and
defaults, in one table.

The table drives three things, so they cannot drift apart:

- :func:`check_piano_assembly`, the hand validation :func:`scene.validate_scene_basic` runs
  without jsonschema (the same limits as the schema);
- :func:`piano_assembly_schema`, the JSON Schema fragment the packaged schema must hold
  (tests/python/test_piano_scene.py compares them, descriptions aside);
- :func:`piano_config`, the assembly with every default filled in, plus the checks across
  fields that a JSON Schema cannot state (each names its field).

Every block is optional. The defaults are those of the C++ specs the piano is built from:
``BoardStandinSpec`` and ``OrthotropicPlateSpec`` (board, mics), ``piano_control_spec``,
``ControlParams``, ``TouchCurve``, ``ReleaseRamp`` and ``LiftCurve`` (dampers, pedals,
touch), the host parameter table ``bdsm/engine/piano_params.hpp`` (levels, una corda felt),
and ADR-0002's placeholders (case B20, FDN B21). Ranges are the C++ validity checks where
one exists. The engine checks again when it builds the piano (piano.py), which is also where
each field here is written into the C++ spec: a field added to this table must be added there.
"""

from __future__ import annotations

import math
import re
from dataclasses import dataclass
from typing import Any

from .scene import NOTE_RANGE, SceneError, _fail, _is_int, _is_number

# --------------------------------------------------------------------------- field kinds


class Field:
    """One scene field: its JSON Schema, its hand check and its default."""

    def schema(self) -> dict[str, Any]:
        raise NotImplementedError

    def check(self, value: Any, path: str) -> None:
        raise NotImplementedError

    def resolve(self, value: Any) -> Any:
        """value (None when absent) with the defaults filled in; None for an absent field
        without a default."""
        raise NotImplementedError


def _bound_text(lo: float | None, lo_exclusive: bool, hi: float | None) -> str:
    parts = []
    if lo is not None:
        parts.append(f"> {lo}" if lo_exclusive else f">= {lo}")
    if hi is not None:
        parts.append(f"<= {hi}")
    return " and ".join(parts)


@dataclass(frozen=True)
class Number(Field):
    """A finite number; minimum or exclusive_minimum, maximum, not_zero as the schema states."""

    default: float | None
    minimum: float | None = None
    exclusive_minimum: float | None = None
    maximum: float | None = None
    not_zero: bool = False

    def schema(self) -> dict[str, Any]:
        s: dict[str, Any] = {"type": "number"}
        if self.minimum is not None:
            s["minimum"] = self.minimum
        if self.exclusive_minimum is not None:
            s["exclusiveMinimum"] = self.exclusive_minimum
        if self.maximum is not None:
            s["maximum"] = self.maximum
        if self.not_zero:
            s["not"] = {"const": 0}
        if self.default is not None:
            s["default"] = self.default
        return s

    def check(self, value: Any, path: str) -> None:
        lo = self.exclusive_minimum if self.exclusive_minimum is not None else self.minimum
        exclusive = self.exclusive_minimum is not None
        ok = _is_number(value)
        if ok and lo is not None:
            ok = value > lo if exclusive else value >= lo
        if ok and self.maximum is not None:
            ok = value <= self.maximum
        if not ok:
            bound = _bound_text(lo, exclusive, self.maximum)
            _fail(path, f"must be a finite number{' ' + bound if bound else ''}, got {value!r}")
        if self.not_zero and value == 0:
            _fail(path, f"must not be 0, got {value!r}")

    def resolve(self, value: Any) -> Any:
        return float(value) if value is not None else self.default


@dataclass(frozen=True)
class Integer(Field):
    """An integer in minimum..maximum, other than the values in exclude."""

    default: int | None
    minimum: int
    maximum: int
    exclude: tuple[int, ...] = ()

    def schema(self) -> dict[str, Any]:
        s: dict[str, Any] = {"type": "integer", "minimum": self.minimum, "maximum": self.maximum}
        if len(self.exclude) == 1:
            s["not"] = {"const": self.exclude[0]}
        elif self.exclude:
            s["not"] = {"enum": list(self.exclude)}
        if self.default is not None:
            s["default"] = self.default
        return s

    def check(self, value: Any, path: str) -> None:
        if not (_is_int(value) and self.minimum <= value <= self.maximum):
            _fail(path, f"must be an integer in {self.minimum}..{self.maximum}, got {value!r}")
        if value in self.exclude:
            _fail(path, f"must not be {int(value)} (reserved), got {value!r}")

    def resolve(self, value: Any) -> Any:
        return int(value) if value is not None else self.default


@dataclass(frozen=True)
class Boolean(Field):
    default: bool

    def schema(self) -> dict[str, Any]:
        return {"type": "boolean", "default": self.default}

    def check(self, value: Any, path: str) -> None:
        if not isinstance(value, bool):
            _fail(path, f"must be true or false, got {value!r}")

    def resolve(self, value: Any) -> Any:
        return value if value is not None else self.default


@dataclass(frozen=True)
class Choice(Field):
    default: str
    values: tuple[str, ...]

    def schema(self) -> dict[str, Any]:
        return {"enum": list(self.values), "default": self.default}

    def check(self, value: Any, path: str) -> None:
        if value not in self.values:
            _fail(path, f"must be one of {list(self.values)}, got {value!r}")

    def resolve(self, value: Any) -> Any:
        return value if value is not None else self.default


@dataclass(frozen=True)
class Overrides(Field):
    """Free-form overrides of a bdsmcore spec (StringSpec, HammerSpec), as string_key scenes
    have them: the engine checks the names and types when it builds the keys."""

    def schema(self) -> dict[str, Any]:
        return {"type": "object"}

    def check(self, value: Any, path: str) -> None:
        if not isinstance(value, dict):
            _fail(path, "must be an object")

    def resolve(self, value: Any) -> Any:
        return dict(value) if value is not None else {}


@dataclass(frozen=True)
class NumberArray(Field):
    """Exactly length finite numbers, each in minimum..maximum where those are given."""

    default: tuple[float, ...] | None
    length: int
    minimum: float | None = None
    maximum: float | None = None

    def schema(self) -> dict[str, Any]:
        item: dict[str, Any] = {"type": "number"}
        if self.minimum is not None:
            item["minimum"] = self.minimum
        if self.maximum is not None:
            item["maximum"] = self.maximum
        s: dict[str, Any] = {
            "type": "array",
            "items": item,
            "minItems": self.length,
            "maxItems": self.length,
        }
        if self.default is not None:
            s["default"] = list(self.default)
        return s

    def _in_range(self, v: Any) -> bool:
        return (
            _is_number(v)
            and (self.minimum is None or v >= self.minimum)
            and (self.maximum is None or v <= self.maximum)
        )

    def check(self, value: Any, path: str) -> None:
        if not (
            isinstance(value, list)
            and len(value) == self.length
            and all(self._in_range(v) for v in value)
        ):
            bound = _bound_text(self.minimum, False, self.maximum)
            _fail(
                path,
                f"must be an array of {self.length} finite numbers{' ' + bound if bound else ''}, "
                f"got {value!r}",
            )

    def resolve(self, value: Any) -> Any:
        if value is not None:
            return [float(v) for v in value]
        return list(self.default) if self.default is not None else None


UNISON_TABLE = "table"


@dataclass(frozen=True)
class Unison(Field):
    """Strings per key for every key: "table" (the model's 1-3, for grand_211 1 below F1, 2 below
    F2, 3 above) or one count, 1-3."""

    def schema(self) -> dict[str, Any]:
        return {
            "oneOf": [{"const": UNISON_TABLE}, {"type": "integer", "minimum": 1, "maximum": 3}],
            "default": UNISON_TABLE,
        }

    def check(self, value: Any, path: str) -> None:
        if value != UNISON_TABLE and not (_is_int(value) and 1 <= value <= 3):
            _fail(path, f"must be {UNISON_TABLE!r} or an integer in 1..3, got {value!r}")

    def resolve(self, value: Any) -> Any:
        if value is None or value == UNISON_TABLE:
            return UNISON_TABLE
        return int(value)


@dataclass(frozen=True)
class Block(Field):
    """An object of named fields, nothing else."""

    fields: dict[str, Field]

    def schema(self) -> dict[str, Any]:
        return {
            "type": "object",
            "additionalProperties": False,
            "properties": {name: f.schema() for name, f in self.fields.items()},
        }

    def check(self, value: Any, path: str) -> None:
        if not isinstance(value, dict):
            _fail(path, "must be an object")
        extra = sorted(set(value) - set(self.fields))
        if extra:
            _fail(path, f"unknown field(s) {extra}")
        for name, f in self.fields.items():
            if name in value:
                f.check(value[name], f"{path}.{name}")

    def resolve(self, value: Any) -> Any:
        value = value if value is not None else {}
        out = {}
        for name, f in self.fields.items():
            v = f.resolve(value.get(name))
            if v is not None:
                out[name] = v
        return out

    def defaults(self) -> dict[str, Any]:
        return self.resolve(None)


@dataclass(frozen=True)
class BlockArray(Field):
    """min_items to max_items objects of one block."""

    item: Block
    min_items: int
    max_items: int
    default: tuple[dict[str, Any], ...]

    def schema(self) -> dict[str, Any]:
        return {
            "type": "array",
            "minItems": self.min_items,
            "maxItems": self.max_items,
            "items": self.item.schema(),
            "default": [dict(d) for d in self.default],
        }

    def check(self, value: Any, path: str) -> None:
        if not (isinstance(value, list) and self.min_items <= len(value) <= self.max_items):
            _fail(path, f"must be an array of {self.min_items} to {self.max_items} objects")
        for i, v in enumerate(value):
            self.item.check(v, f"{path}[{i}]")

    def resolve(self, value: Any) -> Any:
        items = value if value is not None else self.default
        return [self.item.resolve(v) for v in items]


# Object keys naming the notes of the keyboard, 21..108, without leading zeros. A schema
# pattern is ECMA-262, where "$" matches only at the end of the text; in Python's re, which
# python-jsonschema searches with, "$" also matches before a final newline, so "60\n" would
# pass. The lookahead (?!\n) after "$" ends the key in both. The pattern holds the newline
# character itself, as the schema's JSON string "\n" does.
NOTE_KEY_PATTERN = "^(2[1-9]|[3-9][0-9]|10[0-8])$(?!\n)"
assert NOTE_RANGE == (21, 108), "NOTE_KEY_PATTERN spells out 21..108"
_NOTE_KEY = re.compile(NOTE_KEY_PATTERN)


def _note_of_key(key: Any) -> int | None:
    """The note an override's key names, else None. A note has one key, its decimal text
    "60": int() also reads "60\\n", " 60", "+60" and "6_0" as 60, so a second key for one note
    would replace the first one's block."""
    if isinstance(key, str) and _NOTE_KEY.fullmatch(key):
        return int(key)
    return None


@dataclass(frozen=True)
class KeyMap(Field):
    """Per-key blocks keyed by MIDI note ("60"), each for a key of the keyboard."""

    item: Block

    def schema(self) -> dict[str, Any]:
        return {
            "type": "object",
            "propertyNames": {"pattern": NOTE_KEY_PATTERN},
            "additionalProperties": self.item.schema(),
        }

    def check(self, value: Any, path: str) -> None:
        if not isinstance(value, dict):
            _fail(path, "must be an object")
        for key, v in value.items():
            if _note_of_key(key) is None:
                _fail(path, f"key {key!r} is not a note of the keyboard (21..108)")
            self.item.check(v, f"{path}.{key}")

    def resolve(self, value: Any) -> Any:
        """The blocks keyed by int note, in note order. Refuses the keys check() refuses
        rather than reading them with int(), which gives "60" and "60\\n" one note."""
        blocks: dict[int, Any] = {}
        for key, v in (value if value is not None else {}).items():
            note = _note_of_key(key)
            if note is None:
                raise SceneError(f"key {key!r} is not a note of the keyboard (21..108)")
            blocks[note] = self.item.resolve(v)
        return {note: blocks[note] for note in sorted(blocks)}


# --------------------------------------------------------------------------- the table

LEVEL_DB = (-60.0, 12.0)  # mix levels and output gain: the host parameters' range
MAX_SEGMENTS = 16  # BridgeLayoutSpec::kMaxSegments (two ports each, ModalBank kMaxPorts 32)
MAX_MICS = 4  # BoardStandinSpec::kMaxMics
MAX_CASE_MODES = 256  # CaseBankSpec::kMaxModes
MAX_HAMMER_GAP_M = 5e-3  # PianoKeySpec::kMaxHammerGapM
STRING_DIR_TOLERANCE = 1e-9  # |s|^2 within this of 1 (board_standin.cpp validate)


def _controller(default: int) -> Integer:
    """A pedal's MIDI controller: not 88 (the velocity prefix) or 120-127 (channel mode
    messages), which the decoder handles itself (midi_cc::reserved)."""
    return Integer(default, 0, 119, exclude=(88,))


def _level(default: float) -> Number:
    return Number(default, minimum=LEVEL_DB[0], maximum=LEVEL_DB[1])


PLATE = Block(
    {
        "length_x_m": Number(2.1, exclusive_minimum=0),
        "width_y_m": Number(1.45, exclusive_minimum=0),
        "thickness_m": Number(0.009, exclusive_minimum=0),
        "density_kg_m3": Number(430.0, exclusive_minimum=0),
        "youngs_x_pa": Number(77.0e9, exclusive_minimum=0),
        "youngs_y_pa": Number(5.6e9, exclusive_minimum=0),
        "shear_xy_pa": Number(4.9e9, exclusive_minimum=0),
        "poisson_xy": Number(0.37, minimum=0),
        "rib_stiffness_factor": Number(10.0, exclusive_minimum=0),
        "rib_mass_factor": Number(1.3, exclusive_minimum=0),
        "crown_radius_m": Number(20.0, minimum=0),
        "crown_modulus_pa": Number(11.0e9, exclusive_minimum=0),
        "loss_factor": Number(0.02, minimum=0),
        "max_freq_hz": Number(1500.0, exclusive_minimum=0),
    }
)

BRIDGES = Block(
    {
        # No default: the model's own, where its wound strings end (41, F2, for grand_211).
        "first_treble_note": Integer(None, NOTE_RANGE[0] + 2, NOTE_RANGE[1] - 1),
        "bass_segments": Integer(6, 1, MAX_SEGMENTS - 1),
        "treble_segments": Integer(10, 1, MAX_SEGMENTS - 1),
        "margin_m": Number(0.15, minimum=0),
        "bass_lever_m": Number(0.0545, minimum=0),
        "treble_lever_m": Number(0.0295, minimum=0),
        "rocking_scale": Number(1.0, minimum=0),
        "string_dir": NumberArray((1.0, 0.0), 2),
    }
)

# "standin": the simple board, 81 modes up to 1.5 kHz and elements and the network above them, the
# strings of a stretch of bridge on one segment. "full": computed beforehand, every mode up to
# 21.6 kHz, a place for each string. "live": ADR-0012's, made from the full one's table: its modes
# up to 10 kHz and a few broad ones for each key above.
BOARD_MODELS = ("standin", "live", "full")

# What a "full" board is computed of, and with it the "live" one. "own": the piano's own soundboard
# with ribs, bridges and crown, by finite elements, from the numbers of its model in
# bdsmtools/body/pianos (ADR-0010). "plate": ADR-0004's, a plate with two bridges glued on, whose
# sizes board.plate and board.bridges give. The simple board is always the plate.
BOARD_BODIES = ("own", "plate")

BOARD = Block(
    {
        "model": Choice("standin", BOARD_MODELS),
        "body": Choice("own", BOARD_BODIES),
        "plate": PLATE,
        "bridges": BRIDGES,
        "air_density_kg_m3": Number(1.204, exclusive_minimum=0),
        "sound_speed_m_s": Number(343.0, exclusive_minimum=0),
    }
)

MIC = Block(
    {
        "dx_m": Number(0.0),
        "dy_m": Number(0.0),
        "z_m": Number(2.5, not_zero=True),
    }
)

MICS = BlockArray(
    MIC,
    1,
    MAX_MICS,
    ({"dx_m": 0.35, "dy_m": -0.40, "z_m": 2.5}, {"dx_m": 0.05, "dy_m": 0.45, "z_m": 2.5}),
)


def _hammer_gaps(default: tuple[float, ...] | None) -> NumberArray:
    """How much farther [m] each string of a unison hangs from the hammer than one of gap 0."""
    return NumberArray(default, 3, minimum=0, maximum=MAX_HAMMER_GAP_M)


KEY = Block(
    {
        "unison": Integer(None, 1, 3),
        "detune_cents": NumberArray(None, 3),
        "string": Overrides(),
        "hammer": Overrides(),
        "hammer_gap_m": _hammer_gaps(None),
    }
)

KEYS = Block(
    {
        "unison": Unison(),
        "unison_detuning_cents": Number(1.39, minimum=0, maximum=3.0),  # kUnisonDetuningCents
        "string": Overrides(),
        "hammer": Overrides(),
        "hammer_gap_m": _hammer_gaps((0.0, 0.0, 0.0)),
        "overrides": KeyMap(KEY),
    }
)

TOUCH = Block(
    {
        "gamma": Number(1.0, exclusive_minimum=0),
        "v_min_mps": Number(0.5, exclusive_minimum=0, maximum=100.0),
        "v_max_mps": Number(6.0, exclusive_minimum=0, maximum=100.0),
    }
)

DAMPERS = Block(
    {
        # The keys up to this note lift a damper each; the top 19 (90-108) have none (B14).
        # NOTE_RANGE[0] - 1 (20): no dampers.
        "highest_damped_note": Integer(89, NOTE_RANGE[0] - 1, NOTE_RANGE[1]),
        "strength_scale": Number(1.0, minimum=0, maximum=4.0),
        "release_slow_s": Number(0.100, exclusive_minimum=0, maximum=60.0),
        "release_fast_s": Number(0.030, exclusive_minimum=0, maximum=60.0),
    }
)

SOSTENUTO_MODES = ("mechanical", "keys_down")

PEDALS = Block(
    {
        "sustain": Block(
            {
                "controller": _controller(64),
                "bite": Number(0.5, minimum=0, maximum=1.0),
                "width": Number(0.25, minimum=0, maximum=2.0),
                "smoothing_s": Number(0.010, minimum=0, maximum=1.0),
            }
        ),
        "sostenuto": Block(
            {
                "controller": _controller(66),
                "on_value": Integer(64, 1, 127),
                "mode": Choice("mechanical", SOSTENUTO_MODES),
                "catch_lift": Number(0.5, exclusive_minimum=0, maximum=1.0),
                "release_velocity": Integer(64, 0, 127),
            }
        ),
        "una_corda": Block(
            {
                "controller": _controller(67),
                "on_value": Integer(64, 1, 127),
                "felt_scale": Number(0.6, exclusive_minimum=0, maximum=1.0),
            }
        ),
    }
)

CASE = Block(
    {
        "enabled": Boolean(True),
        "level_db": _level(0.0),
        "modes": Integer(64, 1, MAX_CASE_MODES),
        "min_freq_hz": Number(80.0, exclusive_minimum=0),
        "max_freq_hz": Number(4000.0, exclusive_minimum=0),
        "loss_factor_min": Number(0.02, exclusive_minimum=0, maximum=1.0),
        "loss_factor_max": Number(0.05, exclusive_minimum=0, maximum=1.0),
        "action_ratio": Number(5.0, exclusive_minimum=0),
        "key_bottoming": Boolean(True),
        "hammer_return": Boolean(True),
        "pedal_lyre": Boolean(True),
    }
)

FDN = Block(
    {
        "enabled": Boolean(True),
        "level_db": _level(0.0),
        "seed": Integer(1, 0, 2**53 - 1),
    }
)

SLEEP = Block({"enabled": Boolean(True)})

# The pianos whose strings and hammers the engine has (bdsmcore.PianoModel's names). Every other
# field of a scene is written over the one that it names.
MODELS = ("grand_211",)

PIANO = Block(
    {
        "model": Choice("grand_211", MODELS),
        "precision": Choice("double", ("float", "double")),
        "output_gain_db": _level(0.0),
        "keys": KEYS,
        "touch": TOUCH,
        "dampers": DAMPERS,
        "pedals": PEDALS,
        "board": BOARD,
        "mics": MICS,
        "case": CASE,
        "fdn": FDN,
        "sleep": SLEEP,
    }
)


# --------------------------------------------------------------------------- entry points


def piano_assembly_schema() -> dict[str, Any]:
    """The JSON Schema the packaged schema applies to a piano assembly (its ``then``),
    without descriptions."""
    s = PIANO.schema()
    s.pop("type")
    s["properties"] = {"type": True, **s["properties"]}
    return s


def check_piano_assembly(assembly: Any, path: str = "$.assembly") -> None:
    """Hand validation of a piano assembly: the schema's limits. Raises SceneError."""
    if not isinstance(assembly, dict):
        _fail(path, "must be an object")
    PIANO.check({k: v for k, v in assembly.items() if k != "type"}, path)


def piano_config(assembly: dict[str, Any]) -> dict[str, Any]:
    """The assembly with every default filled in: every block and field present, the
    per-key overrides keyed by int note. Runs the hand checks, then the checks across fields
    a JSON Schema cannot state, each naming its field. Raises SceneError."""
    if assembly.get("type") != "piano":
        raise SceneError(f"$.assembly.type: expected 'piano', got {assembly.get('type')!r}")
    check_piano_assembly(assembly)
    cfg = PIANO.resolve({k: v for k, v in assembly.items() if k != "type"})
    _check_across_fields(cfg)
    if cfg["board"]["model"] != "standin":
        _check_computed_board(assembly, cfg["board"]["body"])
        cfg["fdn"]["enabled"] = False  # the board has those modes itself
    return {"type": "piano", **cfg}


def piano_defaults() -> dict[str, Any]:
    """The default piano: piano_config of an assembly with no fields but its type."""
    return piano_config({"type": "piano"})


#: What only the simple board has, by its path in the assembly: of no meaning for a computed board.
STANDIN_ONLY = (
    ("board", "plate", "max_freq_hz"),
    ("board", "bridges", "bass_segments"),
    ("board", "bridges", "treble_segments"),
    ("board", "bridges", "bass_lever_m"),
    ("board", "bridges", "treble_lever_m"),
    ("board", "bridges", "rocking_scale"),
    ("fdn", "level_db"),
    ("fdn", "seed"),
)


#: What the piano's own soundboard has in the numbers of its model: a scene can't give it.
PLATE_ONLY = (
    ("board", "plate"),
    ("board", "bridges"),
    ("board", "air_density_kg_m3"),
    ("board", "sound_speed_m_s"),
    ("mics",),  # the table has how each mode is heard at the default places
)


def _check_computed_board(assembly: dict[str, Any], body: str) -> None:
    """Refuses, by its name, a field of the scene that a full or a live board of this body
    (BOARD_BODIES) would leave without effect."""

    def refuse(fields: tuple[tuple[str, ...], ...], why: str) -> None:
        """Raises for the first of these that the scene has."""
        for path in fields:
            at: Any = assembly
            for name in path:
                at = at.get(name) if isinstance(at, dict) else None
            if at is not None:
                _fail(f"$.assembly.{'.'.join(path)}", why)

    refuse(STANDIN_ONLY, "only the board model 'standin' has it")
    if body == "own":
        refuse(
            PLATE_ONLY,
            "the piano's own soundboard is computed from the numbers of its model; only the board "
            "body 'plate' takes it (board.body)",
        )
    if assembly.get("fdn", {}).get("enabled"):
        _fail(
            "$.assembly.fdn.enabled",
            f"must not be true with the board model {assembly['board']['model']!r}, which has the "
            "modes that the network stands for itself",
        )


def _check_across_fields(cfg: dict[str, Any]) -> None:
    plate = cfg["board"]["plate"]
    bridges = cfg["board"]["bridges"]
    where = "$.assembly.board"
    nu_xy = plate["poisson_xy"]
    nu_yx = nu_xy * plate["youngs_y_pa"] / plate["youngs_x_pa"]
    if not nu_xy * nu_yx < 1.0:
        _fail(
            f"{where}.plate.poisson_xy",
            f"nu_xy nu_yx (nu_yx = nu_xy E_y / E_x) must be < 1, got {nu_xy * nu_yx!r}",
        )
    segments = bridges["bass_segments"] + bridges["treble_segments"]
    if segments > MAX_SEGMENTS:
        _fail(
            f"{where}.bridges",
            f"bass_segments + treble_segments must be <= {MAX_SEGMENTS}, got {segments}",
        )
    margin = bridges["margin_m"]
    if not (2.0 * margin < plate["length_x_m"] and 2.0 * margin < plate["width_y_m"]):
        _fail(
            f"{where}.bridges.margin_m",
            f"twice the margin must be less than the plate's length and width, got {margin!r}",
        )
    sx, sy = bridges["string_dir"]
    s2 = sx * sx + sy * sy
    if not (math.isfinite(s2) and abs(s2 - 1.0) <= STRING_DIR_TOLERANCE):
        _fail(f"{where}.bridges.string_dir", f"must be a unit vector, got {[sx, sy]!r}")
    case = cfg["case"]
    if not case["min_freq_hz"] < case["max_freq_hz"]:
        _fail("$.assembly.case.min_freq_hz", "must be less than max_freq_hz")
    if not case["loss_factor_min"] <= case["loss_factor_max"]:
        _fail("$.assembly.case.loss_factor_min", "must not exceed loss_factor_max")
