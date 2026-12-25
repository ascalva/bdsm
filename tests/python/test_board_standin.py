"""The analytic board stand-in (ADR-0002 step I5): the C++ generator against the Python
reference, the mode count, the high-band resistance, mobility sanity against the M2 board,
passivity of the board description, and the radiation weights against a numerical
Rayleigh integral."""

from __future__ import annotations

import dataclasses
import math

import numpy as np
import pytest

import bdsmcore
from bdsmtools.fem import board_standin as bs
from bdsmtools.fem import standin_tables


@pytest.fixture(scope="module")
def cpp():
    return bdsmcore.board_standin(bdsmcore.default_board_standin())


@pytest.fixture(scope="module")
def ref():
    spec = bdsmcore.default_board_standin()
    lengths = np.array(spec.bridges.key_length_m)
    unisons = np.array(spec.bridges.key_strings)
    return bs.build_board(lengths=lengths, unisons=unisons)


def test_python_defaults_match_the_cpp_spec():
    spec = bdsmcore.default_board_standin()
    p, br = spec.plate, spec.bridges
    rp, rb = bs.PlateSpec(), bs.BridgeSpec()
    for name in (
        "length_x_m", "width_y_m", "thickness_m", "density_kg_m3", "youngs_x_pa", "youngs_y_pa",
        "shear_xy_pa", "poisson_xy", "rib_stiffness_factor", "rib_mass_factor", "crown_radius_m",
        "crown_modulus_pa", "loss_factor", "max_freq_hz",
    ):  # fmt: skip
        assert getattr(p, name) == getattr(rp, name), name
    assert br.first_treble_note == rb.first_treble_note
    assert (br.bass_segments, br.treble_segments) == (rb.bass_segments, rb.treble_segments)
    assert (br.margin_m, br.bass_lever_m, br.treble_lever_m) == (
        rb.margin_m,
        rb.bass_lever_m,
        rb.treble_lever_m,
    )
    assert br.rocking_scale == rb.rocking_scale
    assert (br.string_dir_x, br.string_dir_y) == rb.string_dir
    mics = spec.mics[: spec.mic_count]
    assert [(m.dx_m, m.dy_m, m.z_m) for m in mics] == [
        (m.dx_m, m.dy_m, m.z_m) for m in bs.DEFAULT_MICS
    ]
    assert spec.air_density_kg_m3 == bs.AIR_DENSITY_KG_M3
    assert spec.sound_speed_m_s == bs.SOUND_SPEED_M_S
    # The key table: lengths re-implemented in Python, string counts by register.
    np.testing.assert_allclose(bs.default_lengths(), br.key_length_m, rtol=1e-14)
    assert list(bs.default_unisons()) == list(br.key_strings)


def test_spec_mics_edit_in_place_and_keep_their_count():
    """BoardStandinSpec.mics holds the mic_count mics in use. An edit through it changes the
    spec, a read-modify-write keeps the count, assigning a list sets the mics and the count,
    and an item assignment raises instead of being lost."""
    spec = bdsmcore.default_board_standin()
    assert spec.mic_count == 2 and len(spec.mics) == 2
    base = bdsmcore.board_standin(spec)
    modes = len(base["freq_hz"])
    spec.mics[0].z_m = -2.5  # mirrored over the board: the same field with the opposite sign
    assert spec.mics[0].z_m == -2.5
    over = bdsmcore.board_standin(spec)
    np.testing.assert_array_equal(over["rad_accel"][0], -base["rad_accel"][0])
    np.testing.assert_array_equal(over["rad_accel"][1], base["rad_accel"][1])
    m = spec.mics
    m[1].dx_m = 0.10
    spec.mics = m
    assert spec.mic_count == 2
    assert (spec.mics[0].z_m, spec.mics[1].dx_m) == (-2.5, 0.10)
    assert bdsmcore.board_standin(spec)["rad_accel"].shape == (2, modes)
    with pytest.raises(TypeError):
        spec.mics[0] = bdsmcore.VirtualMicSpec(0.0, 0.0, 1.0)
    spec.mics = [bdsmcore.VirtualMicSpec(0.0, 0.2, 3.0)]
    assert spec.mic_count == 1 and len(spec.mics) == 1
    assert bdsmcore.board_standin(spec)["rad_accel"].shape == (1, modes)
    spec.mics = [*spec.mics, bdsmcore.VirtualMicSpec(0.1, 0.0, -2.0)]
    assert [(v.dx_m, v.dy_m, v.z_m) for v in spec.mics] == [(0.0, 0.2, 3.0), (0.1, 0.0, -2.0)]
    with pytest.raises(ValueError):
        spec.mics = []
    # A mic taken from a temporary spec keeps that spec alive.
    mic = bdsmcore.default_board_standin().mics[1]
    assert (mic.dx_m, mic.dy_m, mic.z_m) == (0.05, 0.45, 2.5)


