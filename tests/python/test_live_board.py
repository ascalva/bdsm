# -- Tests / Live board: the smaller table for live playing, against the full one it is made from --
# OBJECT:    bdsmtools.fem.live_board: the curve through the points, the shared rows among them, the
#            bands' patterns, each key's own modes above the split, what gives way at rest, the
#            command.
# INVARIANT: what the table says is read back from its arrays alone, as the engine will read them,
#            and held against the full table.
# ENFORCED:  test: this file.
# SEE:       live_board.py's overview (the form and its equations); ADR-0012 3 and 9.
"""The live soundboard's table.

A made-up board does for all of it (made_up_board.py). How close the live board of a real table
comes is ADR-0012's section 9 and live_board_check.py's matter; the tolerances here are those of the
arithmetic, with the errors that were measured when the tests were written (2026-12-25).
"""

from __future__ import annotations

import dataclasses
import math

import numpy as np
import pytest
from made_up_board import made_up_board
from scipy.linalg import qr

from bdsmtools.analysis import live_board_check as check
from bdsmtools.fem import live_board as lb
from bdsmtools.fem import mode_table
from bdsmtools.fem.mode_table import ModeTable


@pytest.fixture(scope="module")
def full() -> ModeTable:
    """The made-up board's full table, with modes to 17 kHz."""
    return made_up_board()


@pytest.fixture(scope="module")
def live(full) -> ModeTable:
    """The live board's table made from it."""
    return lb.make_live_table(full)


def rows_at_strings(live: ModeTable) -> np.ndarray:
    """How the strings move with the shared rows, read from the table as the engine will: each
    string reads four points, each point the rows."""
    points = np.zeros((len(live["string.point"]), len(live["point.arc_m"])))
    string = np.arange(len(points))[:, None]
    np.add.at(points, (string, live["string.point"]), live["string.point_weight"])
    return points @ live["point.row_weight"]


def band_at_strings(live: ModeTable, b: int) -> np.ndarray:
    """What band b's modes do at the strings, by way of the band's patterns and the rows."""
    return rows_at_strings(live) @ live[f"band{b}.row_weight"] @ live[f"band{b}.weight"].T


def run_of(live: ModeTable, what: str) -> np.ndarray:
    """The run of every point or row: 0 vertical bass, 1 vertical treble, 2 across bass, 3 across
    treble."""
    return 2 * live[f"{what}.axis"].astype(int) + live[f"{what}.bridge"]


# ==================================================================================================
# The curve
# ==================================================================================================


@pytest.mark.parametrize("count", [4, 5, 17])
def test_a_place_reads_four_points_that_add_up_to_one(count):
    """Between a string's place and the points there are four numbers at most, none negative, with
    the sum one; and points that say where they lie give a curve that says so too. Measured: 6e-16,
    and 1.5e-12 m, by which the last place is moved off the last knot."""
    place = np.linspace(0.2, 1.7, 301)
    w = lb.spline_weights(place, 0.2, 1.7, count)
    assert w.shape == (301, count) and w.min() >= 0.0
    assert (w > 0.0).sum(axis=1).max() == 4
    np.testing.assert_allclose(w.sum(axis=1), 1.0, atol=1e-14)
    np.testing.assert_allclose(w @ lb.point_places(0.2, 1.7, count), place, atol=1e-11)


def test_strings_read_their_own_bridge_and_direction(live):
    """Each string's points lie on its own bridge and in its own direction, around its own place;
    the points stand in the order of the runs, each run from the bass end."""
    strings = len(live["string.note"])
    used = live["string.point_weight"] > 0.0
    for name, own in (
        ("point.bridge", np.tile(live["string.bridge"], 2)),
        ("point.axis", np.repeat([0, 1], strings)),
    ):
        of_points = live[name][live["string.point"]]
        assert np.all((of_points == own[:, None]) | ~used)
    place = (live["point.arc_m"][live["string.point"]] * live["string.point_weight"]).sum(axis=1)
    np.testing.assert_allclose(place, np.tile(live["string.arc_m"], 2), atol=1e-11)
    run = run_of(live, "point")
    assert np.all(np.diff(run) >= 0)
    for j in range(4):
        assert np.all(np.diff(live["point.arc_m"][run == j]) > 0.0)


