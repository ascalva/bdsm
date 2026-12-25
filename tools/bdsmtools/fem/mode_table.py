# -- FEM / Mode table: the .bdsmt file, in which the engine finds the modes of a body --------------
# OBJECT:    a file of named arrays that describe one vibrating body, and beside it a JSON file that
#            says what each array means and what the body was computed from.
# INVARIANT: numbers are float64, in SI units and independent of any sample rate; what is read is
#            bit for bit what was written; a file that is cut short, changed or of another kind is
#            refused; the binary file holds only the arrays, so equal arrays give equal files.
# ENFORCED:  test: tests/python/test_mode_table.py.
# SEE:       docs/DESIGN.md, "Offline Python toolchain and data formats" (what it asks of a table);
#            ADR-0005 (the role that a mode carries); board_table.py (which writes a board's).
"""Reading and writing mode tables: NAME.bdsmt, the numbers, and NAME.json, what they mean.

Some bodies take minutes to compute: a soundboard with its bridges, and one day a whole piano's case
by finite elements. That is done once, away from the engine, and the result is kept in a file that
the engine reads when it is set up. The engine then works out what depends on the sample rate.

The binary file
---------------
All integers are unsigned and little-endian.

    offset  bytes       what
    0       8           "BDSMTAB" and a zero byte
    8       4           the version of this layout, 1
    12      4           A, how many arrays there are
    16      8           the length of the whole file in bytes
    24      8           zero
    32      96 x A      the directory, one entry for each array:
                          48   its name in ASCII, filled up with zero bytes
                           4   its type: 1 float64, 2 bytes
                           4   how many dimensions it has, 1 or 2
                          16   its two dimensions, 8 bytes each (the second is 1 for a vector)
                           8   where its numbers begin, from the start of the file
                          16   zero
    ...                 the numbers, row by row, each array at a multiple of 64 bytes

A reader that has the file in memory needs no copy: every array lies where a processor likes to
load it from. The first dimension counts what the array is about (modes, places, microphones), or
the places if it is a matrix of places by modes.

The JSON file
-------------
It repeats the arrays' names with their shapes and says for each its unit and its meaning. It holds
the SHA-256 of the binary file, so that a table and its description cannot be mixed up, and the
recipe: every value from which the body was computed. The engine does not need it.
"""

from __future__ import annotations

import hashlib
import json
import os
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

MAGIC = b"BDSMTAB\0"
VERSION = 1
ALIGNMENT = 64  # bytes: a cache line of most processors, and the widest vector register

_HEAD = struct.Struct("<8sIIQQ")
_ENTRY = struct.Struct("<48sIIQQQ16x")
_TYPES = {1: np.dtype("<f8"), 2: np.dtype("u1")}


class TableError(ValueError):
    """The file is no mode table that this version can read, or not the one its JSON describes."""


@dataclass
class ModeTable:
    """One body's arrays by name, what each means, and the recipe it was computed by."""

    arrays: dict[str, np.ndarray]  # float64 or uint8, one or two dimensions
    meaning: dict[str, tuple[str, str]] = field(default_factory=dict)  # name: (unit, what it is)
    recipe: dict[str, Any] = field(default_factory=dict)  # plain values that JSON can hold

    def __getitem__(self, name: str) -> np.ndarray:
        """The array of that name."""
        return self.arrays[name]


def recipe_hash(recipe: dict[str, Any]) -> str:
    """The SHA-256 of a recipe, as 64 hexadecimal digits: the same for equal recipes, whatever the
    order of their entries. A cache names its files by it."""
    text = json.dumps(recipe, sort_keys=True, separators=(",", ":"), allow_nan=False)
    return hashlib.sha256(text.encode()).hexdigest()


# ==================================================================================================
# The binary file
# ==================================================================================================


