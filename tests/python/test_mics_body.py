# -- Tests / Mics body: from a computed soundboard's two files to its shapes -----------------------
# OBJECT:    bdsmtools.mics.body, and the option --body of the command.
# INVARIANT: the sum of the sines is the panel's motion at its points; what the table says of modes
#            and strings comes through unchanged; files of two different boards are refused.
# ENFORCED:  test: this file.
# SEE:       test_body_table.py (the two files); test_mics_files.py (what the command makes).
"""A made-up motion on the panel of the concert grand."""

from __future__ import annotations

import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.body import table
from bdsmtools.body.pianos import Piano
from bdsmtools.fem import mode_table
from bdsmtools.mics import body, make
from bdsmtools.mics.outline import area_m2, inside
from bdsmtools.mics.shapes import MicsError

PIANO = Piano.read("grand_274")
STRINGS = len(PIANO.strings()[0])
# Three modes: each a round hill somewhere on the panel, x, y and its width [m], so far from the
# edge that it has died away there to less than a thousandth.
HILLS = np.array([(0.8, 0.4, 0.07), (1.3, 0.35, 0.065), (0.5, 0.6, 0.07)])


def write(folder, more=(), without=(), modes=3):
    """The two files as body/table.py leaves them: a table of three modes, and their motion on the
    grid of the panel. more and without: arrays of the second file to change or to leave out."""
    outline = body.outline_of(PIANO)
    places = table.grid(outline)
    x, y = places.T
    down = np.stack([np.exp(-0.5 * ((x - u) ** 2 + (y - v) ** 2) / s**2) for u, v, s in HILLS], 1)
    face = {"places_m": places, "sides_m": outline.max(axis=0), "area_m2": 1e-4}
    face |= {"down": down.astype(np.float32)[:, :modes]} | dict(more)
    np.savez(folder / "board-face.npz", **{k: v for k, v in face.items() if k not in without})
    rows = np.random.default_rng(1).normal(size=(3 * STRINGS, 3))
    arrays = {
        "mode.freq_hz": np.array([50.0, 80.0, 125.0]),
        "mode.decay_per_s": np.array([3.0, 4.0, 5.0]),
        "port.weight": rows,
        "string.note": np.arange(STRINGS, dtype=np.uint8),
    }
    recipe = {"piano": PIANO.numbers, "air_density_kg_m3": 1.2}
    meaning = {name: ("", "made up") for name in arrays}
    mode_table.write(folder / "board.bdsmt", mode_table.ModeTable(arrays, meaning, recipe))
    return places, down, rows


@pytest.fixture(autouse=True)
def few_functions(monkeypatch):
    """Waves of 10 cm and longer are enough for the hills, and there are a thousand of them, not
    twenty thousand."""
    monkeypatch.setattr(body, "SHORTEST_RAD_M", 62.8)


def test_the_sines_draw_the_motion(tmp_path):
    """At every point of the panel the sum of the sines is the hill, to 2 thousandths of its height;
    the strings are the table's rows up and down and across, those along the strings by themselves;
    and pitch, loss and the air's density are the table's."""
    places, down, rows = write(tmp_path)
    board = body.read(tmp_path / "board.bdsmt")
    (a, b), (i, j) = board.face.sides_m, board.face.half_waves.T
    waves = np.sin(np.outer(places[:, 0], i * math.pi / a))
    waves *= np.sin(np.outer(places[:, 1], j * math.pi / b))
    assert np.abs(waves @ board.face.amount - down).max() < 2e-3
    np.testing.assert_array_equal(board.strings, rows[: 2 * STRINGS])
    np.testing.assert_array_equal(board.along, rows[2 * STRINGS :])
    np.testing.assert_array_equal(board.freq_hz, [50.0, 80.0, 125.0])
    np.testing.assert_array_equal(board.decay_per_s, [3.0, 4.0, 5.0])
    assert board.air_density_kg_m3 == 1.2 and board.about["piano"] == PIANO.numbers


