# -- Blocks / Table: the file with which the engine plays the full board in blocks -----------------
# OBJECT:    the .bdsmt file of a BlockBoard: which arrays it has, in what shape and unit, and what
#            each is for; and the way there and back.
# INVARIANT: what is read back is the BlockBoard that was written, bit for bit; two tables that
#            differ have different recipes, and so different names.
# ENFORCED:  test: tests/python/test_blocks.py (there and back; what a recipe tells apart; which
#            files are refused).
# SEE:       design.py (what the numbers are and how they are made); play.py (how they are used);
#            closing.py (what the core has to work out itself); bdsmtools.fem.mode_table (the file's
#            layout); ADR-0012 9 (the limits).
r"""The full board's table for blocks of 32 samples, for one sample rate.

A block table is a mode table (bdsmtools.fem.mode_table) like the whole board's: named arrays in one
binary file, and beside it a JSON file that says what they are and what they were made from. make.py
writes it.

What is in the file
-------------------
S strings; two rows for each (row s: string s up and down, row S + s: the same string across), or
three (row 2 S + s: along itself, away from the hammers); P points; N modes in rising order of their
frequencies; B bands; J narrow bands; M microphones; K = 32. All these numbers but K are the table's
own: whoever reads it takes them from the arrays. What is not said to be bytes is float64, and is
played as it stands.

    block.rate_hz          1            the sample rate for which all of this holds [Hz]
    block.samples          1            K
    block.top_hz           1            here the modes end: those that the whole board has above are
                                        in the spring [Hz]. At 44.1 kHz it is 19845 at most, 0.45 of
                                        the sample rate, whatever was asked for
    block.along_hz         1            only with three rows a string: from here on the modes stand
                                        still along the strings, and what they give there is in the
                                        spring [Hz]

    string.note, .unison, .bridge  S    bytes, and .arc_m, S: as in the whole board's table
    row.point              rows x 4     bytes: the points that a row reads
    row.point_weight       rows x 4     and by what numbers; its force goes in by the same
    row.own_spring         rows x 3     D, the strings' own springs: how a row answers to a force on
                                        the first, second, third string of its key in the same
                                        direction [1/kg]

    band.edge_hz           B x 2        from where to where each band goes [Hz]; those without modes
                                        are not here
    band.first_mode        B + 1        the first mode of each band, and N
    band.patterns          B            r, its patterns along the bridges
    band.time_in           B K x 12     its patterns of a block's 32 forces, band below band
    band.time_out          B (K+2) x 12 its patterns of the 33 speeds at the samples' edges and, as
                                        the last row, of the place at the block's start over K T
    band<b>.point_weight   P x r        P of design.py: points x patterns
    band<b>.mode_weight    modes x r    M' of design.py: the band's modes x patterns

    narrow.edge_hz         J x 2        from where to where each narrow band goes [Hz]
    narrow.first_mode      J + 1        the first mode of each narrow band, and N
    narrow.band            J            bytes: the band it lies in
    narrow.patterns        J            bytes: t, its patterns in time, 8 or 6
    narrow.mix_in          J 12 x 8     them, made of the band's twelve; unused columns are 0
    narrow.mix_out         J 12 x 8

    mode.freq_hz, .decay_per_s  N       as in the whole board's table
    mode.block_step        N x 4        the state (Omega q, v) after 32 samples from the one before,
                                        row by row
    mode.turn_per_s        N            Omega: the stored energy of a mode is |state|^2 / 2 [J]
    mode.into              N x 16       how the narrow band's patterns push the state: 8 numbers for
                                        Omega q, 8 for v; those behind the first t are 0
    mode.out               N x 16       with which patterns the state is seen, laid out the same
    mode.course            N x 33       for the microphones: the mode's change of speed 0 .. 31
                                        samples after 1 N, and its speed at a block's start under a
                                        swinging force of 1 N
    mode.resistance        N            in samples [T]; `point.lags` have it already, it is here for
                                        the proof
    mode.hear_acceleration, .hear_velocity  N   a microphone's number for the whole board's mode
                                        times this is its number here [kg^-1/2]

    mic.place_m            M x 3        and mic.distance_m, M: as in the whole board's table
    mic.acceleration       M x N        [Pa s^2/m] and mic.velocity [Pa s/m]: in each sample a
                                        microphone gets the sum over the modes of
                                        acceleration (v+ - v) / T + velocity (v+ + v) / 2
    mic.row_acceleration, .row_velocity  M x rows  the same for one mode of the spring's step and of
                                        1 kg behind each row, which the row's force alone pushes:
                                        what is heard of the modes above block.top_hz

    spring.points          P x P        L: the spring's modes at the points [1/kg]
    spring.time_in         K x 2        their one step: its two patterns in time,
    spring.time_out        (K+2) x 2
    spring.into, .out      2 x 2        its numbers, state x pattern,
    spring.block_step      2 x 2        and as for the modes
    spring.turn_per_s      1
    spring.resistance      1            [T]
    spring.lags            K            what one such mode answers to 1 N, its resistance included:
    spring.rest            1            the change of its speed; its place under a steady force [m];
    spring.swing           1            its speed at a block's start under a swinging one [m/s]

    point.bridge           P            bytes: 0 the bass bridge, 1 the treble bridge
    point.direction        P            bytes: 0 up and down, 1 across, 2 along the strings. Those
                                        of the third stand behind all others, and only the third
                                        rows read them
    point.place_m          P            where it stands along its bridge, as string.arc_m
    point.lags             K P x P      the change of speed at the points l samples after a force,
                                        lag below lag: modes, spring and resistances together
    point.rest             P x P        the points' place under steady forces [m/N]
    point.swing            P x P        their speed at a block's start under swinging ones
    point.resistance       P x P        what of these is resistance: that of the modes and the
                                        spring, and what each point along the strings has of its own
                                        [m/(N s)]; for the proof

What is not in it
-----------------
The strings. How they answer depends on their tuning and on the dampers, and the core knows both. So
the core closes the loop itself (closing.py): the table G, from its strings' answers, `point.lags`,
`row.own_spring` and `spring.lags`.

`row.own_spring` and `spring.points` are products of the weights of modes of 1 kg, as all modes are
here. Times `spring.rest` they are a give [m/N].

The recipe
----------
The JSON file says what the table was made from, and the file's name ends with that recipe's hash.
So whoever finds a table by its name has the one that they would make: the same whole board, number
for number, the same choices, the same strings with the same felts, and whether the limits and the
proof were asked for. The strings and their felts change no number of the table, but it is only good
for those that it was checked with.
"""

