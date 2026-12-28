# -- Render / Piano scene: the fields of a scene's piano, their limits and their defaults ----------
# OBJECT:    PIANO, one table of every field of a piano assembly, and what is made of it: the
#            schema's fragment, the validation by hand, the assembly with its defaults filled in,
#            and the files that a scene names read into it.
# INVARIANT: the packaged schema, both validators and the defaults come from this one table, so they
#            agree; a refusal is a SceneError that begins with the field's path; a resolved assembly
#            is itself a valid scene and resolves to itself.
# ENFORCED:  test: tests/python/test_piano_scene.py (the schema, both validators on good and bad
#            scenes, the defaults against the core's own), tests/python/test_piano.py's
#            "test_every_scene_field_reaches_the_spec", tests/python/test_piano_tuning.py (files).
# SEE:       scene.py (the rest of a scene, load_scene); piano.py (the assembly made a spec);
#            scene.schema.json (the same fields, described); ADR-0002 8.3, ADR-0013.
"""The piano assembly of a scene (bdsm-scene/2; ADR-0002 step I4): its fields, their limits and
defaults, in one table.

The table drives three things, so they cannot drift apart:

- :func:`check_piano_assembly`, the hand validation :func:`scene.validate_scene_basic` runs
  without jsonschema (the same limits as the schema);
- :func:`piano_assembly_schema`, the JSON Schema fragment the packaged schema must hold
  (tests/python/test_piano_scene.py compares them, descriptions aside);
- :func:`piano_config`, the assembly with every default filled in, plus the checks across
  fields that a JSON Schema cannot state (each names its field).

Every block is optional, and one that is left out has its defaults, but for ``tuning``: without it
the strings keep the tensions that the model's tables and the scene give them. The defaults are
those of the C++ specs the piano is built from: ``BoardStandinSpec`` and ``OrthotropicPlateSpec``
(board, mics), ``piano_control_spec``, ``ControlParams``, ``TouchCurve``, ``ReleaseRamp`` and
``LiftCurve`` (dampers, pedals, touch), the host parameter table ``bdsm/engine/piano_params.hpp``
(levels, una corda felt), and ADR-0002's placeholders (case B20, FDN B21). Ranges are the C++
validity checks where one exists. The engine checks again when it builds the piano (piano.py),
which is also where each field here is written into the C++ spec: a field added to this table must
be added there.
"""

from __future__ import annotations

import math
import re
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .scene import NOTE_RANGE, SceneError, _fail, _is_int, _is_number

# --------------------------------------------------------------------------- field kinds


class Field:
    """One scene field: its JSON Schema, its hand check and its default."""

    def schema(self) -> dict[str, Any]:
        """The field as a JSON Schema fragment, without a description."""
        raise NotImplementedError

    def check(self, value: Any, path: str) -> None:
        """Raises SceneError, beginning with path, for a value that the schema refuses too."""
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
        """A number with the bounds that there are."""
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
        """Finite, in its bounds, and not 0 where that is refused."""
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
        """As a float, or the default."""
        return float(value) if value is not None else self.default


@dataclass(frozen=True)
class Integer(Field):
    """An integer in minimum..maximum, other than the values in exclude."""

    default: int | None
    minimum: int
    maximum: int
    exclude: tuple[int, ...] = ()

    def schema(self) -> dict[str, Any]:
        """An integer in its range, without the reserved ones."""
        s: dict[str, Any] = {"type": "integer", "minimum": self.minimum, "maximum": self.maximum}
        if len(self.exclude) == 1:
            s["not"] = {"const": self.exclude[0]}
        elif self.exclude:
            s["not"] = {"enum": list(self.exclude)}
        if self.default is not None:
            s["default"] = self.default
        return s

    def check(self, value: Any, path: str) -> None:
        """A whole number (2.0 counts) in its range that is not reserved."""
        if not (_is_int(value) and self.minimum <= value <= self.maximum):
            _fail(path, f"must be an integer in {self.minimum}..{self.maximum}, got {value!r}")
        if value in self.exclude:
            _fail(path, f"must not be {int(value)} (reserved), got {value!r}")

    def resolve(self, value: Any) -> Any:
        """As an int, or the default."""
        return int(value) if value is not None else self.default


