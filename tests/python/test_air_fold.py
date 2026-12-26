# -- Tests / Air fold: a body and its air as one set of modes, against answers known by other means
# OBJECT:    bdsmtools.air.fold: the modes that take the place of a body's own, so that it moves as
#            it does in air.
# INVARIANT: every result is held against something that does not go through the module: numbers
#            worked out by hand, an eigenproblem of linear algebra, or body and air solved together
#            at each frequency.
# ENFORCED:  test: this file.
# SEE:       fold.py's overview (the equations and the three steps); test_air_answers.py (the air's
#            file); test_air_board_table.py (the step in the board's generator); ADR-0008.
"""Folding the air into a body's modes.

Three kinds of air are used. One that is only a weight and a brake, the same at every frequency:
then the results can be written down. One with a tone of its own: then body and air have more tones
together than the body has alone. And the real one of a flat board in an endless wall, from
Rayleigh's integral on a coarse grid (in_a_wall()): it moves a board as a piano's air does, without
the case around it.

The bodies are small, some thirty modes at most, so that the whole file takes ten seconds. The real
board is bdsmtools.air.check_fold's. The tolerances are given with the errors that were measured
when the tests were written (2026-12-23).
"""

from __future__ import annotations

import dataclasses
import math
from collections.abc import Callable

import numpy as np
import pytest
from scipy.linalg import eigh

from bdsmtools.air import fold as f
from bdsmtools.air.answers import AirError, AirOnModes, Answers

RHO, C = 1.2, 343.0
SIDES = (2.1, 1.45)  # the rectangle of the patterns [m]
FREQ = np.concatenate([np.arange(10.0, 100.0, 5.0), np.arange(100.0, 251.0, 10.0)])
CELLS = (18, 12)  # of in_a_wall() for the small board: six and five to the shortest wave on it


# ==================================================================================================
# Airs
# ==================================================================================================


def patterns(along: int, across: int) -> np.ndarray:
    """All pairs of half-waves up to the two numbers."""
    return np.array([(i, j) for i in range(1, along + 1) for j in range(1, across + 1)])


def answers_of(half_waves: np.ndarray, z_at: Callable, freq_hz: np.ndarray = FREQ) -> Answers:
    """Answers with the impedance z_at(f), a symmetric matrix over the patterns."""
    z = np.array([z_at(x) for x in freq_hz])
    upper = np.triu_indices(len(half_waves))
    return Answers(
        lid="open",
        freq_hz=freq_hz,
        half_waves=half_waves,
        sides_m=SIDES,
        resistance=z[:, *upper].real,
        reactance=z[:, *upper].imag,
        density_kg_m3=RHO,
        sound_speed_m_s=C,
    )


def weight_and_brake(mass: np.ndarray, brake: np.ndarray) -> Callable:
    """The impedance of an air that only weighs, i omega mass, and only brakes."""
    return lambda freq_hz: 2j * math.pi * freq_hz * mass + brake


def in_a_wall(freq_hz: float, half_waves: np.ndarray, cells: tuple[int, int]) -> np.ndarray:
    """The impedance of the air on the two faces of a flat board in an endless wall.

    Rayleigh: a piece dA of the face that moves with the velocity v makes the pressure
    i omega rho v e^(-i k R) / (2 pi R) dA at the distance R on its side of the wall. The board is
    cut into cells. A cell's push on itself is the integral over the cell, where 1 / R has a closed
    form and e^(-i k R) is 1 - i k R."""
    (nx, ny), k = cells, 2.0 * math.pi * freq_hz / C
    dx, dy = SIDES[0] / nx, SIDES[1] / ny
    x, y = np.meshgrid((np.arange(nx) + 0.5) * dx, (np.arange(ny) + 0.5) * dy, indexing="ij")
    x, y = x.ravel(), y.ravel()
    r = np.hypot(x[:, None] - x, y[:, None] - y)
    np.fill_diagonal(r, 1.0)
    push = np.exp(-1j * k * r) / r * (dx * dy)
    own = 2.0 * (dx * math.asinh(dy / dx) + dy * math.asinh(dx / dy)) - 1j * k * dx * dy
    np.fill_diagonal(push, own)
    i, j = half_waves.T
    s = np.sin(i * math.pi * x[:, None] / SIDES[0]) * np.sin(j * math.pi * y[:, None] / SIDES[1])
    one_face = 1j * freq_hz * RHO * (s.T @ (push @ s)) * (dx * dy)
    return one_face + one_face.T  # both faces, and symmetric to the last bit


# ==================================================================================================
# The motion of a body, two ways
# ==================================================================================================


def solved(freq_hz: np.ndarray, body: f.Body, z_at: Callable, to: np.ndarray) -> np.ndarray:
    """Velocity per newton at the rows `to` for a force at each of the body's own, (frequencies, to,
    from): body and air solved together at each frequency. z_at(f) is the air on all its modes."""
    w0 = 2.0 * math.pi * body.freq_hz
    out = []
    for freq in freq_hz:
        w = 2.0 * math.pi * freq
        d = np.diag(w0**2 - w * w + 2j * body.decay_per_s * w) + 1j * w * z_at(freq)
        out.append(1j * w * to @ np.linalg.solve(d, body.rows.T))
    return np.array(out)


def of_modes(
    freq_hz: np.ndarray, mode_hz: np.ndarray, decay: np.ndarray, to: np.ndarray, frm: np.ndarray
) -> np.ndarray:
    """The same for modes that know nothing of each other, as the engine runs them."""
    w, w0 = 2.0 * math.pi * freq_hz[:, None], 2.0 * math.pi * mode_hz[None]
    h = 1j * w / (w0**2 - w * w + 2j * decay[None] * w)
    return np.einsum("tk,fk,rk->ftr", to, h, frm)


def wood_alone(body: f.Body, own: f.OwnAir) -> f.Body:
    """The body with what is left of a loss of 2 % per radian, measured in air, for its wood: less
    what the air takes, at least the half. As a rate over the mode's mass without air."""
    wood = np.maximum(0.02 - own.radiated, 0.01)
    rate = 0.5 * wood * 2.0 * math.pi * body.freq_hz * np.sqrt(1.0 + own.mass)
    return dataclasses.replace(body, decay_per_s=rate)


# ==================================================================================================
# Bodies with one mode: by hand
# ==================================================================================================