from __future__ import annotations

import hashlib
import itertools
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.blocks.courses import K
from bdsmtools.blocks.design import (
    TIME_PATTERNS,
    Band,
    BlockBoard,
    NarrowBand,
    Spec,
    SpringPart,
    groups_of_rows,
)
from bdsmtools.blocks.points import READS, Places
from bdsmtools.blocks.stepped import SteppedBoard, below, stepped_board, still_along
from bdsmtools.blocks.strings import String, answers_of
from bdsmtools.fem import mode_table
from bdsmtools.fem.live_board import AXES
from bdsmtools.fem.mode_table import ModeTable

MADE_BY = "bdsmtools.blocks.table 5"  # a new number when the same recipe gives other numbers
MOST_POINTS = 248  # a point's number is a byte, and the points come in groups of eight
MOST = 8  # the patterns in time that a mode has room for
UNISON = 3  # the strings that a key may have

# What each array is, for the JSON file: (unit, meaning). A band's arrays are under "band<b>.".
MEANING = {
    "block.rate_hz": ("Hz", "the sample rate that everything here holds for"),
    "block.samples": ("1", "samples in a block"),
    "block.top_hz": ("Hz", "where the modes end; the whole board's above are in the spring"),
    "block.along_hz": ("Hz", "from here on the modes stand still along the strings"),
    "string.note": ("1", "MIDI note, in the order of the rows"),
    "string.unison": ("1", "which string of the key"),
    "string.bridge": ("1", "0 the bass bridge, 1 the treble bridge"),
    "string.arc_m": ("m", "the string's place along its bridge"),
    "row.point": ("1", "the points that the row reads; rows: strings vertical, across, along"),
    "row.point_weight": ("1", "by what numbers it reads them, and its force goes in"),
    "row.own_spring": ("1/kg", "the row's answer to a force on each string of its key"),
    "band.edge_hz": ("Hz", "from where to where each band goes"),
    "band.first_mode": ("1", "the first mode of each band, and the number of modes"),
    "band.patterns": ("1", "patterns along the bridges"),
    "band.time_in": ("1", "patterns in time of the forces, 32 rows for each band"),
    "band.time_out": ("1", "patterns in time of the speeds and the place, 34 rows a band"),
    "band<b>.point_weight": ("1", "points x patterns: how each point moves with a pattern"),
    "band<b>.mode_weight": ("kg^-1/2", "the band's modes x patterns: how much a mode has of each"),
    "narrow.edge_hz": ("Hz", "from where to where each narrow band goes"),
    "narrow.first_mode": ("1", "the first mode of each narrow band, and the number of modes"),
    "narrow.band": ("1", "the band that it lies in"),
    "narrow.patterns": ("1", "its patterns in time"),
    "narrow.mix_in": ("1", "them, made of the band's, 12 rows a narrow band"),
    "narrow.mix_out": ("1", "the same for the way out"),
    "mode.freq_hz": ("Hz", "as in the whole board's table"),
    "mode.decay_per_s": ("1/s", "as in the whole board's table"),
    "mode.block_step": ("1", "the state (Omega q, v) after a block, 2 x 2"),
    "mode.turn_per_s": ("1/s", "Omega: the energy is half the state's square"),
    "mode.into": ("m/(N s)", "how the patterns push the state, for a mode of 1 kg, 2 x 8"),
    "mode.out": ("1", "with which patterns the state is seen, 2 x 8"),
    "mode.course": ("m/(N s)", "change of speed in each sample after 1 N; speed under a swing"),
    "mode.resistance": ("s/fs", "the resistance that the mode has in point.lags, in samples"),
    "mode.hear_acceleration": ("kg^-1/2", "a microphone's number here over the whole board's"),
    "mode.hear_velocity": ("kg^-1/2", "the same for what it reads of the speed"),
    "mic.place_m": ("m", "where the microphones stand"),
    "mic.distance_m": ("m", "how far from the board"),
    "mic.acceleration": ("Pa s^2/m", "microphones x modes, for (v+ - v) / T"),
    "mic.velocity": ("Pa s/m", "microphones x modes, for (v+ + v) / 2"),
    "mic.row_acceleration": ("Pa s^2/m", "microphones x rows, for a mode of the spring's step"),
    "mic.row_velocity": ("Pa s/m", "and of 1 kg that each row's force pushes alone"),
    "spring.points": ("1/kg", "the spring's modes at the points"),
    "spring.time_in": ("1", "patterns in time of its forces"),
    "spring.time_out": ("1", "of its speeds and its place"),
    "spring.into": ("m/(N s)", "how they push its state, for 1 kg"),
    "spring.out": ("1", "how its state is seen"),
    "spring.block_step": ("1", "its state after a block"),
    "spring.turn_per_s": ("1/s", "its Omega"),
    "spring.resistance": ("s/fs", "in samples"),
    "spring.lags": ("m/(N s)", "its change of speed in each sample after 1 N, for 1 kg"),
    "spring.rest": ("m", "its place under a steady 1 N"),
    "spring.swing": ("m/s", "its speed at a block's start under a swinging 1 N"),
    "point.bridge": ("1", "0 the bass bridge, 1 the treble bridge"),
    "point.direction": ("1", "of the motion that it carries: 0 up and down, 1 across, 2 along"),
    "point.place_m": ("m", "where it stands along its bridge"),
    "point.lags": ("m/(N s)", "the points' change of speed after 1 N, a matrix for each lag"),
    "point.rest": ("m/N", "their place under steady forces"),
    "point.swing": ("m/(N s)", "their speed at a block's start under swinging forces"),
    "point.resistance": ("m/(N s)", "what of point.lags is resistance"),
}


