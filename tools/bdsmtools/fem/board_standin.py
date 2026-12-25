# -- FEM / Board stand-in: the soundboard's modes, ports and mics, in closed form (the reference) --
# OBJECT:    the Python reference of the analytic soundboard: from a plate, two bridges and some
#            mics (BoardSpec) it computes the arrays the engine's board is made of (Board): the
#            plate's modes, how strongly each moves with each piece of bridge, the resistance that
#            stands for the modes above the band, and what each mode sends to each mic. After that,
#            the mobilities by which the tests and the tables look at the result.
# INVARIANT: it is the description core/src/assemblies/board_standin.cpp generates: the same modes
#            in the same order, frequencies to 1e-14, the modal density and the resistance to 1e-12,
#            weights to 1e-12 of the largest (1e-11 of a port's own largest); every segment of a
#            bridge holds at least one key, or ValueError; nothing here runs in the engine.
# ENFORCED:  test: tests/python/test_board_standin.py: test_python_defaults_match_the_cpp_spec,
#            test_cpp_matches_the_python_reference (the tolerances above),
#            test_rocking_weights_are_the_cap_motion_in_the_stated_frame (the signs, by another
#            route), test_layouts_that_leave_a_segment_without_a_key_are_rejected,
#            test_mean_point_mobility_is_one_over_r and
#            test_radiation_weights_match_a_numerical_rayleigh_integral; structural: the engine is
#            C++ and runs no Python.
# SEE:       core/include/bdsm/resonators/orthotropic_plate.hpp (the plate) and
#            core/include/bdsm/assemblies/board_standin.hpp (the board), the C++ side;
#            core/include/bdsm/assemblies/board_frame.hpp (the signs of the whole piano); ADR-0002
#            4.2 (the weights), 5.1 and 5.3 (the high band), and of the gaps its 8.3 lists B16 (the
#            bridges' geometry), B17 (weights averaged along a segment), B18 (the plate) and B22
#            (two virtual mics); ADR-0004 (the full modal board) and bridged_board.py (its
#            generator); standin_tables.py (ADR-0002's tables, computed on this board).
"""Analytic orthotropic board stand-in: the Python reference of the engine's soundboard.

A piano is heard through its soundboard. The strings shake the bridges, the bridges shake the board,
and the board, being large, shakes the air. This module computes the simplest board of about the
right size, weight and stiffness: a rectangular plate, stiffer along the grain than across it, on
simple supports at its four edges. Its modes are products of sines, known in closed form, so no mesh
and no eigenvalue solver is needed. It stands in for a real soundboard, which finite elements are to
compute (milestone M10, materials and calibration). Until then every value here is a placeholder: a
plausible size, wood from the literature, no particular piano.

The engine has its own generator in C++, and this is the reference it is tested against. So the file
is written to be read: its functions are the formulas below, without the generator's shortcuts for
speed, and build_board puts them together.

The plate
---------
x runs along the grain and along the strings, y across them, and w(x, y, t) is the deflection [m]. A
thin plate (Kirchhoff's theory) that is stiffer in one direction than in the other obeys, losses
aside,

    rho h w_tt + D_x w_xxxx + 2 H w_xxyy + D_y w_yyyy + rho h omega_c^2 w = the load [N/m^2]

    a, b           its length along x and its width along y [m]
    h              its thickness [m], and I = h^3 / 12 [m^3]
    rho h          its mass per area, ribs included [kg/m^2]; M = rho h a b is its mass [kg]
    D_x, D_y       its stiffness against bending along x and along y [N m]
    H              its stiffness against twisting, with what couples the two bendings [N m]
    omega_c        what its crown adds [rad/s], below

The stiffnesses follow from the wood, with d = 1 - nu_xy nu_yx and nu_yx = nu_xy E_y / E_x:

    D_x = E_x I / d,    D_y = rib E_y I / d,    H = nu_xy E_y I / d + 2 G_xy I
    rho h = density x thickness x rib_mass

    E_x, E_y       Young's moduli along and across the grain [Pa]
    G_xy           the shear modulus in the plane of the board [Pa]
    nu_xy, nu_yx   Poisson's ratios

The ribs. Spruce is some 14 times stiffer along its grain than across it, and the ribs glued across
the grain make up for that. Here they are smeared: rib, a factor, multiplies D_y and rib_mass the
mass per area, as if they were spread evenly over the plate, because a closed form needs a uniform
one.

Seven times as stiff. The three moduli, E_x, E_y and G_xy, are seven times those of spruce, while
the density stays the wood's. With plain spruce this plate has 227 modes below 1.5 kHz, about three
times as many per hertz as were counted on an upright's board, and it gives way too easily: the
bridge meets 410 kg/s on average from 100 Hz to 1 kHz where about 1000 was measured. Two things are
to blame. A grand's board fills only about two thirds of this rectangle, and its ribs make it some
90 times stiffer across the grain than the bare panel, where rib says 10. One factor on the moduli
makes up for both; it was chosen by these measurements and by ear (ADR-0012, question 6,
2026-12-23), and a computed board replaces it one day (ADR-0010).

The crown. A soundboard is slightly domed, and a dome cannot be pressed in without stretching. For a
shallow spherical cap of radius R_c [m] that adds the same amount to the omega^2 of every mode,

    omega_c^2 = E_c h / (rho h R_c^2)    (E_c the modulus of that stretching [Pa]),

exactly for an isotropic cap, whose modes stay products of sines, and as an estimate here. It
matters for the lowest modes only: with the default 20 m the first one rises from 24.0 to 42.7 Hz.

The modes
---------
On simple supports (no deflection and no bending moment along the edges) the modes are

    phi_ij(x, y) = sin(k_x x) sin(k_y y),    k_x = i pi / a,  k_y = j pi / b    (i, j = 1, 2, ...)
    omega_ij^2   = (D_x k_x^4 + 2 H k_x^2 k_y^2 + D_y k_y^4) / (rho h) + omega_c^2

with omega = 2 pi f in rad/s. Each has the modal mass rho h int int phi^2 dx dy = M / 4 [kg] and the
decay rate sigma = eta omega / 2 [1/s], eta the wood's loss factor. All modes up to max_freq_hz, f_N
in the formulas (1.5 kHz), are kept, sorted by (frequency, i, j): 81 with the default values.

The board's motion is w = sum_n phi_n q_n(t), and every mode is an oscillator of its own, which the
force e_p [N] at a port p drives through the weight w_pn, the mode's deflection there:

    m_n (q_n'' + 2 sigma_n q_n' + omega_n^2 q_n) = sum_p w_pn e_p

Stepping that through time is the engine's work (core/include/bdsm/resonators/modal_bank.hpp). This
module provides its data: omega_n, sigma_n, m_n and w_pn.

The bridges and their ports
---------------------------
A key's landing point is where its strings cross the bridge. All strings start near one line, at the
agraffes (the studs that hold their ends on the keyboard's side), and run along x, so the strings
give the point: x from the speaking length L [m], the part that sounds, from agraffe to bridge, y
from the key's number, both mapped linearly onto the plate and kept margin_m inside its rim,

    x = margin + (L - L_min) / (L_max - L_min) (a - 2 margin)    (L_min, L_max over the 88 keys)
    y = margin + (note - 21) / 87 (b - 2 margin)                 (21 is A0, 108 is C8).

The bass bridge carries the keys below first_treble_note, the treble bridge the rest. Each bridge is
the polyline through its keys' landing points, cut into segments of equal arc length (6 and 10), and
a key belongs to the segment that holds its landing point.

A segment moves as one piece, in two directions, so it is two ports of the board: vertical, v_k, and
horizontal, h_k, in the board's plane across the strings. The ports are numbered

    [v_0 .. v_S-1 | h_0 .. h_S-1]    (S segments, 16 by default),

and their weights are averages along the segment's line G_k, of length |G_k|:

    w_v(k, n) = (1 / |G_k|) int_{G_k} phi_n ds                       (dimensionless)
    w_h(k, n) = +(s_r l_k / |G_k|) int_{G_k} h_k . grad phi_n ds     (dimensionless)

The first is the mean deflection under the segment. The second is rocking. The strings lie on the
bridge's cap, a lever arm l_k [m] away from the board's mid-plane, halfway through its thickness;
where the board tilts, the bridge tilts with it and carries its cap sideways. s_r scales the rocking
(1 by default). Both integrals are exact, one straight piece of the line at a time (piece_averages).

Why an average and not the value at one point. At 1.5 kHz the waves in this board are 0.30 to 0.36 m
long. A segment is 0.11 m on the bass bridge and 0.21 m on the treble bridge, more than half a wave:
the deflection can change its sign under one segment. A segment that moves as one piece takes the
mean. (The treble bridge is long since it starts at F2, whose strings are nearly as long as A0's.
Four segments in the bass and twelve in the treble, 0.16 and 0.17 m, would give the treble 5 to 13%
more of a point's mobility between 0.7 and 1.4 kHz and the bass 10 to 20% less.)

The frame, which fixes the signs. x runs along the strings (agraffe to bridge), y across them from
A0 toward C8, and z = x cross y is the board's normal. Vertical velocities and the deflection w
count along z. In a grand seen from the keyboard z points down: the hammers strike along -z, the
strings and the bridge caps are on the -z side of the board, and the default mics (z > 0) are under
it. The normals of a thin plate stay straight and normal to it (Kirchhoff), so a point at height
zeta along z moves in the plane by -zeta grad w. The cap sits at zeta = -l_k, so it moves by
+l_k grad w, and the component of that along h_k = z cross s_k, with s_k the direction of the
strings, is the horizontal port. (ADR-0002 4.2 writes -l_k grad w, because its w is positive toward
the cap.)

The high band: what stands for the modes left out
-------------------------------------------------
A partial above f_N would find a board that no longer answers. A force moves all modes at once and
their velocities add, so what is missing is velocity: on average over the board, the modes around
any frequency together answer a force F with the velocity F / R, in phase with it (Skudrzyk's
mean-value theorem), where

    R = 4 M / n                                                                   [kg/s]
    n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2 d theta                 [1/Hz]
    D(theta) = D_x cos^4 theta + 2 H cos^2 theta sin^2 theta + D_y sin^4 theta    [N m]

n is the modal density, the number of modes per Hz far above the first. It is a matter of counting:
the modes are the points (i pi / a, j pi / b) of a grid, and those below omega are the ones inside
the curve k(theta)^2 = omega sqrt(rho h / D(theta)), whose area grows in proportion to omega.
D(theta) is the plate's stiffness for a bending wave that runs at the angle theta from x. R does not
depend on the size of the plate: it is what a point of an endless plate of this make opposes to a
force.

The engine therefore gives every segment an element with the resistance R on its vertical axis,
moved by the same force as the modes and adding its velocity to theirs, and one with R / kappa_hb on
its horizontal axis, where

    kappa_hb = s_r^2 l_k^2 k_h^2 / 2,    k_h = (omega^2 rho h / D(theta_h))^(1/4) at f_N    [rad/m]

k_h is the wavenumber of a free bending wave along h_k (theta_h is the angle of h_k from x), and
kappa_hb the ratio of the horizontal to the vertical mobility that rocking has on an endless plate
with waves of that length. Taken at f_N, it lets the element go on where the rocking of the modes
ends. (The piano's elements have three times both resistances, since a grand's bridge gives way less
up there than this plate: kStandinHighBandScale in core/include/bdsm/assemblies/board_standin.hpp.)
The element has a spring and a mass too, which core/include/bdsm/assemblies/bridge.hpp adds;
element_mobility and element_mass compute with them for the checks.

Radiation
---------
A mic hears the acceleration of the board, summed over its area, each point with its own delay and
distance (Rayleigh's integral, for a plate set in an endless wall). Far away, and for a mode that
swings at its own frequency omega_n, that becomes two weights per mode:

    p(t) ~= sum_n [ Re(G_n) a_n(t) - omega_n Im(G_n) v_n(t) ]                         [Pa]
    G_n   = rho_0 / (2 pi r) int int phi_n e^(i k e.(x - x_c)) dA                     [kg/m^2]

    k          omega_n / c, the wavenumber of the mode's sound [rad/m]
    a_n, v_n   the mode's acceleration q_n'' [m/s^2] and velocity q_n' [m/s]
    rho_0, c   the density of air [kg/m^3] and the speed of sound in it [m/s]
    x_c, r, e  the plate's centre, the mic's distance from it [m] and the unit vector from it to
               the mic

The exponential is the lead or the lag of a point's sound against the centre's. The delay r / c that
all points share is not in p; mic_distance_m gives r. Where phi_n is odd about the centre (one of i
and j even, the other odd), the two halves of the plate push against each other, and G_n is
imaginary: the pressure swings a quarter period apart from the acceleration, in step with the
velocity, which therefore carries that part (exactly at omega_n). For all other modes G_n is real. A
mic with z < 0 is on the other side of the board, over it, and hears the mirrored field with the
opposite sign.

How good the far field is: against a numerical Rayleigh integral the magnitudes agree within 0.6 dB
at 60 m, on every mode within 60 dB of the loudest. At the default mics, 2.5 m from the board, it is
an approximation: on the same modes 1 to 2 dB off in the median and up to 19 dB on weak ones
(docs/PROGRESS.md, "Board stand-in").

Not here
--------
- The check of a spec. The C++ validate() refuses values that make no physical sense; this module
  takes what it is given, and refuses only a layout that leaves a segment without a key. (A bridge
  needs two keys to be a line: validate() checks that, this module does not.)
- Anything that runs in time: the step of a mode, the discrete form of an element, and the feedback
  delay network (FDN) that lets the high band ring. They are the engine's.
- What a real board has beyond this one: single ribs, a bridge with a stiffness of its own, a rim, a
  lid. bridged_board.py computes ADR-0004's full board from this plate: every mode up to 0.45 of the
  sample rate, thick-plate modes, the bridges as beams and a port pair for each string. Until that
  board or another runs in real time, this one stays for live playing (its question 6, as amended).
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

AIR_DENSITY_KG_M3 = 1.204  # rho_0
SOUND_SPEED_M_S = 343.0  # c
LOWEST_NOTE = 21  # the MIDI note of A0, the lowest key
HIGHEST_NOTE = 108  # C8, the highest
NUM_NOTES = HIGHEST_NOTE - LOWEST_NOTE + 1  # 88

# ==================================================================================================
# What a board is made from: the plate, the bridges, the mics
# ==================================================================================================
#
# The defaults are the C++ generator's, value for value (test_python_defaults_match_the_cpp_spec),
# and all are placeholders (overview).


@dataclass(frozen=True)
class PlateSpec:
    """The plate: its size, its wood, its ribs and its crown (overview, "The plate").

    ADR-0002 5.1 names the wood's constants E_L, E_R, G_LR and nu_LR: L is the direction along the
    grain, x here, and R the one across it, y."""

    length_x_m: float = 2.1  # along the grain and the strings
    width_y_m: float = 1.45  # across
    thickness_m: float = 0.009  # h
    density_kg_m3: float = 430.0  # of the wood, without the ribs
    youngs_x_pa: float = 77.0e9  # E_L: 7 x spruce's 11 GPa (overview, "Seven times as stiff")
    youngs_y_pa: float = 5.6e9  # E_R: 7 x 0.8 GPa
    shear_xy_pa: float = 4.9e9  # G_LR: 7 x 0.7 GPa (literature scale; DESIGN.md gives none)
    poisson_xy: float = 0.37  # nu_LR (literature scale)
    rib_stiffness_factor: float = 10.0  # D_y multiplier
    rib_mass_factor: float = 1.3  # rho h multiplier
    crown_radius_m: float = 20.0  # 0: flat
    crown_modulus_pa: float = 11.0e9  # membrane modulus of the crown term
    loss_factor: float = 0.02  # eta: sigma = eta omega / 2
    max_freq_hz: float = 1500.0  # f_N: modes up to here are kept


@dataclass(frozen=True)
class BridgeSpec:
    """The two bridges: which keys each carries, where they land, and how much the bridge rocks
    (overview, "The bridges and their ports")."""

    first_treble_note: int = 41  # F2: the bass bridge carries A0-E2, the wound strings
    bass_segments: int = 6  # how many equal arcs the bass bridge is cut into
    treble_segments: int = 10  # and the treble bridge
    margin_m: float = 0.15  # no landing point is nearer to the rim than this
    bass_lever_m: float = 0.0545  # l_k: bridge height 50 mm + h / 2
    treble_lever_m: float = 0.0295  # 25 mm + h / 2
    rocking_scale: float = 1.0  # s_r; 0: no rocking, and no horizontal element
    string_dir: tuple[float, float] = (1.0, 0.0)  # s_k: unit vector, agraffe to bridge


@dataclass(frozen=True)
class MicSpec:
    """One virtual mic, by its position relative to the centre of the plate [m]: dx_m along the
    strings, dy_m across them toward the treble, z_m along the normal, positive under the board."""

    dx_m: float  # offset from the plate centre
    dy_m: float
    z_m: float


# Placeholder pair 2.5 m from the board on the +z side, under it in the frame above: one under
# the bass side toward the tail, one under the treble side. Not mirror images through the
# centre: those hear every mode at the same level (their G_n are complex conjugates). A mic at
# (dx, dy, -z) is over the board and hears the negative of what (dx, dy, z) hears.
DEFAULT_MICS = (MicSpec(0.35, -0.40, 2.5), MicSpec(0.05, 0.45, 2.5))


@dataclass(frozen=True)
class BoardSpec:
    """Everything build_board needs but the strings (their lengths and numbers): the plate, the
    bridges, the mics and the air between them."""

    plate: PlateSpec = field(default_factory=PlateSpec)
    bridges: BridgeSpec = field(default_factory=BridgeSpec)
    mics: tuple[MicSpec, ...] = DEFAULT_MICS
    air_density_kg_m3: float = AIR_DENSITY_KG_M3
    sound_speed_m_s: float = SOUND_SPEED_M_S


# ==================================================================================================
# The plate: stiffnesses, modes, and the resistance of its high band
# ==================================================================================================


@dataclass(frozen=True)
class Rigidities:
    """The constants of the plate's equation, derived from a PlateSpec (rigidities)."""

    dx: float  # D_x [N m]
    dy: float  # D_y, ribs included [N m]
    hc: float  # H [N m]
    rho_h: float  # mass per area, ribs included [kg/m^2]
    mass_kg: float  # M = rho h a b
    crown_omega2: float  # omega_c^2 [1/s^2]; 0 for a flat plate


