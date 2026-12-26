# -- Air / Fold: a body and the air that hangs on it, as one set of modes --------------------------
# OBJECT:    the modes that take the place of a soundboard's own, so that it moves as it does in
#            air: the body's modes, the air's answers and the places where strings pull go in, and a
#            new set of modes comes out, with everything a table needs to go over to it.
# INVARIANT: every new mode loses energy, so nothing that pushes at a row gets energy back from the
#            set in the mean; a tone of body and air that rings, and that the rows can hear, is in
#            the set at its pitch and with its decay; the typical row, and the face as the air sees
#            it, move as body and air solved together do, within the errors that the report states;
#            the spring that the body's own modes leave below them stays as it was.
# ENFORCED:  structural (the fit gives a ringing tone no more play than FoldSpec.pitch_play and
#            decay_play); at run time: fold() and Folded.compliance() raise FoldError where one of
#            the others does not hold; test: tests/python/test_air_fold.py (bodies and airs made up
#            so that the answer is known); by hand: bdsmtools.air.check_fold (the real board,
#            ADR-0008's numbers).
# SEE:       ADR-0008 4.1, 5.1 and appendix A.2 (the decision, the derivation, what one hears);
#            answers.py (the air); fem/board_table.py (who calls this); ADR-0004 3.3 (the spring).
"""The modes of a body with the air that hangs on it.

A soundboard that moves has to push the air aside. The air hangs on it like a weight, so its tones
sink: a piano's lowest from 40 to 35 Hz. The air carries energy away as sound, so tones that
radiate well die sooner. And because all parts of the board move the same air, it ties the board's
modes to each other.

The engine knows one kind of thing that sounds: a bank of modes, each a mass on a spring with some
loss. A board with its air is such a thing too, as long as nothing about the air changes while one
plays. This module looks for its modes. The engine then runs them like any others, and the air costs
next to nothing.

The equations
-------------
Let q_n be the coordinates of the bare body's modes [m sqrt(kg)], each with the modal mass 1 kg. In
a steady motion at the frequency omega (time runs as e^(+i omega t))

    (omega_n^2 - omega^2 + 2 i sigma_n omega) q_n + i omega sum_m Z_nm(omega) q_m = f_n

    omega_n     the body's own frequencies, without air [1/s]
    sigma_n     their decay rates, from what the wood swallows [1/s]
    Z_nm        the air on the modes: its push on n per velocity of m [1/s] (answers.py)
    f_n         the push on mode n: (a row's weight for n) times (the force at that row)

or D(omega) q = f. A row r is a place and a direction in which a string pulls. Per newton there, the
place moves with the velocity

    Y(omega) = i omega  r D(omega)^-1 r^T                       "the body and its air, together"

What the engine can run is instead a sum over modes that know nothing of each other,

    Y(omega) = i omega  sum_k g_k^2 / (omega_k^2 - omega^2 + 2 i sigma_k omega),   g_k = r . P_k

with a frequency omega_k, a decay sigma_k and a shape P_k each. P_k says how much of every bare mode
the new mode k holds, so whatever is known of the bare modes, at any place, is known of it too. To
be found are omega_k, sigma_k and P_k, such that the second Y is the first.

Step 1: the roots
-----------------
Left alone, body and air can swing only in such a way that D(w) x = 0. This has solutions x at
certain complex frequencies w = omega_d + i sigma: tones that die away as e^(-sigma t). They are the
true modes of the two together. Near each of them D^-1 is -x x^T / (2 omega_d (omega - w)), with x
scaled for that, so they are most of the answer. If the air were a constant mass, a textbook
eigenproblem would give them all. But Z changes with the frequency, so they are hunted one by one
(_hunt), by Newton's method from a guess: first from every bare mode at the pitch that its own air
gives it, then from the places where the exact motion still differs most from the sum of the roots
found so far.

Step 2: the fit
---------------
The roots are not yet a table, for two reasons.

- Their shapes are complex: not all parts of the board pass through zero at the same moment. A mode
  of the engine is real. It gets the real part of a root's shape, and where the imaginary part is
  large, that goes in as a second mode at the same pitch, for the fit to work with.
- Between its tones the board gives more to the air than any root says, because a slow mode that is
  shaken faster than its own pitch radiates better than at its pitch. A few very broad modes stand
  for that ("helpers", three to an octave with a loss factor of 0.5, each in two shapes).

From there all omega_k, sigma_k and P_k are moved until the motion of all rows is close to the exact
one, by least squares over the frequencies (_Misfit). Two things are held. A tone that rings, one
that loses less than 5 % of its energy per radian, is a tone that one can hear by itself, so it
keeps its pitch to a fifth of its own half-width and its decay to a tenth. And the other modes have
to stay broader than that, so that no tone comes in that is none. Modes that add next to nothing are
left out. Then some 90 modes stand below 1 kHz for today's board, which has 64 there without air.

It never gets all the way. Where two tones lie closer together than they are wide, and radiate as
one, no small set of modes with real shapes moves every row as they do. On today's board one string
in ten is off by a quarter around 100 Hz, where three tones lie within 10 Hz and the lowest of them
is 14 Hz wide. The report says how far off each third of an octave is, and fold() refuses a bad one.

The fit is a search that ends after a number of steps. On another machine, or with another number of
threads, it ends at slightly different modes, whose sum is as close to the exact motion. So a table
with air is known by its own SHA-256, not by its recipe alone.

Step 3: the modes above
-----------------------
From 1 kHz up the air moves the pitches of today's board by a few cents and hardly ties its modes to
each other. There each mode keeps to itself: it becomes heavier by its own air (own_air()), and it
loses what the next section says.

Where the one ends and the other begins, no mode may be lost and none may stand on both sides. A
mode goes out by the pitch that it has with its own air, and its tone comes in by the root's, and
the two differ by a hertz or so. So the end lies where neither is near, in the first wide gap from
FoldSpec.to_hz up (_end()).

The loss of the wood
--------------------
The loss of a soundboard is measured in air, so what the sound carries away is in the number
already. It must not be counted twice: the wood gets what the air leaves, but at least half of the
whole (FoldSpec.loss_has_air). For a body whose number is the wood's alone, the air comes on top. A
mode by itself loses the same two parts, the wood's and that of its own air.

A plate that radiates too well
------------------------------
Today's board is a smooth plate, seven times as stiff in bending as ADR-0004 had it, so that its
bridge is as hard to move as a real one (ADR-0012). The waves on so stiff a plate overtake the sound
in the air at 600 to 850 Hz, and from there on it would give the air more than a real board loses in
all. The ribs of a real board keep its waves slower than sound up to several kHz. The air therefore
sees the plate's modes weakened, so that none gives it more than 1 % of its energy per radian
(RadiationLimit). The strings notice nothing of that. A board computed with its ribs needs no limit.

Why the spring needs care
-------------------------
The modes above the table's end are left out, but not their give at rest: the engine puts one spring
in their place, "the body's whole give less what the modes in the table hold" (ADR-0004 3.3). At a
string's end that is about 1 nm/N up and down. The fitted modes hold more give at rest than those
that they replace, on today's board 10 to 70 nm/N more: the broad ones among them have some too,
and the fit, which begins at 25 Hz, does not look there. Taken from the spring, that would make it
negative, and the bridge wrong at high frequencies, where the spring counts most. Folded.
compliance() adds the difference to the body's whole give, where it does no harm (it is a few
percent of that): the spring stays the bare body's.

Not here: a shut lid. The air under it has sharp tones of its own, for which answers.py has no form
yet. Air that is a body of its own because parts of it change while one plays, as in a drum: that is
a bank of modes beside the skins' and a joint between them (ADR-0008 4.2).
"""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass, field

