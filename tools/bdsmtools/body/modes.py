# -- Body / Modes: every mode of a body up to a frequency, and none missing ------------------------
# OBJECT:    the search for all modes of a body below a frequency, one stretch after the other, with
#            a count that proves that it found them all.
# INVARIANT: every mode below the frequency is there exactly once, in the order of the frequencies,
#            or the search fails: it never returns an incomplete set.
# ENFORCED:  runtime check (Search._agree between neighbors, all_modes at the end); test:
#            tests/python/test_body_modes.py (made-up spectra, and a search that overlooks a mode).
# SEE:       model.py (the modes near one frequency, and the count); ADR-0010 4 and appendix A.5.
"""All modes of a body, slice by slice.

A grand's soundboard has more than ten thousand modes below 21.6 kHz. model.py finds the hundred or
so that are nearest to one frequency. A method that finds "most" of them would leave holes in the
sound, and nobody would notice at once. So the modes are counted, and each gets its number.

A slice
-------
Around a shift s model.py finds the k modes nearest to it. If the farthest of them lies at the
distance r, then these are all modes between s - r and s + r: any other in there would be nearer. So
a slice is a run of modes without a gap. And the factorization for the shift tells how many modes of
the whole body lie below s. If b do, and q of the slice's own, then the slice begins with the mode
number b - q (the lowest mode of the body has the number 0), and all its modes have their numbers.

Neighbors
---------
Two neighboring slices should overlap, so that a few modes are in both. These have their numbers
from two counts and two searches that know nothing of each other, so one can be checked by the
other: the same number has to mean the same frequency. If a search had overlooked a mode, all
numbers beyond it would be off by one, and the frequencies would not agree. If two slices do not
overlap enough, a third is put between them.

Which slice gives the modes that both have? Where two modes have almost the same frequency, any
mixture of the two shapes is nearly as good a pair of modes, and the slices may have found different
mixtures. One mode of the pair must not come from one slice and its partner from the other. So the
cut between two slices is made in the widest gap between two frequencies that both know.

Where the next slice goes
-------------------------
The lowest slice stands a little below zero, so that a body that is free to move does not make the
matrix singular. Each next one is placed beyond the reach of the last by most of that reach, counted
in frequency and not in its square: the modes of a plate lie evenly there, about so many in each
hertz. That leaves a small overlap.

Shapes are long, a million numbers for each mode. Only what `keep` takes from them is stored.

Two meshes
----------
At low frequencies the shapes are smooth, and a coarser mesh with fewer unknowns does as well in
less time. So the low modes may come from one mesh and the high ones from a finer one. They are
joined by their *numbers*. By frequency some would be lost: a finer mesh gives every mode a slightly
lower frequency, by half a percent, say, and 50 Hz are a dozen modes and more. The joint lies where
both meshes have a wide gap between two modes, so that both mean the same two.
"""

from __future__ import annotations

import contextlib
import itertools
import math
import os
from collections.abc import Callable
from contextlib import AbstractContextManager
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from bdsmtools.body.model import Model

Keep = Callable[[np.ndarray], dict[str, np.ndarray]]  # from shapes to arrays with a row for each

LOWEST_HZ = 15.0  # the first shift is minus the square of this
STEP = 0.85  # how far beyond the last slice's end the next shift goes, in parts of its reach
SAME = 1.0e-6  # two slices' values for one mode may differ by this part of it
ALIKE = 0.02  # and two meshes' frequencies for one mode by this part
OVERLAP = 4  # the modes that two neighbors must have in common, at least


def square(frequency_hz: float) -> float:
    """lambda = omega^2 [(rad/s)^2] of a frequency."""
    return (2.0 * math.pi * frequency_hz) ** 2


def hertz(value: np.ndarray | float) -> np.ndarray | float:
    """The frequency of a lambda; 0 Hz for one below zero, which is zero but for rounding."""
    return np.sqrt(np.maximum(value, 0.0)) / (2.0 * math.pi)