def one_mode(z: complex) -> tuple[f.Body, Answers]:
    """A body with one mode at 80 Hz that loses 2 % per radian, one row that it moves by 0.7, and an
    air that answers it with i omega Im(z) + Re(z)."""
    half_waves = np.array([[1, 1]])
    amount = np.array([[0.9]])
    air = weight_and_brake(np.array([[z.imag / 0.81]]), np.array([[z.real / 0.81]]))
    body = f.Body(
        np.array([80.0]),
        np.array([0.01 * 2.0 * math.pi * 80.0]),
        f.Face(half_waves, SIDES, amount),
        np.array([[0.7]]),
    )
    return body, answers_of(half_waves, air)


@pytest.mark.parametrize(
    ("loss_has_air", "radiated", "whole"),
    [(True, 0.004, 0.02), (True, 0.03, 0.04), (False, 0.004, 0.024)],
)
def test_the_loss_of_one_mode(loss_has_air, radiated, whole):
    """An air of 0.3 kg per kilogram of the mode lowers its pitch by sqrt(1.3) and its weight at the
    row as well. What it carries off, `radiated` per radian, is contained in a loss that was
    measured in air (the wood gets the rest, 2 % less 0.4), but the wood keeps at least the half
    (1 % and 3), and it comes on top of a loss that is the wood's alone. All of it comes out to
    rounding."""
    wet = 2.0 * math.pi * 80.0 / math.sqrt(1.3)
    body, air = one_mode(radiated * wet * 1.3 + 0.3j)
    spec = f.FoldSpec(to_hz=200.0, with_to_hz=200.0, loss_has_air=loss_has_air)
    out = f.fold(body, air, spec)
    np.testing.assert_allclose(out.freq_hz, [80.0 / math.sqrt(1.3)], rtol=1e-9)
    np.testing.assert_allclose(out.decay_per_s, [0.5 * whole * wet], rtol=1e-9)
    np.testing.assert_allclose(np.abs(out.rows(body.rows)), [[0.7 / math.sqrt(1.3)]], rtol=1e-9)


def test_the_wood_of_an_open_piano_under_another_lid():
    """The loss was measured with the lid open. Under another lid the wood keeps its own part of it,
    and the air's part is the new one. By hand: with the open lid the air weighs 0.3 and takes away
    2 / s from each of two modes of 1 kg, at 80 and at 220 Hz, so the wood has 2 % of 2 pi f
    sqrt(1.3) less 2 / s, or the half. The other air weighs 0.5 and takes away 9 / s: a mode has
    1.5 kg then, and dies away at (wood + 9 / s) / 3 kg. The same for the mode that is folded and
    for the one above the band, at 180 Hz, that stays by itself."""
    freq, half_waves = np.array([80.0, 220.0]), np.array([[1, 1], [2, 1]])
    body = f.Body(freq, 0.01 * math.tau * freq, f.Face(half_waves, SIDES, np.eye(2)), np.eye(2))
    open_lid, other = (
        answers_of(half_waves, weight_and_brake(m * np.eye(2), r * np.eye(2)))
        for m, r in ((0.3, 2.0), (0.5, 9.0))
    )
    out = f.fold(body, other, f.FoldSpec(to_hz=150.0, with_to_hz=300.0), in_the_open=open_lid)
    measured = 0.02 * math.tau * freq * math.sqrt(1.3)
    wood = np.maximum(measured - 2.0, 0.5 * measured)
    np.testing.assert_allclose(out.freq_hz, freq / math.sqrt(1.5), rtol=1e-9)
    np.testing.assert_allclose(out.decay_per_s, (wood + 9.0) / 3.0, rtol=1e-9)


def test_air_that_is_shut_in_is_a_spring():
    """Air that cannot get away is not a weight but a spring, k = 1.2 times the mode's own stiffness
    here: Z = k / (i omega). By hand: omega^2 = omega_0^2 + k, so the mass of the air counts as
    -k / omega^2. The search for the pitch begins at the bare mode's, where that is -1.2, more than
    the mode itself weighs, and it overshoots each time."""
    body, _ = one_mode(0.0)
    stiff = 1.2 * (math.tau * 80.0) ** 2
    pattern = body.face.half_waves
    air = answers_of(pattern, lambda x: np.array([[stiff / 0.81 / (1j * math.tau * x)]]))
    own = f.own_air(body, air, air.on_modes(body.face.amount), f.FoldSpec())
    np.testing.assert_allclose(own.mass, [-1.2 / 2.2], rtol=1e-6)


def test_the_limit_goes_by_the_pitch_in_air():
    """An air of 0.5 kg takes a mode of 1 kg from 80 to 65 Hz. A limit that begins at 70 Hz does not
    touch it, though the bare mode lies above that."""
    body, air = one_mode(0.05 * math.tau * 80.0 + 0.5j)
    limit = f.RadiationLimit(most=0.01, from_hz=70.0, full_hz=75.0)
    own = f.own_air(body, air, air.on_modes(body.face.amount), f.FoldSpec(limit=limit))
    assert own.radiated[0] > 0.03 and own.seen[0] == 1.0


def test_a_root_and_its_mirror_image_are_a_mode():
    """omega_d + i sigma and its mirror image -omega_d + i sigma, both with the scale that _hunt()
    gives a root, add up to the answer of the engine's kind of mode with the frequency
    sqrt(omega_d^2 + sigma^2)."""
    w, g = np.array([500.0 + 60.0j, 900.0 + 20.0j]), np.array([[0.7, -0.2], [0.1, 1.1]])
    omega = np.linspace(100.0, 1500.0, 50)
    got = f._of_roots(w, g, omega)
    np.testing.assert_allclose(got, f._of_modes(np.abs(w), w.imag, g, omega), rtol=1e-12)


# ==================================================================================================
# Airs whose tones linear algebra knows
# ==================================================================================================