def test_points_can_say_what_they_claim():
    """The basis of what the points can say is orthonormal, and the settings that go with it make
    it: string map times setting is the basis, in the strings' units, to rounding. A bridge that is
    given more points than it has strings gets one for each."""
    rng = np.random.default_rng(3)
    arc = np.sort(rng.uniform(0.0, 1.5, 60))
    run = lb._Run(arc, rng.normal(size=(60, 200)), rng.uniform(0.3, 2.0, 60))
    for points in (12, 100):
        run.set_points(points, 1.0e-3)
        assert run.string_map.shape == (60, min(points, 60)) and len(run.place) == min(points, 60)
        np.testing.assert_allclose(run.says.T @ run.says, np.eye(run.says.shape[1]), atol=1e-12)
        got = run.string_map @ run.by_points / run.size[:, None]
        np.testing.assert_allclose(got, run.says, atol=1e-10)
    assert run.lost_at_points(0, 200) < 1e-7  # a point for each string loses nothing


# ==================================================================================================
# Below the split
# ==================================================================================================


def test_patterns_are_counted_right():
    """What the first k patterns of a matrix leave out is the distance to the best that k can do,
    also when the matrix is longer than what the singular values know of it; the fewest are found;
    and the filling goes where the most is left out, until the sum is right or all are used."""
    a = np.random.default_rng(5).normal(size=(8, 30))
    u, s, vt = np.linalg.svd(a, full_matrices=False)
    left_out = lb._left_out(s, math.hypot(np.linalg.norm(a), 2.0))
    for k in range(9):
        missed = np.linalg.norm(a - (u[:, :k] * s[:k]) @ vt[:k])
        assert left_out[k] == pytest.approx(math.hypot(missed, 2.0), rel=1e-9)
    assert lb._fewest(left_out, left_out[3]) == 3 and lb._fewest(left_out, 0.5) == 8
    count = [1, 1, 1, 1]
    lb._fill(count, [np.array(x) for x in ([9, 5, 1, 0], [9, 4, 3, 2], [9, 0.5], [9, 1, 0])], 6)
    assert count == [2, 2, 1, 1]
    lb._fill(count, [np.array(x) for x in ([9, 5, 1, 0], [9, 4, 3, 2], [9, 0.5], [9, 1, 0])], 100)
    assert count == [3, 3, 1, 2]


def misses(full: ModeTable, live: ModeTable, b: int, got: np.ndarray) -> list[float]:
    """The overview's misfit of band b in each of the four runs, for these motions of the strings.
    The size of a string's motion is that in the highest band."""
    first = live["band.first_mode"].astype(int)
    strings = len(full["string.note"])
    weight = full["port.weight"]
    size = np.sqrt((weight[:, first[-2] : first[-1]] ** 2).mean(axis=1, keepdims=True))
    exact = weight[:, first[b] : first[b + 1]] / size
    out = []
    for axis in range(2):
        for side in range(2):
            r = axis * strings + np.flatnonzero(full["string.bridge"] == side)
            out.append(np.linalg.norm((got / size - exact)[r]) / np.linalg.norm(exact[r]))
    return out


def test_every_band_follows_the_strings_within_its_limit(full, live):
    """The modes below the split are the full table's, and what the strings feel of them misses the
    full weights by no more than the band's limit, in each of the four runs; the largest of the four
    misses is the one the table states (to 1e-9)."""
    spec = lb.LiveBoardSpec()
    first = live["band.first_mode"].astype(int)
    edges = np.searchsorted(full["mode.freq_hz"], spec.edges_hz())
    np.testing.assert_array_equal(first, edges)
    for name in ("mode.freq_hz", "mode.decay_per_s", "mode.mass_kg", "mode.role"):
        np.testing.assert_array_equal(live[name], full[name][: first[-1]])
    for name in ("mic.acceleration", "mic.velocity"):
        np.testing.assert_array_equal(live[name], full[name][:, : first[-1]])
    for b, limit in enumerate(spec.misfit):
        missed = misses(full, live, b, band_at_strings(live, b))
        assert max(missed) <= limit
        assert max(missed) == pytest.approx(live["band.misfit"][b], abs=1e-9)