import numpy as np
from scipy.optimize import minimize

from bdsmtools.air.answers import AirError, AirOnModes, Answers, sines

GENERATOR = "bdsmtools.air.fold 1"  # raise the number when the same input gives other numbers


class FoldError(ValueError):
    """The new set of modes is not what fold() promises (the header's INVARIANT)."""


# ==================================================================================================
# What goes in
# ==================================================================================================


@dataclass(frozen=True)
class Face:
    """How a body's modes move its face up and down, as sums of the patterns of answers.py.

    amount[q, n] is how much of pattern q mode n holds [1/sqrt(kg)]. Each pair of half-waves stands
    here once. A mode that does not move the face, such as one in the board's own plane, has zeros:
    it pushes no air."""

    half_waves: np.ndarray  # (Q, 2) int, both 1 or more
    sides_m: tuple[float, float]  # the rectangle of the patterns
    amount: np.ndarray  # (Q, N)

    @classmethod
    def sampled(
        cls,
        half_waves: np.ndarray,
        sides_m: tuple[float, float],
        x_m: np.ndarray,
        y_m: np.ndarray,
        area_m2: float | np.ndarray,
        deflection: np.ndarray,
    ) -> Face:
        """The face of a body of any outline inside the rectangle, from its modes' deflection
        (points, N) at points that stand for area_m2 of it each. Outside its own edge it stands
        still. The patterns are orthogonal over the rectangle, each with a quarter of its area:
        amount = 4 / (a b) times the sum of area x deflection x sine over the points. Good for
        patterns whose half-waves are several points long."""
        i, j = half_waves.T
        a, b = sides_m
        s = np.sin(np.outer(x_m, i * math.pi / a)) * np.sin(np.outer(y_m, j * math.pi / b))
        weigh = np.broadcast_to(area_m2, x_m.shape)[:, None] * (4.0 / (a * b))
        return cls(half_waves, sides_m, s.T @ (weigh * deflection))

    def on(self, half_waves: np.ndarray, modes: int) -> np.ndarray:
        """The first modes on other patterns, (patterns, modes): the rows of amount for those that
        the face has, zeros for the others."""
        at = {(int(i), int(j)): q for q, (i, j) in enumerate(self.half_waves)}
        if len(at) < len(self.half_waves):
            raise AirError("a pattern stands twice in the body's face")
        out = np.zeros((len(half_waves), modes))
        for p, (i, j) in enumerate(half_waves):
            q = at.get((int(i), int(j)))
            if q is not None:
                out[p] = self.amount[q, :modes]
        return out


@dataclass(frozen=True)
class Body:
    """A body in empty space: its modes, by ascending frequency, each with the modal mass 1 kg."""

    freq_hz: np.ndarray  # (N) without loss
    decay_per_s: np.ndarray  # (N) sigma; FoldSpec.loss_has_air says what is in it
    face: Face
    rows: np.ndarray  # (R, N): how far each mode moves the places that matter [1/sqrt(kg)]


@dataclass(frozen=True)
class RadiationLimit:
    """How much of its energy a mode may give the air (overview, "A plate that radiates too well").
    Nothing is changed below from_hz and the limit holds from full_hz up; between them it comes in
    smoothly over the logarithm of the pitch."""

    most: float = 0.01  # loss factor: the share of a mode's energy per radian
    from_hz: float = 300.0
    full_hz: float = 500.0


@dataclass(frozen=True)
class FoldSpec:
    """How the folding is done. The defaults are those of ADR-0008; it does not have the three on
    tones that ring, which came with this module."""

    to_hz: float = 1000.0  # body and air are solved together to here or a little above (_end())
    # Of the bare modes up to here the new ones are made: those a little above the end still bend
    # the motion below it.
    with_to_hz: float = 1600.0
    from_hz: float = 25.0  # the fit begins here, under the lowest tone
    loss_has_air: bool = True  # the body's decay rates were measured in air
    wood_keeps: float = 0.5  # the wood's least share of such a loss
    limit: RadiationLimit | None = None
    rings: float = 0.05  # a tone with a smaller loss factor than this rings, and is held:
    pitch_play: float = 0.2  # its pitch moves by at most this share of its half-width sigma,
    decay_play: float = 0.1  # and its decay by at most this share
    helpers: int = 3  # broad modes to an octave
    helper_shapes: int = 2  # and in how many shapes each
    least: float = 0.002  # a mode that adds less than this share to the motion is left out
    steps: int = 1200  # of the fit, at most; 0: none, what goes into the fit comes out of it
    worst_error: float = 0.15  # the median row's error may not be larger in any band,
    worst_face_error: float = 0.30  # nor that of the face: 30 % are 1 to 2 dB at a microphone


# ==================================================================================================
# Each mode with its own air
# ==================================================================================================


@dataclass(frozen=True)
class OwnAir:
    """What the air does to each mode of a body if it moves alone. All (N)."""

    mass: np.ndarray  # the air that swings along, over the modal mass
    radiated: np.ndarray  # loss factor: energy that leaves as sound, per radian
    seen: np.ndarray  # how much of the mode's motion the air sees: 1, or less under a limit