def test_an_air_that_only_weighs_is_an_eigenproblem():
    """A constant mass matrix M ties twelve modes together: K x = omega^2 (1 + M) x gives pitches
    and shapes. The wood's losses are not in proportion to the new mass, so they give a rate of
    x^T diag(sigma) x only to first order, and shapes that are not quite real. Pitches within 2e-4
    (5e-5 measured), rates within 1e-3 (1e-4), what each mode does at each row within 0.5 % of the
    largest (0.1 %). A share of the bare modes' strain energy goes over by the strain that each
    brings, (omega_n x_n)^2."""
    rng = np.random.default_rng(11)
    half_waves = patterns(4, 3)
    freq = np.linspace(40.0, 170.0, 12)
    a = rng.normal(size=(12, 12))
    mass = 0.25 * a @ a.T / 12.0
    body = f.Body(
        freq,
        0.01 * 2.0 * math.pi * freq,
        f.Face(half_waves, SIDES, np.eye(12)),
        rng.normal(size=(6, 12)),
    )
    air = answers_of(half_waves, weight_and_brake(mass, np.zeros((12, 12))))
    out = f.fold(body, air, f.FoldSpec(to_hz=200.0, with_to_hz=250.0, steps=60))

    w2, x = eigh(np.diag((2.0 * math.pi * freq) ** 2), np.eye(12) + mass)
    # The wood keeps its 2 % per radian at the pitch that each mode has with its own air.
    sigma = body.decay_per_s * np.sqrt(1.0 + np.diag(mass))
    assert len(out.freq_hz) == 12
    np.testing.assert_allclose(out.freq_hz, np.sqrt(w2) / (2.0 * math.pi), rtol=2e-4)
    np.testing.assert_allclose(out.decay_per_s, (x**2).T @ sigma, rtol=1e-3)
    want = (body.rows @ x) ** 2
    np.testing.assert_allclose(out.rows(body.rows) ** 2, want, atol=0.005 * want.max())
    share, strain = rng.uniform(0.2, 0.7, 12), (freq[:, None] * x) ** 2
    np.testing.assert_allclose(out.shares(share), share @ strain / strain.sum(0), rtol=2e-3)


@pytest.mark.parametrize("steps", [0, 60])
def test_a_tone_of_the_air_itself_is_found(steps):
    """An air with a tone of its own at 130 Hz, with a loss of 10 % per radian: a mass of 1 kg on a
    spring, whose other end follows the sum of h_n times mode n. Left out of the coordinates it is

        Z = omega_a^2 (i omega + 2 sigma_a) h h^T / (omega_a^2 - omega^2 + 2 i sigma_a omega)

    and as a seventh coordinate it makes a body with constant coefficients, whose tones are the
    eigenvalues of a matrix. The search has to find all seven, one more than the body has modes.
    Without a step of the fit the modes are the roots themselves: pitch to 2e-5 and decay to 1e-3
    (4e-6 and 2e-4 measured); off the real axis Z is a cubic, and the air's own tone lies far off
    it. After a fit they are where they were but for their play, a fifth of a half-width in pitch
    and a tenth in decay, and no other mode rings."""
    half_waves = patterns(3, 2)
    freq = np.array([45.0, 71.0, 98.0, 127.0, 149.0, 188.0])
    h = np.array([0.2, 0.3, -0.25, 0.35, 0.3, -0.2])
    wa, sa = 2.0 * math.pi * 130.0, 0.05 * 2.0 * math.pi * 130.0

    def z_at(freq_hz: float) -> np.ndarray:
        w = 2.0 * math.pi * freq_hz
        return wa**2 * (1j * w + 2.0 * sa) / (wa**2 - w * w + 2j * sa * w) * np.outer(h, h)

    body = f.Body(
        freq,
        0.01 * 2.0 * math.pi * freq,
        f.Face(half_waves, SIDES, np.eye(6)),
        np.random.default_rng(3).normal(size=(5, 6)),
    )
    air = answers_of(half_waves, z_at, np.arange(10.0, 290.1, 0.5))
    spec = f.FoldSpec(to_hz=250.0, with_to_hz=250.0, helpers=0, steps=steps, least=0.0)
    own = f.own_air(body, air, air.on_modes(np.eye(6)), spec)
    out = f.fold(body, air, spec)

    stiff = np.zeros((7, 7))
    stiff[:6, :6] = np.diag((2.0 * math.pi * freq) ** 2) + wa**2 * np.outer(h, h)
    stiff[:6, 6] = stiff[6, :6] = -(wa**2) * h
    stiff[6, 6] = wa**2
    loss = 2.0 * np.diag(np.append(wood_alone(body, own).decay_per_s, sa))
    first_order = np.block([[np.zeros((7, 7)), np.eye(7)], [-stiff, -loss]])
    tones = np.linalg.eigvals(first_order)
    tones = tones[tones.imag > 0.0]
    assert len(tones) == 7
    assert (-2.0 * tones.real < 0.05 * np.abs(tones)).all()  # they ring
    for tone in tones:
        k = int(np.argmin(np.abs(2.0 * math.pi * out.freq_hz - abs(tone))))
        pitch = 2e-5 * abs(tone) if steps == 0 else 0.2 * -tone.real
        assert abs(2.0 * math.pi * out.freq_hz[k] - abs(tone)) < pitch
        assert out.decay_per_s[k] == pytest.approx(-tone.real, rel=1e-3 if steps == 0 else 0.105)
    # And no mode of the table rings that is none of them.
    table = np.flatnonzero(out.decay_per_s < 0.0245 * 2.0 * math.pi * out.freq_hz)
    for k in table:
        near = np.min(np.abs(2.0 * math.pi * out.freq_hz[k] - np.abs(tones)))
        assert near < 0.21 * out.decay_per_s[k]


def test_tones_at_the_solvers_own_frequencies():
    """The air is solved every 10 Hz up there. A mode whose bare pitch goes from 126 to 140 Hz in
    small steps, in an air with a tone of its own at 130 Hz: its tone goes from 97 to 102 Hz. It is
    found at every step, right above one of the solver's frequencies as well as between them, and
    rises each time by nearly the same."""
    wa, sa = math.tau * 130.0, 0.1 * math.tau * 130.0

    def z_at(freq_hz: float) -> np.ndarray:
        w = math.tau * freq_hz
        return np.array([[0.3 * wa**2 * (1j * w + 2.0 * sa) / (wa**2 - w * w + 2j * sa * w)]])

    air = answers_of(np.array([[1, 1]]), z_at).on_modes(np.eye(1))
    tones = []
    for pitch in math.tau * np.arange(126.0, 140.0, 0.02):
        body = f._Together(np.array([pitch]), np.array([0.02 * pitch]), air)
        tones.append(f._hunt(body, pitch * (0.8 + 0.01j), np.ones(1, complex)))
    assert None not in tones
    at = np.array([w.real for w, _ in tones]) / math.tau
    assert at[0] < 98.0 and at[-1] > 101.0


def test_two_tones_side_by_side():
    """Two modes that lie 0.3 % apart, closer than they are wide, and a weight that ties them: both
    tones are found, at the pitches of the eigenproblem."""
    half_waves = np.array([[1, 1], [2, 1]])
    freq = np.array([90.0, 90.27])
    mass = np.array([[0.2, 0.0004], [0.0004, 0.2]])
    body = f.Body(freq, 0.01 * math.tau * freq, f.Face(half_waves, SIDES, np.eye(2)), np.eye(2))
    air = answers_of(half_waves, weight_and_brake(mass, np.zeros((2, 2))))
    out = f.fold(body, air, f.FoldSpec(to_hz=200.0, with_to_hz=200.0, helpers=0, steps=0))
    w2, _ = eigh(np.diag((math.tau * freq) ** 2), np.eye(2) + mass)
    np.testing.assert_allclose(out.freq_hz, np.sqrt(w2) / math.tau, rtol=1e-5)