def test_a_good_choice_of_places():
    """The chosen places say what all others do: the shapes come back from their values there, to
    rounding, and no place follows a chosen one by more than 1.05. The pivoted factorization alone
    is not enough for that: on these random shapes it leaves weights up to 1.3."""
    rng = np.random.default_rng(8)
    first_guess = []
    for places, count in ((30, 12), (40, 25), (9, 9), (20, 1)):
        shapes = rng.normal(size=(places, count))
        chosen, weights = lb._choose(shapes)
        assert len(chosen) == count and np.all(np.diff(chosen) > 0)
        np.testing.assert_allclose(weights @ shapes[chosen], shapes, atol=1e-12)
        np.testing.assert_array_equal(weights[chosen], np.eye(count))
        assert np.abs(weights).max() <= 1.05
        pivots = qr(shapes.T, mode="r", pivoting=True)[1][:count]
        first_guess.append(np.abs(np.linalg.solve(shapes[pivots].T, shapes.T)).max())
    assert max(first_guess) > 1.2


def test_rows_are_points_and_patterns_belong_to_rows(live):
    """A shared row stands for one point of the bridge, which moves with it one to one and with no
    other row; the points between follow the rows of their own bridge and direction only, by weights
    of 1.05 at most. The same holds for a band's patterns and the rows."""
    points, rows = run_of(live, "point"), run_of(live, "row")
    levels = [(live["point.row_weight"], live["row.point"], points, rows)]
    for b, counts in enumerate(live["band.patterns"]):
        run = np.repeat(np.arange(4), counts)
        levels.append((live[f"band{b}.row_weight"], live[f"band{b}.pattern_row"], rows, run))
    for weight, chosen, above, below in levels:
        assert weight.shape == (len(above), len(below))
        assert np.all(np.diff(chosen.astype(int)) > 0) and np.array_equal(above[chosen], below)
        np.testing.assert_array_equal(weight[chosen], np.eye(len(below)))
        assert not weight[above[:, None] != below].any() and np.abs(weight).max() <= 1.05


def test_the_work_is_a_small_part_and_fills_the_loops(full, live):
    """The rows come in fours and the bands' patterns in twelves, the lowest band needs fewer than
    some band above it, none has more than there are rows, and one way through the board is under a
    tenth of the full board's products."""
    patterns = live["band.patterns"].astype(int)
    rows = np.bincount(run_of(live, "row"), minlength=4)
    assert rows.sum() % 4 == 0 and np.all(patterns <= rows)
    many = patterns.sum(axis=1)
    assert np.all(many % 12 == 0) and many[0] < many.max()
    modes, maps = lb.products(live)
    assert modes == (np.diff(live["band.first_mode"].astype(int)) * many).sum()
    weights = [live[f"band{b}.row_weight"] for b in range(len(many))]
    assert maps == sum(((w != 0.0) & (w != 1.0)).sum() for w in weights)
    strings = len(full["string.note"])
    assert modes + maps < 0.1 * 2 * strings * len(full["mode.freq_hz"])


def test_no_more_rows_and_patterns_than_needed(full):
    """Before the filling up, one pattern fewer in any run of any band misses the band's limit, even
    if the best shapes are taken that the rows can say. What the rows lose of each band, as a part
    of what they may lose, squared and summed over the bands, is under one in every run (0.50 to
    0.84 measured, the points' part included); with one row fewer it is over one, whichever they are
    (2.3 to 3.8)."""
    spec = lb.LiveBoardSpec(rows_multiple=1, patterns_multiple=1)
    live = lb.make_live_table(full, spec)
    first = live["band.first_mode"].astype(int)
    strings = len(full["string.note"])
    of_string = 2 * np.repeat([0, 1], strings) + np.tile(full["string.bridge"], 2)
    of_row, rows = run_of(live, "row"), rows_at_strings(live)
    size = np.sqrt((full["port.weight"][:, first[-2] : first[-1]] ** 2).mean(axis=1, keepdims=True))
    lost, lost_at_least = np.zeros((2, 4))
    for j in range(4):
        mine = of_string == j
        basis, _ = np.linalg.qr((rows / size)[np.ix_(mine, of_row == j)])  # what the rows can say
        parts = []
        for b, limit in enumerate(spec.misfit):
            exact = (full["port.weight"][:, first[b] : first[b + 1]] / size)[mine]
            exact = exact / np.linalg.norm(exact)
            said = np.linalg.svd(basis.T @ exact, compute_uv=False)
            left_out = np.sqrt(np.maximum(0.0, 1.0 - np.cumsum(said**2)))
            many = int(live["band.patterns"][b, j])
            assert left_out[many - 1] <= limit < (left_out[many - 2] if many > 1 else 1.0)
            lost[j] += (left_out[-1] / (spec.row_share * limit)) ** 2
            parts.append(exact / (spec.row_share * limit))
        shapes = np.linalg.svd(np.concatenate(parts, axis=1), compute_uv=False)
        lost_at_least[j] = (shapes[basis.shape[1] - 1 :] ** 2).sum()
    assert np.all(lost <= 1.0) and np.all(lost_at_least > 1.0)


