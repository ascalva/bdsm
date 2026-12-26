# -- Tests / Tuning: scales, key pitches and the stretch, computed a second time ------------------
# OBJECT:    bdsmcore's tunings (core/include/bdsm/control/tuning.hpp and scale_files.hpp) against a
#            second reader of Scala's texts, a second arithmetic of scales and maps, and a second
#            solution of the stretch, all written here from ADR-0013 and the formats' description.
# INVARIANT: both readers take and refuse the same texts, damaged ones too, and find the same
#            numbers; pitches agree within 1e-9 cent; the stretch within 1e-9 cent.
# ENFORCED:  by itself.
# SEE:       core/src/control/scale_files.cpp, tuning.cpp (what is tested); test_scale_files.cpp and
#            test_tuning.cpp (published tables, and what is refused with which words).
"""Tunings by two ways: the core's, and the plainest one in Python.

The two share no line. The reader here works with regular expressions where the core goes digit by
digit; the stretch here is a least-squares fit of all its terms at once (an orthogonal
decomposition of a matrix with 456 rows), where the core solves 88 banded equations."""

from __future__ import annotations

import math
import random
import re

import numpy as np
import pytest

import bdsmcore

MEANTONE = (
    b"! meanquar.scl\n!\n1/4-comma meantone scale\n 12\n!\n 76.04900\n 193.15686\n 310.26471\n"
    b" 5/4\n 503.42157\n 579.47057\n 696.57843\n 25/16\n 889.73529\n 1006.84314\n"
    b" 1082.89214\n 2/1\n"
)
TWELVE_KEYS = b"! a map\n12\n0\n127\n60\n69\n440.0\n12\n0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"

# ---------------------------------------------------------------------------------------- the texts

WHOLE = re.compile(rb"[+-]?[0-9]+")
DECIMAL = re.compile(rb"[+-]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?")
# A number with a remark that sticks to it: behind a mark anything, else no more digits or signs.
WITH_REMARK = re.compile(rb"([0-9+\-./]+)([!#;(\[{=].*|[^0-9+\-]*)", re.DOTALL)


def content_lines(text: bytes) -> list[bytes]:
    """The lines that are no comments."""
    text = text.removeprefix(b"\xef\xbb\xbf")
    lines = re.split(rb"\r\n|\n|\r", text)
    if lines[-1] == b"":  # behind the last line's end there is no other line
        lines.pop()
    return [line for line in lines if not line.startswith(b"!")]


def words(line: bytes) -> list[bytes]:
    """A line's words, between spaces and tabs; the first without a remark that sticks to it."""
    first, *rest = [word for word in re.split(rb"[ \t]+", line) if word] or [b""]
    if remark := WITH_REMARK.fullmatch(first):
        first = remark[1]
    return [first, *rest] if first else []


def whole(line: bytes, least: int, most: int) -> int:
    """The first word as a whole number between two bounds."""
    word = words(line)[0]
    if not WHOLE.fullmatch(word) or not least <= int(word) <= most:
        raise ValueError(word)
    return int(word)


def step_cents(line: bytes) -> float:
    """One step of a scale in cents."""
    word = words(line)[0]
    if b"." in word:
        if not DECIMAL.fullmatch(word):
            raise ValueError(word)
        cents = float(word)
    else:
        above, *below = word.split(b"/")
        if len(below) > 1 or not all(WHOLE.fullmatch(part) for part in (above, *below)):
            raise ValueError(word)
        if re.match(rb"[ \t]*[0-9+\-/]+[ \t]+/", line):
            raise ValueError("blanks in a ratio")
        numerator, denominator = int(above), int(below[0]) if below else 1
        if numerator <= 0 or denominator <= 0:
            raise ValueError(word)
        cents = 1200.0 * (math.log2(numerator) - math.log2(denominator))
    if not abs(cents) <= 120000.0:
        raise ValueError(word)
    return cents


def second_scl(text: bytes) -> list[float]:
    """The steps in a .scl text, or ValueError or IndexError."""
    lines = content_lines(text)
    steps = whole(lines[1], 1, 2048)
    cents = [step_cents(lines[2 + i]) for i in range(steps)]
    if not cents[-1] > 0.0:
        raise ValueError("period")
    return cents