@dataclass(frozen=True)
class Boolean(Field):
    """true or false."""

    default: bool

    def schema(self) -> dict[str, Any]:
        """A boolean."""
        return {"type": "boolean", "default": self.default}

    def check(self, value: Any, path: str) -> None:
        """Only true and false: 0 and 1 are numbers."""
        if not isinstance(value, bool):
            _fail(path, f"must be true or false, got {value!r}")

    def resolve(self, value: Any) -> Any:
        """As it is, or the default."""
        return value if value is not None else self.default


@dataclass(frozen=True)
class Choice(Field):
    """One of a few words."""

    default: str
    values: tuple[str, ...]

    def schema(self) -> dict[str, Any]:
        """The words as an enum."""
        return {"enum": list(self.values), "default": self.default}

    def check(self, value: Any, path: str) -> None:
        """One of the words, as it is spelled."""
        if value not in self.values:
            _fail(path, f"must be one of {list(self.values)}, got {value!r}")

    def resolve(self, value: Any) -> Any:
        """As it is, or the default."""
        return value if value is not None else self.default


@dataclass(frozen=True)
class Overrides(Field):
    """Free-form overrides of a bdsmcore spec (StringSpec, HammerSpec), as string_key scenes
    have them: the engine checks the names and types when it builds the keys."""

    def schema(self) -> dict[str, Any]:
        """Any object."""
        return {"type": "object"}

    def check(self, value: Any, path: str) -> None:
        """An object, whatever it holds."""
        if not isinstance(value, dict):
            _fail(path, "must be an object")

    def resolve(self, value: Any) -> Any:
        """A copy; none is an empty one."""
        return dict(value) if value is not None else {}


@dataclass(frozen=True)
class NumberArray(Field):
    """Exactly length finite numbers, each in minimum..maximum where those are given."""

    default: tuple[float, ...] | None
    length: int
    minimum: float | None = None
    maximum: float | None = None

    def schema(self) -> dict[str, Any]:
        """An array of its length, each number with the bounds."""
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
        """So many finite numbers, each in the bounds."""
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
        """As a list of floats, or the default."""
        if value is not None:
            return [float(v) for v in value]
        return list(self.default) if self.default is not None else None


UNISON_TABLE = "table"


@dataclass(frozen=True)
class Unison(Field):
    """Strings per key for every key: "table" (the model's 1-3: 1 below F1, 2 below F2, 3 above on
    grand_211, and 3 from A#1 up on grand_274) or one count, 1-3."""

    def schema(self) -> dict[str, Any]:
        """The word or a count, as oneOf."""
        return {
            "oneOf": [{"const": UNISON_TABLE}, {"type": "integer", "minimum": 1, "maximum": 3}],
            "default": UNISON_TABLE,
        }

    def check(self, value: Any, path: str) -> None:
        """The word "table", or a count of 1 to 3."""
        if value != UNISON_TABLE and not (_is_int(value) and 1 <= value <= 3):
            _fail(path, f"must be {UNISON_TABLE!r} or an integer in 1..3, got {value!r}")

    def resolve(self, value: Any) -> Any:
        """The word or an int; "table" for none."""
        if value is None or value == UNISON_TABLE:
            return UNISON_TABLE
        return int(value)


@dataclass(frozen=True)
class Block(Field):
    """An object of named fields, nothing else."""

    fields: dict[str, Field]

    def schema(self) -> dict[str, Any]:
        """An object with these fields and no other."""
        return {
            "type": "object",
            "additionalProperties": False,
            "properties": {name: f.schema() for name, f in self.fields.items()},
        }

    def check(self, value: Any, path: str) -> None:
        """Each field by its own rule; one that has no rule is refused by its name."""
        if not isinstance(value, dict):
            _fail(path, "must be an object")
        extra = sorted(set(value) - set(self.fields))
        if extra:
            _fail(path, f"unknown field(s) {extra}")
        for name, f in self.fields.items():
            if name in value:
                f.check(value[name], f"{path}.{name}")

    def resolve(self, value: Any) -> Any:
        """Every field with its default; those without one stay away."""
        value = value if value is not None else {}
        out = {}
        for name, f in self.fields.items():
            v = f.resolve(value.get(name))
            if v is not None:
                out[name] = v
        return out

    def defaults(self) -> dict[str, Any]:
        """The block that a scene without a word has."""
        return self.resolve(None)


@dataclass(frozen=True)
class OptionalBlock(Block):
    """A block whose absence means something: nothing stands in for it."""

    def resolve(self, value: Any) -> Any:
        """The block with its defaults, or None for one that is not there."""
        return super().resolve(value) if value is not None else None


