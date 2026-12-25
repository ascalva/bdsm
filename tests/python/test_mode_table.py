# -- Tests / Mode table: the .bdsmt file, what comes back from it and what is refused --------------
# OBJECT:    bdsmtools.fem.mode_table: the binary layout, its JSON description, and the refusals.
# INVARIANT: what is read is bit for bit what was written; no damaged file is read as a table.
# ENFORCED:  test: this file.
# SEE:       mode_table.py (the layout, byte by byte); tests/cpp/test_mode_table.cpp (the engine's
#            reader, on a file from this writer).
"""Mode tables: written and read back, and damaged in every way that a file can be."""

from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np
import pytest

from bdsmtools.fem import mode_table as mt


def a_table() -> mt.ModeTable:
    """Three arrays of both types and both dimensions, with values that are easily damaged: a
    negative zero, the smallest and the largest numbers, and one that has no short decimal form."""
    arrays = {
        "mode.freq_hz": np.array([-0.0, 5e-324, 1.7976931348623157e308, 1.0 / 3.0]),
        "port.weight": np.arange(12.0).reshape(3, 4) / 7.0,
        "mode.role": np.array([0, 1, 255], dtype=np.uint8),
    }
    meaning = {name: ("Hz" if "freq" in name else "1", f"about {name}") for name in arrays}
    return mt.ModeTable(arrays, meaning, {"cap_hz": 21600.0, "mics": [[0.1, 0.2, 2.5]]})


def test_what_is_read_is_what_was_written(tmp_path):
    """Every bit, every name in its order, the meanings and the recipe."""
    t = a_table()
    digest = mt.write(tmp_path / "deep" / "x.bdsmt", t)
    back = mt.read(tmp_path / "deep" / "x.bdsmt")
    assert list(back.arrays) == list(t.arrays)
    for name, a in t.arrays.items():
        assert back[name].dtype == a.dtype and back[name].shape == a.shape
        assert back[name].tobytes() == a.tobytes()
    assert back.meaning == t.meaning and back.recipe == t.recipe
    about = json.loads((tmp_path / "deep" / "x.json").read_text())
    assert about["sha256"] == digest and about["recipe_sha256"] == mt.recipe_hash(t.recipe)


def test_a_write_that_is_stopped_leaves_no_table(tmp_path, monkeypatch):
    """Stopped in the middle of either file, nothing stands under the table's name and nothing else
    is left lying about; a table that was there before stays whole."""
    path, whole = tmp_path / "x.bdsmt", Path.write_bytes

    def stopped_at(suffix):
        def write_bytes(self, data):
            if suffix not in self.name:
                return whole(self, data)
            whole(self, data[: len(data) // 2])
            raise KeyboardInterrupt

        return write_bytes

    for suffix in (".bdsmt", ".json"):
        monkeypatch.setattr(Path, "write_bytes", stopped_at(suffix))
        with pytest.raises(KeyboardInterrupt):
            mt.write(path, a_table())
        assert not path.exists() and not list(tmp_path.glob("*.part"))
    monkeypatch.undo()
    mt.write(path, a_table())
    before = path.read_bytes()
    monkeypatch.setattr(Path, "write_bytes", stopped_at(".bdsmt"))
    other = a_table()
    other.arrays["mode.freq_hz"][0] = 1.0
    with pytest.raises(KeyboardInterrupt):
        mt.write(path, other)
    assert path.read_bytes() == before


def test_the_layout_is_the_documented_one():
    """The header and one directory entry, field by field at the offsets that the overview gives: a
    reader in another language goes by those."""
    raw = mt.to_bytes(a_table().arrays)
    assert raw[:8] == b"BDSMTAB\0"
    assert struct.unpack_from("<IIQQ", raw, 8) == (1, 3, len(raw), 0)
    second = 32 + 96  # port.weight
    assert raw[second : second + 48].rstrip(b"\0") == b"port.weight"
    code, ndim, first, last, start = struct.unpack_from("<IIQQQ", raw, second + 48)
    assert (code, ndim, first, last) == (1, 2, 3, 4)
    assert raw[second + 80 : second + 96] == b"\0" * 16
    assert start % 64 == 0
    # Row by row: the entry in row 1, column 2.
    assert struct.unpack_from("<d", raw, start + 8 * (1 * 4 + 2)) == (6.0 / 7.0,)


def test_the_c_plus_plus_tests_sample_is_the_writers():
    """The file that tests/cpp/test_mode_table.cpp reads is what this writer makes of a_table(), bit
    for bit: so the C++ reader is tested on the writer's own work, and stays so."""
    sample = Path(__file__).parents[1] / "cpp" / "data" / "mode_table_sample.bdsmt"
    assert sample.read_bytes() == mt.to_bytes(a_table().arrays)


def test_equal_recipes_have_one_hash():
    """The order of the entries does not count, a value does; what JSON cannot hold is refused."""
    a = mt.recipe_hash({"x": 1.5, "y": [1, 2]})
    assert a == mt.recipe_hash({"y": [1, 2], "x": 1.5})
    assert a != mt.recipe_hash({"x": 1.5, "y": [2, 1]})
    with pytest.raises(ValueError):
        mt.recipe_hash({"x": float("nan")})


def test_damaged_files_are_refused(tmp_path):
    """Cut at every length (each is another kind of loss: in the header, the directory, the
    numbers), another magic or version, an entry that points outside, and a changed number, which
    only the hash in the JSON file can tell."""
    raw = mt.to_bytes(a_table().arrays)
    for n in range(len(raw)):
        with pytest.raises(mt.TableError):
            mt.from_bytes(raw[:n])
    with pytest.raises(mt.TableError):
        mt.from_bytes(raw + b"\0")

    def changed(at: int, value: bytes) -> bytes:
        return raw[:at] + value + raw[at + len(value) :]

    entry = 32
    for broken in (
        changed(0, b"X"),
        changed(8, struct.pack("<I", 2)),
        changed(12, struct.pack("<I", 1 << 31)),  # a directory larger than the file
        changed(entry + 48, struct.pack("<I", 3)),  # an unknown type
        changed(entry + 52, struct.pack("<I", 3)),  # three dimensions
        changed(entry + 56, struct.pack("<Q", 1 << 60)),  # too many numbers
        changed(entry + 72, struct.pack("<Q", len(raw))),  # numbers beyond the end
        changed(entry + 72, struct.pack("<Q", 33)),  # at no multiple of 64
        changed(entry + 96, raw[entry : entry + 48]),  # the first name again
    ):
        with pytest.raises(mt.TableError):
            mt.from_bytes(broken)

    path = tmp_path / "x.bdsmt"
    mt.write(path, a_table())
    path.write_bytes(changed(len(raw) - 1, b"\x07"))
    with pytest.raises(mt.TableError, match="another table"):
        mt.read(path)


def test_what_the_layout_cannot_hold_is_refused(tmp_path):
    """Other number types, three dimensions, names that do not fit, and meanings that do not belong
    to the arrays."""
    good = np.zeros(2)
    for name, a in (
        ("float32", np.zeros(2, dtype=np.float32)),
        ("int64", np.zeros(2, dtype=np.int64)),
        ("cube", np.zeros((2, 2, 2))),
        ("", good),
        ("x" * 48, good),
        ("caf\u00e9", good),
    ):
        with pytest.raises(mt.TableError):
            mt.to_bytes({name: a})
    with pytest.raises(mt.TableError, match="do not agree"):
        mt.write(tmp_path / "x.bdsmt", mt.ModeTable({"a": good}, {"b": ("1", "nothing")}))