def rigidities(p: PlateSpec) -> Rigidities:
    """D_x, D_y, H, rho h, M and omega_c^2 of a plate: the overview's formulas.

    H takes the bare plate's D_y, without the rib factor: the ribs stiffen the board against bending
    across the grain and against nothing else."""
    i3 = p.thickness_m * p.thickness_m * p.thickness_m / 12.0
    nu_yx = p.poisson_xy * p.youngs_y_pa / p.youngs_x_pa
    d = 1.0 - p.poisson_xy * nu_yx
    dx = p.youngs_x_pa * i3 / d
    dy_bare = p.youngs_y_pa * i3 / d
    dy = p.rib_stiffness_factor * dy_bare
    hc = p.poisson_xy * dy_bare + 2.0 * p.shear_xy_pa * i3
    rho_h = p.density_kg_m3 * p.thickness_m * p.rib_mass_factor
    mass = rho_h * p.length_x_m * p.width_y_m
    crown = 0.0
    if p.crown_radius_m > 0.0:
        crown = p.crown_modulus_pa * p.thickness_m / (rho_h * p.crown_radius_m * p.crown_radius_m)
    return Rigidities(dx, dy, hc, rho_h, mass, crown)


def mode_omega2(r: Rigidities, kx: float, ky: float) -> float:
    """omega^2 [1/s^2] of the mode with the wavenumbers kx and ky [rad/m], crown included:
    (D_x kx^4 + 2 H kx^2 ky^2 + D_y ky^4) / (rho h) + omega_c^2."""
    kx2 = kx * kx
    ky2 = ky * ky
    num = r.dx * kx2 * kx2 + 2.0 * r.hc * kx2 * ky2 + r.dy * ky2 * ky2
    return num / r.rho_h + r.crown_omega2