def test_cpp_matches_the_python_reference(cpp, ref):
    # Plate constants.
    assert cpp["dx"] == pytest.approx(ref.rig.dx, rel=1e-15)
    assert cpp["dy"] == pytest.approx(ref.rig.dy, rel=1e-15)
    assert cpp["hc"] == pytest.approx(ref.rig.hc, rel=1e-15)
    assert cpp["mass_kg_total"] == pytest.approx(ref.rig.mass_kg, rel=1e-15)
    assert cpp["crown_omega2"] == pytest.approx(ref.rig.crown_omega2, rel=1e-15)
    # The trapezoid rule (C++) against adaptive quadrature (Python).
    assert cpp["modal_density_per_hz"] == pytest.approx(ref.modal_density_per_hz, rel=1e-12)
    assert cpp["resistance_kg_s"] == pytest.approx(ref.resistance_kg_s, rel=1e-12)
    # Modes: the same (i, j) in the same order.
    assert len(cpp["freq_hz"]) == ref.modes.count
    np.testing.assert_array_equal(cpp["i"], ref.modes.i)
    np.testing.assert_array_equal(cpp["j"], ref.modes.j)
    np.testing.assert_allclose(cpp["freq_hz"], ref.modes.freq_hz, rtol=1e-14)
    np.testing.assert_allclose(cpp["decay_per_s"], ref.modes.decay_per_s, rtol=1e-14)
    np.testing.assert_allclose(cpp["mass_kg"], ref.modes.mass_kg, rtol=1e-15)
    # Geometry: landing points, segment assignment, polylines.
    pts = bs.landing_points(
        ref.spec.plate,
        ref.spec.bridges,
        np.array(bdsmcore.default_board_standin().bridges.key_length_m),
    )
    np.testing.assert_allclose(cpp["landing_x_m"], pts[:, 0], atol=1e-14)
    np.testing.assert_allclose(cpp["landing_y_m"], pts[:, 1], atol=1e-14)
    np.testing.assert_array_equal(cpp["note_segment"], ref.note_segment)
    assert len(cpp["segments"]) == ref.num_segments
    for k, (c, r) in enumerate(zip(cpp["segments"], ref.segments, strict=True)):
        assert c["bridge"] == r.bridge
        assert (c["first_note"], c["last_note"]) == (r.notes[0], r.notes[-1])
        assert c["strings"] == r.strings
        assert c["length_m"] == pytest.approx(r.length_m, rel=1e-13)
        np.testing.assert_allclose(c["polyline"], r.polyline, atol=1e-13)
        np.testing.assert_allclose(c["centre"], r.centre, atol=1e-13)
        assert c["h_dir"] == pytest.approx(tuple(r.h_dir))
        assert c["lever_m"] == r.lever_m
        assert c["kappa_hb"] == pytest.approx(ref.kappa_hb[k], rel=1e-13)
        assert c["r_v_kg_s"] == pytest.approx(ref.r_v[k], rel=1e-12)
        assert c["r_h_kg_s"] == pytest.approx(ref.r_h[k], rel=1e-12)
    # Weights, port by port, relative to each port's largest weight.
    w = cpp["weights"]
    assert w.shape == ref.weights.shape == (32, ref.modes.count)
    scale = np.abs(ref.weights).max(axis=1, keepdims=True)
    assert np.abs(w - ref.weights).max(axis=None, initial=0.0) <= 1e-12 * scale.max()
    assert (np.abs(w - ref.weights) <= 1e-11 * scale).all()
    # Radiation weights, mic by mic.
    for name, rv in (("rad_accel", ref.rad_accel), ("rad_vel", ref.rad_vel)):
        got = cpp[name]
        assert got.shape == rv.shape
        mscale = np.abs(rv).max(axis=1, keepdims=True)
        assert (np.abs(got - rv) <= 1e-12 * mscale).all(), name
    np.testing.assert_allclose(cpp["mic_distance_m"], ref.mic_distance_m, rtol=1e-15)