def second_kbm(text: bytes) -> tuple:
    """The seven values and the pattern in a .kbm text, or ValueError or IndexError."""
    lines = content_lines(text)
    size = whole(lines[0], 0, 256)
    first, last, middle, reference = (whole(lines[i], 0, 127) for i in range(1, 5))
    if last < first or not DECIMAL.fullmatch(word := words(lines[5])[0]):
        raise ValueError("last or frequency")
    hz = float(word)
    if not (math.isfinite(hz) and hz > 0.0):
        raise ValueError("frequency")
    octave = whole(lines[6], -1_000_000, 1_000_000)
    entries = lines[7 : 7 + size]
    while entries and not any(words(line) for line in lines[7 + len(entries) - 1 :]):
        entries.pop()  # empty lines at the end of the text
    pattern = [
        None if words(line)[0] in (b"x", b"X") else whole(line, -1_000_000, 1_000_000)
        for line in entries
    ]
    pattern += [None] * (size - len(pattern))
    if size and pattern[(reference - middle) % size] is None:
        raise ValueError("reference")
    return first, last, middle, reference, hz, octave, pattern


def damaged(chance: random.Random, texts: list[bytes]) -> bytes:
    """One of the texts with one to six changes."""
    pieces = [b"\n", b"\r", b"!", b" ", b"/", b".", b"-", b"e", b"x", b"0", b"7", b"\n\n", b"127"]
    pieces += [b"2049", b"2/1", b"\x00", b"\xff", b"99999999999999999999", b"1.5e-3", b"\t"]
    text = chance.choice(texts)
    for _ in range(chance.randint(1, 6)):
        at = chance.randint(0, len(text))
        end = min(len(text), at + chance.randint(0, 3))
        change = chance.randrange(5)
        if change == 0:
            text = text[:at] + chance.choice(pieces) + text[at:]
        elif change == 1:
            text = text[:at] + text[end:]
        elif change == 2:
            text = text[:at] + chance.choice(pieces) + text[end:]
        elif change == 3:
            text = text[:at] + text[at:end] + text[at:]
        else:
            other = chance.choice(texts)
            text = text[:at] + other[chance.randint(0, len(other)) :]
    return text


def outcome(read, text: bytes):
    """What a reader makes of a text, or None when it refuses."""
    try:
        return read(text)
    except (ValueError, IndexError):
        return None


def test_two_readers_agree_on_damaged_texts():
    """Three thousand damaged texts, each through both readers: the same ones are refused, and the
    others give the same numbers (a decimal one to the bit up to 15 digits, all to 1e-12 of their
    size)."""
    chance = random.Random(20261226)
    texts = [MEANTONE, TWELVE_KEYS, b"x\r\n3\r\n9/8\r\n3/2\r\n2\r\n", b"y\n2\n-5.\n1.2e3\n"]
    texts += [b"4\n0\n127\n60\n70\n400.0\n6\n0\n1\n3\n4\n", b"0\n0\n127\n60\n59\n246.941651\n0\n"]
    texts += [
        b"z\n2(steps)\n700.0cents\n2/1!the period\n",
        b"3(keys)\n0\n127\n60\n60\n9.Hz\n3\n0\n1a\nx\n",
    ]
    read = {"scl": 0, "kbm": 0}
    for _ in range(3000):
        text = damaged(chance, texts)
        ours, second = outcome(bdsmcore.read_scl, text), outcome(second_scl, text)
        assert (ours is None) == (second is None), text
        if second is not None:
            read["scl"] += 1
            np.testing.assert_allclose(ours, second, rtol=1e-12, atol=1e-9, err_msg=repr(text))
        ours, second = outcome(bdsmcore.read_kbm, text), outcome(second_kbm, text)
        assert (ours is None) == (second is None), text
        if second is not None:
            read["kbm"] += 1
            got = (ours.first, ours.last, ours.middle, ours.reference_key)
            assert got == second[:4], text
            assert ours.reference_hz == pytest.approx(second[4], rel=1e-12)
            assert (ours.octave_degrees, ours.pattern) == second[5:], text
    assert min(read.values()) > 100  # the damage leaves some of each kind whole