@dataclass(frozen=True)
class Slice:
    """The modes nearest to one shift."""

    shift: float  # s [(rad/s)^2]
    first: int  # the number of its lowest mode among all modes of the body
    values: np.ndarray  # lambda of each, rising
    kept: dict[str, np.ndarray]  # what is stored of their shapes, a row for each mode

    @property
    def end(self) -> int:
        """One past the number of its highest mode."""
        return self.first + len(self.values)

    def overlaps(self, higher: Slice) -> bool:
        """Whether a slice further up has enough modes in common with this one."""
        return self.end - higher.first >= OVERLAP

    @property
    def reach(self) -> float:
        """Up to which lambda it has every mode."""
        return self.shift + np.abs(self.values - self.shift).max()

    def value(self, number: int) -> float:
        """lambda of the mode with this number."""
        return float(self.values[number - self.first])


class Search:
    """The search in one body: slices as they are asked for, and their agreement.

    count: k, the modes of a slice. folder: finished slices are kept there, and a slice that is
    found there is not computed again, so a long search can be broken off and taken up. around: what
    surrounds the work on each slice, such as waiting for a lock and holding it. tell: is given a
    line about each slice."""

    def __init__(
        self,
        model: Model,
        keep: Keep,
        count: int = 120,
        folder: Path | None = None,
        around: Callable[[], AbstractContextManager[object]] = contextlib.nullcontext,
        tell: Callable[[str], None] = lambda line: None,
    ):
        self._model, self._keep, self._count = model, keep, min(count, model.count - 2)
        self._folder, self._around, self._tell = folder, around, tell

    def slice_at(self, shift: float) -> Slice:
        """The slice at a shift, from the folder or computed."""
        file = None
        if self._folder is not None:
            name = f"{self._model.fingerprint[:16]}_{self._count}_{shift:.9e}.npz"
            file = self._folder / name
            if file.exists():
                with np.load(file) as stored:
                    kept = {n[5:]: stored[n] for n in stored.files if n.startswith("kept_")}
                    return Slice(shift, int(stored["first"]), stored["values"], kept)
        with self._around():
            values, shapes = self._model.modes_near(shift, self._count)
            first = self._model.below() - int(np.count_nonzero(values < shift))
            found = Slice(shift, first, values, self._keep(shapes))
        self._tell(
            f"{hertz(shift):7.0f} Hz: modes {found.first} to {found.end - 1}, "
            f"{hertz(values[0]):.0f} to {hertz(values[-1]):.0f} Hz"
        )
        if file is not None:
            file.parent.mkdir(parents=True, exist_ok=True)
            half = file.with_suffix(".part.npz")  # so that a broken-off write is never read
            kept = {f"kept_{name}": array for name, array in found.kept.items()}
            np.savez(half, first=found.first, values=found.values, **kept)
            os.replace(half, file)
        return found

    def between(self, low: Slice, high: Slice) -> list[Slice]:
        """The slices that are needed between two so that each overlaps the next, all checked."""
        if low.overlaps(high):
            self._agree(low, high)
            return []
        middle = 0.5 * (math.sqrt(max(low.shift, 0.0)) + math.sqrt(high.shift))
        added = self.slice_at(middle**2)
        return [*self.between(low, added), added, *self.between(added, high)]

    def _agree(self, low: Slice, high: Slice) -> None:
        """The modes that both slices have must have the same frequencies in both."""
        for number in range(max(low.first, high.first), min(low.end, high.end)):
            one, other = low.value(number), high.value(number)
            if abs(one - other) > SAME * max(abs(one), square(LOWEST_HZ)):
                raise RuntimeError(
                    f"mode {number} has {hertz(one):.4f} Hz in one slice and {hertz(other):.4f} "
                    "in the next: a mode has been overlooked"
                )