def test_tones_that_ring_are_held():
    """Three modes within 9 Hz that radiate as one: the air brakes the sum of them. Together they
    make one broad tone and two that hardly radiate, at 87.8 and 89.9 Hz, and none of the three has
    a real shape. No small set of modes with real shapes moves the rows like that (the fit stays 19
    to 30 % off around there), and a fit left to itself moves the two tones by a third of their
    half-width and more, to get a little closer. A tone that rings has to stay: its pitch to a fifth
    of the half-width, its decay to a tenth. And no mode rings that is none of them. The tones are
    the eigenvalues of a matrix, as above."""
    freq, h = np.array([85.0, 90.0, 94.0]), np.array([1.61, 0.23, 1.13])
    half_waves, omega = patterns(3, 1), math.tau * np.array([85.0, 90.0, 94.0])
    rows = np.random.default_rng(3).normal(size=(5, 3))
    body = f.Body(freq, 0.005 * omega, f.Face(half_waves, SIDES, np.eye(3)), rows)
    brake = 30.0 * np.outer(h, h)
    air = answers_of(half_waves, weight_and_brake(0.05 * np.eye(3), brake))
    spec = f.FoldSpec(to_hz=160.0, with_to_hz=200.0, steps=300, loss_has_air=False)
    out = f.fold(body, air, dataclasses.replace(spec, worst_error=0.5, worst_face_error=0.9))

    loss = np.diag(0.01 * omega * math.sqrt(1.05)) + brake
    zero, one = np.zeros((3, 3)), np.eye(3)
    first_order = np.block([[zero, one], [-np.diag(omega**2) / 1.05, -loss / 1.05]])
    tones = np.linalg.eigvals(first_order)
    ring = tones[(tones.imag > 0.0) & (-2.0 * tones.real < 0.05 * np.abs(tones))]
    assert len(ring) == 2
    pitch, decay = math.tau * out.freq_hz, out.decay_per_s
    away = np.abs(pitch[:, None] - np.abs(ring)) / -ring.real
    changed = np.abs(np.log(decay[:, None] / -ring.real))
    stands = (away < 0.2001) & (changed < 0.1001)
    assert stands.any(0).all()
    assert (stands.any(1) | (2.0 * decay > 0.049 * pitch)).all()


def test_a_broad_mode_does_not_come_to_ring():
    """The fit by itself: one row, whose exact motion is a tone at 100 Hz that loses 1 % per radian.
    One mode of the fit's begins there with a loss of 8 %. As a tone that is held it cannot become
    narrower than nine tenths of that; as a free mode it would have to become the tone, but stops at
    5 %, where ringing begins."""
    freq = np.exp(np.arange(math.log(50.0), math.log(200.0), 0.003))
    tone = np.array([math.tau * 100.0])
    exact = f._of_modes(tone, 0.005 * tone, np.ones((1, 1)), math.tau * freq)[:, :, None]
    misfit, spec = f._Misfit(freq, exact), f.FoldSpec()
    for held, least in ((True, 0.08 * math.exp(-0.1)), (False, 0.05)):
        start = tone, 0.04 * tone, np.ones((1, 1))
        _, decay, _, _ = misfit.refine(*start, np.array([held]), spec, 200)
        assert (1.0 - 1e-9) * least < 2.0 * decay[0] / tone[0] < 1.02 * least


# ==================================================================================================
# A board in an endless wall
# ==================================================================================================


@dataclasses.dataclass(frozen=True)
class Board:
    """A plate of 15 kg with three weights on it, in the air of an endless wall. The weights mix the
    plate's thirty sines, as a bridge does. 14 rows, and 30 places that the folding never hears of.
    Two modes more slide in the plate's own plane, one at 137 Hz and one at 700; the last three rows
    feel them. The face counts its sines in another order than the answers do."""

    body: f.Body
    air: Answers
    spec: f.FoldSpec
    out: f.Folded
    said: list[str]
    elsewhere: np.ndarray  # (30, modes)

    def low(self) -> AirOnModes:
        """The answers on the modes that are solved together, those below with_to_hz."""
        n = int(np.searchsorted(self.body.freq_hz, self.spec.with_to_hz))
        return self.air.on_modes(self.body.face.on(self.air.half_waves, n))

    def z_at(self, freq_hz: float, seen: float | np.ndarray = 1.0) -> np.ndarray:
        """The air on all modes, straight from the integral, each seen with a factor."""
        a = self.body.face.amount * seen
        return a.T @ in_a_wall(freq_hz, self.body.face.half_waves, CELLS) @ a


@pytest.fixture(scope="module")
def board() -> Board:
    """Folded once for all tests that look at it, in a second or two."""
    half_waves = patterns(6, 5)
    i, j = half_waves.T
    size = 2.0 / math.sqrt(5.0 * SIDES[0] * SIDES[1])  # 5 kg/m2, so that each sine has 1 kg

    def sines(x: float, y: float) -> np.ndarray:
        return size * np.sin(i * math.pi * x / SIDES[0]) * np.sin(j * math.pi * y / SIDES[1])

    mass = np.eye(30)
    for x, y, kg in ((0.7, 0.5, 0.5), (1.3, 0.8, 0.8), (1.7, 0.3, 0.3)):
        mass += kg * np.outer(sines(x, y), sines(x, y))
    own_hz = 20.0 * ((i * SIDES[1] / SIDES[0]) ** 2 + j**2)
    w2, x = eigh(np.diag((2.0 * math.pi * own_hz) ** 2), mass)

    rng = np.random.default_rng(5)
    rows = np.array([sines(*at) for at in rng.uniform(0.1, 0.9, (14, 2)) * SIDES]) @ x
    elsewhere = np.array([sines(*at) for at in rng.uniform(0.05, 0.95, (30, 2)) * SIDES]) @ x
    freq = np.append(np.sqrt(w2) / (2.0 * math.pi), [137.0, 700.0])
    sliding = np.zeros((14, 2))
    sliding[-3:] = [[0.4, 0.1], [-0.3, 0.5], [0.2, -0.6]]
    rows = np.hstack([rows, sliding])
    order = np.argsort(freq)
    amount = np.hstack([size * x, np.zeros((30, 2))])[:, order]
    body = f.Body(
        freq[order],
        0.01 * 2.0 * math.pi * freq[order],
        f.Face(half_waves[::-1], SIDES, amount[::-1]),
        rows[:, order],
    )
    air = answers_of(half_waves, lambda x: in_a_wall(x, half_waves, CELLS))
    spec = f.FoldSpec(to_hz=200.0, with_to_hz=320.0, from_hz=15.0, steps=60)
    said: list[str] = []
    out = f.fold(body, air, spec, say=said.append)
    elsewhere = np.hstack([elsewhere, np.zeros((30, 2))])[:, order]
    return Board(body, air, spec, out, said, elsewhere)