# ==================================================================================================
# There and back
# ==================================================================================================


def to_table(
    board: BlockBoard, stepped: SteppedBoard, whole: ModeTable, recipe: dict[str, Any]
) -> ModeTable:
    """The file's contents for a board made from this whole table by this recipe (`recipe_of`).
    stepped: the board that it was made of (`design.Draft.stepped`)."""
    S, strings = board.row_weight, len(whole["string.note"])
    axes = len(S) // strings
    assert strings * axes == len(S)
    # 1. The rows: four points each, and the strings' own springs key by key.
    point = np.empty((len(S), READS), dtype=np.uint8)
    weight = np.empty((len(S), READS))
    for r, row in enumerate(S):
        point[r] = np.flatnonzero(row)
        weight[r] = row[point[r]]
    own = np.zeros((len(S), UNISON))
    for rows in groups_of_rows(whole["string.note"], axes):
        own[rows[:, None], np.arange(len(rows))] = board.spring_own[np.ix_(rows, rows)]
    # 2. The bands.
    bands = board.bands
    narrow = [(b, q) for b, band in enumerate(bands) for q in band.narrow]
    mixes = np.zeros((2, len(narrow), TIME_PATTERNS, MOST))
    for j, (_, q) in enumerate(narrow):
        mixes[0, j, :, : q.mix_in.shape[1]] = q.mix_in
        mixes[1, j, :, : q.mix_out.shape[1]] = q.mix_out
    n, s = board.modes, board.spring
    arrays = {
        "block.rate_hz": np.array([board.rate_hz]),
        "block.samples": np.array([float(K)]),
        "block.top_hz": np.array([board.top_hz]),
        **{f"string.{x}": whole[f"string.{x}"] for x in ("note", "unison", "bridge", "arc_m")},
        "row.point": point,
        "row.point_weight": weight,
        "row.own_spring": own,
        "band.edge_hz": np.array([[b.low_hz, b.high_hz] for b in bands]),
        "band.first_mode": np.array([float(b.first) for b in bands] + [float(n)]),
        "band.patterns": np.array([float(b.point_weight.shape[1]) for b in bands]),
        "band.time_in": np.concatenate([b.time_in for b in bands]),
        "band.time_out": np.concatenate([b.time_out for b in bands]),
        "narrow.edge_hz": np.array([[q.low_hz, q.high_hz] for _, q in narrow]),
        "narrow.first_mode": np.array([float(q.first) for _, q in narrow] + [float(n)]),
        "narrow.band": np.array([b for b, _ in narrow], dtype=np.uint8),
        "narrow.patterns": np.array([q.mix_in.shape[1] for _, q in narrow], dtype=np.uint8),
        "narrow.mix_in": mixes[0].reshape(-1, MOST),
        "narrow.mix_out": mixes[1].reshape(-1, MOST),
        "mode.freq_hz": whole["mode.freq_hz"][:n],
        "mode.decay_per_s": whole["mode.decay_per_s"][:n],
        "mode.block_step": board.block_step.reshape(n, 4),
        "mode.turn_per_s": board.turn_per_s,
        "mode.into": np.concatenate([b.into for b in bands]).reshape(n, 2 * MOST),
        "mode.out": np.concatenate([b.out for b in bands]).reshape(n, 2 * MOST),
        "mode.course": board.course,
        "mode.resistance": board.resistance,
        "mode.hear_acceleration": stepped.hear_acceleration,
        "mode.hear_velocity": stepped.hear_velocity,
        "mic.place_m": whole["mic.place_m"],
        "mic.distance_m": whole["mic.distance_m"],
        "mic.acceleration": stepped.mic_acceleration,
        "mic.velocity": stepped.mic_velocity,
        "mic.row_acceleration": stepped.row_acceleration,
        "mic.row_velocity": stepped.row_velocity,
        "spring.points": board.spring_points,
        "spring.time_in": s.time_in,
        "spring.time_out": s.time_out,
        "spring.into": s.into,
        "spring.out": s.out,
        "spring.block_step": s.block_step,
        "spring.turn_per_s": np.array([s.turn_per_s]),
        "spring.resistance": np.array([s.resistance]),
        "spring.lags": s.lags,
        "spring.rest": np.array([s.rest]),
        "spring.swing": np.array([s.swing]),
        "point.bridge": board.places.bridge,
        "point.direction": board.places.direction,
        "point.place_m": board.places.arc_m,
        "point.lags": board.lags.reshape(-1, S.shape[1]),
        "point.rest": board.rest,
        "point.swing": board.swing,
        "point.resistance": board.point_resistance,
    }
    for b, band in enumerate(bands):
        arrays[f"band{b}.point_weight"] = band.point_weight
        arrays[f"band{b}.mode_weight"] = band.mode_weight
    if axes > AXES:
        arrays["block.along_hz"] = np.array([board.along_hz])
    return ModeTable(arrays=arrays, meaning=_meaning(arrays), recipe=recipe)