def test_rocking_weights_are_the_cap_motion_in_the_stated_frame(ref):
    """The frame (board_standin.hpp, board_standin.py): z = x cross y points down and the
    hammers strike along -z, so the strings and the bridge cap sit on the -z side of the board,
    at normal coordinate zeta = -l. Kirchhoff kinematics moves a point at zeta in-plane by
    U = -zeta grad w, so a unit modal displacement moves the cap along h by the line average of
    h . U = +l h . grad phi. Slopes by central differences, not the reference's closed form."""
    xg, wg = np.polynomial.legendre.leggauss(24)
    t_nodes, t_weights = 0.5 * (xg + 1.0), 0.5 * wg
    kx, ky = ref.modes.kx, ref.modes.ky

    def phi(x, y):
        return np.sin(kx * x) * np.sin(ky * y)

    eps = 1e-6
    S = ref.num_segments
    for k, seg in enumerate(ref.segments):
        zeta_cap = -seg.lever_m  # the strings' side
        want = np.zeros(ref.modes.count)
        total = 0.0
        for p0, p1 in zip(seg.polyline[:-1], seg.polyline[1:], strict=True):
            ln = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
            total += ln
            for t, wt in zip(t_nodes, t_weights, strict=True):
                x, y = p0 + t * (p1 - p0)
                wx = (phi(x + eps, y) - phi(x - eps, y)) / (2 * eps)
                wy = (phi(x, y + eps) - phi(x, y - eps)) / (2 * eps)
                want += ln * wt * (seg.h_dir[0] * -zeta_cap * wx + seg.h_dir[1] * -zeta_cap * wy)
        want *= ref.spec.bridges.rocking_scale / total
        got = ref.weights[S + k]
        scale = np.abs(want).max()
        sel = np.abs(want) > 1e-3 * scale
        assert (np.sign(got[sel]) == np.sign(want[sel])).all(), (k, np.median(got[sel] / want[sel]))
        assert np.abs(got - want).max() <= 1e-7 * scale, k


def test_layouts_that_leave_a_segment_without_a_key_are_rejected():
    """Equal arcs leave a segment with no key when a bridge's keys cannot fill its segments
    (first_treble_note 23: 2 bass keys on 6 segments; 107: 2 treble keys on 10). The C++
    validate() and the Python reference reject the same layouts, so the tables never see an
    empty segment, and every layout both accept gives every segment at least one key."""
    base = bdsmcore.default_board_standin()
    lengths = np.array(base.bridges.key_length_m)
    unisons = np.array(base.bridges.key_strings)
    plate = bs.PlateSpec()
    for ftn in (23, 107):
        br = dataclasses.replace(bs.BridgeSpec(), first_treble_note=ftn)
        with pytest.raises(ValueError, match="no key"):
            bs.build_board(spec=bs.BoardSpec(bridges=br), lengths=lengths, unisons=unisons)
    # A bridge with one key or none has no line to cut at all.
    for ftn in (bs.LOWEST_NOTE, bs.LOWEST_NOTE + 1, bs.HIGHEST_NOTE, bs.HIGHEST_NOTE + 1):
        br = dataclasses.replace(bs.BridgeSpec(), first_treble_note=ftn, bass_segments=1)
        with pytest.raises(ValueError, match="fewer than two keys"):
            bs.build_board(spec=bs.BoardSpec(bridges=br), lengths=lengths, unisons=unisons)
        spec = bdsmcore.default_board_standin()
        spec.bridges.first_treble_note = ftn
        spec.bridges.bass_segments = 1
        with pytest.raises(RuntimeError):
            bdsmcore.board_standin(spec)
    accepted = rejected = 0
    for bass in (1, 4, 6, 10, 15):
        for ftn in range(bs.LOWEST_NOTE + 2, bs.HIGHEST_NOTE):
            br = dataclasses.replace(
                bs.BridgeSpec(), first_treble_note=ftn, bass_segments=bass,
                treble_segments=16 - bass,
            )  # fmt: skip
            try:
                segs, _ = bs.segments(plate, br, lengths, unisons)
            except ValueError:
                segs = None
            spec = bdsmcore.default_board_standin()
            spec.bridges.first_treble_note = ftn
            spec.bridges.bass_segments = bass
            spec.bridges.treble_segments = 16 - bass
            try:
                cpp_segs = bdsmcore.board_standin(spec)["segments"]
            except RuntimeError:
                cpp_segs = None
            assert (segs is None) == (cpp_segs is None), (bass, ftn)
            if segs is None:
                rejected += 1
                continue
            accepted += 1
            assert all(s.notes and s.strings > 0 for s in segs), (bass, ftn)
            assert [(c["first_note"], c["last_note"]) for c in cpp_segs] == [
                (s.notes[0], s.notes[-1]) for s in segs
            ], (bass, ftn)
    assert accepted > 0 and rejected > 0