def off(got: np.ndarray, exact: np.ndarray) -> np.ndarray:
    """The relative error over the frequencies, for every pair of rows."""
    return np.sqrt((np.abs(got - exact) ** 2).mean(0) / (np.abs(exact) ** 2).mean(0))


BAND = np.exp(np.arange(math.log(17.0), math.log(224.0), 0.0095))  # all of the report's: 272 steps


def test_the_new_modes_move_as_board_and_air_do(board):
    """The heart of it. Reference: all 32 modes with the whole air, straight from the integral,
    solved at each frequency, to a sixth of an octave beyond the end of the folding. The rows' own
    motion is off by 3.9 % for the middle one and 7.2 at most, that at the 30 other places by 3.6
    and 10.9. The bare modes are off by more than the motion itself."""
    body, out = board.body, board.out
    own = f.own_air(body, board.air, board.low(), board.spec)
    to = np.vstack([body.rows, board.elsewhere])
    exact = solved(BAND, wood_alone(body, own), board.z_at, to)
    got = of_modes(BAND, out.freq_hz, out.decay_per_s, out.rows(to), out.rows(body.rows))
    error, n = off(got, exact), len(body.rows)
    assert np.median(np.diag(error[:n])) < 0.06 and np.diag(error[:n]).max() < 0.10
    assert np.median(error[n:]) < 0.06 and error[n:].max() < 0.15
    bare = of_modes(BAND, body.freq_hz, body.decay_per_s, to, body.rows)
    assert np.median(np.diag(off(bare, exact)[:n])) > 1.0


def test_the_report_tells_the_truth(board):
    """Every number of the report against the same worked out here from the reference of the test
    above: the errors of the rows and of the whole face in every band, for the median row and one in
    ten, and the resistance. The report leaves the air's ties of the modes above 320 Hz out, and
    takes other steps through each band: that makes 0.3 % of the motion, and 0.002 in the
    resistance's ratio."""
    body, out, report = board.body, board.out, board.out.report
    own = f.own_air(body, board.air, board.low(), board.spec)
    truth = wood_alone(body, own)
    face = body.face.amount
    freq = np.exp(np.arange(math.log(15.0), math.log(224.4), 0.005))
    exact = solved(freq, truth, board.z_at, np.vstack([body.rows, face]))
    to = np.vstack([out.rows(body.rows), out.rows(face)])
    got = of_modes(freq, out.freq_hz, out.decay_per_s, to, out.rows(body.rows))
    w, n = math.tau * freq[:, None], len(body.rows)
    np.testing.assert_allclose(report.band_hz, 200.0 * 2.0 ** (np.arange(-10, 1) / 3.0))
    for b, middle in enumerate(report.band_hz):
        s = (freq >= middle * 2 ** (-1 / 6)) & (freq < middle * 2 ** (1 / 6))
        rows = [np.einsum("frr->fr", m[s][:, :n]) / w[s] for m in (got, exact)]
        whole = [
            np.sqrt((np.abs(m[s][:, n:] / w[s][:, None]) ** 2).sum(1)) for m in (exact, got - exact)
        ]
        error = off(*rows)
        all_over = np.sqrt((whole[1] ** 2).mean(0) / (whole[0] ** 2).mean(0))
        assert report.typical[b] == pytest.approx(np.median(error), abs=0.01)
        assert report.tenth[b] == pytest.approx(np.percentile(error, 90), abs=0.015)
        assert report.face_typical[b] == pytest.approx(np.median(all_over), abs=0.01)
        assert report.face_tenth[b] == pytest.approx(np.percentile(all_over, 90), abs=0.015)
    ratio = np.einsum("frr->fr", got[:, :n]).real / np.einsum("frr->fr", exact[:, :n]).real
    assert report.least_resistance == pytest.approx(ratio.min(), abs=0.02)
    assert report.most_resistance == pytest.approx(ratio.max(), rel=0.05)
    assert report.replaced == 9 and report.fitted == len(out.freq_hz) - (32 - 9)
    assert any("9 tones of body and air" in line for line in board.said)


def test_the_report_counts_the_modes_above_the_band(monkeypatch):
    """A mode far above the band gives way like a spring in it, and a row feels that too. By hand:
    one mode at 80 Hz, whose shape comes out of the fit 1.1 times too large, and a stronger one at
    600 Hz, which pushes no air and is not solved together with anything."""
    freq, half_waves = np.array([80.0, 600.0]), np.array([[1, 1]])
    body = f.Body(
        freq,
        0.01 * math.tau * freq,
        f.Face(half_waves, SIDES, np.array([[1.0, 0.0]])),
        np.array([[1.0, 10.0]]),
    )
    air = answers_of(half_waves, weight_and_brake(np.zeros((1, 1)), np.zeros((1, 1))))
    fit = f._fit
    monkeypatch.setattr(f, "_fit", lambda *a: (lambda w, s, p: (w, s, 1.1 * p))(*fit(*a)))
    spec = f.FoldSpec(to_hz=200.0, with_to_hz=300.0, helpers=0, steps=0)
    out = f.fold(body, air, dataclasses.replace(spec, worst_error=1.0, worst_face_error=1.0))
    band = np.exp(np.arange(math.log(200.0 * 2 ** (-1 / 6)), math.log(200.0 * 2 ** (1 / 6)), 0.002))
    w, w0 = math.tau * band[:, None], math.tau * freq
    low, high = (np.array([1.0, 100.0]) / (w0**2 - w * w + 0.02j * w0 * w)).T
    by_hand = 0.21 * np.linalg.norm(low) / np.linalg.norm(low + high)
    assert by_hand == pytest.approx(0.022, abs=0.001)
    assert out.report.typical[-1] == pytest.approx(by_hand, rel=0.02)


