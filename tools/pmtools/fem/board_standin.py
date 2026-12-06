"""Analytic orthotropic board stand-in: the Python reference (ADR-0002 step I5).

The M3 soundboard until M10's FEM tables (ADR-0002 4.2, 5.1, 5.3; gaps B16-B18 and B22).
`core/src/board_standin.cpp` generates the same board description in C++, and
`tests/python/test_board_standin.py` checks that the two agree.

Plate (B18). A simply supported orthotropic rectangle, grain and strings along x. The
ribs run across the grain and are smeared into D_y and rho h. With h^3/12 = I and
d = 1 - nu_xy nu_yx (nu_yx = nu_xy E_y / E_x):

    D_x = E_x I / d,  D_y = rib E_y I / d,  H = nu_xy E_y I / d + 2 G_xy I,  rho h x rib_mass.

Modes phi_ij = sin(i pi x / a) sin(j pi y / b) with modal mass M / 4 (M = rho h a b), and

    omega_ij^2 = (D_x k_x^4 + 2 H k_x^2 k_y^2 + D_y k_y^4) / (rho h) + omega_c^2 ,

where the crown term omega_c^2 = E_c h / (rho h R_c^2) is the membrane stiffness of a
shallow spherical cap of radius R_c (exact for an isotropic cap, whose modes stay sin x sin;
an isotropic estimate here). Loss sigma = eta omega / 2. Modes up to max_freq_hz, sorted by
(frequency, i, j).

High band (5.1, 5.3). Modal density n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2
d theta, D(theta) = D_x cos^4 + 2 H cos^2 sin^2 + D_y sin^4; the element resistance
R = 4 M / n on every segment's vertical axis; on its horizontal axis R / kappa_hb with
kappa_hb = s_r^2 l^2 k_h(f_N)^2 / 2, k_h the free bending wavenumber along h at f_N.

Bridges (B16). The landing point of each key is the scale's (x from the speaking length,
y from the key number) mapped linearly onto the plate, margin_m inside the rim: the
longest string at x = a - margin, the shortest at x = margin, A0 at y = margin and C8 at
y = b - margin. The bass bridge carries the keys below first_treble_note and the treble
bridge the rest; each is the polyline through its keys' landing points, cut into segments
of equal arc length. A key belongs to the segment that holds its landing point.

Weights (B17, 4.2). Port order [v_0 .. v_15 | h_0 .. h_15]. Vertical: the mode shape
averaged along the segment's polyline; horizontal (rocking): +s_r l_k times the slope
along h_k = z x s_k averaged the same way, l_k the bridge's lever arm. Both in closed form.
The cap sits at normal coordinate zeta = -l_k (on the strings' side; see the frame next),
and Kirchhoff kinematics moves a point at zeta in-plane by -zeta grad w, so the cap moves by
+l_k grad w (ADR-0002 4.2 writes -l_k grad w because its w is positive toward the cap).

Frame: x along the strings (agraffe to bridge), y across them from A0 toward C8, z = x cross
y the board normal; vertical velocities and the deflection w are along z. In a grand seen
from the keyboard z points down: the hammers strike along -z, the strings and the bridge
caps are on the -z side of the board, and the default mics (z > 0) sit under the board.

Radiation (B22). Far-field weights of the baffled plate at each mode's own frequency: the
pressure at a virtual mic (position relative to the plate centre; its distance r and the
delay r / c from there are separate) is

    p(t) ~= sum_n [ Re(G_n) a_n(t) - omega_n Im(G_n) v_n(t) ],
    G_n = rho_0 / (2 pi r) int int phi_n e^(i k e.(x - x_c)) dA,  k = omega_n / c,

a_n and v_n the modal acceleration and velocity, e the unit vector to the mic. The
quadrature part (Im G_n, the odd modes' dipole phase) rides on the velocity, exact at
omega_n. A mic with z < 0 hears the mirrored field with the opposite sign.

Every value is a placeholder until M10 (FEM tables, calibration).
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

AIR_DENSITY_KG_M3 = 1.204
SOUND_SPEED_M_S = 343.0
LOWEST_NOTE = 21
HIGHEST_NOTE = 108
NUM_NOTES = HIGHEST_NOTE - LOWEST_NOTE + 1


@dataclass(frozen=True)
class PlateSpec:
    length_x_m: float = 2.1  # along the grain and the strings
    width_y_m: float = 1.45  # across
    thickness_m: float = 0.009
    density_kg_m3: float = 430.0
    youngs_x_pa: float = 11.0e9  # E_L
    youngs_y_pa: float = 0.8e9  # E_R
    shear_xy_pa: float = 0.7e9  # G_LR (literature scale; DESIGN.md gives none)
    poisson_xy: float = 0.37  # nu_LR (literature scale)
    rib_stiffness_factor: float = 10.0  # D_y multiplier
    rib_mass_factor: float = 1.3  # rho h multiplier
    crown_radius_m: float = 20.0  # 0: flat
    crown_modulus_pa: float = 11.0e9  # membrane modulus of the crown term
    loss_factor: float = 0.02
    max_freq_hz: float = 1500.0


@dataclass(frozen=True)
class BridgeSpec:
    first_treble_note: int = 43  # G2: the bass bridge carries A0-F#2
    bass_segments: int = 6
    treble_segments: int = 10
    margin_m: float = 0.15
    bass_lever_m: float = 0.0545  # bridge height 50 mm + h / 2
    treble_lever_m: float = 0.0295  # 25 mm + h / 2
    rocking_scale: float = 1.0  # s_r
    string_dir: tuple[float, float] = (1.0, 0.0)  # unit vector, agraffe to bridge


@dataclass(frozen=True)
class MicSpec:
    dx_m: float  # offset from the plate centre
    dy_m: float
    z_m: float


# Placeholder pair 2.5 m from the board on the +z side, under it in the frame above: one under
# the bass side toward the tail, one under the treble side. Not mirror images through the
# centre: those hear every mode at the same level. A mic at (dx, dy, -z) is over the board and
# hears the negative of what (dx, dy, z) hears.
DEFAULT_MICS = (MicSpec(0.35, -0.40, 2.5), MicSpec(0.05, 0.45, 2.5))


@dataclass(frozen=True)
class BoardSpec:
    plate: PlateSpec = field(default_factory=PlateSpec)
    bridges: BridgeSpec = field(default_factory=BridgeSpec)
    mics: tuple[MicSpec, ...] = DEFAULT_MICS
    air_density_kg_m3: float = AIR_DENSITY_KG_M3
    sound_speed_m_s: float = SOUND_SPEED_M_S


# ---------------------------------------------------------------------------------- plate


@dataclass(frozen=True)
class Rigidities:
    dx: float
    dy: float
    hc: float
    rho_h: float
    mass_kg: float
    crown_omega2: float


def rigidities(p: PlateSpec) -> Rigidities:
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
    kx2 = kx * kx
    ky2 = ky * ky
    num = r.dx * kx2 * kx2 + 2.0 * r.hc * kx2 * ky2 + r.dy * ky2 * ky2
    return num / r.rho_h + r.crown_omega2


@dataclass(frozen=True)
class Modes:
    i: np.ndarray  # int, half-waves along x
    j: np.ndarray  # int, half-waves along y
    kx: np.ndarray  # rad/m
    ky: np.ndarray
    freq_hz: np.ndarray
    omega: np.ndarray
    decay_per_s: np.ndarray  # sigma = eta omega / 2
    mass_kg: np.ndarray  # modal mass M / 4

    @property
    def count(self) -> int:
        return len(self.freq_hz)


def plate_modes(p: PlateSpec, max_freq_hz: float | None = None) -> Modes:
    fmax = p.max_freq_hz if max_freq_hz is None else max_freq_hz
    r = rigidities(p)
    a, b = p.length_x_m, p.width_y_m
    rows = []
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
    rows.sort()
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
    c2 = math.cos(theta) ** 2
    s2 = math.sin(theta) ** 2
    return r.dx * c2 * c2 + 2.0 * r.hc * c2 * s2 + r.dy * s2 * s2


def modal_density_per_hz(p: PlateSpec) -> float:
    """General orthotropic asymptotic density (ADR-0002 5.1), by adaptive quadrature."""
    from scipy.integrate import quad

    r = rigidities(p)
    integral = quad(
        lambda t: stiffness_at(r, t) ** -0.5, 0.0, math.pi / 2, epsabs=0.0, epsrel=1e-13
    )[0]
    return p.length_x_m * p.width_y_m / math.pi * math.sqrt(r.rho_h) * integral


def high_band_resistance(p: PlateSpec) -> float:
    """R = 4 M / n [kg/s]."""
    return 4.0 * rigidities(p).mass_kg / modal_density_per_hz(p)


def bending_wavenumber(p: PlateSpec, freq_hz: float, theta: float) -> float:
    """Free bending wavenumber [rad/m] along direction theta (from x) at freq_hz (no crown)."""
    r = rigidities(p)
    w = 2.0 * math.pi * freq_hz
    return (w * w * r.rho_h / stiffness_at(r, theta)) ** 0.25


# -------------------------------------------------------------------------------- bridges


def default_lengths() -> np.ndarray:
    """Speaking lengths [m] of A0..C8 from the M2 key table (core/src/piano_tables.cpp)."""
    anchors = [
        (21, 2.000),
        (36, 1.450),
        (48, 1.020),
        (60, 0.620),
        (72, 0.320),
        (84, 0.165),
        (96, 0.085),
        (108, 0.052),
    ]
    out = np.empty(NUM_NOTES)
    for n in range(LOWEST_NOTE, HIGHEST_NOTE + 1):
        k = 0
        while k + 2 < len(anchors) and anchors[k + 1][0] < n:
            k += 1
        (na, la), (nb, lb) = anchors[k], anchors[k + 1]
        t = (n - na) / (nb - na)
        out[n - LOWEST_NOTE] = math.exp((math.log(lb) - math.log(la)) * t + math.log(la))
    return out


def default_unisons() -> np.ndarray:
    """Strings per key (core/src/piano_tables.cpp): 1 below F1, 2 below G2, 3 above."""
    n = np.arange(LOWEST_NOTE, HIGHEST_NOTE + 1)
    return np.where(n < 29, 1, np.where(n < 43, 2, 3))


def landing_points(p: PlateSpec, br: BridgeSpec, lengths: np.ndarray) -> np.ndarray:
    """(88, 2) landing points [m] on the plate."""
    lmin, lmax = float(lengths.min()), float(lengths.max())
    m = br.margin_m
    pts = np.empty((NUM_NOTES, 2))
    for k in range(NUM_NOTES):
        pts[k, 0] = m + (lengths[k] - lmin) / (lmax - lmin) * (p.length_x_m - 2.0 * m)
        pts[k, 1] = m + k / (NUM_NOTES - 1) * (p.width_y_m - 2.0 * m)
    return pts


@dataclass
class Segment:
    bridge: str  # "bass" or "treble"
    notes: list[int]
    strings: int
    length_m: float
    polyline: np.ndarray  # (P, 2) vertices of its bridge line
    centre: np.ndarray  # point at half its arc length
    h_dir: np.ndarray  # z x s
    lever_m: float


def _arc_point(pts: np.ndarray, cum: np.ndarray, s: float) -> np.ndarray:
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
    """The segments, bass bridge first, and the segment of each key (88,). ValueError if a
    segment holds no key (C++: validate())."""
    lengths = default_lengths() if lengths is None else lengths
    unisons = default_unisons() if unisons is None else unisons
    pts_all = landing_points(p, br, lengths)
    sx, sy = br.string_dir
    h_dir = np.array([-sy, sx])
    note_seg = np.full(NUM_NOTES, -1, dtype=np.int64)
    out: list[Segment] = []
    split = br.first_treble_note - LOWEST_NOTE
    for name, lo_k, hi_k, ns, lever in (
        ("bass", 0, split, br.bass_segments, br.bass_lever_m),
        ("treble", split, NUM_NOTES, br.treble_segments, br.treble_lever_m),
    ):
        pts = pts_all[lo_k:hi_k]
        cum = np.zeros(len(pts))
        for v in range(1, len(pts)):
            d = pts[v] - pts[v - 1]
            cum[v] = cum[v - 1] + math.hypot(d[0], d[1])
        tot = cum[-1]
        base = len(out)
        bounds = [tot * s / ns for s in range(ns)] + [tot]
        for v in range(len(pts)):
            s = 0
            while s + 1 < ns and bounds[s + 1] <= cum[v]:
                s += 1
            note_seg[lo_k + v] = base + s
        for s in range(ns):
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


# -------------------------------------------------------------------------------- weights


def _sinc(u: np.ndarray) -> np.ndarray:
    small = np.abs(u) < 1e-4
    safe = np.where(small, 1.0, u)
    return np.where(small, 1.0 - u * u / 6.0, np.sin(safe) / safe)


def piece_averages(modes: Modes, p0: np.ndarray, p1: np.ndarray) -> tuple[np.ndarray, ...]:
    """Averages of phi, dphi/dx and dphi/dy along the straight piece p0 -> p1 (closed form)."""
    kx, ky = modes.kx, modes.ky
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    xm, ym = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
    cm = kx * xm - ky * ym  # phase of the difference term at the midpoint
    cp = kx * xm + ky * ym
    sm = _sinc(0.5 * (kx * dx - ky * dy))
    sp = _sinc(0.5 * (kx * dx + ky * dy))
    phi = 0.5 * (np.cos(cm) * sm - np.cos(cp) * sp)
    dphix = 0.5 * kx * (np.sin(cp) * sp - np.sin(cm) * sm)
    dphiy = 0.5 * ky * (np.sin(cp) * sp + np.sin(cm) * sm)
    return phi, dphix, dphiy


def segment_weights(
    modes: Modes, seg: Segment, rocking_scale: float
) -> tuple[np.ndarray, np.ndarray]:
    """Vertical and rocking weights of one segment (line averages over its polyline)."""
    acc_v = np.zeros(modes.count)
    acc_h = np.zeros(modes.count)
    total = 0.0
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
    return np.sin(modes.kx * x) * np.sin(modes.ky * y)


# ------------------------------------------------------------------------------ radiation


def _far_field_1d(
    k_index: np.ndarray, length: float, gamma: np.ndarray
) -> tuple[np.ndarray, np.ndarray]:
    """int_0^L sin(m pi x / L) e^(i gamma (x - L/2)) dx as (real, imaginary) parts."""
    half = 0.5 * k_index * math.pi
    up = _sinc(0.5 * gamma * length + half)
    um = _sinc(0.5 * gamma * length - half)
    odd = (k_index % 2) == 1
    sign_odd = np.where(((k_index - 1) // 2) % 2 == 0, 1.0, -1.0)
    sign_even = np.where((k_index // 2) % 2 == 0, 1.0, -1.0)
    re = np.where(odd, 0.5 * length * sign_odd * (up + um), 0.0)
    im = np.where(odd, 0.0, -0.5 * length * sign_even * (up - um))
    return re, im


def radiation_weights(
    p: PlateSpec, modes: Modes, mic: MicSpec, air_density: float, sound_speed: float
) -> tuple[np.ndarray, np.ndarray, float]:
    """(weights on modal acceleration [Pa s^2/m], on modal velocity [Pa s/m], distance [m])."""
    r = math.sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m)
    alpha, beta = mic.dx_m / r, mic.dy_m / r
    k = modes.omega / sound_speed
    xr, xi = _far_field_1d(modes.i, p.length_x_m, k * alpha)
    yr, yi = _far_field_1d(modes.j, p.width_y_m, k * beta)
    scale = air_density / (2.0 * math.pi * r) * (1.0 if mic.z_m >= 0.0 else -1.0)
    g_re = scale * (xr * yr - xi * yi)
    g_im = scale * (xr * yi + xi * yr)
    return g_re, -modes.omega * g_im, r


# -------------------------------------------------------------------------------- the board


@dataclass
class Board:
    spec: BoardSpec
    rig: Rigidities
    modes: Modes
    modal_density_per_hz: float
    resistance_kg_s: float  # R = 4 M / n
    segments: list[Segment]
    note_segment: np.ndarray  # (88,)
    weights: np.ndarray  # (2 S, N): [v_0 .. v_S-1 | h_0 .. h_S-1]
    kappa_hb: np.ndarray  # (S,)
    r_v: np.ndarray  # (S,) kg/s
    r_h: np.ndarray  # (S,) kg/s
    rad_accel: np.ndarray  # (mics, N)
    rad_vel: np.ndarray  # (mics, N)
    mic_distance_m: np.ndarray  # (mics,)

    @property
    def num_segments(self) -> int:
        return len(self.segments)


def build_board(
    spec: BoardSpec | None = None,
    lengths: np.ndarray | None = None,
    unisons: np.ndarray | None = None,
) -> Board:
    spec = BoardSpec() if spec is None else spec
    p, br = spec.plate, spec.bridges
    rig = rigidities(p)
    modes = plate_modes(p)
    n = modal_density_per_hz(p)
    R = 4.0 * rig.mass_kg / n
    segs, note_seg = segments(p, br, lengths, unisons)
    S = len(segs)
    W = np.zeros((2 * S, modes.count))
    kap = np.zeros(S)
    for k, s in enumerate(segs):
        W[k], W[S + k] = segment_weights(modes, s, br.rocking_scale)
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


# ------------------------------------------------------------------------------ mobilities


def mobility(
    modes: Modes, wa: np.ndarray, wb: np.ndarray, freq_hz: np.ndarray, chunk: int = 512
) -> np.ndarray:
    """Transfer mobility sum_n wa wb i omega / (m (omega_n^2 - omega^2 + 2 i sigma omega))."""
    f = np.atleast_1d(np.asarray(freq_hz, dtype=float))
    out = np.zeros(len(f), dtype=complex)
    ww = wa * wb / modes.mass_kg
    for c in range(0, len(f), chunk):
        om = 2.0 * math.pi * f[c : c + chunk, None]
        den = modes.omega[None, :] ** 2 - om**2 + 2j * modes.decay_per_s[None, :] * om
        out[c : c + chunk] = (ww[None, :] * 1j * om / den).sum(axis=1)
    return out


def element_mobility(freq_hz: np.ndarray, r: float, kc: float, mc: float) -> np.ndarray:
    """Kelvin-Voigt element with mass (ADR-0002 5.3): 1 / (R + k_c / (i omega) + i omega m_c)."""
    om = 2.0 * math.pi * np.atleast_1d(np.asarray(freq_hz, dtype=float))
    return 1.0 / (r + kc / (1j * om) + 1j * om * mc)


def element_mass(r: float, fs: float, mass_freq_hz: float = 16000.0) -> float:
    """m_c = R / omega_w with omega_w = (2/T) tan(pi f_m T), f_m capped at 0.45 fs (5.3)."""
    t = 1.0 / fs
    fm = min(mass_freq_hz, 0.45 * fs)
    return r / (2.0 / t * math.tan(math.pi * fm * t))
