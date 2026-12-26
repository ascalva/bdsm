# -- Tests / Air answers: what the air pushes back, from its file to a body's modes ----------------
# OBJECT:    bdsmtools.air.answers: the file of the air's impedance, the impedance on a body's
#            modes, and its values between the solver's frequencies and a little off the real axis.
# INVARIANT: nothing is lost or bent on the way: what is read is what was written, the answer to a
#            motion does not hang on how the motion is cut into modes, and a file that cannot be the
#            answer of any air is refused with a sentence that says why.
# ENFORCED:  test: this file.
# SEE:       answers.py's overview (the definitions); test_air_fold.py (what is made of them).
"""The air's answers: file, modes, and frequencies in between.

The airs here are made up: smooth matrices with the signs that an air has. The real ones are 200 MB
files outside the repository (bdsmtools.air); bdsmtools.air.check_fold uses them.
"""

from __future__ import annotations

import dataclasses
import json

import numpy as np
import pytest

from bdsmtools.air import answers
from bdsmtools.air.answers import AirError, Answers

HALF_WAVES = np.array([(i, j) for i in range(1, 5) for j in range(1, 4)])  # 12 patterns
UPPER = np.triu_indices(len(HALF_WAVES))


def made_up(freq_hz: np.ndarray, whole) -> Answers:
    """Answers whose impedance at f is whole(f), a symmetric complex matrix over HALF_WAVES."""
    z = np.array([whole(f) for f in freq_hz])
    return Answers(
        lid="open",
        freq_hz=freq_hz,
        half_waves=HALF_WAVES,
        sides_m=(2.1, 1.45),
        resistance=z[:, *UPPER].real,
        reactance=z[:, *UPPER].imag,
        density_kg_m3=1.2,
        sound_speed_m_s=343.0,
        about={"made_by": "a test"},
    )


def symmetric(rng: np.random.Generator) -> np.ndarray:
    """A random symmetric matrix over the patterns with positive eigenvalues."""
    a = rng.normal(size=(len(HALF_WAVES), len(HALF_WAVES)))
    return a @ a.T


def cubic(rng: np.random.Generator):
    """An impedance whose every entry is a polynomial of the third degree in the frequency, with a
    positive real part above zero: a cubic spline through it is the polynomial itself."""
    c = [symmetric(rng) for _ in range(4)]
    d = [symmetric(rng) for _ in range(4)]

    def whole(f):
        x = f / 100.0
        real = c[0] + c[1] * x + c[2] * x**2 + 0.1 * c[3] * x**3
        return real + 1j * (d[0] * x + d[1] * x**2 - 0.1 * d[2] * x**3)

    return whole


def test_the_file_gives_back_what_was_written(tmp_path):
    """Every number to the last bit, and the SHA-256 that the recipe of a table will name."""
    a = made_up(np.linspace(10.0, 300.0, 30), cubic(np.random.default_rng(1)))
    path = answers.write(tmp_path, a)
    assert path.name == "air-open.bdsmt"
    b = answers.read(tmp_path, "open")
    for name in ("freq_hz", "half_waves", "resistance", "reactance"):
        np.testing.assert_array_equal(getattr(b, name), getattr(a, name))
    assert (b.sides_m, b.lid, b.about) == (a.sides_m, a.lid, a.about)
    assert b.sha256 == json.loads(path.with_suffix(".json").read_text())["sha256"]


def test_the_answer_does_not_hang_on_how_a_motion_is_cut_into_modes():
    """Z on modes is A^T Z A. Checked at a frequency of the solver's against the plain product, and
    with the same motions cut into other modes: A Q for A, with Q orthogonal, gives Q^T (...) Q.
    Rounding alone (1e-13 measured). The result is symmetric to the last bit, which the search for
    the roots relies on."""
    rng = np.random.default_rng(2)
    freq = np.linspace(10.0, 300.0, 30)
    whole = cubic(rng)
    a = made_up(freq, whole)
    amount = rng.normal(size=(len(HALF_WAVES), 5))
    on = a.on_modes(amount)
    want = amount.T @ whole(freq[7]) @ amount
    np.testing.assert_allclose(on.at(freq[7]), want, rtol=1e-11)
    q, _ = np.linalg.qr(rng.normal(size=(5, 5)))
    turned = a.on_modes(amount @ q).at(freq[7])
    np.testing.assert_allclose(turned, q.T @ want @ q, atol=1e-11 * np.abs(want).max())
    np.testing.assert_array_equal(on.at(freq[7]), on.at(freq[7]).T)