@dataclass(frozen=True)
class Modes:
    """The plate's modes as arrays of one length N, in the order (frequency, i, j). Entry n of each
    belongs to the mode sin(kx x) sin(ky y).

    The frequencies are those without loss. The engine places its modes' damped frequencies there,
    which would be lower by eta^2 / 8 of themselves: less than 0.1 cent."""

    i: np.ndarray  # int, half-waves along x
    j: np.ndarray  # int, half-waves along y
    kx: np.ndarray  # rad/m
    ky: np.ndarray
    freq_hz: np.ndarray  # omega / (2 pi)
    omega: np.ndarray  # rad/s
    decay_per_s: np.ndarray  # sigma = eta omega / 2
    mass_kg: np.ndarray  # modal mass M / 4

    @property
    def count(self) -> int:
        """N, the number of modes."""
        return len(self.freq_hz)


def plate_modes(p: PlateSpec, max_freq_hz: float | None = None) -> Modes:
    """Every mode of the plate at or below max_freq_hz [Hz] (default: the spec's own limit, f_N).

    A higher limit also gives modes of the same plate that the engine's board leaves out:
    standin_tables.py takes those up to 24 kHz as the truth it holds the board against."""
    fmax = p.max_freq_hz if max_freq_hz is None else max_freq_hz
    r = rigidities(p)
    a, b = p.length_x_m, p.width_y_m
    rows = []
    # The frequency rises with i and with j. So row i is done at its first mode above the limit, and
    # when the first mode of a row (j = 1) lies above it, so does every mode of the later rows.
    i = 1
    while True:
        kx = i * math.pi / a
        if math.sqrt(mode_omega2(r, kx, math.pi / b)) / (2.0 * math.pi) > fmax:
            break
        j = 1
        while True:
            ky = j * math.pi / b
            f = math.sqrt(mode_omega2(r, kx, ky)) / (2.0 * math.pi)
            if f > fmax:
                break
            rows.append((f, i, j))
            j += 1
        i += 1
    rows.sort()  # by frequency, then i, then j: the order of the C++ generator, ties included
    f = np.array([x[0] for x in rows])
    ii = np.array([x[1] for x in rows], dtype=np.int64)
    jj = np.array([x[2] for x in rows], dtype=np.int64)
    w = 2.0 * math.pi * f
    return Modes(
        i=ii,
        j=jj,
        kx=ii * math.pi / a,
        ky=jj * math.pi / b,
        freq_hz=f,
        omega=w,
        decay_per_s=0.5 * p.loss_factor * w,
        mass_kg=np.full(len(f), r.mass_kg / 4.0),
    )