def test_where_the_folding_ends():
    """Not at a pitch: there a mode could go out by its own pitch while the tone that takes its
    place lies beyond the end, or stay while the tone comes in as well. The end stands at the lowest
    place, from the pitch that was asked for to 6 % above it, that is a hundredth of that pitch away
    from every mode and tone; if there is none, as far away as it can."""
    for pitch, at in (
        ([150.0, 240.0], 200.0),
        ([197.0, 199.9, 203.0], 205.0),
        ([199.0, 201.0, 203.0, 206.0, 209.0, 211.0, 213.0], 204.5),
    ):
        assert f._end(np.array(pitch), 200.0) == pytest.approx(at, abs=0.051)

    # Two modes that a weight ties so strongly that the upper one, at 91.3 Hz with its own air, has
    # its tone at 92.8. Asked to end between the two, the folding takes in both.
    freq, half_waves = np.array([90.0, 100.0]), np.array([[1, 1], [2, 1]])
    mass = np.array([[0.2, 0.1], [0.1, 0.2]])
    body = f.Body(freq, 0.01 * math.tau * freq, f.Face(half_waves, SIDES, np.eye(2)), np.eye(2))
    air = answers_of(half_waves, weight_and_brake(mass, np.zeros((2, 2))))
    out = f.fold(body, air, f.FoldSpec(to_hz=92.0, with_to_hz=150.0, helpers=0, steps=0))
    w2, _ = eigh(np.diag((math.tau * freq) ** 2), np.eye(2) + mass)

    np.testing.assert_allclose(out.freq_hz, np.sqrt(w2) / math.tau, rtol=1e-4)


def test_a_board_that_the_air_sees_weakened(board):
    """The same with a limit on what a mode radiates, 1 % from 100 Hz up. Reference: every mode's
    motion counts for the air with its own factor, on the way out and on the way back. heard() has
    to give the 30 places as the air sees them, rows() as they are. Without a fit, to save time: off
    by 3.7 and 3.8 % for the middle one of the places, 8.7 at most."""
    body = board.body
    limit = f.RadiationLimit(most=0.01, from_hz=60.0, full_hz=100.0)
    spec = dataclasses.replace(board.spec, limit=limit, steps=0)
    own = f.own_air(body, board.air, board.low(), spec)
    assert own.seen.min() < 0.7
    out = f.fold(body, board.air, spec)
    np.testing.assert_array_equal(out.seen, own.seen)
    rows = out.rows(body.rows)
    truth = wood_alone(body, own)
    for bare, new in (
        (board.elsewhere * own.seen, out.heard(board.elsewhere)),
        (board.elsewhere, out.rows(board.elsewhere)),
    ):
        exact = solved(BAND, truth, lambda x: board.z_at(x, own.seen), bare)
        error = off(of_modes(BAND, out.freq_hz, out.decay_per_s, new, rows), exact)
        assert np.median(error) < 0.08 and error.max() < 0.2

    # The report's error of the face is that of the face as the air sees it.
    band = np.exp(np.arange(math.log(141.5), math.log(178.1), 0.005))
    exact = solved(band, truth, lambda x: board.z_at(x, own.seen), body.face.amount * own.seen)
    got = of_modes(band, out.freq_hz, out.decay_per_s, out.heard(body.face.amount), rows)
    w = math.tau * band[:, None, None]
    share = np.linalg.norm((got - exact) / w, axis=(0, 1)) / np.linalg.norm(exact / w, axis=(0, 1))
    assert out.report.face_typical[-2] == pytest.approx(np.median(share), abs=0.004)


def test_the_air_weighs_on_the_lowest_tone(board):
    """What one hears first of it: the first tone sinks, here from 26.2 to 23.4 Hz. By hand: the air
    on a rigid disk in a wall weighs 8/3 rho a^3 on each face, and a disk as large as the board has
    a = 0.98 m. That makes 6 kg on both, two fifths of the plate. A board that is held at its edge
    moves less of it: a fifth to two fifths of the mode's mass, then."""
    disk = 2.0 * 8.0 / 3.0 * RHO * (SIDES[0] * SIDES[1] / math.pi) ** 1.5
    plate = 5.0 * SIDES[0] * SIDES[1]
    assert disk / plate == pytest.approx(0.4, abs=0.01)
    bare, wet = board.body.freq_hz[0], board.out.freq_hz[0]
    assert 0.2 < (bare / wet) ** 2 - 1.0 < 0.4


def test_a_motion_that_pushes_no_air_stays_as_it_was(board):
    """The two modes in the plate's own plane. The one above the band goes through untouched but for
    rounding. The one in it is a root of its own, and the fit has nothing to gain from it: pitch
    within 1e-4 (2e-6 measured), rate and weights within 3 % (0.2 and 0.6 %)."""
    body, out = board.body, board.out
    rows = out.rows(body.rows)
    above = int(np.argmin(np.abs(out.freq_hz - 700.0)))
    was = int(np.flatnonzero(body.freq_hz == 700.0)[0])
    assert out.freq_hz[above] == pytest.approx(700.0, rel=1e-14)
    assert out.decay_per_s[above] == pytest.approx(body.decay_per_s[was], rel=1e-14)
    np.testing.assert_array_equal(rows[:, above], body.rows[:, was])

    was = int(np.flatnonzero(body.freq_hz == 137.0)[0])
    slides = np.abs(rows[-3:] / np.abs(body.rows[-3:, was])[:, None] - 1.0).max(0)
    k = min(np.flatnonzero(np.abs(out.freq_hz - 137.0) < 1.0), key=lambda k: slides[k])
    assert out.freq_hz[k] == pytest.approx(137.0, rel=1e-4)
    assert out.decay_per_s[k] == pytest.approx(body.decay_per_s[was], rel=0.03)
    np.testing.assert_allclose(np.abs(rows[-3:, k]), np.abs(body.rows[-3:, was]), rtol=0.03)


@pytest.mark.parametrize("loss_has_air", [True, False])
def test_the_modes_above_the_band(board, loss_has_air):
    """Above the band every mode keeps to itself: its pitch and its weights are lower by
    sqrt(1 + mass) of its own air, and it loses what the wood takes and what it radiates. Where 2 %
    were measured in air, that is 2 %, or 1 % and what it radiates if that is more. In the table all
    modes stand by ascending pitch."""
    body = board.body
    spec = dataclasses.replace(board.spec, loss_has_air=loss_has_air, steps=0)
    out = f.fold(body, board.air, spec)
    own = f.own_air(body, board.air, board.low(), spec)
    pitch = body.freq_hz / np.sqrt(1.0 + own.mass)
    above = np.flatnonzero(pitch > spec.to_hz)
    above = above[np.argsort(pitch[above])]
    assert own.radiated[above].max() > 0.003  # some of them are faster than sound
    radiated = own.radiated[above]
    loss = np.maximum(0.02, 0.01 + radiated) if loss_has_air else 0.02 + radiated
    k = np.searchsorted(out.freq_hz, pitch[above] * (1.0 - 1e-12))
    np.testing.assert_allclose(out.freq_hz[k], pitch[above], rtol=1e-12)
    np.testing.assert_allclose(out.decay_per_s[k], loss * math.pi * pitch[above], rtol=1e-12)
    want = (body.rows / np.sqrt(1.0 + own.mass))[:, above]
    np.testing.assert_allclose(out.rows(body.rows)[:, k], want, rtol=1e-12)
    assert (np.diff(out.freq_hz) >= 0.0).all()