def test_a_damaged_text_says_where():
    """What a tool shows its user: the line and the reason."""
    with pytest.raises(ValueError, match=r"scale, line 4: a ratio must be above zero"):
        bdsmcore.read_scl(b"! a comment\nx\n1\n-3/2\n")
    with pytest.raises(ValueError, match=r"map, line 5: .*reference key plays nothing"):
        bdsmcore.read_kbm(b"4\n0\n127\n60\n61\n440.0\n7\n0\nx\n4\n5\n")


# -------------------------------------------------------------------------------------- the pitches


def second_pitches(cents: list[float], key_map: bdsmcore.KeyMap) -> np.ndarray:
    """The 128 pitches of a scale under a map; NaN for a key that plays nothing."""

    def degree(key: int) -> int | None:
        away = key - key_map.middle
        if not key_map.pattern:
            return away
        times, place = divmod(away, len(key_map.pattern))
        entry = key_map.pattern[place]
        octave = key_map.octave_degrees or len(cents)
        return None if entry is None else entry + times * octave

    def height(d: int) -> float:
        times, place = divmod(d, len(cents))
        return times * cents[-1] + (cents[place - 1] if place else 0.0)

    reference = height(degree(key_map.reference_key))
    hz = np.full(128, np.nan)
    for key in range(128):
        if not key_map.first <= key <= key_map.last:
            hz[key] = 440.0 * 2.0 ** ((key - 69) / 12)
        elif (d := degree(key)) is not None:
            hz[key] = key_map.reference_hz * 2.0 ** ((height(d) - reference) / 1200.0)
    return hz


def test_random_scales_on_random_maps():
    """Two hundred scales of 1 to 40 steps in any order, with any period, under maps with and
    without a pattern: every key within 1e-9 cent, and the same keys silent."""
    chance = random.Random(5)
    for _ in range(200):
        steps = chance.randint(1, 40)
        cents = [chance.uniform(-300.0, 2400.0) for _ in range(steps)]
        cents[-1] = chance.uniform(100.0, 2400.0)
        key_map = bdsmcore.KeyMap()
        key_map.first, key_map.last = sorted(chance.choices(range(128), k=2))
        key_map.middle = chance.randrange(128)
        key_map.reference_key = chance.randrange(128)
        key_map.reference_hz = chance.uniform(20.0, 4000.0)
        key_map.octave_degrees = chance.randint(-3, 3 * steps)
        size = chance.randint(0, 24)
        pattern = [chance.choice([None, chance.randint(-9, 60)]) for _ in range(size)]
        if size:  # the reference must play
            pattern[(key_map.reference_key - key_map.middle) % size] = 3
        key_map.pattern = pattern
        ours = bdsmcore.scale_pitches(cents, key_map).hz
        second = second_pitches(cents, key_map)
        second[~((second > 0.0) & np.isfinite(second))] = np.nan
        np.testing.assert_array_equal(np.isnan(ours), np.isnan(second))
        off = 1200.0 * np.log2(ours / second)
        assert np.nanmax(np.abs(off), initial=0.0) < 1e-9


def test_the_names_of_the_temperaments():
    """The names that a scene or a menu shows, and what is said about one that there is not."""
    names = bdsmcore.temperament_names()
    assert names[0] == "equal"
    assert len(names) == len(set(names)) == 8
    for name in names:
        assert bdsmcore.temperament_pitches(name, 3, 415.0).hz[69] == 415.0
        assert bdsmcore.temperament_cents(name)[0] == 0.0
    with pytest.raises(ValueError, match="no temperament"):
        bdsmcore.temperament_pitches("well-tempered")
    with pytest.raises(ValueError, match="a4_hz"):
        bdsmcore.temperament_pitches("equal", 0, 500.0)
    with pytest.raises(ValueError, match="tonic"):
        bdsmcore.temperament_pitches("equal", 12)


# -------------------------------------------------------------------------------------- the stretch