@dataclass(frozen=True)
class FileText(Field):
    """The text of another file: ``{"file": "meantone.scl"}``, its path from the scene's folder, or
    ``{"text": "..."}``, the text itself. scene.load_scene reads the file and puts the text in its
    place (:func:`with_file_texts`), so a scene that has been loaded holds all that it plays."""

    longest: int  # bytes

    def schema(self) -> dict[str, Any]:
        """An object with one of the two names."""
        return {
            "type": "object",
            "additionalProperties": False,
            "properties": {
                "file": {"type": "string", "minLength": 1},
                "text": {"type": "string"},
            },
            "minProperties": 1,
            "maxProperties": 1,
        }

    def check(self, value: Any, path: str) -> None:
        """One of the two, a text; a path is not empty."""
        if not (
            isinstance(value, dict)
            and len(value) == 1
            and set(value) <= {"file", "text"}
            and all(isinstance(v, str) for v in value.values())
            and value.get("file") != ""
        ):
            _fail(path, 'must be {"file": a path} or {"text": the text itself}')

    def resolve(self, value: Any) -> Any:
        """As it is: only a folder makes a path a file (read)."""
        return dict(value) if value is not None else None

    def read(self, value: dict[str, str], folder: Path, path: str) -> dict[str, str]:
        """The value with the file's text in place of its path. Raises SceneError."""
        if "file" not in value:
            return value
        try:
            with (folder / value["file"]).open("rb") as f:
                raw = f.read(self.longest + 1)
        except (OSError, ValueError) as e:  # ValueError: a path with a null character
            reason = e.strerror if isinstance(e, OSError) else str(e)
            raise SceneError(f"{path}.file: cannot read {value['file']!r}: {reason}") from None
        if len(raw) > self.longest:
            raise SceneError(f"{path}.file: {value['file']!r} has more than {self.longest} bytes")
        # Old files have their remarks in an old alphabet. Only plain digits and letters are read of
        # them, which are the same in all.
        try:
            return {"text": raw.decode("utf-8")}
        except UnicodeDecodeError:
            return {"text": raw.decode("latin-1")}


@dataclass(frozen=True)
class NoteNumbers(Field):
    """A number for each of some keys, by MIDI note: ``{"60": -1.5}``."""

    minimum: float
    maximum: float

    def schema(self) -> dict[str, Any]:
        """An object of numbers with the keys' notes as names."""
        return {
            "type": "object",
            "propertyNames": {"pattern": NOTE_KEY_PATTERN},
            "additionalProperties": Number(
                None, minimum=self.minimum, maximum=self.maximum
            ).schema(),
        }

    def check(self, value: Any, path: str) -> None:
        """Notes of the keyboard, each spelled one way, and numbers in the bounds."""
        if not isinstance(value, dict):
            _fail(path, "must be an object")
        for key, v in value.items():
            if _note_of_key(key) is None:
                _fail(path, f"key {key!r} is not a note of the keyboard (21..108)")
            Number(None, minimum=self.minimum, maximum=self.maximum).check(v, f"{path}.{key}")

    def resolve(self, value: Any) -> Any:
        """The numbers keyed by int note, in note order."""
        given = value if value is not None else {}
        return {int(key): float(given[key]) for key in sorted(given, key=int)}


@dataclass(frozen=True)
class BlockArray(Field):
    """min_items to max_items objects of one block."""

    item: Block
    min_items: int
    max_items: int
    default: tuple[dict[str, Any], ...]

    def schema(self) -> dict[str, Any]:
        """An array of so many blocks."""
        return {
            "type": "array",
            "minItems": self.min_items,
            "maxItems": self.max_items,
            "items": self.item.schema(),
            "default": [dict(d) for d in self.default],
        }

    def check(self, value: Any, path: str) -> None:
        """So many blocks, each by its rules."""
        if not (isinstance(value, list) and self.min_items <= len(value) <= self.max_items):
            _fail(path, f"must be an array of {self.min_items} to {self.max_items} objects")
        for i, v in enumerate(value):
            self.item.check(v, f"{path}[{i}]")

    def resolve(self, value: Any) -> Any:
        """Every block with its defaults, or the default blocks."""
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
        """An object of blocks with the keys' notes as names."""
        return {
            "type": "object",
            "propertyNames": {"pattern": NOTE_KEY_PATTERN},
            "additionalProperties": self.item.schema(),
        }

    def check(self, value: Any, path: str) -> None:
        """Notes of the keyboard, each spelled one way, each with a block."""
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
        # No default: the model's own, where its wound strings end (41, F2, for both).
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

