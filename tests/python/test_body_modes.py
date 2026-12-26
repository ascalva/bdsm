# -- Tests / Python: every mode, and none missing --------------------------------------------------
# OBJECT:    tests of tools/bdsmtools/body/modes.py on made-up bodies whose modes are known.
# INVARIANT: the search returns every mode below the frequency once, however they lie; and it fails
#            when a mode is overlooked or counted twice.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       tools/bdsmtools/body/modes.py; tests/python/test_body_model.py (a real plate).
"""The search asks a body for three things: its modes near a shift, their number below it, and
nothing else. So a list of frequencies can play the body. Its shapes are the rows of a unit matrix,
and from what the search keeps of them one can read which modes it returned.
"""

import contextlib
import itertools

import numpy as np
import pytest

from bdsmtools.body.modes import OVERLAP, Slice, all_modes, joint, parts, square


class List:
    """A body that has just these modes [Hz]. It can be told to overlook some of them, by their
    numbers, when it is asked for modes, though not when it counts."""

    def __init__(self, frequency_hz: np.ndarray, overlooked: tuple[int, ...] = ()):
        self.values = np.sort((2.0 * np.pi * np.asarray(frequency_hz, float)) ** 2)
        self.count = len(self.values)
        self.fingerprint = f"{hash(tuple(self.values)):064x}"
        self.overlooked = overlooked
        self.searches = 0
        self._shift = 0.0

    def shift_to(self, shift: float) -> None:
        """Moves the shift, from which below() counts."""
        self._shift = shift

    def below(self) -> int:
        """How many modes lie below it."""
        return int(np.count_nonzero(self.values < self._shift))

    def modes_near(self, shift: float, count: int) -> tuple[np.ndarray, np.ndarray]:
        """The nearest ones, with their shapes."""
        self.shift_to(shift)
        self.searches += 1
        seen = np.setdiff1d(np.arange(self.count), self.overlooked)
        near = np.sort(seen[np.argsort(np.abs(self.values[seen] - shift), kind="stable")[:count]])
        return self.values[near], np.eye(self.count)[near]


def which(shapes: np.ndarray) -> dict[str, np.ndarray]:
    """What is kept of some shapes here: the numbers of their modes."""
    return {"number": np.argmax(shapes, axis=1)}


def spectra() -> dict[str, np.ndarray]:
    """Lists of frequencies as bodies have them, and worse ones."""
    rng = np.random.default_rng(1)
    even = 4.0 + 5.0 * np.arange(1200)
    gap = np.where(even < 3000.0, even, even + 1500.0)
    crowd = np.sort(np.concatenate([even, rng.uniform(2000.0, 2040.0, 200)]))
    return {
        "a plate": even,
        "scattered": np.sort(rng.uniform(10.0, 6000.0, 1200)),
        "pairs": np.sort(np.concatenate([even, even * (1.0 + 1e-12)])),
        "a gap": gap,
        "a crowd": crowd,
        "a free body": np.concatenate([np.zeros(6), even]),
        "a bar": 3.0 * np.arange(1, 60) ** 2,
        "few": np.array([50.0, 120.0, 300.0, 301.0, 900.0, 1500.0, 1501.0, 2200.0]),
    }


@pytest.mark.parametrize("name", list(spectra()))
@pytest.mark.parametrize("count", [20, 60])
@pytest.mark.parametrize("up_to_hz", [700.0, 4321.0, 9000.0])
def test_every_mode_once(name, count, up_to_hz):
    """All modes below the frequency, in their order, whatever the slices are."""
    frequency_hz = np.sort(spectra()[name])
    found_hz, kept = all_modes(List(frequency_hz), up_to_hz, which, count=count)
    expected = np.count_nonzero(frequency_hz < up_to_hz)
    np.testing.assert_array_equal(kept["number"], np.arange(expected))
    np.testing.assert_allclose(found_hz, frequency_hz[:expected], rtol=1e-12, atol=1e-9)


def test_the_slices_overlap_only_a_little():
    """On a plate's spectrum the search needs hardly more slices than its modes fill."""
    body = List(4.0 + 5.0 * np.arange(1200))
    all_modes(body, 5000.0, which, count=60)
    assert 1000 / 60 < body.searches < 1.4 * 1000 / 60


def test_an_overlooked_mode_is_noticed():
    """A search that overlooks one mode, wherever it lies, does not return. If that is the highest
    mode asked for, it may lie above the last shift, where only the count at the end can tell."""
    frequency_hz = 4.0 + 5.0 * np.arange(1000)
    cases = [(number, 4000.0) for number in (0, 1, 57, 300, 555, 700, 797)]
    cases += [(number, float(frequency_hz[number] + 1.0)) for number in range(750, 800, 3)]
    for number, up_to_hz in cases:
        with pytest.raises(RuntimeError, match=r"overlooked|are found|equations are wrong"):
            all_modes(List(frequency_hz, overlooked=(number,)), up_to_hz, which, count=40)


def test_a_search_can_be_taken_up_again(tmp_path):
    """With a folder, slices that are there are read and not computed. Another body does not take
    them for its own."""
    frequency_hz = 4.0 + 5.0 * np.arange(400)
    first = List(frequency_hz)
    found = all_modes(first, 1500.0, which, count=40, folder=tmp_path)
    assert first.searches == len(list(tmp_path.iterdir())) > 3
    for file in sorted(tmp_path.iterdir())[:2]:
        file.unlink()
    again = List(frequency_hz)
    repeated = all_modes(again, 1500.0, which, count=40, folder=tmp_path)
    assert again.searches == 2
    np.testing.assert_array_equal(found[0], repeated[0])
    np.testing.assert_array_equal(found[1]["number"], repeated[1]["number"])
    other = List(frequency_hz + 1.3)
    all_modes(other, 1500.0, which, count=40, folder=tmp_path)
    assert other.searches > 3