def _on_average(x: np.ndarray, d: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """1 / sqrt(x^2 - 1), where x > 1, and 1 / sqrt(1 - x^2), where x < 1, each averaged from x - d
    to x + d with a triangle for the weight: the second difference of twice their integral."""

    def second_difference(g: Callable[[np.ndarray], np.ndarray]) -> np.ndarray:
        return (g(x + d) - 2.0 * g(x) + g(x - d)) / d**2

    def slow(y: np.ndarray) -> np.ndarray:
        y = np.maximum(y, 1.0)
        return y * np.arccosh(y) - np.sqrt(y * y - 1.0)

    def fast(y: np.ndarray) -> np.ndarray:
        y = np.abs(y)
        z = np.minimum(y, 1.0)
        return y * np.arcsin(z) + np.sqrt(1.0 - z * z)

    return second_difference(slow), second_difference(fast)


@dataclass(frozen=True)
class _Waves:
    """One mode as waves on a plate, for own_air()."""

    motion: np.ndarray  # each pattern's part of the mode's motion squared, over the plate
    kappa: np.ndarray  # its wavenumber [rad/m]
    spread: np.ndarray  # and how far from there its spectrum has its first zeros
    density_kg_m3: float
    sound_speed_m_s: float

    def __call__(self, freq_hz: float) -> tuple[float, float]:
        """The mass of the mode's air, and its resistance [1/s]."""
        k = 2.0 * math.pi * freq_hz / self.sound_speed_m_s
        slow, fast = _on_average(self.kappa / k, self.spread / k)
        mass = 2.0 * self.density_kg_m3 / k * float(self.motion @ slow)
        return mass, 2.0 * self.density_kg_m3 * self.sound_speed_m_s * float(self.motion @ fast)


@dataclass(frozen=True)
class _Solved:
    """The same for a mode whose air the solver has worked out."""

    air: AirOnModes
    mode: int

    def __call__(self, freq_hz: float) -> tuple[float, float]:
        """The mass of the mode's air, and its resistance [1/s]."""
        z = self.air.at(freq_hz)[self.mode, self.mode]
        return z.imag / (2.0 * math.pi * freq_hz), z.real


def _settle(freq_hz: float, air: _Waves | _Solved) -> tuple[float, float, float]:
    """The pitch [Hz] of a mode with its own air, that air's mass, and what it takes per radian. The
    mass lowers the pitch, and the pitch decides the mass, so it goes round until both stand."""
    f, mass, last = freq_hz, 0.0, 0.0
    for _ in range(60):
        new, resistance = air(f)
        # Air that is shut in makes the mass negative. Below -0.6 the pitch would run away.
        step = max(new, -0.6) - mass
        if abs(step) < 1e-10:
            break
        if step * last < 0.0:  # it swings to and fro: half-way
            step *= 0.5
        mass, last = mass + step, step
        f = freq_hz / math.sqrt(1.0 + mass)
    return f, mass, resistance / (2.0 * math.pi * f) / (1.0 + mass)


def own_air(
    body: Body,
    answers: Answers,
    solved: AirOnModes,
    spec: FoldSpec,
    seen: np.ndarray | None = None,
) -> OwnAir:
    """The air of every mode by itself. solved: the answers on the body's lowest modes. seen: how
    much of each mode's motion the air sees, where that is known already; otherwise spec.limit says
    it.

    As far up as the solver went, both numbers come from the solved air. Above, the board is large
    beside the waves on it, and each pattern is taken as a wave with the wavenumber kappa that moves
    the air on both faces of an endless plate. If it is slower than sound (kappa > k = omega / c)
    the air only follows, over a depth of 1 / sqrt(kappa^2 - k^2); if it is faster, sound leaves at
    a slant:

        mass per area         2 rho / sqrt(kappa^2 - k^2)                  kappa > k
        resistance per area   2 rho c / sqrt(1 - kappa^2 / k^2)            kappa < k

    (rho the density of air, c the speed of sound). But a wave that ends after the length L has no
    sharp wavenumber. Its spectrum is a peak with the first zeros at kappa +- 2 pi / L. So both
    formulas are averaged over the wavenumber, with a triangle between those zeros for the weight.
    That also takes away their poles at the speed of sound. A pattern with the amount A has
    A^2 a b / 4 of the mode's motion squared, integrated over the rectangle a x b."""
    face, f0 = body.face, body.freq_hz
    a, b = face.sides_m
    kappa = sines(face.half_waves, face.sides_m)
    # 2 pi / L, with L along the wave: across the rectangle's two sides it is as long as they are.
    along = np.stack([face.half_waves[:, 0] / a, face.half_waves[:, 1] / b]) * math.pi / kappa
    spread = 2.0 * math.pi * np.hypot(along[0] / a, along[1] / b)
    mass, radiated = np.zeros(len(f0)), np.zeros(len(f0))
    for n in range(len(f0)):
        if n < solved.count:
            f, mass[n], radiated[n] = _settle(f0[n], _Solved(solved, n))
            if f < solved.top_hz:
                continue
        motion = 0.25 * a * b * face.amount[:, n] ** 2
        some = motion > 1e-9 * motion.sum()
        waves = _Waves(
            motion[some], kappa[some], spread[some], answers.density_kg_m3, answers.sound_speed_m_s
        )
        _, mass[n], radiated[n] = _settle(f0[n], waves)

    # Seen with the factor s, a mode's air has s^2 of its mass and s^2 of its resistance. With
    # r = eta (1 + m), the resistance over omega, s^2 r / (1 + s^2 m) = most gives s.
    r = radiated * (1.0 + mass)
    if seen is None and spec.limit is None:
        seen = np.ones(len(f0))
    elif seen is None:
        most, from_hz, full_hz = spec.limit.most, spec.limit.from_hz, spec.limit.full_hz
        with np.errstate(divide="ignore", invalid="ignore"):
            s2 = np.where(radiated > most, most / (r - most * mass), 1.0)
        ramp = np.log(f0 / np.sqrt(1.0 + mass) / from_hz) / math.log(full_hz / from_hz)
        share = 0.5 - 0.5 * np.cos(math.pi * np.clip(ramp, 0.0, 1.0))
        seen = np.sqrt(np.minimum(s2, 1.0) ** share)
    s2 = seen**2
    return OwnAir(s2 * mass, s2 * r / (1.0 + s2 * mass), seen)


# ==================================================================================================
# Body and air together
# ==================================================================================================


@dataclass(frozen=True)
class _Together:
    """D(omega) of the overview for the lowest n modes of a body."""

    omega: np.ndarray  # (n) without air [1/s]
    decay: np.ndarray  # (n) the wood's alone [1/s]
    air: AirOnModes

    def at(self, freq_hz: float) -> np.ndarray:
        """D at a real frequency, (n, n) complex, symmetric."""
        w = 2.0 * math.pi * freq_hz
        d = 1j * w * self.air.at(freq_hz)
        d[np.diag_indices(len(self.omega))] += self.omega**2 - w * w + 2j * self.decay * w
        return d

    def near(self, w: complex) -> tuple[np.ndarray, np.ndarray]:
        """D and its derivative over w at a complex w near the real axis."""
        z, dz = self.air.near(w / (2.0 * math.pi))
        own = np.diag_indices(len(self.omega))
        d = 1j * w * z
        d[own] += self.omega**2 - w * w + 2j * self.decay * w
        slope = 1j * z + 1j * w * dz / (2.0 * math.pi)
        slope[own] += -2.0 * w + 2j * self.decay
        return d, slope


def _end(pitch_hz: np.ndarray, to_hz: float) -> float:
    """Where the folding ends (overview, step 3): from to_hz to 6 % above it, as far from every
    pitch as can be. A hundredth of to_hz is far enough; then the lowest place."""
    at = to_hz * np.linspace(1.0, 1.06, 241)
    clear = np.abs(at[:, None] - pitch_hz[None]).min(1)
    return float(at[np.argmax(np.minimum(clear, 0.01 * to_hz) - 1e-3 * (at - to_hz))])


def _hunt(body: _Together, w: complex, x: np.ndarray) -> tuple[complex, np.ndarray] | None:
    """A root of D near the guess w, with its shape, or None if the search runs away. Mostly it is
    the nearest one; Newton's method does not promise that.

    Newton's method for w and x at once: solve D u = D' x with the old x; then x points the way u
    does, and w moves by (x.x) / (x.u). Near a root each round doubles the digits. The shape is
    scaled so that near the root D^-1 = -x x^T / (2 Re w (omega - w)), which is how a mode of 1 kg
    looks there."""
    for _ in range(40):
        d, slope = body.near(w)
        try:
            u = np.linalg.solve(d, slope @ x)
        except np.linalg.LinAlgError:  # w is a root to the last bit: step aside and see it again
            w *= 1.0 + 1e-9
            continue
        at = x.conj()
        new = w - (at @ x) / (at @ u)
        x = u / np.linalg.norm(u)
        if not 0.3 * w.real < new.real < 3.0 * w.real or abs(new.imag) > 0.6 * new.real:
            return None
        if abs(new - w) < 1e-9 * abs(new):
            _, slope = body.near(new)
            return new, x * np.sqrt(-2.0 * new.real / (x @ slope @ x) + 0j)
        w = new
    return None


class _Roots:
    """The roots found so far: w [1/s] with positive real and imaginary parts, and their shapes."""

    def __init__(self, count: int, top_hz: float) -> None:
        self.w: list[complex] = []
        self.x: list[np.ndarray] = []
        self._count, self._top = count, 2.0 * math.pi * top_hz

    def add(self, found: tuple[complex, np.ndarray] | None) -> bool:
        """Takes a root in, unless it is none, above the top, not dying away, or known. (Two roots
        within 1e-5 of each other count as one. The fit then makes up for the other one.)"""
        if found is None or found[0].imag <= 0.0 or found[0].real > self._top:
            return False
        w, x = found
        if any(abs(w - v) < 1e-5 * abs(w) for v in self.w):
            return False
        # x and -x are the same mode. Its largest entry counts as positive, so that a table does not
        # hang on where the hunt began.
        self.w.append(w)
        self.x.append(x if x[int(np.argmax(np.abs(x)))].real >= 0.0 else -x)
        return True

    def arrays(self) -> tuple[np.ndarray, np.ndarray]:
        """All roots by ascending pitch, and their shapes as columns."""
        order = np.argsort([w.real for w in self.w])
        if len(order) == 0:
            return np.zeros(0, complex), np.zeros((self._count, 0), complex)
        return np.array(self.w)[order], np.array(self.x).T[:, order]


def _of_roots(w: np.ndarray, g: np.ndarray, omega: np.ndarray) -> np.ndarray:
    """What roots with the weights g (R, K) at the rows make of D^-1 there, (frequencies, R): each
    root and its mirror image at -conj(w), which belongs to the same real motion."""
    left = -(g**2) / (2.0 * w.real)
    one = 1.0 / (omega[:, None] - w[None])
    other = 1.0 / (omega[:, None] + w.conj()[None])
    return one @ left.T - other @ left.conj().T


def _of_modes(omega_k: np.ndarray, decay: np.ndarray, g: np.ndarray, omega: np.ndarray):
    """The same for modes of the engine's kind: real shapes, one frequency and one decay each."""
    return (1.0 / _denominator(omega_k, decay, omega)) @ (g**2).T


def _denominator(omega_k: np.ndarray, decay: np.ndarray, omega: np.ndarray) -> np.ndarray:
    """omega_k^2 - omega^2 + 2 i sigma_k omega, (frequencies, modes)."""
    w = omega[:, None]
    return omega_k[None] ** 2 - w * w + 2j * decay[None] * w


@dataclass(frozen=True)
class _Alone:
    """The modes as they are if each keeps to itself, with its own air (overview, step 3)."""

    pitch: np.ndarray  # (N) [1/s]
    decay: np.ndarray  # (N) what the wood and its own air take [1/s]
    lighter: np.ndarray  # (N) the factor on its weights at the rows, 1 / sqrt(1 + mass)

    def of_inverse(self, freq_hz: np.ndarray, which: np.ndarray) -> np.ndarray:
        """What some of them stand for in D^-1, (frequencies, modes): a diagonal at each."""
        h = 1.0 / _denominator(self.pitch[which], self.decay[which], 2.0 * math.pi * freq_hz)
        return self.lighter[which] ** 2 * h

    def rest(self, freq_hz: np.ndarray, count: int, above_hz: float) -> np.ndarray:
        """The same for the first modes, count of them, but zero where the pitch is below a limit:
        what those above it do, over all the modes in D."""
        out = np.zeros((len(freq_hz), count), complex)
        stay = np.flatnonzero(self.pitch[:count] >= 2.0 * math.pi * above_hz)
        out[:, stay] = self.of_inverse(freq_hz, stay)
        return out


def _find_roots(
    body: _Together,
    own_pitch_hz: np.ndarray,
    exact: np.ndarray,
    rows: np.ndarray,
    rest: np.ndarray,
    freq_hz: np.ndarray,
    top_hz: float,
) -> tuple[np.ndarray, np.ndarray]:
    """Step 1 of the overview: all roots below top_hz. own_pitch_hz: of every bare mode with its own
    air. exact: D^-1 at the rows, (frequencies, R); rest: the part of it that no root below top_hz
    stands for."""
    n = len(body.omega)
    roots = _Roots(n, top_hz)
    # From each bare mode at the pitch that its own air gives it. Two tries: from the mode itself,
    # and from a little of every mode, which finds a second root close by.
    for a in np.flatnonzero(own_pitch_hz[:n] < 1.3 * top_hz):
        guess = 2.0 * math.pi * own_pitch_hz[a]
        x = np.zeros(n, complex)
        x[a] = 1.0
        roots.add(_hunt(body, guess * (1.0 + 0.01j), x))
        shaken = x + 0.05 * np.random.default_rng(a).normal(size=n)
        roots.add(_hunt(body, guess * (1.0 + 0.03j), shaken))
    # Then from where the sum of the roots misses the exact motion most.
    omega = 2.0 * math.pi * freq_hz
    size = (np.abs(exact) ** 2).sum(1)
    for _ in range(8):
        w, x = roots.arrays()
        miss = (np.abs(_of_roots(w, rows @ x, omega) + rest - exact) ** 2).sum(1) / size
        peaks = np.flatnonzero((miss[1:-1] > miss[:-2]) & (miss[1:-1] > miss[2:])) + 1
        peaks = peaks[np.argsort(-miss[peaks])][:24]
        before = len(roots.w)
        for p in peaks[miss[peaks] > 1e-5]:
            start = omega[p] * (1.0 + 0.01j)
            d, slope = body.near(start)
            # The three roots of the matrix that D is close to there.
            step, shape = np.linalg.eig(np.linalg.solve(slope, d))
            for q in np.argsort(np.abs(step))[:3]:
                roots.add(_hunt(body, start - step[q], shape[:, q]))
        if len(roots.w) == before:
            break
    return roots.arrays()


# ==================================================================================================
# The fit
# ==================================================================================================


class _Misfit:
    """How far a set of modes is from the exact motion, and which way is better (step 2).

    In coordinates in which every row counts alike (_fit()), the exact answer is a symmetric matrix
    H(f) for every frequency, and K modes with the shapes P make sum_k P_k P_k^T h_k(f) of it, with
    h_k = 1 / (omega_k^2 - omega^2 + 2 i sigma_k omega). The cost is the mean over the frequencies
    of

        weight(f) |H(f) - sum_k P_k P_k^T h_k(f)|^2

    The weight makes the error relative: it divides by the square of the exact answer, on average
    over a third of an octave around f, as the report does."""

    def __init__(self, freq_hz: np.ndarray, target: np.ndarray) -> None:
        self.omega = 2.0 * math.pi * freq_hz
        self.target = target  # H, (F, n, n)
        size = (np.abs(target) ** 2).sum((1, 2))
        octave = np.log2(freq_hz)
        around = [size[np.abs(octave - x) < 1.0 / 6.0].mean() for x in octave]
        self.weight = 1.0 / np.array(around)

    def share(self, omega_k: np.ndarray, decay: np.ndarray, p: np.ndarray) -> np.ndarray:
        """How much each mode adds to the motion, in the measure of the cost: rms over the band."""
        h = 1.0 / _denominator(omega_k, decay, self.omega)
        return (p**2).sum(0) * np.sqrt((self.weight[:, None] * np.abs(h) ** 2).mean(0))

    def cost(self, omega_k: np.ndarray, decay: np.ndarray, p: np.ndarray):
        """The cost and its derivatives over omega_k, sigma_k and P."""
        n, k = p.shape
        h = 1.0 / _denominator(omega_k, decay, self.omega)
        total, d_omega, d_decay, d_p = 0.0, np.zeros(k), np.zeros(k), np.zeros((n, k))
        for a in range(0, len(self.omega), 64):  # in pieces that stay in the cache
            f = slice(a, a + 64)
            w, wt = self.omega[f], self.weight[f]
            # E = the modes' sum less the exact answer, real and imaginary part by themselves:
            # products of real matrices are three times as fast.
            real = np.matmul(p[None] * h[f].real[:, None], p.T) - self.target[f].real
            imag = np.matmul(p[None] * h[f].imag[:, None], p.T) - self.target[f].imag
            total += float((wt * ((real**2).sum((1, 2)) + (imag**2).sum((1, 2)))).sum())
            ep_r, ep_i = np.matmul(real, p), np.matmul(imag, p)
            d_p += 4.0 * np.einsum("f,fk,fnk->nk", wt, h[f].real, ep_r, optimize=True)
            d_p += 4.0 * np.einsum("f,fk,fnk->nk", wt, h[f].imag, ep_i, optimize=True)
            # d cost / d h_k is 2 P_k^T E P_k, and h_k moves with omega_k^2 and with sigma_k.
            pep_r, pep_i = (p[None] * ep_r).sum(1), (p[None] * ep_i).sum(1)
            dh = -(h[f] ** 2)
            d_omega += 4.0 * omega_k * (wt[:, None] * (dh.real * pep_r + dh.imag * pep_i)).sum(0)
            dh = dh * 2j * w[:, None]
            d_decay += 2.0 * (wt[:, None] * (dh.real * pep_r + dh.imag * pep_i)).sum(0)
        scale = 1.0 / len(self.omega)
        return total * scale, d_omega * scale, d_decay * scale, d_p * scale

    def refine(
        self,
        omega_k: np.ndarray,
        decay: np.ndarray,
        p: np.ndarray,
        held: np.ndarray,
        spec: FoldSpec,
        steps: int,
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray, float]:
        """Moves the modes towards the least cost; returns them with the cost's root, the relative
        error of all rows' motion. held: which of them are tones that ring (step 2).

        The unknowns are one number for each pitch and each decay, and the shapes over their own
        size, scaled so that a step of 1 means about as much for each: for a free mode 1 % of its
        pitch, 30 % of what its decay is above the least one, the whole of a shape. A tone that
        rings goes no farther than its play: tanh of its unknown times that. So no decay can become
        negative, and no free mode can come to ring."""
        if steps == 0:
            return omega_k, decay, p, math.sqrt(self.cost(omega_k, decay, p)[0])
        n, k = p.shape
        size = np.linalg.norm(p, axis=0)
        least = np.where(held, 0.0, 0.5 * spec.rings * omega_k)
        above = np.maximum(decay - least, 1e-3 * decay)

        def unpack(z: np.ndarray):
            u, v = z[:k], z[k : 2 * k]
            tone = omega_k + spec.pitch_play * decay * np.tanh(u)
            return (
                np.where(held, tone, omega_k * np.exp(0.01 * u)),
                np.where(
                    held,
                    decay * np.exp(spec.decay_play * np.tanh(v)),
                    least + above * np.exp(0.3 * v),
                ),
                z[2 * k :].reshape(n, k) * size,
            )

        def f(z: np.ndarray):
            w, s, q = unpack(z)
            c, dw, ds, dq = self.cost(w, s, q)
            flat_u, flat_v = 1.0 / np.cosh(z[:k]) ** 2, 1.0 / np.cosh(z[k : 2 * k]) ** 2
            du = np.where(held, spec.pitch_play * decay * flat_u, 0.01 * w) * dw
            dv = np.where(held, spec.decay_play * s * flat_v, 0.3 * (s - least)) * ds
            return c, np.concatenate([du, dv, (dq * size).ravel()])

        start = np.concatenate([np.zeros(2 * k), (p / size).ravel()])
        options = {"maxiter": steps, "maxfun": int(1.3 * steps), "maxcor": 20}
        best = minimize(f, start, jac=True, method="L-BFGS-B", options=options)
        return (*unpack(best.x), math.sqrt(best.fun))

    def hidden(
        self, omega_k: np.ndarray, decay: np.ndarray, p: np.ndarray, target: np.ndarray
    ) -> np.ndarray:
        """The part of the modes' shapes that no row sees, once the rest is settled. target: the
        exact motion there for a push that the rows can give, (F, hidden, n). The modes make
        sum_k c_k p_k^T h_k(f) of it, which is linear in the c_k: least squares, with the weight of
        the cost."""
        h = 1.0 / _denominator(omega_k, decay, self.omega)
        root = np.sqrt(self.weight)[:, None]
        g = root * h
        a = (g.real.T @ g.real + g.imag.T @ g.imag) * (p.T @ p)
        aim = target @ p  # (F, hidden, K)
        b = np.einsum("fk,fck->ck", (root * g).real, aim.real, optimize=True)
        b += np.einsum("fk,fck->ck", (root * g).imag, aim.imag, optimize=True)
        # Modes that do nearly the same would get large shapes of opposite sign: a small price on
        # size keeps them apart.
        size = np.sqrt(np.diag(a))
        a = a / size / size[:, None] + 1e-6 * np.eye(len(a))
        return np.linalg.solve(a, (b / size).T).T / size


def _helpers(
    misfit: _Misfit, omega_k: np.ndarray, decay: np.ndarray, p: np.ndarray, spec: FoldSpec
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The broad modes of step 2: around a few frequencies, the shapes in which the roots lose too
    little. There the exact answer less the roots' sum has a negative imaginary part, a loss, whose
    largest eigenvectors are the shapes that miss most of it."""
    freq = misfit.omega / (2.0 * math.pi)
    spacing = math.log(2.0) / spec.helpers
    at = np.exp(np.arange(math.log(1.3 * freq[0]), math.log(1.1 * freq[-1]), spacing))
    h = 1.0 / _denominator(omega_k, decay, misfit.omega)
    half_loss = 0.25  # sigma over omega: a loss factor of 0.5
    extra_w, extra_p = [], []
    for f in at:
        near = np.abs(np.log(freq / f)) < 0.5 * spacing
        if f > freq[-1]:  # the last one stands above the band, for what comes in from there
            near = np.arange(len(freq)) > len(freq) - 40
        missing = np.zeros((p.shape[0], p.shape[0]))
        for a in np.flatnonzero(near):
            missing -= (misfit.target[a] - (p * h[a]) @ p.T).imag / near.sum()
        loss, shape = np.linalg.eigh(missing)
        w = 2.0 * math.pi * f
        for r in range(1, min(spec.helper_shapes, len(loss)) + 1):
            if loss[-r] > 0.0:
                # At its own pitch a mode has the answer -i / (2 sigma omega); it gets half of what
                # is missing there, since its neighbours give some too.
                extra_w.append(w)
                extra_p.append(shape[:, -r] * math.sqrt(0.5 * loss[-r] * 2.0 * half_loss * w * w))
    # As a pair omega_d + i sigma, the pitch without loss is a little higher.
    extra = np.array(extra_w)
    return (
        np.concatenate([omega_k, extra * math.sqrt(1.0 + half_loss**2)]),
        np.concatenate([decay, half_loss * extra]),
        np.hstack([p, np.array(extra_p).T.reshape(p.shape[0], -1)]),
    )


def _fit(
    together: _Together,
    rows: np.ndarray,
    w: np.ndarray,
    x: np.ndarray,
    rest: np.ndarray,
    freq_hz: np.ndarray,
    spec: FoldSpec,
    say: Callable[[str], None],
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Step 2 of the overview: from the roots w with their shapes x to modes of the engine's kind,
    as (omega_k, sigma_k, P). rest: what is not theirs to stand for, a diagonal over the bare modes
    for every frequency."""
    n = len(together.omega)
    # The rows see a motion q of the modes only through rows q, and that by far fewer numbers than q
    # has: on a soundboard some 50 of 114, because neighboring strings press on nearly the same
    # place. In the coordinates y = there q every row counts alike (|y|^2 is the sum of all rows'
    # motions squared). The rest of a motion, z = hidden q, no row sees, but the air does.
    values, vectors = np.linalg.eigh(rows.T @ rows)
    seen = values > 1e-7 * values[-1]
    there = (vectors[:, seen] * np.sqrt(values[seen])).T
    back = vectors[:, seen] / np.sqrt(values[seen])
    hidden = vectors[:, ~seen].T

    target = np.empty((len(freq_hz), len(there), len(there)), complex)
    unseen = np.empty((len(freq_hz), len(hidden), len(there)), complex)
    own = np.diag_indices(n)
    for a, f in enumerate(freq_hz):
        e = np.linalg.inv(together.at(f))
        e[own] -= rest[a]
        e = (0.5 * (e + e.T)) @ there.T
        target[a], unseen[a] = there @ e, hidden @ e
    misfit = _Misfit(freq_hz, target)

    # A root is a mode, and its second one where a good part of its shape is imaginary. The two
    # share the pitch, but where the tone is broad the second stands a little beside, for a start.
    # (On today's board the second modes bring the error of the rows from 5.8 to 5.5 %.)
    rings = 2.0 * w.imag < spec.rings * np.abs(w)
    twice = np.linalg.norm(x.imag, axis=0) > 0.125 * np.linalg.norm(x, axis=0)
    beside = np.where(rings, 1.0, 1.1)[twice]
    omega_k = np.concatenate([np.abs(w), np.abs(w[twice].real + 1j * beside * w[twice].imag)])
    decay = np.concatenate([w.imag, beside * w[twice].imag])
    held = np.concatenate([rings, rings[twice]])
    p = there @ np.hstack([x.real, x.imag[:, twice]])
    if spec.helpers:
        omega_k, decay, p = _helpers(misfit, omega_k, decay, p, spec)
        held = np.concatenate([held, np.zeros(len(omega_k) - len(held), bool)])
    offered = len(omega_k)
    before = math.sqrt(misfit.cost(omega_k, decay, p)[0])

    start_omega, start_decay = omega_k, decay
    kept = np.arange(offered)
    for steps in (0, spec.steps, spec.steps // 3):
        # First without a step, to leave out what adds next to nothing; then the fit; and a shorter
        # one if it has made some superfluous. A tone that rings begins at its own place each time.
        omega_k = np.where(held[kept], start_omega[kept], omega_k)
        decay = np.where(held[kept], start_decay[kept], decay)
        omega_k, decay, p, error = misfit.refine(omega_k, decay, p, held[kept], spec, steps)
        enough = misfit.share(omega_k, decay, p) > spec.least
        kept, omega_k, decay, p = kept[enough], omega_k[enough], decay[enough], p[:, enough]
        if steps == spec.steps and enough.all():
            break
    say(
        f"{offered} modes on offer, {len(kept)} taken; relative error of all rows' motion "
        f"{100 * before:.1f} % before the fit, {100 * error:.1f} % after it"
    )
    return omega_k, decay, back @ p + hidden.T @ misfit.hidden(omega_k, decay, p, unseen)


# ==================================================================================================
# What comes out
# ==================================================================================================


@dataclass(frozen=True)
class Report:
    """How well the new modes do, against body and air solved together (_Together) in thirds of an
    octave, the last one around the end of the folding. It cannot see an error in what goes into
    both: the air's answers, the split of the loss, the body itself.

    A row's motion is its own, when it is pushed. The face's is the whole face's as the air sees it,
    when that row is pushed. An error is the rms difference over the band, relative to the rms of
    the exact motion."""

    band_hz: np.ndarray  # (B) the middles of the bands
    typical: np.ndarray  # (B) the median row's error
    tenth: np.ndarray  # (B) and what one row in ten exceeds
    face_typical: np.ndarray  # (B) the same two for the face
    face_tenth: np.ndarray  # (B)
    least_resistance: float  # the smallest ratio of a row's Re Y to the true one, at any frequency
    most_resistance: float  # and the largest: between two tones, where next to nothing is lost
    replaced: int  # how many of the body's own modes went out
    fitted: int  # and how many came in

    def lines(self) -> list[str]:
        """The report for people."""

        def bands(typical: np.ndarray, tenth: np.ndarray) -> str:
            return "  ".join(
                f"{f:.0f} Hz {100 * a:.0f}, {100 * b:.0f} %"
                for f, a, b in zip(self.band_hz, typical, tenth, strict=True)
            )

        return [
            f"{self.fitted} modes of body and air in place of {self.replaced}",
            "error of the rows' own motion in thirds of an octave, median and one row in ten:",
            bands(self.typical, self.tenth),
            "error of the whole face's motion, as the air sees it, when a row is pushed:",
            bands(self.face_typical, self.face_tenth),
            f"resistance of a row over the true one: {self.least_resistance:.2f} at least, "
            f"{self.most_resistance:.1f} at most",
        ]


@dataclass(frozen=True)
class Folded:
    """The new set of modes, by ascending frequency, and how to carry over what is known of the
    bare body's modes.

    A new mode is either a mixture of the bare modes below FoldSpec.with_to_hz, or one bare mode
    that has become heavier. rows(), heard() and shares() do both at once."""

    freq_hz: np.ndarray  # (M) without loss
    decay_per_s: np.ndarray  # (M)
    seen: np.ndarray  # (N) OwnAir.seen of the bare modes
    report: Report
    _bare_omega: np.ndarray = field(repr=False)  # (N)
    _mixture: np.ndarray = field(repr=False)  # (n, K): P
    _gone: np.ndarray = field(repr=False)  # the bare modes that the mixtures replace
    _kept: np.ndarray = field(repr=False)  # the others
    _lighter: np.ndarray = field(repr=False)  # 1 / sqrt(1 + mass) of those kept
    _order: np.ndarray = field(repr=False)  # sorts (mixtures, kept) by frequency

    def rows(self, bare: np.ndarray) -> np.ndarray:
        """How far each new mode moves some places, from how far each bare one does: (places, N) to
        (places, M). Any motion that is a sum over the modes goes over like this."""
        n = len(self._mixture)
        new = np.hstack([bare[:, :n] @ self._mixture, bare[:, self._kept] * self._lighter])
        return new[:, self._order]

    def heard(self, bare: np.ndarray) -> np.ndarray:
        """The same for the motion as the air sees it: for what a mode sends to a microphone. Good
        wherever the way through the air is worked out at the frequency that sounds. A weight for
        each mode, worked out at the mode's own pitch (fem/near_field.py), fits a mode that rings;
        for the broad ones it is a rough guess, right in loudness and not in phase."""
        return self.rows(bare * self.seen)

    def shares(self, bare: np.ndarray) -> np.ndarray:
        """An estimate of what share of each new mode's strain energy lies in a part of the body,
        from the bare modes' shares, (N) to (M): in a mixture every bare mode counts by the strain
        that it brings. Exact for the whole body. For a part of it the bare modes share strain
        among each other as well, and that is not known here."""
        n = len(self._mixture)
        strain = (self._mixture * self._bare_omega[:n, None]) ** 2
        mixed = bare[:n] @ strain / strain.sum(0)
        return np.concatenate([mixed, bare[self._kept]])[self._order]

    def compliance(self, whole: np.ndarray, bare: np.ndarray) -> np.ndarray:
        """The body's whole give at rest between rows, [m/N], for a table with the new modes
        (overview, "Why the spring needs care"). whole: the bare body's; bare: the same rows on its
        modes.

        Raises FoldError if the new modes hold another give than the bare ones by more than a
        quarter of a row's whole: then they are not the same body's."""

        def held(rows: np.ndarray, omega: np.ndarray) -> np.ndarray:
            g = rows / omega
            return g @ g.T

        new, omega = self.rows(bare), 2.0 * math.pi * self.freq_hz
        n = len(self._mixture)
        # The modes above are lighter by the same factor in row and pitch: they hold what they held.
        mixed = np.isin(self._order, np.arange(self._mixture.shape[1]))
        more = held(new[:, mixed], omega[mixed])
        more -= held(bare[:, :n][:, self._gone], self._bare_omega[self._gone])
        most = float(np.max(np.abs(np.diag(more)) / np.diag(whole)))
        if not most < 0.25:
            raise FoldError(f"the new modes change a row's give at rest by {100 * most:.0f} %")
        out = whole + more
        return 0.5 * (out + out.T)


def fold(
    body: Body,
    answers: Answers,
    spec: FoldSpec = FoldSpec(),
    *,
    in_the_open: Answers | None = None,
    say: Callable[[str], None] = lambda _: None,
) -> Folded:
    """The modes of a body with its air (overview). say gets a line about every step.

    answers: the air for the state of the lid that the table is for. in_the_open: the air in which
    the body's loss was measured, the lid on its long stick; needed when answers are another lid's.
    It says how much of the measured loss was sound.

    For ADR-0008's board, with 117 modes below 1.6 kHz and 468 rows, it takes some two minutes on
    one core. The time grows with the square of the number of modes.

    Raises AirError when the answers do not fit the body, and FoldError when the result is not what
    this module promises."""
    if in_the_open is None:
        if spec.loss_has_air and answers.lid != "open":
            raise AirError("the loss was measured with the lid open: the open air is needed too")
        in_the_open = answers
    n = int(np.searchsorted(body.freq_hz, spec.with_to_hz))
    top_hz = spec.to_hz * 2.0 ** (1.0 / 6.0)  # of the report's last band
    if n == 0:
        raise AirError(f"the body has no mode below {spec.with_to_hz:g} Hz")
    for a in (answers, in_the_open):
        _check_answers(a, body.face, n, spec.from_hz, top_hz)

    omega = 2.0 * math.pi * body.freq_hz
    open_air = in_the_open.on_modes(body.face.on(in_the_open.half_waves, n))
    in_open = own_air(body, in_the_open, open_air, spec)
    if answers is in_the_open:
        own = in_open
    else:
        lid_air = answers.on_modes(body.face.on(answers.half_waves, n))
        own = own_air(body, answers, lid_air, spec, seen=in_open.seen)
    heavier = np.sqrt(1.0 + own.mass)
    pitch = omega / heavier
    pitch_hz = pitch / (2.0 * math.pi)
    say(
        f"each mode with its own air: the first falls from {body.freq_hz[0]:.1f} Hz "
        f"to {pitch_hz[0]:.1f}"
    )
    if pitch_hz.min() >= spec.to_hz:
        raise AirError(f"with its air the body has no mode below {spec.to_hz:g} Hz")
    if pitch_hz.min() < 1.1 * spec.from_hz:
        raise AirError(
            f"the lowest tone, near {pitch_hz.min():.1f} Hz, lies too close to the beginning of "
            f"the fit at {spec.from_hz:g} Hz (FoldSpec.from_hz)"
        )

    # The loss of the wood, as a decay rate over the bare modal mass. A loss factor eta at the pitch
    # omega_n / sqrt(1 + m) is the rate eta omega_n sqrt(1 + m) / 2 there.
    eta = 2.0 * body.decay_per_s / omega
    if spec.loss_has_air:
        eta = np.maximum(eta - in_open.radiated, spec.wood_keeps * eta)
    wood = 0.5 * eta * omega * np.sqrt(1.0 + in_open.mass)

    if answers is in_the_open and spec.limit is None:
        air = open_air
    else:
        air = answers.on_modes(body.face.on(answers.half_waves, n) * own.seen[:n])
    together = _Together(omega[:n], wood[:n], air)

    alone = _Alone(pitch, wood / heavier**2 + 0.5 * own.radiated * pitch, 1.0 / heavier)

    def steps(to_hz: float, by: float) -> np.ndarray:
        """Frequencies from the beginning of the fit on, each larger than the last by this share."""
        return np.exp(np.arange(math.log(spec.from_hz), math.log(to_hz), by))

    # The tones, to a little beyond the end, because they help to say where that is.
    low, reach_hz = body.rows[:, :n], 1.08 * spec.to_hz
    freq = steps(reach_hz, 0.0025)
    exact = np.empty((len(freq), len(low)), complex)
    for a, f in enumerate(freq):
        exact[a] = (low.T * np.linalg.solve(together.at(f), low.T)).sum(0)
    others = alone.rest(freq, n, reach_hz) @ (low**2).T
    roots, shapes = _find_roots(together, pitch_hz, exact, low, others, freq, reach_hz)
    end_hz = _end(np.concatenate([pitch_hz, roots.real / (2.0 * math.pi)]), spec.to_hz)
    below = roots.real < 2.0 * math.pi * end_hz
    roots, shapes = roots[below], shapes[:, below]
    say(f"{len(roots)} tones of body and air below {end_hz:.0f} Hz, where the folding ends")

    # What goes out, and what stays by itself.
    gone, kept = np.flatnonzero(pitch_hz < end_hz), np.flatnonzero(pitch_hz >= end_hz)
    if gone[-1] >= n:
        raise AirError(
            f"the air lowers a mode from {body.freq_hz[gone[-1]]:.0f} Hz to below the end of the "
            "folding: more modes have to be solved together (FoldSpec.with_to_hz)"
        )
    fit_freq = steps(end_hz, 0.003)
    rest = alone.rest(fit_freq, n, end_hz)
    fitted = _fit(together, low, roots, shapes, rest, fit_freq, spec, say)
    omega_k, decay_k, mixture = fitted

    all_freq = steps(top_hz, 0.0025)
    # The bare modes above with_to_hz are not in D; they stand beside it.
    high = np.arange(n, len(omega))
    beside = alone.of_inverse(all_freq, high) @ (body.rows[:, high] ** 2).T
    bands = spec.to_hz * 2.0 ** (np.arange(-40, 1) / 3.0)
    bands = bands[bands * 2.0 ** (-1.0 / 6.0) >= spec.from_hz]
    face = body.face.on(answers.half_waves, n) * own.seen[:n]
    rest = alone.rest(all_freq, n, end_hz)
    report = _report(all_freq, bands, together, low, face, fitted, rest, beside, len(gone))
    for line in report.lines():
        say(line)
    all_omega = np.concatenate([omega_k, pitch[kept]])
    all_decay = np.concatenate([decay_k, alone.decay[kept]])
    _check(all_decay, report, spec)
    order = np.argsort(all_omega, kind="stable")
    return Folded(
        freq_hz=all_omega[order] / (2.0 * math.pi),
        decay_per_s=all_decay[order],
        seen=own.seen,
        report=report,
        _bare_omega=omega,
        _mixture=mixture,
        _gone=gone,
        _kept=kept,
        _lighter=alone.lighter[kept],
        _order=order,
    )


def _check_answers(a: Answers, face: Face, modes: int, from_hz: float, to_hz: float) -> None:
    """Raises AirError unless the answers reach far enough and are for this body: the same
    rectangle, and patterns for the motion of its first modes."""
    if a.freq_hz[-1] < to_hz or a.freq_hz[0] > from_hz:
        raise AirError(
            f"the air was solved from {a.freq_hz[0]:g} to {a.freq_hz[-1]:g} Hz only; "
            f"{from_hz:g} to {to_hz:.0f} Hz are needed"
        )
    if not np.allclose(a.sides_m, face.sides_m, rtol=1e-6):
        raise AirError(f"the air was solved for a board of {a.sides_m} m, not {face.sides_m}")
    moves = (face.amount[:, :modes] ** 2).sum(0)
    known = (face.on(a.half_waves, modes) ** 2).sum(0)
    missing = np.max(
        1.0 - known / np.where(moves > 0.0, moves, 1.0), where=moves > 0.0, initial=0.0
    )
    if missing > 0.01:
        raise AirError(
            f"{100 * missing:.0f} % of a mode's motion is in patterns that the answers do not "
            "have: the air would not feel it"
        )


def _report(
    freq: np.ndarray,
    bands: np.ndarray,
    together: _Together,
    rows: np.ndarray,
    face: np.ndarray,
    fitted: tuple[np.ndarray, np.ndarray, np.ndarray],
    rest: np.ndarray,
    beside: np.ndarray,
    replaced: int,
) -> Report:
    """Holds the new modes against body and air solved together, at the frequencies freq (F).

    rows (R, n) and face (Q, n): what the modes in D do at the rows, and to the patterns of the face
    as the air sees them. rest (F, n): the modes by themselves among those. beside (F, R): what the
    modes that are not in D do at the rows."""
    omega_k, decay_k, mixture = fitted
    pushed = 1.0 / _denominator(omega_k, decay_k, 2.0 * math.pi * freq)
    pull = (rows @ mixture).T
    size = np.linalg.qr(face, mode="r")  # |face q| = |size q|, with fewer numbers
    exact, made = np.empty((2, len(freq), len(rows)), complex)
    whole, off = np.empty((2, len(freq), len(rows)))
    for a, f in enumerate(freq):
        q = np.linalg.solve(together.at(f), rows.T)
        new = (mixture * pushed[a]) @ pull + rest[a][:, None] * rows.T
        exact[a], made[a] = (rows.T * q).sum(0), (rows.T * new).sum(0)
        whole[a] = (np.abs(size @ q) ** 2).sum(0)
        off[a] = (np.abs(size @ (new - q)) ** 2).sum(0)
    exact, made = exact + beside, made + beside

    moving = np.abs(exact).max(0) > 0.0  # a row that stands still has no relative error
    errors = []
    for f in bands:
        s = (freq >= f * 2.0 ** (-1.0 / 6.0)) & (freq < f * 2.0 ** (1.0 / 6.0))
        own = (np.abs(made[s] - exact[s]) ** 2).mean(0)[moving]
        own = np.sqrt(own / (np.abs(exact[s]) ** 2).mean(0)[moving])
        all_over = np.sqrt(off[s].mean(0)[moving] / whole[s].mean(0)[moving])
        errors.append([g(e) for e in (own, all_over) for g in (np.median, _one_in_ten)])
    # Re Y = -omega Im(displacement per newton).
    ratio = made[:, moving].imag / exact[:, moving].imag
    typical, tenth, face_typical, face_tenth = np.array(errors).T
    return Report(
        band_hz=bands,
        typical=typical,
        tenth=tenth,
        face_typical=face_typical,
        face_tenth=face_tenth,
        least_resistance=float(ratio.min()),
        most_resistance=float(ratio.max()),
        replaced=replaced,
        fitted=len(omega_k),
    )


def _one_in_ten(error: np.ndarray) -> float:
    """What one in ten exceeds."""
    return float(np.percentile(error, 90))


def _check(decay: np.ndarray, report: Report, spec: FoldSpec) -> None:
    """The header's promises that can fail. Each mode's part of a row's resistance is
    2 sigma g^2 omega^2 over a square, so with every sigma above zero no row can be without."""
    if not (np.isfinite(decay).all() and (decay > 0.0).all()):
        raise FoldError("a mode does not lose energy")
    if not report.least_resistance > 1.0 / 3.0:
        raise FoldError(
            f"a row has only {report.least_resistance:.2f} of its true resistance at some frequency"
        )
    for what, typical, bound in (
        ("rows'", report.typical, spec.worst_error),
        ("face's", report.face_typical, spec.worst_face_error),
    ):
        worst = int(np.argmax(typical))
        if not typical[worst] <= bound:
            raise FoldError(
                f"the {what} motion is off by {100 * typical[worst]:.0f} % in the median around "
                f"{report.band_hz[worst]:.0f} Hz; {100 * bound:.0f} % is the bound"
            )
