# -- Tests / Packing: complex matrices in 8 and 16 bits --------------------------------------------
# OBJECT:    bdsmtools.mics.packing: tiles of 16 rows in 8 bits, blocks of 8 rows in 16 bits.
# INVARIANT: every number comes back within half a step, from the place where the overview of
#            packing.py says it lies.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (packed(), a reader that shares no code with the package).
"""Numbers in few bits, there and back."""

from __future__ import annotations

import mics_piano
import numpy as np
import pytest

from bdsmtools.mics import packing


def some(rows: int, columns: int) -> np.ndarray:
    """Random complex numbers whose columns, and whose rows, differ in size by up to 10^6."""
    rng = np.random.default_rng(rows + columns)
    sizes = 10.0 ** rng.uniform(-3.0, 3.0, size=columns) * 10.0 ** rng.uniform(-3.0, 0.0, (rows, 1))
    return sizes * (rng.normal(size=(rows, columns)) + 1j * rng.normal(size=(rows, columns)))


def test_where_each_number_lies():
    """A matrix whose numbers are small integers, chosen so that no two are alike. By hand: row 17
    and column 2 of 5 is the second row of the second tile (a tile is 16 rows of 5 columns, 160
    bytes), and in it the third column. Its real part stands at 160 + 2 x 32 + 1, the imaginary one
    16 bytes on. In blocks of 8 rows it is row 1 of block 2, and a number has two bytes."""
    rows, columns = 32, 5
    m = np.zeros((rows, columns), complex)
    m[17, 2] = 127 - 5j
    raw, step = packing.tiles(m)
    numbers = raw.view(np.int8)
    assert step.shape == (columns,) and step[2] == 1.0
    assert np.flatnonzero(numbers).tolist() == [160 + 64 + 1, 160 + 64 + 1 + 16]
    assert numbers[225] == 127 and numbers[241] == -5
    raw, step = packing.blocks(m)
    numbers = np.frombuffer(raw.tobytes(), "<i2")
    first = 2 * (16 * columns) + 2 * 16 + 1
    assert step.shape == (4,) and np.flatnonzero(numbers).tolist() == [first, first + 8]
    assert numbers[first] == 32767 and numbers[first + 8] == round(-5 / 127 * 32767)


@pytest.mark.parametrize(("rows", "columns"), [(16, 1), (48, 7), (35, 40)])
def test_a_number_comes_back_within_half_a_step(rows, columns):
    """Real and imaginary part each, for tiles with a step per column and for blocks with one per
    eight rows; read by this test's own reader and by the package's. The step is the largest part
    that shares it over 127, or over 32,767: no smaller one would hold it. The bound has a little
    room for the rounding of the products themselves."""
    m = some(rows, columns)
    raw, step = packing.tiles(m)
    full = -(-rows // 16) * 16
    back = mics_piano.packed(raw, "i1", np.tile(step, (full // 16, 1)), 16, columns)
    np.testing.assert_array_equal(back, packing.from_tiles(raw, step, full))
    assert not back[rows:].any()
    off = back[:rows] - m
    assert (np.maximum(np.abs(off.real), np.abs(off.imag)) <= 0.500001 * step).all()
    top = np.maximum(np.abs(m.real).max(axis=0), np.abs(m.imag).max(axis=0))
    np.testing.assert_allclose(step, top / 127.0)

    raw, step = packing.blocks(m)
    back = mics_piano.packed(raw, "<i2", np.tile(step[:, None], (1, columns)), 8, columns)
    np.testing.assert_array_equal(back, packing.from_blocks(raw, step, columns))
    assert len(back) == -(-rows // 8) * 8 and not back[rows:].any()
    off = back[:rows] - m
    each = np.repeat(step, 8)[:rows, None]
    assert (np.maximum(np.abs(off.real), np.abs(off.imag)) <= 0.500001 * each).all()
    top = np.array(
        [np.maximum(np.abs(b.real), np.abs(b.imag)).max() for b in np.split(m, range(8, rows, 8))]
    )
    np.testing.assert_allclose(step, top / 32767.0)


def test_nothing_but_zeros():
    """A column or a block of zeros has a step too, 1, so that nobody divides by zero."""
    for pack in (packing.tiles, packing.blocks):
        raw, step = pack(np.zeros((16, 3), complex))
        assert not raw.any() and (step > 0.0).all()


def test_rounded_up():
    """To the next multiple, and not beyond a number that is one."""
    assert [packing.rounded_up(n, 16) for n in (0, 1, 15, 16, 17)] == [0, 16, 16, 16, 32]