def piano_partials() -> tuple[np.ndarray, list[int]]:
    """How sharp the partials of the default strings are, and how many lie below 16 kHz."""
    cents, count = np.zeros((88, 10)), []
    for i in range(88):
        string = bdsmcore.default_piano_key(21 + i).strings[0]
        first = string.mode_freq(1)
        kept = [n for n in range(1, 11) if string.mode_freq(n) < 16000.0]
        count.append(len(kept))
        for n in kept:
            cents[i, n - 1] = 1200.0 * math.log2(string.mode_freq(n) / (n * first))
            assert string.partial_cents(n) == pytest.approx(cents[i, n - 1], abs=1e-10)
    return cents, count


def second_stretch(cents: np.ndarray, count: list[int], pairs: list[int]) -> np.ndarray:
    """The curve of ADR-0013 A.5 as a least-squares fit: one row for every pair of partials that
    should meet and one for every bend, each multiplied by the root of its weight."""
    rows, wanted = [], []

    def term(weight: float, factors: dict[int, float], want: float) -> None:
        row = np.zeros(88)
        for key, factor in factors.items():
            row[key] = factor
        rows.append(math.sqrt(weight) * row)
        wanted.append(math.sqrt(weight) * want)

    for i in range(76):
        there = [m for m in range(1, 6) if count[i] >= 2 * m and count[i + 12] >= m]
        if pairs[i]:
            weights = {max(m for m in there if m <= pairs[i]): 1.0}
        else:
            weights = {}
            for m in there:
                hz = 2 * m * 440.0 * 2.0 ** ((i + 21 - 69) / 12)
                bell = math.exp(-0.5 * (math.log2(hz / 600.0) / 0.8) ** 2)
                nodes = abs(math.sin(2 * m * math.pi / 8) * math.sin(m * math.pi / 8))
                weights[m] = nodes * bell / m
            total = sum(weights.values())
            weights = {m: w / total for m, w in weights.items()}
        for m, weight in weights.items():
            term(weight, {i + 12: 1.0, i: -1.0}, cents[i, 2 * m - 1] - cents[i + 12, m - 1])
    for i in range(1, 87):
        term(30.0, {i - 1: 1.0, i: -2.0, i + 1: 1.0}, 0.0)
    free = [k for k in range(88) if k != 48]  # A4 stays
    solution = np.zeros(88)
    fit = np.linalg.lstsq(np.array(rows)[:, free], np.array(wanted), rcond=None)
    solution[free] = fit[0]
    return solution


def test_the_stretch_by_another_method():
    """The default strings' curve, by the listening rule, by each pair alone and by a mixture."""
    cents, count = piano_partials()
    mixed = [3] * 20 + [0] * 40 + [1] * 16
    for pairs in ([0] * 76, [1] * 76, [2] * 76, [3] * 76, [4] * 76, mixed):
        curve = bdsmcore.solve_stretch(cents, count, pairs)
        np.testing.assert_allclose(
            curve.cents, second_stretch(cents, count, pairs), atol=1e-9, rtol=0.0
        )
        assert curve.at(440.0) == 0.0


def test_a_stretched_piano():
    """From a temperament to a string: the pitches with the stretch on them, the tension that gives
    one of them, and what is said of a scale that this piano cannot play."""
    cents, count = piano_partials()
    curve = bdsmcore.solve_stretch(cents, count)
    pitches = bdsmcore.temperament_pitches("vallotti", 0, 442.0)
    stretched = bdsmcore.stretched_hz(pitches, curve)
    off = 1200.0 * np.log2(stretched / pitches.hz)
    keys = 69 + 12.0 * np.log2(pitches.hz / 440.0)
    inside = slice(22, 108)
    want = np.interp(keys, np.arange(21, 109), curve.cents)
    fork = np.interp(69 + 12.0 * math.log2(442.0 / 440.0), np.arange(21, 109), curve.cents)
    np.testing.assert_allclose(off[inside], want[inside] - fork, atol=1e-9)

    string = bdsmcore.default_piano_key(40).strings[0]
    string.tension_n = string.tension_for_partial(3, 3.0 * stretched[40])
    assert string.mode_freq(3) == pytest.approx(3.0 * stretched[40], rel=1e-13)
    assert 0.2 < string.strength_share < 0.8

    demand = bdsmcore.string_demand(bdsmcore.scale_pitches([1200.0 * i / 19 for i in range(1, 20)]))
    assert not demand["strings_stay"]
    assert bdsmcore.string_demand(pitches)["strings_stay"]