def test_the_masses_may_be_any(full, live):
    """A table whose modes have other masses, with weights to match, is the same board: the strings
    then move sqrt(m) times as much per coordinate."""
    m = 1.0 + 3.0 * np.abs(np.sin(np.arange(len(full["mode.freq_hz"]))))
    arrays = dict(full.arrays)
    arrays["mode.mass_kg"] = m
    for name in ("port.weight", "mic.acceleration", "mic.velocity"):
        arrays[name] = arrays[name] * np.sqrt(m)
    other = lb.make_live_table(dataclasses.replace(full, arrays=arrays))
    np.testing.assert_allclose(other["own.weight"], live["own.weight"], rtol=1e-12)
    np.testing.assert_allclose(
        other["own.mic_acceleration"], live["own.mic_acceleration"], rtol=1e-9
    )
    kept = np.sqrt(m[: len(live["mode.freq_hz"])])
    got, want = band_at_strings(other, 3), band_at_strings(live, 3)
    here = slice(*live["band.first_mode"][3:5].astype(int))
    np.testing.assert_allclose(got, want * kept[here], atol=1e-10)


# ==================================================================================================
# Above the split, and at rest
# ==================================================================================================


def test_own_modes_keep_the_loss_and_the_give(full, live):
    """Each slice's mode has the slice's sum of squared weights at every string, so the same mean
    loss; and all strings together give way to a slow push as they do through the slice's modes."""
    spec = lb.LiveBoardSpec()
    own = lb.own_modes(full, spec)
    assert own.edges_hz[0] == spec.split_hz and own.edges_hz[-1] == spec.top_hz
    for s in range(len(own.freq_hz)):
        n = slice(*np.searchsorted(full["mode.freq_hz"], own.edges_hz[s : s + 2]))
        g = full["port.weight"][:, n]
        np.testing.assert_allclose(own.weight[:, s] ** 2, (g**2).sum(axis=1), rtol=1e-12)
        give = ((g / full["mode.freq_hz"][n]) ** 2).sum()
        assert (own.weight[:, s] ** 2).sum() / own.freq_hz[s] ** 2 == pytest.approx(give, rel=1e-12)
        assert own.edges_hz[s] < own.freq_hz[s] < own.edges_hz[s + 1]
    np.testing.assert_array_equal(live["own.freq_hz"], own.freq_hz)


def test_the_give_above_makes_the_whole(full, live):
    """What the modes below the split hold and `key.give_above` together are the full board's static
    compliance between the strings of every key."""
    strings, note = len(full["string.note"]), full["string.note"]
    kept = len(live["mode.freq_hz"])
    held = full["port.weight"][:, :kept] / (2.0 * math.pi * full["mode.freq_hz"][:kept])
    scale = np.abs(full["port.compliance"]).max()
    for k in range(88):
        for axis in range(2):
            r = axis * strings + np.flatnonzero(note == 21 + k)
            block = live["key.give_above"][axis * 88 + k].reshape(3, 3)
            u = len(r)
            whole = held[r] @ held[r].T + block[:u, :u]
            np.testing.assert_allclose(
                whole, full["port.compliance"][np.ix_(r, r)], atol=1e-12 * scale
            )
            assert not block[u:].any() and not block[:, u:].any()