def _meaning(arrays: dict[str, Any]) -> dict[str, tuple[str, str]]:
    """MEANING for these arrays, a band's among them."""
    out = {}
    for name in arrays:
        head, _, tail = name.partition(".")
        general = f"band<b>.{tail}" if head[:4] == "band" and head != "band" else name
        out[name] = MEANING[general]
    return out


def axes_of(blocks: ModeTable) -> int:
    """How many directions of the strings' ends a block table has rows for: 2 or 3."""
    return len(blocks["row.point"]) // len(blocks["string.note"])


def made_of(whole: ModeTable, blocks: ModeTable) -> SteppedBoard:
    """The stepped board that a block table describes (`design.Draft.stepped`), from the whole one
    that it was made from: with the same directions, and with the same modes made spring."""
    stepped = stepped_board(whole, float(blocks["block.rate_hz"][0]), axes_of(blocks))
    stepped = below(stepped, float(blocks["block.top_hz"][0]))
    if axes_of(blocks) == AXES:
        return stepped
    return still_along(stepped, float(blocks["block.along_hz"][0]))


def from_table(table: ModeTable) -> BlockBoard:
    """The BlockBoard that the file describes. Raises ValueError for another kind of table."""
    if "block.samples" not in table.arrays or table["block.samples"][0] != K:
        raise ValueError(f"no table for blocks of {K} samples")
    points = len(table["point.rest"])
    n, note = len(table["mode.turn_per_s"]), table["string.note"]
    S = np.zeros((len(table["row.point"]), points))
    np.put_along_axis(S, table["row.point"].astype(int), table["row.point_weight"], axis=1)
    own = np.zeros((len(S), len(S)))
    for rows in groups_of_rows(note, axes_of(table)):
        own[np.ix_(rows, rows)] = table["row.own_spring"][rows, : len(rows)]
    edges = table["band.first_mode"].astype(int)
    inner = table["narrow.first_mode"].astype(int)
    into = table["mode.into"].reshape(n, 2, MOST)
    out = table["mode.out"].reshape(n, 2, MOST)
    bands = []
    for b, (first, last) in enumerate(itertools.pairwise(edges)):
        narrow = []
        for j in np.flatnonzero(table["narrow.band"] == b):
            t = int(table["narrow.patterns"][j])
            at = slice(j * TIME_PATTERNS, (j + 1) * TIME_PATTERNS)
            narrow.append(
                NarrowBand(
                    *table["narrow.edge_hz"][j].tolist(),
                    int(inner[j]),
                    int(inner[j + 1]),
                    table["narrow.mix_in"][at, :t],
                    table["narrow.mix_out"][at, :t],
                )
            )
        bands.append(
            Band(
                low_hz=float(table["band.edge_hz"][b, 0]),
                high_hz=float(table["band.edge_hz"][b, 1]),
                first=int(first),
                last=int(last),
                point_weight=table[f"band{b}.point_weight"],
                mode_weight=table[f"band{b}.mode_weight"],
                time_in=table["band.time_in"][b * K : (b + 1) * K],
                time_out=table["band.time_out"][b * (K + 2) : (b + 1) * (K + 2)],
                into=into[first:last],
                out=out[first:last],
                narrow=tuple(narrow),
            )
        )
    return BlockBoard(
        rate_hz=float(table["block.rate_hz"][0]),
        top_hz=float(table["block.top_hz"][0]),
        along_hz=float(table["block.along_hz"][0]) if axes_of(table) > AXES else 0.0,
        places=Places(table["point.bridge"], table["point.direction"], table["point.place_m"]),
        row_weight=S,
        bands=tuple(bands),
        block_step=table["mode.block_step"].reshape(n, 2, 2),
        turn_per_s=table["mode.turn_per_s"],
        resistance=table["mode.resistance"],
        course=table["mode.course"],
        spring=SpringPart(
            time_in=table["spring.time_in"],
            time_out=table["spring.time_out"],
            into=table["spring.into"],
            out=table["spring.out"],
            block_step=table["spring.block_step"],
            turn_per_s=float(table["spring.turn_per_s"][0]),
            resistance=float(table["spring.resistance"][0]),
            lags=table["spring.lags"],
            rest=float(table["spring.rest"][0]),
            swing=float(table["spring.swing"][0]),
        ),
        spring_points=table["spring.points"],
        spring_own=own,
        point_resistance=table["point.resistance"],
        lags=table["point.lags"].reshape(K, points, points),
        rest=table["point.rest"],
        swing=table["point.swing"],
    )