def test_the_spring_stays_the_bare_bodys(board):
    """What the modes leave of the body's give at rest is a spring, here of 1 nm/N and less. The new
    modes hold up to 125 times that more than the old ones, and without the correction all of it
    would be taken from the spring. With it, the spring is the old one to 1e-12 of the
    whole give."""
    body, out = board.body, board.out

    def held(rows: np.ndarray, freq_hz: np.ndarray) -> np.ndarray:
        g = rows / (2.0 * math.pi * freq_hz)
        return g @ g.T

    a = np.random.default_rng(8).normal(size=(14, 14))
    spring = 1e-9 * a @ a.T / 14.0
    whole = held(body.rows, body.freq_hz) + spring
    new = out.rows(body.rows)
    left = out.compliance(whole, body.rows) - held(new, out.freq_hz)
    np.testing.assert_allclose(left, spring, atol=1e-12 * np.abs(whole).max())
    trap = whole - held(new, out.freq_hz) - spring
    assert np.abs(np.diag(trap)).max() > 30.0 * np.diag(spring).max()

    # Modes that are not this body's: shapes half as large again.
    wrong = dataclasses.replace(out, _mixture=1.5 * out._mixture)
    with pytest.raises(f.FoldError, match="give at rest by"):
        wrong.compliance(whole, body.rows)


def test_what_stays_of_a_share(board):
    """What is the same for all modes stays, no new share lies outside the old ones, and the modes
    that stay by themselves keep theirs. (The mixtures: the eigenproblem above.)"""
    n, out = len(board.body.freq_hz), board.out
    np.testing.assert_allclose(out.shares(np.ones(n)), 1.0, rtol=1e-12)
    old = np.random.default_rng(2).uniform(0.2, 0.7, n)
    new = out.shares(old)
    assert old.min() <= new.min() and new.max() <= old.max()
    np.testing.assert_array_equal(new[-5:], old[-5:])


# ==================================================================================================
# Each mode with its own air
# ==================================================================================================


def test_waves_on_a_plate_that_ends():
    """own_air()'s closed forms above the solver's range, against Rayleigh's integral over the
    finite board. Waves much slower than sound, (12, 9) at 700 Hz, and much faster, (2, 2) at 1 kHz:
    the mass of the first is off by 0.3 %, the loss of the second by 0.6. Waves at 0.97 and 1.04
    times the wavenumber of sound, (11, 3) and (12, 3) at 1 kHz, where an endless plate's formulas
    have their poles: masses off by 9 and 1 %, losses by 8 and 7."""
    half_waves = np.array([[12, 9], [2, 2], [11, 3], [12, 3]])
    amount = 0.6 * np.eye(4)
    freq = np.array([700.0, 1000.0, 1000.0, 1000.0])
    body = f.Body(freq, np.ones(4), f.Face(half_waves, SIDES, amount), np.ones((1, 4)))
    air = answers_of(half_waves, weight_and_brake(np.eye(4), np.eye(4)))
    own = f.own_air(body, air, air.on_modes(amount[:, :1]), f.FoldSpec(to_hz=100.0))
    pitch = freq / np.sqrt(1.0 + own.mass)
    exact = np.array(
        [
            0.36
            * in_a_wall(pitch[n], half_waves[n : n + 1], (60, 42))[0, 0]
            / (math.tau * pitch[n])
            for n in range(4)
        ]
    )
    assert own.mass[0] == pytest.approx(exact.imag[0], rel=0.03)
    assert own.radiated[1] == pytest.approx(exact.real[1], rel=0.01)
    np.testing.assert_allclose(own.mass[2:], exact.imag[2:], rtol=0.12)
    np.testing.assert_allclose((own.radiated * (1.0 + own.mass))[2:], exact.real[2:], rtol=0.12)


def test_the_limit_on_what_a_mode_radiates(board):
    """With a limit of 1 % from 100 Hz up, and none below 60, no mode above 100 Hz gives the air
    more. Those that gave less keep what they had, those below 60 Hz too. What the air sees less of,
    it sees less of in mass and in loss alike, by the square."""
    body, on = board.body, board.low()
    limit = f.RadiationLimit(most=0.01, from_hz=60.0, full_hz=100.0)
    free = f.own_air(body, board.air, on, board.spec)
    held = f.own_air(body, board.air, on, dataclasses.replace(board.spec, limit=limit))
    pitch = body.freq_hz / np.sqrt(1.0 + free.mass)
    over = (free.radiated > 0.01) & (pitch > 100.0)
    assert over.sum() >= 4
    np.testing.assert_allclose(held.radiated[over], 0.01, rtol=1e-12)
    alone = (free.radiated <= 0.01) | (pitch < 60.0)
    assert alone.sum() >= 4
    for name in ("mass", "radiated", "seen"):
        np.testing.assert_array_equal(getattr(held, name)[alone], getattr(free, name)[alone])
    between = (free.radiated > 0.01) & (pitch > 60.0) & (pitch < 100.0)
    assert between.any() and (held.seen[between] < 1.0).all()
    np.testing.assert_allclose(held.mass, held.seen**2 * free.mass, rtol=1e-12)
    brake = free.radiated * (1.0 + free.mass)
    np.testing.assert_allclose(held.radiated * (1.0 + held.mass), held.seen**2 * brake, rtol=1e-12)