def stiffness_at(r: Rigidities, theta: float) -> float:
    """D(theta) [N m], the plate's stiffness for a bending wave that runs at the angle theta [rad]
    from x: D_x cos^4 theta + 2 H cos^2 theta sin^2 theta + D_y sin^4 theta."""
    c2 = math.cos(theta) ** 2
    s2 = math.sin(theta) ** 2
    return r.dx * c2 * c2 + 2.0 * r.hc * c2 * s2 + r.dy * s2 * s2


def modal_density_per_hz(p: PlateSpec) -> float:
    """n [1/Hz], the number of modes per Hz far above the first (ADR-0002 5.1): the overview's
    integral over the direction of the waves, by adaptive quadrature.

    The simple formula (a b / 2) sqrt(rho h) / (D_x D_y)^(1/4) holds only for a plate with
    H = sqrt(D_x D_y), and this one is far from it: 103 against 576 N m. The crown is left out: it
    does not matter at high frequencies. The C++ generator sums the integral by another rule."""
    from scipy.integrate import quad

    r = rigidities(p)
    integral = quad(
        lambda t: stiffness_at(r, t) ** -0.5, 0.0, math.pi / 2, epsabs=0.0, epsrel=1e-13
    )[0]
    return p.length_x_m * p.width_y_m / math.pi * math.sqrt(r.rho_h) * integral