# ==================================================================================================
# What it was made from
# ==================================================================================================


def _digest(raw: bytes) -> str:
    """SHA-256 as 64 hexadecimal digits."""
    return hashlib.sha256(raw).hexdigest()


def strings_digest(strings: list[String]) -> str:
    """One number for how the strings answer and for the felts that lie on them (strings.py). In
    single precision, so that it does not change with the last digits, in which two machines may
    differ."""
    felts = [
        x
        for s in strings
        for x in (np.shape(s.felt), np.ravel(s.felt), np.ravel(s.lever), [s.full_kg_s])
    ]
    return _digest(np.concatenate([answers_of(strings).ravel(), *felts]).astype("<f4").tobytes())


def recipe_of(
    whole: ModeTable, rate_hz: float, spec: Spec, strings: list[String], checked: bool
) -> dict[str, Any]:
    """Everything that a block table is made from. strings: those that it is made for, one for each
    row; checked: whether it had to keep the limits and pass the proof before it was written."""
    return {
        "made_by": MADE_BY,
        "rate_hz": float(rate_hz),
        "spec": spec.recipe(),
        "strings": strings_digest(strings),
        "checked": checked,
        "full_board_sha256": _digest(mode_table.to_bytes(whole.arrays)),  # as its own file says
        "full_board": whole.recipe,
    }