def test_between_the_frequencies_and_beside_the_real_axis():
    """A cubic spline through a polynomial of the third degree is that polynomial, so its values
    between the solver's frequencies, at complex ones, and its derivative are known. 1e-10 bounds
    the rounding of the spline's own system (3e-13 measured). Above the last frequency the answer
    stays what it is there."""
    freq = np.linspace(10.0, 300.0, 30)
    whole = cubic(np.random.default_rng(3))
    one = np.eye(len(HALF_WAVES))
    on = made_up(freq, whole).on_modes(one)
    np.testing.assert_allclose(on.at(123.4), whole(123.4), rtol=1e-10)
    f = 123.4 + 5.6j
    z, dz = on.near(f)
    # The polynomial's real and imaginary part have real coefficients, so its value at a complex
    # frequency is whole(f) with complex f.
    np.testing.assert_allclose(z, whole(f), rtol=1e-10)
    step = 1e-3
    slope = (whole(f + step) - whole(f - step)) / (2.0 * step)
    np.testing.assert_allclose(dz, slope, atol=1e-8 * np.abs(slope).max())
    np.testing.assert_array_equal(on.at(5000.0), on.at(300.0))


def test_the_cubics_go_over_into_each_other_beside_the_real_axis():
    """Through numbers that are no polynomial every step has a cubic of its own. On the axis they
    meet; 10 Hz beside it, above one of the solver's frequencies, the two sides are 5 % apart.
    near() gives the same from both, their mean. On the axis it is the spline within 3e-4, because
    a neighbor counts a little beyond its own step; where there is none, to rounding."""
    freq = np.linspace(10.0, 300.0, 30)
    on = made_up(freq, lambda x: np.exp(1j * x / 15.0) * np.eye(len(HALF_WAVES))).on_modes(
        np.eye(len(HALF_WAVES))
    )
    left, right = (on.near(100.0 + side * 1e-9 + 10.0j)[0][0, 0] for side in (-1.0, 1.0))
    assert abs(left - right) < 1e-8 * abs(left)
    cubics = [on.spline.c[:, k, 0] @ [1.0, 1j] for k in (8, 9)]  # to the left and to the right
    sides = [np.polyval(c, 100.0 + 10.0j - freq[k]) for c, k in zip(cubics, (8, 9), strict=True)]
    assert 0.02 < abs(sides[0] - sides[1]) / abs(left) < 0.1
    assert left == pytest.approx(0.5 * (sides[0] + sides[1]), rel=1e-7)
    for x, within in ((10.0, 1e-12), (13.0, 1e-12), (87.0, 3e-4), (100.0, 1e-12), (299.0, 1e-12)):
        z, dz = on.near(complex(x))
        np.testing.assert_allclose(z, on.at(x), atol=within)
        slope = on.spline(x, 1) @ [1.0, 1j]
        np.testing.assert_allclose(dz.ravel(), slope, atol=within)