def test_mode_count_lowest_mode_and_density(cpp, ref):
    # ADR-0002 8.3, row B18, as amended on 2026-12-23: 81 modes up to 1.5 kHz, an upright's density
    # (ADR-0012, Appendix D; it was 227 with plain spruce, and 182 in the draft).
    n = len(cpp["freq_hz"])
    assert n == 81
    # The crown lifts the lowest mode above A0 (27.5 Hz): measured 42.7 Hz.
    assert cpp["freq_hz"][0] > 27.5
    # ADR-0002 9.3.2: n f_N predicts the modes between f_N and 2 f_N within 5% (89 vs 91.7).
    p = ref.spec.plate
    above = bs.plate_modes(p, 2 * p.max_freq_hz).count - n
    assert above == bdsmcore.plate_mode_count(bdsmcore.default_board_standin().plate, 3000.0) - n
    assert abs(above / (cpp["modal_density_per_hz"] * p.max_freq_hz) - 1) <= 0.05
    # The FDN's total delay n fs (ADR-0002 5.7) at 48 kHz.
    assert 2900 < cpp["modal_density_per_hz"] * 48000 < 2970


def test_mean_point_mobility_is_one_over_r(ref):
    """Skudrzyk's mean: Re Y averaged over the plate and the band is n / (4 M) = 1 / R.
    Measured 0.99 over the bridge region (margin 0.15 m), where B18 asks for 10%, and 0.83 over
    the whole plate: a plate has fewer modes than n f, by a share that grows with the wavelength,
    and they are missing at its edges."""
    rng = np.random.default_rng(1)
    p = ref.spec.plate
    f = np.geomspace(200, 1400, 400)
    for margin, tol in ((0.15, 0.05), (0.0, 0.20)):
        acc = []
        for _ in range(60):
            x = rng.uniform(margin, p.length_x_m - margin)
            y = rng.uniform(margin, p.width_y_m - margin)
            w = bs.point_weights(ref.modes, x, y)
            acc.append(bs.mobility(ref.modes, w, w, f).real.mean())
        assert np.mean(acc) * ref.resistance_kg_s == pytest.approx(1.0, abs=tol), margin


def test_the_bridge_is_as_hard_to_move_as_an_uprights(cpp):
    """On average between 100 Hz and 1 kHz a real upright's bridge meets the strings with about 1000
    kg/s (Wogram's measurement; ADR-0012, Appendix D). Each of the 16 segments' ports is to do so
    within 30%: 1 over the mean conductance is 813 to 1256 kg/s here, the median 984. (With a plate
    of plain spruce, until 2026-12-23, the median was 452.)"""
    f = np.geomspace(100, 1000, 600)
    modes = bs.Modes(
        i=cpp["i"], j=cpp["j"], kx=cpp["kx"], ky=cpp["ky"], freq_hz=cpp["freq_hz"],
        omega=2 * np.pi * cpp["freq_hz"], decay_per_s=cpp["decay_per_s"], mass_kg=cpp["mass_kg"],
    )  # fmt: skip
    z = np.array([1.0 / bs.mobility(modes, w, w, f).real.mean() for w in cpp["weights"][:16]])
    assert (z > 700.0).all() and (z < 1300.0).all(), z
    assert np.median(z) == pytest.approx(1000.0, rel=0.1)


def test_board_description_is_passive(cpp):
    """Re Y_H(omega) = W diag(Re y_n) W^T (+ the elements' Re Y_E) is positive semidefinite."""
    f_n = cpp["freq_hz"]
    sig = cpp["decay_per_s"]
    m = cpp["mass_kg"]
    W = cpp["weights"]
    assert (f_n > 0).all() and (sig >= 0).all() and (m > 0).all()
    segs = cpp["segments"]
    rv = np.array([s["r_v_kg_s"] for s in segs])
    rh = np.array([s["r_h_kg_s"] for s in segs])
    assert (rv > 0).all() and (rh > 0).all()
    fs = 48000.0
    R = np.concatenate([rv, rh])
    for f in np.geomspace(10, 20000, 60):
        om = 2 * np.pi * f
        wn = 2 * np.pi * f_n
        y = 1j * om / (m * (wn**2 - om**2 + 2j * sig * om))
        Y = (W * y) @ W.T
        np.testing.assert_allclose(Y, Y.T, rtol=0, atol=1e-15 * np.abs(Y).max())  # reciprocal
        ev = np.linalg.eigvalsh(Y.real)
        assert ev.min() >= -1e-12 * ev.max()
        el = np.array(
            [
                bs.element_mobility(np.array([f]), r, 2 * np.pi * 1500 * r, bs.element_mass(r, fs))[
                    0
                ]
                for r in R
            ]
        )
        assert (el.real > 0).all()
        assert np.linalg.eigvalsh(Y.real + np.diag(el.real)).min() > 0