def test_own_modes_are_as_loud(full, live):
    """A push at a key's strings is as loud at the first microphone, slice by slice, as through the
    full board's modes, at the frequencies the fit used. Over all keys, both directions and all
    slices the powers differ by 2e-7 in the median and 5% at the 95th percentile; a slice much
    quieter than its neighbors stays too loud, because their modes reach into it."""
    own = lb.own_modes(full, lb.LiveBoardSpec())
    freq, decay = full["mode.freq_hz"], full["mode.decay_per_s"]
    n = slice(*np.searchsorted(freq, own.edges_hz[[0, -1]]))
    strings = len(full["string.note"])
    w_n, w_o = 2.0 * math.pi * freq[n], 2.0 * math.pi * own.freq_hz
    off = []
    for s in range(len(own.freq_hz)):
        low, high = own.edges_hz[s : s + 2]
        w = 2.0 * math.pi * (low + (high - low) * np.arange(8) / 8.0)[:, None]
        accel, vel = full["mic.acceleration"][0, n], full["mic.velocity"][0, n]
        sent = 1j * w * (1j * w * accel + vel) / (w_n**2 - w**2 + 2j * decay[n] * w)
        own_answer = 1j * w * 1j * w / (w_o**2 - w**2 + 2j * own.decay_per_s * w)
        for axis in range(2):
            for k in range(88):
                r = axis * strings + np.flatnonzero(full["string.note"] == 21 + k)
                wanted = (np.abs(sent @ full["port.weight"][r][:, n].T) ** 2).mean()
                weight = np.sqrt((live["own.weight"][r] ** 2).mean(axis=0))
                heard = own_answer @ (weight * live["own.mic_acceleration"][axis * 88 + k])
                off.append(abs((np.abs(heard) ** 2).mean() / wanted - 1.0))
    assert np.median(off) < 1e-3 and np.percentile(off, 95) < 0.1


# ==================================================================================================
# The table and the command
# ==================================================================================================


def test_every_array_is_explained(live):
    """The table says of each of its arrays what it is, and explains nothing that is not there."""
    assert set(live.meaning) == set(live.arrays)


def test_a_table_that_ends_too_low_is_refused(full):
    """The slices need every mode up to their end."""
    arrays = {**full.arrays, "mode.complete_to_hz": np.array([16000.0])}
    with pytest.raises(ValueError, match="ends at 16000 Hz"):
        lb.make_live_table(dataclasses.replace(full, arrays=arrays))


def test_the_command(full, tmp_path, capsys):
    """It writes the table beside the full one, once; made again it is the same bytes; another split
    is another file."""
    path = tmp_path / "board.bdsmt"
    mode_table.write(path, full)
    assert lb.main([str(path), "--unchecked"]) == 0
    (made,) = tmp_path.glob("board-live-*.bdsmt")
    assert "thousand products each way" in capsys.readouterr().out
    assert mode_table.read(made).recipe["full_board"] == {"made": "up"}
    before = made.read_bytes()
    assert lb.main([str(path)]) == 0 and "is there already" in capsys.readouterr().out
    assert lb.main([str(path), "--again", "--unchecked"]) == 0 and made.read_bytes() == before
    assert lb.main([str(path), "--split-hz", "8000", "--unchecked"]) == 0
    assert len(list(tmp_path.glob("board-live-*.bdsmt"))) == 2


def test_the_command_refuses_what_is_too_far_off(tmp_path, capsys, monkeypatch):
    """Without --unchecked the comparison with the full board decides: one missed limit, and there
    is no file, but a line that says which."""
    path = tmp_path / "board.bdsmt"
    mode_table.write(path, made_up_board())
    answer = [check.Verdict("near", "%", (1.0,), (1.0,)), check.Verdict("far", "%", (2.0,), (1.0,))]
    monkeypatch.setattr(check, "compare", lambda full, live, piano: answer)
    assert lb.main([str(path)]) == 1 and not list(tmp_path.glob("board-live-*"))
    out = capsys.readouterr().out
    assert "MISSED far: 2 %, limit 1" in out and "near" not in out and "not written" in out
    answer.pop()
    assert lb.main([str(path)]) == 0 and len(list(tmp_path.glob("board-live-*.bdsmt"))) == 1