def high_band_resistance(p: PlateSpec) -> float:
    """R = 4 M / n [kg/s], the resistance that stands for the modes above the band (overview, "The
    high band")."""
    return 4.0 * rigidities(p).mass_kg / modal_density_per_hz(p)


def bending_wavenumber(p: PlateSpec, freq_hz: float, theta: float) -> float:
    """Free bending wavenumber [rad/m] along direction theta (from x) at freq_hz (no crown):
    (omega^2 rho h / D(theta))^(1/4). The wave's length is 2 pi over it [m]."""
    r = rigidities(p)
    w = 2.0 * math.pi * freq_hz
    return (w * w * r.rho_h / stiffness_at(r, theta)) ** 0.25


# ==================================================================================================
# The bridges: where the keys land, and which segment carries them
# ==================================================================================================


# The speaking lengths [mm] of the grand of 211 cm, a Steinway B's (the engine's table in
# core/src/assemblies/piano_tables.cpp names the source): A0 to B0, then an octave to a line from
# C1, then C8.
_LENGTHS_MM = """
1506 1491 1473
1450 1427 1410 1387 1361 1335 1307 1283 1255 1231 1200 1170
1138 1111 1081 1052 1027 1472 1441 1415 1381 1340 1308 1275
1215 1161 1111 1060 1001 959 908 862 817 776 735 697
657 622 589 559 527 498 473 448 427 403 384 365
337 322 311 298 286 272 256 242 230 219 206 197
188 178 168 159 151 140 133 126 122 114 108 101
94 89 84 80 74 71 67 64 60 57 54 51
49
"""


def default_lengths() -> np.ndarray:
    """Speaking lengths [m] of A0..C8, those of the engine's default piano."""
    return np.array([float(mm) for mm in _LENGTHS_MM.split()]) / 1000.0


def default_unisons() -> np.ndarray:
    """Strings per key of the same piano: 1 below F1, 2 from F1 to E2, 3 from F2 up; 236 in all."""
    n = np.arange(LOWEST_NOTE, HIGHEST_NOTE + 1)
    return np.where(n < 29, 1, np.where(n < 41, 2, 3))


def landing_points(p: PlateSpec, br: BridgeSpec, lengths: np.ndarray) -> np.ndarray:
    """(88, 2) landing points [m] on the plate, A0 first: x from the key's speaking length and y
    from its number, both mapped onto the plate inside the margin (overview). lengths: the 88
    speaking lengths [m], not all equal."""
    lmin, lmax = float(lengths.min()), float(lengths.max())
    m = br.margin_m
    pts = np.empty((NUM_NOTES, 2))
    for k in range(NUM_NOTES):
        pts[k, 0] = m + (lengths[k] - lmin) / (lmax - lmin) * (p.length_x_m - 2.0 * m)
        pts[k, 1] = m + k / (NUM_NOTES - 1) * (p.width_y_m - 2.0 * m)
    return pts


@dataclass
class Segment:
    """One segment of a bridge: the piece that moves as a whole and is two ports of the board."""

    bridge: str  # "bass" or "treble"
    notes: list[int]  # the MIDI notes of the keys that land on it, ascending; at least one
    strings: int  # how many strings they have together
    length_m: float  # arc length of its line, |G_k|
    polyline: np.ndarray  # (P, 2) vertices of its bridge line
    centre: np.ndarray  # point at half its arc length
    h_dir: np.ndarray  # z x s: the horizontal port's direction, in the plane of the board
    lever_m: float  # l_k, its bridge's lever arm


def _arc_point(pts: np.ndarray, cum: np.ndarray, s: float) -> np.ndarray:
    """The point [m] at the arc length s [m] along the polyline pts, whose vertices lie at the arc
    lengths cum. The clamp of k puts the far end, s = the whole length, into the last piece."""
    k = int(np.searchsorted(cum, s, side="right")) - 1
    k = min(max(k, 0), len(pts) - 2)
    t = (s - cum[k]) / (cum[k + 1] - cum[k])
    return pts[k] + t * (pts[k + 1] - pts[k])