# How the strings are tuned (control/tuning.hpp, assemblies/piano_tuning.hpp; ADR-0013). A
# temperament and the pitch of A4 say how high each key is, or a scale and its map do; the names of
# the temperaments are to_string's.
TEMPERAMENTS = (
    "equal",
    "pythagorean",
    "quarter_comma_meantone",
    "werckmeister_iii",
    "kirnberger_ii",
    "kirnberger_iii",
    "vallotti",
    "young_ii",
)
TONICS = ("C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B")
# Which partials meet in an octave: all that one hears, or one pair (StretchRule::pair, 0 to 4).
OCTAVES = ("heard", "2:1", "4:2", "6:3", "8:4")
MAX_SCALE_TEXT = 1_000_000  # kMaxScaleText [byte]

TUNING = OptionalBlock(
    {
        "a4_hz": Number(440.0, minimum=380.0, maximum=480.0),
        "temperament": Choice("equal", TEMPERAMENTS),
        "tonic": Choice("C", TONICS),
        "scale": FileText(MAX_SCALE_TEXT),
        "key_map": FileText(MAX_SCALE_TEXT),
        "stretch": Number(1.0, minimum=0.0, maximum=2.0),
        "octaves": Choice("heard", OCTAVES),
        "key_cents": NoteNumbers(-1200.0, 1200.0),
        "keep_strings": Boolean(False),
        "as_it_sounds": Boolean(True),  # on a computed board only (_check_tuning)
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
MODELS = ("grand_211", "grand_274")

PIANO = Block(
    {
        "model": Choice("grand_211", MODELS),
        "precision": Choice("double", ("float", "double")),
        "output_gain_db": _level(0.0),
        "keys": KEYS,
        "tuning": TUNING,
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
    _check_tuning(assembly, cfg)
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


def _check_tuning(assembly: dict[str, Any], cfg: dict[str, Any]) -> None:
    """Refuses, by its name, a field that a tuning would leave without effect: a scale stands in
    place of a temperament, a map says itself how high the keys are, a tuning gives every string its
    tension, and how far a board pulls a key is known only of a computed one. Beside a scale or a
    map cfg keeps of the pitch of A4, the temperament and its tonic only what the scene gives: the
    defaults are not the scale's."""
    tuning = assembly.get("tuning")
    if tuning is None:
        return
    if cfg["board"]["model"] == "standin":
        if "as_it_sounds" in tuning:
            _fail(
                "$.assembly.tuning.as_it_sounds",
                "only the board models 'full' and 'live' have it",
            )
        del cfg["tuning"]["as_it_sounds"]
    for source, unread in (
        ("scale", ("temperament",)),
        ("key_map", ("temperament", "a4_hz", "tonic")),
    ):
        for name in unread if source in tuning else ():
            if name in tuning:
                _fail(f"$.assembly.tuning.{name}", f"not read beside {source}")
    if "scale" in tuning or "key_map" in tuning:
        for name in ("temperament", "a4_hz", "tonic"):
            if name not in tuning:
                del cfg["tuning"][name]
    keys = assembly.get("keys", {})
    blocks = {"$.assembly.keys": keys}
    for note, one in keys.get("overrides", {}).items():
        blocks[f"$.assembly.keys.overrides.{note}"] = one
    for path, block in blocks.items():
        if "tension_n" in block.get("string", {}):
            _fail(
                f"{path}.string.tension_n",
                "not read beside $.assembly.tuning, which gives every string its tension",
            )


def with_file_texts(assembly: dict[str, Any], folder: Path) -> dict[str, Any]:
    """A piano assembly in which every file that it names (FileText) is replaced by its text; the
    paths begin at `folder`. The assembly must have passed the checks. Raises SceneError for a file
    that cannot be read."""

    def read(block: Block, value: dict[str, Any], path: str) -> dict[str, Any]:
        out = dict(value)
        for name, field in block.fields.items():
            if name not in out:
                continue
            if isinstance(field, FileText):
                out[name] = field.read(out[name], folder, f"{path}.{name}")
            elif isinstance(field, Block):
                out[name] = read(field, out[name], f"{path}.{name}")
        return out

    return read(PIANO, assembly, "$.assembly")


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