def test_what_surrounds_a_slice():
    """`around` is entered and left once for every slice, and `tell` gets a line for each."""
    log = []

    @contextlib.contextmanager
    def around():
        log.append("in")
        yield
        log.append("out")

    body = List(4.0 + 5.0 * np.arange(400))
    all_modes(body, 1500.0, which, count=40, around=around, tell=log.append)
    assert log[:3] == ["in", "out", log[2]] and log[2].startswith("      0 Hz: modes 0 to 39")
    assert [x for x in log if x in ("in", "out")] == ["in", "out"] * body.searches
    assert len(log) == 3 * body.searches


def test_a_body_with_negative_stiffness_is_refused():
    """Its equations would let it gain energy as it moves."""
    body = List(4.0 + 5.0 * np.arange(400))
    body.values[0] = -square(100.0)
    with pytest.raises(RuntimeError, match="equations are wrong"):
        all_modes(body, 1000.0, which, count=40)


def test_the_cut_never_parts_a_pair():
    """Two modes with nearly the same frequency come from the same slice. Here every mode is one of
    such a pair, and each slice marks what it returns."""
    pairs_hz = np.repeat(4.0 + 5.0 * np.arange(500), 2) * np.tile([1.0, 1.0 + 1e-9], 500)
    marks = itertools.count()

    def mark(shapes: np.ndarray) -> dict[str, np.ndarray]:
        """The number of the slice, for each of its modes."""
        return {"slice": np.full(len(shapes), next(marks))}

    _, kept = all_modes(List(pairs_hz), 2000.0, mark, count=30)
    of = kept["slice"][: len(kept["slice"]) // 2 * 2].reshape(-1, 2)
    assert len(np.unique(of)) > 10
    np.testing.assert_array_equal(of[:, 0], of[:, 1])


def test_slices_that_overlap_too_much():
    """However many slices lie over each other, each mode is taken once, from a slice that has it,
    and a slice that the others make superfluous gives none."""
    rng = np.random.default_rng(8)
    values = square(1.0) * np.cumsum(rng.uniform(0.1, 1.0, 400)) ** 2
    for _ in range(200):
        firsts, end = [0], 40
        while end < 380:
            firsts.append(int(rng.integers(firsts[-1], end - OVERLAP + 1)))
            end = max(end, firsts[-1] + 40)
        slices = [Slice(values[n + 20], n, values[n : n + 40], {}) for n in firsts]
        taken = parts(slices)
        assert taken[0][1] == 0 and taken[-1][2] == slices[-1].end
        for (_, _, end), (_, start, _) in itertools.pairwise(taken):
            assert start == end
        for part, start, end in taken:
            assert part.first <= start < end <= part.end
        assert len(taken) < 400 / 40 * 3


# ==================================================================================================
# Two meshes
# ==================================================================================================


def test_two_meshes_are_joined_by_number():
    """The coarser mesh has every mode too high, the more the higher it lies: by 0.4% at 2 kHz, two
    modes' distance. Joined, every mode is there once, the low ones from the coarser mesh."""
    rng = np.random.default_rng(3)
    fine_hz = np.sort(rng.uniform(10.0, 6000.0, 1500))
    coarse_hz = fine_hz * (1.0 + 0.004 * (fine_hz / 2000.0) ** 2)
    lower = all_modes(List(coarse_hz), 2000.0, which, count=40)
    fine = List(fine_hz)
    found_hz, kept = all_modes(fine, 5000.0, which, coarser=lower, count=40)
    np.testing.assert_array_equal(kept["number"], np.arange(np.count_nonzero(fine_hz < 5000.0)))
    is_coarse = np.isclose(found_hz, coarse_hz[: len(found_hz)], rtol=1e-9)
    begins = int(np.argmin(is_coarse[50:])) + 50
    assert is_coarse[:begins].all() and 0.9 * len(lower[0]) < begins <= len(lower[0])
    np.testing.assert_allclose(found_hz[begins:], fine_hz[begins : len(found_hz)], rtol=1e-12)
    # By frequency modes would have been lost: this is how many the finer mesh has more.
    assert np.count_nonzero(fine_hz < 2000.0) > len(lower[0])
    assert fine.searches < 1.6 * (len(found_hz) - begins) / 40 + 2


def test_the_joint_lies_in_a_gap_of_both_meshes():
    """Both meshes have a wide gap below mode 95, and each has another one of its own."""
    coarse_hz = 10.0 * np.arange(1, 101)
    fine_hz = 0.998 * 10.0 * np.arange(1, 141)
    for hz, own in ((coarse_hz, 90), (fine_hz, 93)):
        hz[own:] += 9.0
        hz[95:] += 5.0
    higher = Slice(square(900.0), 80, square(1.0) * fine_hz[80:120] ** 2, {})
    assert joint(coarse_hz, higher) == 95
    with pytest.raises(RuntimeError, match="none of the coarser"):
        joint(coarse_hz[:83], higher)
    with pytest.raises(RuntimeError, match="not of the same body"):
        joint(1.05 * coarse_hz, higher)