def test_a_table_with_two_directions(tmp_path):
    """Its board has no motion along the strings; all else is as with three."""
    write(tmp_path)
    path = tmp_path / "board.bdsmt"
    old, before = mode_table.read(path), body.read(path)
    old.arrays["port.weight"] = old.arrays["port.weight"][: 2 * STRINGS]
    mode_table.write(path, old)
    after = body.read(path)
    assert after.along is None and before.along is not None
    np.testing.assert_array_equal(after.strings, before.strings)


def test_the_outline_in_the_microphones_frame():
    """Counterclockwise, from the corner of its rectangle, with the bass side along y = 0; as large
    as the points of the panel say; and the strings press inside it, the highest nearest the
    treble."""
    corner = body.outline_of(PIANO)
    np.testing.assert_allclose(corner.min(axis=0), 0.0, atol=1e-12)
    points = table.grid(corner)
    assert area_m2(corner) == pytest.approx(len(points) * table.GRID_M**2, rel=0.005)
    assert (np.abs(corner[:, 1]) < 1e-3).sum() >= 2
    turned = np.array(PIANO.along_the_strings()).T
    first_pins = PIANO.feet()[0][:, 0] @ turned
    shift = (PIANO.panel(held=False).outline_m @ turned).min(axis=0)
    x, y = (first_pins - shift).T
    assert inside(corner, x, y).all()
    assert y[0] < 0.4 and y[-1] > 1.1 and x[-1] < x[0]


def test_two_files_are_known_by_one_checksum(tmp_path):
    """Another motion of the panel, or another table, is another board."""
    write(tmp_path)
    first = body.read(tmp_path / "board.bdsmt").sha256
    assert first == body.read(tmp_path / "board.bdsmt").sha256
    places, down, _ = write(tmp_path)
    write(tmp_path, {"down": (1.001 * down).astype(np.float32)})
    assert len(places) and body.read(tmp_path / "board.bdsmt").sha256 != first


def test_what_is_refused(tmp_path):
    """No motion beside the table, one mode too few in it, points of another distance, an array too
    few; and a table that does not say which piano it is of."""
    path = tmp_path / "board.bdsmt"
    with pytest.raises(MicsError, match=r"board\.bdsmt is not there"):
        body.read(path)
    write(tmp_path)
    (tmp_path / "board-face.npz").unlink()
    with pytest.raises(MicsError, match=r"board-face\.npz is not there"):
        body.read(path)
    write(tmp_path, modes=2)
    with pytest.raises(MicsError, match="not one motion for each"):
        body.read(path)
    write(tmp_path, {"area_m2": 4e-4})
    with pytest.raises(MicsError, match=r"not 0\.01 m apart"):
        body.read(path)
    write(tmp_path, without=("sides_m",))
    with pytest.raises(MicsError, match="sides_m"):
        body.read(path)
    write(tmp_path)
    old = mode_table.read(path)
    recipe = {"air_density_kg_m3": 1.2}
    mode_table.write(path, mode_table.ModeTable(old.arrays, old.meaning, recipe))
    with pytest.raises(MicsError, match="piano"):
        body.read(path)


def test_the_command_takes_a_table(tmp_path, monkeypatch, capsys):
    """With --body the command reads the table by body.read() and makes the same file as from the
    shapes; it takes one of the two options and not both."""
    board, seen = mics_piano.board(outline=True), []
    monkeypatch.setattr(body, "read", lambda path: seen.append(path) or board)
    arrays = mics_piano.live_table()
    meaning = {name: ("", "made up") for name in arrays}
    live = tmp_path / "live.bdsmt"
    recipe = {"full_board": mics_piano.RECIPE}
    mode_table.write(live, mode_table.ModeTable(arrays, meaning, recipe))
    command = [str(tmp_path), "--body", str(tmp_path / "board.bdsmt"), "--live", str(live)]
    assert make.main(command) == 0
    assert seen == [tmp_path / "board.bdsmt"]
    assert (tmp_path / "live-microphones.bdsmt").exists()
    with pytest.raises(SystemExit):
        make.main([*command, "--shapes", "x"])
    assert "not allowed with" in capsys.readouterr().err