def segments(
    p: PlateSpec,
    br: BridgeSpec,
    lengths: np.ndarray | None = None,
    unisons: np.ndarray | None = None,
) -> tuple[list[Segment], np.ndarray]:
    """The segments, bass bridge first, and the segment of each key (88,). ValueError if a bridge
    has fewer than two keys, or a segment none (C++: validate()).

    lengths [m] and unisons are those of the 88 keys (default: the engine's own key table). Equal
    arcs can miss every landing point where a bridge has few keys for its segments: two keys, say,
    lie at the two ends of their bridge and leave its inner segments empty."""
    lengths = default_lengths() if lengths is None else lengths
    unisons = default_unisons() if unisons is None else unisons
    pts_all = landing_points(p, br, lengths)
    sx, sy = br.string_dir
    h_dir = np.array([-sy, sx])  # z x s
    note_seg = np.full(NUM_NOTES, -1, dtype=np.int64)
    out: list[Segment] = []
    split = br.first_treble_note - LOWEST_NOTE
    if not 2 <= split <= NUM_NOTES - 2:  # one key's landing point is no line to cut into arcs
        raise ValueError(
            f"first_treble_note {br.first_treble_note} leaves a bridge with fewer than two keys"
        )
    for name, lo_k, hi_k, ns, lever in (
        ("bass", 0, split, br.bass_segments, br.bass_lever_m),
        ("treble", split, NUM_NOTES, br.treble_segments, br.treble_lever_m),
    ):
        # The bridge's line and the arc length at each of its vertices, the landing points.
        pts = pts_all[lo_k:hi_k]
        cum = np.zeros(len(pts))
        for v in range(1, len(pts)):
            d = pts[v] - pts[v - 1]
            cum[v] = cum[v - 1] + math.hypot(d[0], d[1])
        tot = cum[-1]
        base = len(out)
        # Equal arcs. The last bound is the whole length itself, not a rounded ns / ns of it.
        bounds = [tot * s / ns for s in range(ns)] + [tot]
        # A key that lands on a bound belongs to the segment after it, the bridge's last key to the
        # last segment.
        for v in range(len(pts)):
            s = 0
            while s + 1 < ns and bounds[s + 1] <= cum[v]:
                s += 1
            note_seg[lo_k + v] = base + s
        for s in range(ns):
            # The segment's own line: from one bound to the next, through the points between.
            lo, hi = bounds[s], bounds[s + 1]
            verts = [_arc_point(pts, cum, lo)]
            verts += [pts[v] for v in range(len(pts)) if lo < cum[v] < hi]
            verts.append(_arc_point(pts, cum, hi))
            notes = [
                LOWEST_NOTE + lo_k + v for v in range(len(pts)) if note_seg[lo_k + v] == base + s
            ]
            if not notes:  # as validate() in C++: too few keys for the bridge's segments
                raise ValueError(
                    f"{name} bridge segment {s} (of {ns}) holds no key: its {len(pts)} keys"
                    " cannot fill its equal arcs"
                )
            strings = int(sum(unisons[n - LOWEST_NOTE] for n in notes))
            out.append(
                Segment(
                    bridge=name,
                    notes=notes,
                    strings=strings,
                    length_m=hi - lo,
                    polyline=np.array(verts),
                    centre=_arc_point(pts, cum, 0.5 * (lo + hi)),
                    h_dir=h_dir.copy(),
                    lever_m=lever,
                )
            )
    return out, note_seg


# ==================================================================================================
# The ports' weights: the mode shapes and their slopes, averaged along a segment
# ==================================================================================================


def _sinc(u: np.ndarray) -> np.ndarray:
    """sin(u) / u, 1 at u = 0. Near 0 the quotient would be 0 / 0, and the start of the series,
    1 - u^2 / 6, is exact to rounding there: what it drops, u^4 / 120, is below 1e-18."""
    small = np.abs(u) < 1e-4
    safe = np.where(small, 1.0, u)  # np.where computes both branches: no division by zero in either
    return np.where(small, 1.0 - u * u / 6.0, np.sin(safe) / safe)


def piece_averages(modes: Modes, p0: np.ndarray, p1: np.ndarray) -> tuple[np.ndarray, ...]:
    """Averages of phi, dphi/dx and dphi/dy along the straight piece p0 -> p1 (closed form).

    One value per mode in each of the three arrays; p0 and p1 are points of the plate [m], phi is
    dimensionless and its slopes are in 1/m. The product of sines is a difference of two cosines,

        sin(kx x) sin(ky y) = ( cos(kx x - ky y) - cos(kx x + ky y) ) / 2,

    and on a straight line both phases, kx x - ky y and kx x + ky y, change evenly. A cosine whose
    phase runs evenly over a range D about the middle value c has the mean cos(c) sin(D/2) / (D/2),
    a sine the mean sin(c) sin(D/2) / (D/2). The slopes, kx cos(kx x) sin(ky y) and
    ky sin(kx x) cos(ky y), split into sines of the same two phases."""
    kx, ky = modes.kx, modes.ky
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    xm, ym = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
    cm = kx * xm - ky * ym  # phase of the difference term at the midpoint
    cp = kx * xm + ky * ym  # and of the sum term
    sm = _sinc(0.5 * (kx * dx - ky * dy))
    sp = _sinc(0.5 * (kx * dx + ky * dy))
    phi = 0.5 * (np.cos(cm) * sm - np.cos(cp) * sp)
    dphix = 0.5 * kx * (np.sin(cp) * sp - np.sin(cm) * sm)
    dphiy = 0.5 * ky * (np.sin(cp) * sp + np.sin(cm) * sm)
    return phi, dphix, dphiy