def to_bytes(arrays: dict[str, np.ndarray]) -> bytes:
    """The binary file's contents, the arrays in the order given.

    Raises TableError for a name, a type or a shape that the layout cannot hold."""
    entries, blocks = [], []
    at = _HEAD.size + _ENTRY.size * len(arrays)
    for name, a in arrays.items():
        code = {"f": 1, "u": 2}.get(a.dtype.kind, 0)
        if code == 0 or a.dtype.itemsize != _TYPES[code].itemsize:
            raise TableError(f"{name}: {a.dtype} is neither float64 nor uint8")
        raw = name.encode("ascii", errors="replace")
        if not 0 < len(raw) < 48 or b"?" in raw:
            raise TableError(f"{name!r}: not a name of 1 to 47 ASCII characters")
        if a.ndim not in (1, 2):
            raise TableError(f"{name}: {a.ndim} dimensions")
        start = -(-at // ALIGNMENT) * ALIGNMENT  # rounded up
        second = a.shape[1] if a.ndim == 2 else 1
        entries.append(_ENTRY.pack(raw, code, a.ndim, a.shape[0], second, start))
        data = np.ascontiguousarray(a, dtype=_TYPES[code]).tobytes()
        blocks.append(b"\0" * (start - at) + data)
        at = start + len(data)
    return b"".join([_HEAD.pack(MAGIC, VERSION, len(arrays), at, 0), *entries, *blocks])


def from_bytes(raw: bytes) -> dict[str, np.ndarray]:
    """The arrays of a binary file's contents, as copies of their own.

    Raises TableError when the contents are not such a file, or not all of it."""
    if len(raw) < _HEAD.size:
        raise TableError("too short for a mode table")
    magic, version, count, length, _ = _HEAD.unpack_from(raw)
    if magic != MAGIC:
        raise TableError("not a mode table")
    if version != VERSION:
        raise TableError(f"a mode table of version {version}; this reads {VERSION}")
    if length != len(raw):
        raise TableError(f"{len(raw)} bytes, where the table has {length}")
    if _HEAD.size + count * _ENTRY.size > length:
        raise TableError("the directory does not fit into the file")
    arrays: dict[str, np.ndarray] = {}
    for e in range(count):
        name_raw, code, ndim, first, second, start = _ENTRY.unpack_from(
            raw, _HEAD.size + e * _ENTRY.size
        )
        name = name_raw.rstrip(b"\0").decode("ascii", errors="replace")
        if code not in _TYPES or ndim not in (1, 2) or (ndim == 1 and second != 1):
            raise TableError(f"{name}: an entry this version does not know")
        size = first * second
        if start + size * _TYPES[code].itemsize > length or start % ALIGNMENT != 0:
            raise TableError(f"{name}: does not lie inside the file")
        if name in arrays:
            raise TableError(f"{name}: twice in one table")
        a = np.frombuffer(raw, dtype=_TYPES[code], count=size, offset=start).copy()
        arrays[name] = a.reshape(first, second) if ndim == 2 else a
    return arrays


# ==================================================================================================
# The two files together
# ==================================================================================================


def write(path: Path, table: ModeTable) -> str:
    """Writes path (NAME.bdsmt) and NAME.json beside it; returns the binary file's SHA-256.

    Neither name shows a file that is not whole, and NAME.bdsmt comes last: a table that took ten
    minutes is asked for by its name alone, so half of one, left by a run that was stopped, would
    stand in the way for good. Two runs that write the same table do not meet either.

    Raises TableError when an array has no meaning given, or a meaning no array."""
    if set(table.meaning) != set(table.arrays):
        odd = sorted(set(table.meaning) ^ set(table.arrays))
        raise TableError(f"arrays and their meanings do not agree: {odd}")
    raw = to_bytes(table.arrays)
    digest = hashlib.sha256(raw).hexdigest()
    about = {
        "format": "bdsmt",
        "version": VERSION,
        "sha256": digest,
        "arrays": {
            name: {
                "type": "float64" if a.dtype.kind == "f" else "byte",
                "shape": list(a.shape),
                "unit": table.meaning[name][0],
                "meaning": table.meaning[name][1],
            }
            for name, a in table.arrays.items()
        },
        "recipe": table.recipe,
        "recipe_sha256": recipe_hash(table.recipe),
    }
    text = json.dumps(about, indent=1, allow_nan=False) + "\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    for target, content in ((path.with_suffix(".json"), text.encode()), (path, raw)):
        part = target.with_name(f"{target.name}.{os.getpid()}.part")
        try:
            part.write_bytes(content)
            part.replace(target)
        finally:
            part.unlink(missing_ok=True)
    return digest


def read(path: Path) -> ModeTable:
    """The table at path (NAME.bdsmt) with its description, NAME.json.

    Raises TableError when either is broken or the description is another table's, and OSError when
    one of them is not there."""
    raw = path.read_bytes()
    arrays = from_bytes(raw)
    about = json.loads(path.with_suffix(".json").read_text())
    if about.get("sha256") != hashlib.sha256(raw).hexdigest():
        raise TableError(f"{path.name}: its JSON file describes another table")
    meaning = {name: (d["unit"], d["meaning"]) for name, d in about["arrays"].items()}
    return ModeTable(arrays=arrays, meaning=meaning, recipe=about["recipe"])