def test_a_face_from_points():
    """A body with an outline of its own, a disk of 1.3 m across in the rectangle, that moves as a
    dome: (1 - r^2 / R^2)^2, and as that times x. From points 2 cm apart to patterns up to 24 x 16
    and back, at places on the disk and beside it: within 5e-3 of the dome's height (1.6e-3)."""
    x, y = (g.ravel() for g in np.meshgrid(np.arange(0.01, 2.1, 0.02), np.arange(0.01, 1.45, 0.02)))

    def dome(x: np.ndarray, y: np.ndarray) -> np.ndarray:
        r2 = ((x - 1.0) ** 2 + (y - 0.7) ** 2) / 0.65**2
        height = np.where(r2 < 1.0, (1.0 - r2) ** 2, 0.0)
        return np.stack([height, height * (x - 1.0)], axis=1)

    inside = dome(x, y)[:, 0] > 0.0
    half_waves = patterns(24, 16)
    points = x[inside], y[inside]
    face = f.Face.sampled(half_waves, SIDES, *points, 0.02**2, dome(*points))
    at = np.random.default_rng(4).uniform(size=(300, 2)) * SIDES
    i, j = half_waves.T
    sines = np.sin(i * math.pi * at[:, :1] / SIDES[0]) * np.sin(j * math.pi * at[:, 1:] / SIDES[1])
    np.testing.assert_allclose(sines @ face.amount, dome(*at.T), atol=5e-3)


def test_a_face_on_other_patterns():
    """The answers name their patterns in their own order. What the face lacks of them is zero, and
    what it has beyond them is left out."""
    face = f.Face(np.array([[1, 1], [2, 1], [1, 2]]), SIDES, np.arange(12.0).reshape(3, 4))
    got = face.on(np.array([[1, 2], [3, 3], [1, 1]]), 2)
    np.testing.assert_array_equal(got, [[8.0, 9.0], [0.0, 0.0], [0.0, 1.0]])


# ==================================================================================================
# What is refused
# ==================================================================================================


def test_answers_that_do_not_fit_the_body(board):
    """Answers that end below the band, that begin above it, for a board of another size, be it for
    the table's lid or for the open one, or that lack patterns in which the body moves. A loss that
    was measured in another air than the one at hand. A body with nothing to fold, or with a tone
    where the fit begins."""
    body, air, spec = board.body, board.air, board.spec

    def cut(which: slice) -> Answers:
        names = ("freq_hz", "resistance", "reactance")
        return dataclasses.replace(air, **{n: getattr(air, n)[which] for n in names})

    with pytest.raises(AirError, match="from 10 to 190 Hz only"):
        f.fold(body, cut(slice(None, -6)), spec)
    with pytest.raises(AirError, match="from 20 to 250 Hz only"):
        f.fold(body, cut(slice(2, None)), spec)
    with pytest.raises(AirError, match=r"\(2.0, 1.45\) m, not \(2.1, 1.45\)"):
        f.fold(body, dataclasses.replace(air, sides_m=(2.0, 1.45)), spec)
    with pytest.raises(AirError, match="to 190 Hz only"):
        f.fold(body, cut(slice(None, -6)), spec, in_the_open=air)
    with pytest.raises(AirError, match="to 190 Hz only"):
        f.fold(body, air, spec, in_the_open=cut(slice(None, -6)))

    few = answers_of(patterns(5, 5), lambda x: in_a_wall(x, patterns(5, 5), CELLS))
    with pytest.raises(AirError, match="3 % of a mode's motion is in patterns that the answers do"):
        f.fold(body, few, spec)
    twice = f.Face(np.vstack([body.face.half_waves] * 2), SIDES, np.vstack([body.face.amount] * 2))
    with pytest.raises(AirError, match="stands twice"):
        f.fold(dataclasses.replace(body, face=twice), air, spec)

    with pytest.raises(AirError, match="the open air is needed too"):
        f.fold(body, dataclasses.replace(air, lid="half"), spec)
    for change in ({"to_hz": 23.0}, {"with_to_hz": 23.0}):
        with pytest.raises(AirError, match="no mode below 23 Hz"):
            f.fold(body, air, dataclasses.replace(spec, **change))
    with pytest.raises(AirError, match="too close to the beginning"):
        f.fold(body, air, dataclasses.replace(spec, from_hz=22.0))
    with pytest.raises(AirError, match="more modes have to be solved together"):
        f.fold(body, air, dataclasses.replace(spec, with_to_hz=170.0))


def test_an_air_that_drives_the_body():
    """answers.read() looks at the patterns one by one. Here each loses energy by itself, and two
    that swing against each other gain some: no air does that, and no modes come out. (The tone that
    grows is not taken in, and without it the resistance of the rows is wrong.)"""
    half_waves = np.array([[1, 1], [2, 1]])
    air = answers_of(
        half_waves, weight_and_brake(np.eye(2) * 0.2, np.array([[1.0, 40.0], [40.0, 1.0]]))
    )
    body = f.Body(
        np.array([80.0, 81.0]),
        np.array([5.0, 5.0]),
        f.Face(half_waves, SIDES, np.eye(2)),
        np.eye(2),
    )
    with pytest.raises(f.FoldError, match="of its true resistance"):
        f.fold(body, air, f.FoldSpec(to_hz=200.0, with_to_hz=200.0, steps=20))


def test_a_wrong_fit_does_not_get_out(board, monkeypatch):
    """The checks at run time, with defects put into the fit's result one at a time: a mode that
    gains energy; all shapes 1.2 times too large; the first mode missing; motions that no row feels
    but the air does. Each is refused with what is wrong. A row that no mode moves is no defect."""
    body, air = board.body, board.air
    spec = dataclasses.replace(board.spec, steps=0)
    fit = f._fit

    def defect(change: Callable) -> None:
        monkeypatch.setattr(f, "_fit", lambda *a: change(*fit(*a)))
        f.fold(body, air, spec)

    def first_gains(w, s, p):
        return w, np.append(-s[0], s[1:]), p

    with pytest.raises(f.FoldError, match="does not lose energy"):
        defect(first_gains)
    with pytest.raises(f.FoldError, match="the rows' motion is off by"):
        defect(lambda w, s, p: (w, s, 1.2 * p))
    with pytest.raises(f.FoldError, match="of its true resistance"):
        defect(lambda w, s, p: (w[1:], s[1:], p[:, 1:]))

    low = body.rows[:, : int(np.searchsorted(body.freq_hz, spec.with_to_hz))]
    unfelt = np.linalg.svd(low)[2][np.linalg.matrix_rank(low) :]
    with pytest.raises(f.FoldError, match="the face's motion is off by"):
        defect(lambda w, s, p: (w, s, p + 0.5 * unfelt.T @ np.ones((len(unfelt), len(w)))))

    monkeypatch.setattr(f, "_fit", fit)
    still = dataclasses.replace(body, rows=np.vstack([body.rows, np.zeros(len(body.freq_hz))]))
    out = f.fold(still, air, spec)
    np.testing.assert_array_equal(out.rows(still.rows)[-1], 0.0)