def segment_weights(
    modes: Modes, seg: Segment, rocking_scale: float
) -> tuple[np.ndarray, np.ndarray]:
    """Vertical and rocking weights of one segment (line averages over its polyline): w_v and w_h of
    the overview, one value per mode, dimensionless. rocking_scale is s_r."""
    acc_v = np.zeros(modes.count)
    acc_h = np.zeros(modes.count)
    total = 0.0
    # The average over the line is that over its straight pieces, each weighted by its length.
    for q in range(len(seg.polyline) - 1):
        p0, p1 = seg.polyline[q], seg.polyline[q + 1]
        ln = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
        phi, gx, gy = piece_averages(modes, p0, p1)
        acc_v += ln * phi
        acc_h += ln * (seg.h_dir[0] * gx + seg.h_dir[1] * gy)
        total += ln
    # The cap sits on the strings' side, at zeta = -l along z: it moves by +l grad w.
    return acc_v / total, rocking_scale * seg.lever_m * acc_h / total


def point_weights(modes: Modes, x: float, y: float) -> np.ndarray:
    """The weights of a port at the single point (x, y) [m]: each mode's shape there. The tables
    compare a segment with the points it stands for, and a test averages the mobility over points of
    the whole plate (test_mean_point_mobility_is_one_over_r)."""
    return np.sin(modes.kx * x) * np.sin(modes.ky * y)


# ==================================================================================================
# Radiation: what each mode sends to a mic
# ==================================================================================================