def test_shorter_waves_than_the_solvers_move_the_air_of_an_endless_plate():
    """What the answers say of their own patterns stays as it was. A mode made of shorter ones moves
    a layer of air, 1 / sqrt(kappa^2 - k^2) deep on both faces, and loses nothing to it. Long and
    short waves do not feel each other."""
    rng = np.random.default_rng(6)
    freq = np.arange(100.0, 1501.0, 100.0)
    a = made_up(freq, cubic(rng))
    longest = answers.sines(HALF_WAVES, a.sides_m).max()
    offered = np.array([(i, j) for i in range(1, 9) for j in range(1, 9)])
    more = a.and_shorter(offered)
    short = more.half_waves[len(HALF_WAVES) :]
    kappa = answers.sines(short, a.sides_m)
    assert (more.half_waves[: len(HALF_WAVES)] == HALF_WAVES).all() and kappa.min() > longest
    # As long as the solver's longest, but not one of its own: such a one has no closed form.
    left_out = {(i, j) for i, j in offered} - {(i, j) for i, j in more.half_waves}
    assert left_out and all(np.hypot(i / 2.1, j / 1.45) * np.pi < longest for i, j in left_out)
    # Sound at the last frequency has 0.8 of the wavenumber of the longest short wave at most.
    assert more.freq_hz[-1] < 0.8 * kappa.min() * 343.0 / (2.0 * np.pi) <= more.freq_hz[-1] + 100.0

    amount = np.zeros((len(more.half_waves), 4))
    amount[: len(HALF_WAVES), :2] = rng.normal(size=(len(HALF_WAVES), 2))
    amount[len(HALF_WAVES) :, 2:] = rng.normal(size=(len(short), 2))
    fits = a.freq_hz <= more.freq_hz[-1]
    cut = dataclasses.replace(
        a, freq_hz=freq[fits], resistance=a.resistance[fits], reactance=a.reactance[fits]
    )
    alone = cut.on_modes(amount[: len(HALF_WAVES), :2])
    for f in (100.0, 300.0):
        z = more.on_modes(amount).at(f)
        np.testing.assert_allclose(z[:2, :2], alone.at(f), rtol=1e-12)
        np.testing.assert_array_equal(z, z.T)
        assert not z[:2, 2:].any() and not z[2:, 2:].real.any()
        layer = 2.0 * 1.2 / np.sqrt(kappa**2 - (2.0 * np.pi * f / 343.0) ** 2)
        part = amount[len(HALF_WAVES) :, 2:]
        mass = 2.1 * 1.45 / 4.0 * part.T @ (layer[:, None] * part)
        np.testing.assert_allclose(z[2:, 2:].imag, 2.0 * np.pi * f * mass, rtol=1e-12)
    # Nothing shorter on offer: the answers themselves.
    assert a.and_shorter(HALF_WAVES) is a


def test_files_that_are_no_answers_are_refused(tmp_path):
    """Each defect by itself, and the message says what is wrong. The first is the usual one: the
    files are not in the repository, so the message names the one that is missing."""
    good = made_up(np.linspace(10.0, 300.0, 30), cubic(np.random.default_rng(4)))
    with pytest.raises(AirError, match=r"air-open\.bdsmt is not there.*outside the repository"):
        answers.read(tmp_path, "open")
    with pytest.raises(AirError, match="'closed'"):
        answers.read(tmp_path, "closed")

    def refused(message: str, **change) -> None:
        answers.write(tmp_path, dataclasses.replace(good, **change))
        with pytest.raises(AirError, match=message):
            answers.read(tmp_path, "open")

    broken = good.reactance.copy()
    broken[3, 4] = np.nan
    refused("not finite", reactance=broken)
    refused("one triangle for 12 patterns", resistance=good.resistance[:, :-1])
    refused("ascending", freq_hz=good.freq_hz[::-1])
    refused(
        "four frequencies",
        freq_hz=good.freq_hz[:3],
        resistance=good.resistance[:3],
        reactance=good.reactance[:3],
    )
    # Pattern 1's own answer stands after the 12 numbers of row 0. An air that drives it is none.
    driving = good.resistance.copy()
    driving[5, 12] = -1e-3
    refused("gains energy", resistance=driving)

    # Another lid's file under this one's name, and a file that was changed after it was written.
    path = answers.write(tmp_path, dataclasses.replace(good, lid="half"))
    for end in (".bdsmt", ".json"):
        path.with_suffix(end).replace(tmp_path / f"air-open{end}")
    with pytest.raises(AirError, match="computed for the lid 'half'"):
        answers.read(tmp_path, "open")
    path = answers.write(tmp_path, good)
    raw = bytearray(path.read_bytes())
    raw[-1] ^= 1
    path.write_bytes(raw)
    with pytest.raises(AirError, match="describes another table"):
        answers.read(tmp_path, "open")