def parts(slices: list[Slice]) -> list[tuple[Slice, int, int]]:
    """Which modes each of a chain of slices gives to the whole: the slice, the number of the first
    mode that is taken from it, and one past the last. Each slice overlaps the next.

    A slice whose two neighbors overlap without it is not needed and gives nothing. (One that was
    put between two others can turn out so.) The cut between two slices lies in the widest gap
    between two frequencies that both know, and never below the cut before."""
    needed = slices[:1]
    for this, following in itertools.pairwise(slices[1:]):
        if not needed[-1].overlaps(following):
            needed.append(this)
    needed += slices[1:][-1:]

    starts = [needed[0].first]
    for low, high in itertools.pairwise(needed):
        lowest = max(high.first, starts[-1])
        numbers = range(lowest + 1, low.end)  # the first mode from the higher slice is one of these
        gaps = [hertz(low.value(n)) - hertz(low.value(n - 1)) for n in numbers]
        starts.append(numbers[int(np.argmax(gaps))])
    return list(zip(needed, starts, [*starts[1:], needed[-1].end], strict=True))


def joint(lower_hz: np.ndarray, higher: Slice) -> int:
    """The number of the first mode that is taken from a finer mesh: where the smaller of the two
    meshes' gaps below it is widest. lower_hz: the coarser mesh's modes, from number 0 on. higher:
    a slice of the finer one that has some of the last of them too."""
    numbers = np.arange(max(higher.first, 1) + 1, len(lower_hz))
    if len(numbers) < OVERLAP:
        raise RuntimeError("the finer mesh's first slice has none of the coarser one's last modes")
    higher_hz = hertz(higher.values)[numbers - higher.first]
    if np.abs(higher_hz / lower_hz[numbers] - 1.0).max() > ALIKE:
        raise RuntimeError("the two meshes are not of the same body, or one is far too coarse")
    coarse = lower_hz[numbers] - lower_hz[numbers - 1]
    fine = higher_hz - hertz(higher.values)[numbers - 1 - higher.first]
    return int(numbers[np.argmax(np.minimum(coarse, fine))])


def all_modes(
    model: Model,
    up_to_hz: float,
    keep: Keep,
    coarser: tuple[np.ndarray, dict[str, np.ndarray]] | None = None,
    **options,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """The frequencies of all modes below one [Hz], and what `keep` takes from their shapes.

    coarser: what this function has found on a coarser mesh of the same body, up to some lower
    frequency. The search begins near its end then, and the result holds those modes too. (Where the
    two meet, a mode of the finer mesh may lie a little below the last of the coarser one.)
    options: Search's."""
    search = Search(model, keep, **options)
    if coarser is None:
        slices = [search.slice_at(-square(LOWEST_HZ))]
        if slices[0].first != 0 or slices[0].values[0] < slices[0].shift:
            raise RuntimeError("a mode with less than no stiffness: the body's equations are wrong")
        begins = 0
    else:
        # A quarter of a slice below the coarser mesh's last mode, so that there is much to compare.
        near = coarser[0][max(len(coarser[0]) - options.get("count", 120) // 4, 0)]
        slices = [search.slice_at(square(near))]
        begins = joint(coarser[0], slices[0])
    while hertz(slices[-1].reach) < up_to_hz and slices[-1].end < model.count:
        last = slices[-1]
        end, start = math.sqrt(last.reach), math.sqrt(max(last.shift, 0.0))
        following = search.slice_at((end + STEP * (end - start)) ** 2)
        slices += [*search.between(last, following), following]

    values, kept = [], []
    for part, start, end in parts(slices):
        taken = slice(max(start, begins) - part.first, max(end, begins) - part.first)
        values.append(part.values[taken])
        kept.append({name: array[taken] for name, array in part.kept.items()})
    together = np.concatenate(values)
    below = int(np.count_nonzero(together < square(up_to_hz)))

    # The last slice has no neighbor above it. One more count, at the very end, checks it.
    model.shift_to(square(up_to_hz))
    if model.below() != begins + below:
        raise RuntimeError(
            f"{model.below()} modes below {up_to_hz} Hz, and {begins + below} are found"
        )
    frequency_hz = hertz(together[:below])
    found = {n: np.concatenate([k[n] for k in kept])[:below] for n in kept[0]}
    if coarser is None:
        return frequency_hz, found
    lower_hz, lower = coarser
    found = {n: np.concatenate([lower[n][:begins], array]) for n, array in found.items()}
    return np.concatenate([lower_hz[:begins], frequency_hz]), found