def _far_field_1d(
    k_index: np.ndarray, length: float, gamma: np.ndarray
) -> tuple[np.ndarray, np.ndarray]:
    """int_0^L sin(m pi x / L) e^(i gamma (x - L/2)) dx as (real, imaginary) parts.

    The far field of a product of sines is the product of two of these, one per axis. k_index is
    m >= 1, length L [m], gamma the component of the sound's wavenumber along the axis [rad/m]; the
    result is in m. With the sine as a difference of two exponentials the integral becomes

        (L / 2i) ( i^m sinc(gamma L / 2 + m pi / 2) - i^(-m) sinc(gamma L / 2 - m pi / 2) ),

    which is real for odd m (a shape that is even about the middle) and imaginary for even m."""
    half = 0.5 * k_index * math.pi
    up = _sinc(0.5 * gamma * length + half)
    um = _sinc(0.5 * gamma * length - half)
    odd = (k_index % 2) == 1
    # i^m is i (-1)^((m-1)/2) for odd m, and (-1)^(m/2) for even m: the signs of the two cases.
    sign_odd = np.where(((k_index - 1) // 2) % 2 == 0, 1.0, -1.0)
    sign_even = np.where((k_index // 2) % 2 == 0, 1.0, -1.0)
    re = np.where(odd, 0.5 * length * sign_odd * (up + um), 0.0)
    im = np.where(odd, 0.0, -0.5 * length * sign_even * (up - um))
    return re, im


def radiation_weights(
    p: PlateSpec, modes: Modes, mic: MicSpec, air_density: float, sound_speed: float
) -> tuple[np.ndarray, np.ndarray, float]:
    """(weights on modal acceleration [Pa s^2/m], on modal velocity [Pa s/m], distance [m]).

    For one mic, one value per mode: Re(G_n) and -omega_n Im(G_n) of the overview, and r, from which
    the caller has the delay r / c. air_density [kg/m^3], sound_speed [m/s]."""
    r = math.sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m)
    alpha, beta = mic.dx_m / r, mic.dy_m / r  # e's components in the plane of the board
    k = modes.omega / sound_speed  # each mode at its own frequency
    xr, xi = _far_field_1d(modes.i, p.length_x_m, k * alpha)
    yr, yi = _far_field_1d(modes.j, p.width_y_m, k * beta)
    # Over the board (z < 0) the same motion pushes the air the other way.
    scale = air_density / (2.0 * math.pi * r) * (1.0 if mic.z_m >= 0.0 else -1.0)
    g_re = scale * (xr * yr - xi * yi)
    g_im = scale * (xr * yi + xi * yr)
    return g_re, -modes.omega * g_im, r


# ==================================================================================================
# The board: all of it together
# ==================================================================================================


@dataclass
class Board:
    """The finished description: the arrays that the C++ generator gives the engine for its board
    bank, its high band and its mics, and what they were made from. S is the number of segments
    (16), N that of the modes (81 by default)."""

    spec: BoardSpec
    rig: Rigidities
    modes: Modes
    modal_density_per_hz: float  # n
    resistance_kg_s: float  # R = 4 M / n
    segments: list[Segment]  # the bass bridge's first
    note_segment: np.ndarray  # (88,): the segment of each key, A0 first
    weights: np.ndarray  # (2 S, N): [v_0 .. v_S-1 | h_0 .. h_S-1]
    kappa_hb: np.ndarray  # (S,): rocking against vertical motion at f_N
    r_v: np.ndarray  # (S,) kg/s: the vertical elements' resistance, R
    r_h: np.ndarray  # (S,) kg/s: the horizontal elements', R / kappa_hb; inf: no element
    rad_accel: np.ndarray  # (mics, N): Re G_n [Pa s^2/m]
    rad_vel: np.ndarray  # (mics, N): -omega_n Im G_n [Pa s/m]
    mic_distance_m: np.ndarray  # (mics,): from the plate's centre

    @property
    def num_segments(self) -> int:
        """S, the number of segments: half the number of ports."""
        return len(self.segments)


def build_board(
    spec: BoardSpec | None = None,
    lengths: np.ndarray | None = None,
    unisons: np.ndarray | None = None,
) -> Board:
    """The whole board from its spec: the counterpart of the C++ board_standin_generate().

    spec: the plate, the bridges, the mics and the air (default: the engine's). lengths [m] and
    unisons: the speaking length and the number of strings of the 88 keys (default: the engine's
    key table). ValueError when a bridge would have fewer than two keys, or a segment none."""
    spec = BoardSpec() if spec is None else spec
    p, br = spec.plate, spec.bridges
    rig = rigidities(p)
    modes = plate_modes(p)
    n = modal_density_per_hz(p)
    R = high_band_resistance(p)
    segs, note_seg = segments(p, br, lengths, unisons)
    S = len(segs)
    W = np.zeros((2 * S, modes.count))
    kap = np.zeros(S)
    for k, s in enumerate(segs):
        W[k], W[S + k] = segment_weights(modes, s, br.rocking_scale)
        # kappa_hb: how rocking compares with vertical motion at the top of the band.
        theta = math.atan2(s.h_dir[1], s.h_dir[0])
        kh = bending_wavenumber(p, p.max_freq_hz, theta)
        kap[k] = (br.rocking_scale * s.lever_m * kh) ** 2 / 2.0
    rv = np.full(S, R)
    rh = np.array([R / k if k > 0.0 else math.inf for k in kap])  # no rocking: no element
    ra = np.zeros((len(spec.mics), modes.count))
    rv_ = np.zeros_like(ra)
    dist = np.zeros(len(spec.mics))
    for m, mic in enumerate(spec.mics):
        ra[m], rv_[m], dist[m] = radiation_weights(
            p, modes, mic, spec.air_density_kg_m3, spec.sound_speed_m_s
        )
    return Board(
        spec=spec,
        rig=rig,
        modes=modes,
        modal_density_per_hz=n,
        resistance_kg_s=R,
        segments=segs,
        note_segment=note_seg,
        weights=W,
        kappa_hb=kap,
        r_v=rv,
        r_h=rh,
        rad_accel=ra,
        rad_vel=rv_,
        mic_distance_m=dist,
    )


# ==================================================================================================
# Mobilities: how the board answers a steady force
# ==================================================================================================
#
# The mobility Y(omega) of a port is the velocity with which it answers a steady force, per newton
# [m/s per N = s/kg], both of them turning as e^(i omega t). Its real part is the velocity in phase
# with the force: a force of amplitude F feeds the board the mean power F^2 Re Y / 2 [W], which is
# what a string loses to it. The mobilities of parts that the same force moves add up, so a
# segment's modes and its high-band element together can be held against the whole plate
# (standin_tables.py). Nothing here goes to the engine.


def mobility(
    modes: Modes, wa: np.ndarray, wb: np.ndarray, freq_hz: np.ndarray, chunk: int = 512
) -> np.ndarray:
    """Transfer mobility sum_n wa wb i omega / (m (omega_n^2 - omega^2 + 2 i sigma omega)) [s/kg].

    The velocity at port a per force at port b, wa and wb their weights (one per mode), at each of
    the frequencies freq_hz [Hz]; complex. With wa = wb it is a port's own mobility. It follows from
    the overview's equation of a mode for a steady force. The frequencies are taken chunk at a time,
    which bounds the matrix of frequencies by modes."""
    f = np.atleast_1d(np.asarray(freq_hz, dtype=float))
    out = np.zeros(len(f), dtype=complex)
    ww = wa * wb / modes.mass_kg
    for c in range(0, len(f), chunk):
        om = 2.0 * math.pi * f[c : c + chunk, None]
        den = modes.omega[None, :] ** 2 - om**2 + 2j * modes.decay_per_s[None, :] * om
        out[c : c + chunk] = (ww[None, :] * 1j * om / den).sum(axis=1)
    return out


def element_mobility(freq_hz: np.ndarray, r: float, kc: float, mc: float) -> np.ndarray:
    """Kelvin-Voigt element with mass (ADR-0002 5.3): 1 / (R + k_c / (i omega) + i omega m_c).

    The mobility [s/kg] of the high-band element of one axis of a segment at the frequencies freq_hz
    [Hz]: a dashpot r = R [kg/s] beside a spring kc [N/m], and a mass mc [kg]. Well below the corner
    k_c / (2 pi R) the spring holds the element still, and the bank's own modes answer; above it the
    dashpot rules, up to where the mass takes over. This is the element in continuous time. The
    engine's, stepped at a sample rate, has at each frequency the mobility this one has at a higher
    one (element_mass)."""
    om = 2.0 * math.pi * np.atleast_1d(np.asarray(freq_hz, dtype=float))
    return 1.0 / (r + kc / (1j * om) + 1j * om * mc)


def element_mass(r: float, fs: float, mass_freq_hz: float = 16000.0) -> float:
    """m_c = R / omega_w with omega_w = (2/T) tan(pi f_m T) (ADR-0002 5.3), f_m at most 0.45 fs.

    The mass [kg] of the element with the resistance r [kg/s] at the sample rate fs = 1 / T [Hz].
    The engine steps the element as a mode, and a mode has a mass; its reaction omega m_c should not
    reach R below f_m = mass_freq_hz [Hz]. The engine's step (the bilinear rule) gives the element
    at the frequency f the mobility it has in continuous time at the angular frequency
    (2/T) tan(pi f T), a higher one. So the mass is chosen for that image omega_w of f_m:
    omega_w m_c = R. The cap (bridge.hpp's HighBandRules::mass_sizing_hz has it, the ADR does not)
    keeps f_m below half the sample rate; it acts at sample rates below 35.6 kHz."""
    t = 1.0 / fs
    fm = min(mass_freq_hz, 0.45 * fs)
    return r / (2.0 / t * math.tan(math.pi * fm * t))