def _rayleigh(cpp, mic, r_scale: float, panels: int = 48, order: int = 6):
    """Numerical Rayleigh integral rho_0/(2 pi) int int phi e^(-i k R) / R dA per mode at the
    mic direction scaled to distance r_scale, returned as the far-field-normalized G
    (p e^(i k r) at the same distance, the delay from the plate centre removed)."""
    spec = bdsmcore.default_board_standin()
    a, b = spec.plate.length_x_m, spec.plate.width_y_m
    xg, wg = np.polynomial.legendre.leggauss(order)

    def nodes(length):
        h = length / panels
        x = ((np.arange(panels)[:, None] + 0.5 * (xg[None, :] + 1.0)) * h).ravel()
        w = np.tile(0.5 * h * wg, panels)
        return x, w

    x, wx = nodes(a)
    y, wy = nodes(b)
    r0 = math.sqrt(mic.dx_m**2 + mic.dy_m**2 + mic.z_m**2)
    s = r_scale / r0
    mx, my, mz = a / 2 + s * mic.dx_m, b / 2 + s * mic.dy_m, s * mic.z_m
    R = np.sqrt((mx - x[:, None]) ** 2 + (my - y[None, :]) ** 2 + mz**2)
    out = np.zeros(len(cpp["freq_hz"]), dtype=complex)
    for n, (kx, ky, f) in enumerate(zip(cpp["kx"], cpp["ky"], cpp["freq_hz"], strict=True)):
        k = 2 * math.pi * f / spec.sound_speed_m_s
        phi = np.sin(kx * x)[:, None] * np.sin(ky * y)[None, :]
        integrand = phi * np.exp(-1j * k * R) / R
        p = spec.air_density_kg_m3 / (2 * math.pi) * (wx @ integrand @ wy)
        out[n] = p * np.exp(1j * k * r_scale) * r_scale / r0  # far-field G at distance r0
    return out


def test_radiation_weights_match_a_numerical_rayleigh_integral(cpp):
    """B22: the analytic far-field weights against a numerical Rayleigh integral along each
    mic's direction, for every mode within 60 dB of the mic's strongest. At 60 m the
    magnitudes agree within 1 dB (measured 0.58 dB); the phase converges as 1/r (the Fresnel
    term k rho^2 / 2r), so the complex value is checked at 200 m (measured 0.14 relative, which
    a wrong sign on the quadrature part would make about 2). At the mics' own 2.56 m the far
    field is an approximation: median 1.0-1.9 dB, worst 19 dB on weak modes (PROGRESS.md)."""
    spec = bdsmcore.default_board_standin()
    om = 2 * np.pi * cpp["freq_hz"]
    for m in range(spec.mic_count):
        g = cpp["rad_accel"][m] - 1j * cpp["rad_vel"][m] / om  # G = Re G + i Im G
        level = 20 * np.log10(np.abs(g) / np.abs(g).max())
        sel = level >= -60.0
        assert sel.sum() >= 70  # of 81: 76 and 79
        near = _rayleigh(cpp, spec.mics[m], 60.0)
        db = 20 * np.log10(np.abs(near[sel]) / np.abs(g[sel]))
        assert np.abs(db).max() <= 1.0, (m, np.abs(db).max())
        far = _rayleigh(cpp, spec.mics[m], 200.0)
        assert (np.abs(far[sel] - g[sel]) / np.abs(g[sel])).max() <= 0.2


def test_tables_script_runs(capsys):
    """The recomputation behind ADR-0002's corrected tables (4.2, 5.2, 5.3, 5.5) still runs."""
    b = bs.build_board()
    standin_tables.summary(b)
    standin_tables.kappa_table(b)
    standin_tables.inband_shares(b)
    out = capsys.readouterr().out
    assert "kappa_h" in out and "keys with f1 < f_N" in out