def made_from(blocks: ModeTable, whole: ModeTable) -> bool:
    """Whether a block table was made from exactly this whole board."""
    said = blocks.recipe.get("full_board_sha256")
    return said == _digest(mode_table.to_bytes(whole.arrays))


def read_both(whole_path: Path, blocks_path: Path) -> tuple[ModeTable, ModeTable]:
    """A whole board's table and a block table made from it. Raises ValueError if it was made from
    another one or by another version of this package, whose arrays may be others."""
    whole, blocks = mode_table.read(whole_path), mode_table.read(blocks_path)
    said = blocks.recipe.get("made_by")
    if said != MADE_BY:
        raise ValueError(f"{blocks_path} was made by {said!r}, not by {MADE_BY!r}: make it again")
    if not made_from(blocks, whole):
        raise ValueError(f"{blocks_path} was not made from {whole_path}")
    return whole, blocks


def path_beside(whole_path: Path, recipe: dict[str, Any]) -> Path:
    """Where a table is written: beside the whole board's, by its name, the sample rate and the
    first twelve digits of its recipe's hash."""
    key, rate = mode_table.recipe_hash(recipe)[:12], recipe["rate_hz"] / 1000.0
    return whole_path.with_name(f"{whole_path.stem}-blocks-{rate:g}k-{key}.bdsmt")


def is_there(path: Path, recipe: dict[str, Any]) -> bool:
    """Whether a whole table of this recipe lies there. A broken one, and one whose description
    belongs to another, are as good as none."""
    try:
        found = mode_table.read(path).recipe
        return mode_table.recipe_hash(found) == mode_table.recipe_hash(recipe)
    except (OSError, ValueError, KeyError):  # TableError and a broken JSON file are ValueErrors
        return False
