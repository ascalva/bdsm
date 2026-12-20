"""Recompute ADR-0002's stand-in tables on the corrected board (step I5).

ADR-0002 section 10 lists four results computed with the draft's geometry (1.9 x 1.3 m,
182 modes, segment 0 off the plate) and R = 428 kg/s: the kappa_h table (4.2), the
connection comparison (5.2), the crossover medians (5.3) and the in-band shares (5.5).
This script recomputes them on `board_standin.build_board()`, with the same methods as the
draft's scripts (artifacts/m3-design/bridge-hb/tensor_and_highband.py, segment_vs_point.py
and verify-energy/r2/b2_kv_band_fdn.py), except where noted:

- R = 4 M / n with the general density (5.1), R_h per bridge from kappa_hb (5.3);
- the element is the adopted one: k_c = 2 pi f_N R and m_c = R / omega_w, warped at 48 kHz
  (5.3); the draft's rule k_c = pi^2 f_N R without a mass is also shown in 5.2;
- the "truth" is the same plate's modal sum to 24 kHz (crown included).

Run: uv run python -m pmtools.fem.standin_tables
"""

from __future__ import annotations

import math
import sys

import numpy as np

from pmtools.fem import board_standin as bs

F_N = 1500.0
FS = 48000.0


def midi_hz(note: int) -> float:
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def band_means(y: np.ndarray, f: np.ndarray, bands) -> np.ndarray:
    return np.array([y[(f >= lo) & (f < hi)].mean() for lo, hi in bands])


def summary(b: bs.Board) -> None:
    p = b.spec.plate
    m3 = bs.plate_modes(p, 2.0 * F_N)
    above = int(np.sum(m3.freq_hz > F_N))
    print("== Stand-in")
    print(
        f"  plate {p.length_x_m} x {p.width_y_m} m, h {p.thickness_m * 1e3:.1f} mm,"
        f" ribs D_y x{p.rib_stiffness_factor:g}, rho h x{p.rib_mass_factor:g};"
        f" crown R_c {p.crown_radius_m:g} m"
        f" (+{math.sqrt(b.rig.crown_omega2) / (2 * math.pi):.1f} Hz in quadrature);"
        f" eta {p.loss_factor}"
    )
    print(
        f"  D_x {b.rig.dx:.1f}, D_y {b.rig.dy:.1f}, H {b.rig.hc:.1f} N m;"
        f" rho h {b.rig.rho_h:.3f} kg/m^2; M {b.rig.mass_kg:.2f} kg"
    )
    print(
        f"  modes <= {F_N:.0f} Hz: {b.modes.count}"
        f" (lowest {b.modes.freq_hz[0]:.1f} Hz; A0 is 27.5 Hz);"
        f" n = {b.modal_density_per_hz:.4f} /Hz; R = 4M/n = {b.resistance_kg_s:.1f} kg/s"
    )
    print(
        f"  modes in ({F_N:.0f}, {2 * F_N:.0f}] Hz: {above};"
        f" n f_N = {b.modal_density_per_hz * F_N:.1f}"
        f" ({100 * (above / (b.modal_density_per_hz * F_N) - 1):+.1f}%)"
    )
    print(
        f"  special-orthotropic 8 sqrt(rho h)(D_x D_y)^1/4 = "
        f"{8 * math.sqrt(b.rig.rho_h) * (b.rig.dx * b.rig.dy) ** 0.25:.1f} kg/s;"
        f" FDN total delay n fs = {b.modal_density_per_hz * FS:.0f} samples at 48 kHz"
    )
    print("  segments:")
    for k, s in enumerate(b.segments):
        print(
            f"   {k:2d} {s.bridge:6s} keys {s.notes[0]:3d}-{s.notes[-1]:3d}"
            f" ({s.strings:2d} strings)"
            f" length {s.length_m:.3f} m centre ({s.centre[0]:.3f}, {s.centre[1]:.3f})"
            f" kappa_hb {b.kappa_hb[k]:.3f} R_h {b.r_h[k]:.0f} kg/s"
        )


def kappa_table(b: bs.Board) -> None:
    print("\n== 4.2: kappa_h and rho per band, medians over the 16 segments (modal part only)")
    bands = [(50, 100), (100, 200), (200, 400), (400, 800), (800, 1400)]
    f = np.geomspace(40, 1450, 1500)
    S = b.num_segments
    kap = np.zeros((S, len(bands)))
    rho = np.zeros((S, len(bands)))
    for k in range(S):
        wv, wh = b.weights[k], b.weights[S + k]
        yvv = band_means(bs.mobility(b.modes, wv, wv, f).real, f, bands)
        yhh = band_means(bs.mobility(b.modes, wh, wh, f).real, f, bands)
        yvh = band_means(bs.mobility(b.modes, wv, wh, f).real, f, bands)
        kap[k] = yhh / yvv
        rho[k] = yvh / np.sqrt(yvv * yhh)
    print("   band [Hz]        " + "  ".join(f"{lo:>4d}-{hi:<4d}" for lo, hi in bands))
    print("   kappa_h          " + "  ".join(f"{v:9.3f}" for v in np.median(kap, axis=0)))
    print("   median |rho|     " + "  ".join(f"{v:9.3f}" for v in np.median(np.abs(rho), axis=0)))
    print("   per segment kappa_h / rho:")
    for k in range(S):
        print(
            f"    {k:2d} "
            + "  ".join(f"{kap[k, c]:6.3f}/{rho[k, c]:+.2f}" for c in range(len(bands)))
        )
    p = b.spec.plate
    lev = b.spec.bridges.treble_lever_m
    ky = bs.bending_wavenumber(p, 261.63, math.pi / 2)
    print(
        f"   infinite plate at C4 (261.63 Hz): l^2 k_y^2 / 2 = {lev**2 * ky**2 / 2:.3f}"
        f" (k_y {ky:.1f} rad/m, l {lev * 1e3:.1f} mm)"
    )
    k4 = int(b.note_segment[60 - bs.LOWEST_NOTE])
    wv, wh = b.weights[k4], b.weights[S + k4]
    fc4 = np.array([261.63])
    yvv = bs.mobility(b.modes, wv, wv, fc4)[0]
    yvh = bs.mobility(b.modes, wv, wh, fc4)[0]
    print(f"   C4 on segment {k4}: |Y_vh| / |Y_vv| at 261.6 Hz = {abs(yvh) / abs(yvv):.3f}")


def connection_table(b: bs.Board, full: bs.Modes) -> None:
    print("\n== 5.2: Re Y band means at the segment centres / the full modal sum to 24 kHz")
    R = b.resistance_kg_s
    mc = bs.element_mass(R, FS)
    bands = [
        (354, 707),
        (707, 1414),
        (1414, 2000),
        (2000, 2828),
        (2828, 4000),
        (4000, 5657),
        (5657, 8000),
        (8000, 11314),
        (11314, 16000),
    ]
    f = np.geomspace(300, 20000, 1200)
    names = (
        "truncated bank",
        "parallel R",
        "series R",
        "KV adopted (f_c = f_N, m_c)",
        "KV rule (k_c = pi^2 f_N R)",
    )
    rows = {n: [] for n in names}
    kc_exact = []
    for s in b.segments:
        x0, y0 = s.centre
        wf = bs.point_weights(full, x0, y0)
        wt = bs.point_weights(b.modes, x0, y0)
        ytrue = bs.mobility(full, wf, wf, f).real
        yt = bs.mobility(b.modes, wt, wt, f)
        sel = full.freq_hz > F_N
        flex = np.sum(wf[sel] ** 2 / (full.mass_kg[sel] * full.omega[sel] ** 2))
        flex += b.modal_density_per_hz / (4 * math.pi**2 * b.rig.mass_kg * full.freq_hz[-1])
        kc_exact.append(1.0 / flex)
        cands = {
            "truncated bank": yt,
            "parallel R": 1.0 / (1.0 / yt + R),
            "series R": yt + 1.0 / R,
            "KV adopted (f_c = f_N, m_c)": yt
            + bs.element_mobility(f, R, 2 * math.pi * F_N * R, mc),
            "KV rule (k_c = pi^2 f_N R)": yt + bs.element_mobility(f, R, math.pi**2 * F_N * R, 0.0),
        }
        tb = band_means(ytrue, f, bands)
        for n, y in cands.items():
            rows[n].append(band_means(y.real, f, bands) / tb)
    print("   band [Hz]                     " + " ".join(f"{lo:>5d}-{hi:<5d}" for lo, hi in bands))
    for n in names:
        r = np.array(rows[n])
        med = np.median(r, axis=0)
        print(f"   {n:28s} med " + " ".join(f"{v:11.2f}" for v in med))
        print(f"   {'':28s} min " + " ".join(f"{v:11.2f}" for v in r.min(axis=0)))
        print(f"   {'':28s} max " + " ".join(f"{v:11.2f}" for v in r.max(axis=0)))
        print(
            f"   {'':28s} summary: inside the band {med[:2].min():.2f}-{med[:2].max():.2f},"
            f" above {med[2:].min():.2f}-{med[2:].max():.2f}"
        )
    kres = math.pi**2 * F_N * R
    print(
        f"   residual stiffness at the centres: median {np.median(kc_exact):.3e} N/m"
        f" ({min(kc_exact):.2e}-{max(kc_exact):.2e}); pi^2 f_N R = {kres:.3e} N/m"
    )


def crossover_table(b: bs.Board, full: bs.Modes) -> None:
    print("\n== 5.3: segment model / each landing point's own Re Y, medians over the 88 keys")
    R = b.resistance_kg_s
    mc = bs.element_mass(R, FS)
    bands = [
        (177, 354),
        (354, 707),
        (707, 1000),
        (1000, 1414),
        (1414, 2000),
        (2000, 2828),
        (2828, 4000),
        (4000, 8000),
    ]
    f = np.geomspace(150, 8000, 900)
    variants = {
        "no high band": None,
        "f_c = f_N / 2": math.pi * F_N * R,
        "f_c = f_N (adopted)": 2 * math.pi * F_N * R,
        "f_c = pi f_N / 2": math.pi**2 * F_N * R,
    }
    pts = bs.landing_points(b.spec.plate, b.spec.bridges, bs.default_lengths())
    res = {k: [] for k in variants}
    seg_y = [bs.mobility(b.modes, b.weights[k], b.weights[k], f) for k in range(b.num_segments)]
    for n in range(bs.NUM_NOTES):
        x, y = pts[n]
        w = bs.point_weights(full, x, y)
        yt = band_means(bs.mobility(full, w, w, f).real, f, bands)
        ys = seg_y[int(b.note_segment[n])]
        for name, kc in variants.items():
            ye = ys if kc is None else ys + bs.element_mobility(f, R, kc, mc)
            res[name].append(band_means(ye.real, f, bands) / yt)
    print("   band [Hz]            " + "".join(f"{lo:>6d}-{hi:<6d}    " for lo, hi in bands))
    for name, r in res.items():
        r = np.array(r)
        med = np.median(r, axis=0)
        p10 = np.percentile(r, 10, axis=0)
        p90 = np.percentile(r, 90, axis=0)
        print(
            f"   {name:20s}"
            + "".join(f"{m:5.2f}[{a:4.2f},{c:4.2f}]" for m, a, c in zip(med, p10, p90, strict=True))
        )
        print(f"   {'':20s} 354-1414 Hz medians: {med[1:4].min():.2f}-{med[1:4].max():.2f}")


def inband_shares(b: bs.Board) -> None:
    print("\n== 5.5: share of each key's fundamental bridge loss taken by the element (f1 < f_N)")
    R = b.resistance_kg_s
    S = b.num_segments
    rows = []
    for note in range(bs.LOWEST_NOTE, bs.HIGHEST_NOTE + 1):
        f1 = midi_hz(note)
        if f1 > F_N:
            continue
        k = int(b.note_segment[note - bs.LOWEST_NOTE])
        fg = np.geomspace(f1 * 2 ** (-1 / 12), f1 * 2 ** (1 / 12), 41)
        yv = bs.mobility(b.modes, b.weights[k], b.weights[k], fg).real.mean()
        yh = bs.mobility(b.modes, b.weights[S + k], b.weights[S + k], fg).real.mean()

        def el(rk: float, fg=fg) -> float:
            return bs.element_mobility(
                fg, rk, 2 * math.pi * F_N * rk, bs.element_mass(rk, FS)
            ).real.mean()

        ev, eh = el(b.r_v[k]), el(b.r_h[k])
        rows.append((note, f1, ev / (yv + ev), eh / (yh + eh)))
    rows = np.array(rows)
    for note in (36, 48, 60, 72, 84):
        r = rows[rows[:, 0] == note][0]
        print(
            f"   key {note} (f1 {r[1]:7.1f} Hz): vertical {100 * r[2]:5.1f}%,"
            f" horizontal {100 * r[3]:5.1f}%"
        )
    print(
        f"   {len(rows)} keys with f1 < f_N: vertical median {100 * np.median(rows[:, 2]):.1f}%"
        f" (max {100 * rows[:, 2].max():.1f}%),"
        f" horizontal median {100 * np.median(rows[:, 3]):.1f}%"
        f" (max {100 * rows[:, 3].max():.1f}%); R_v {R:.0f} kg/s"
    )


def transfer_3db(b: bs.Board) -> None:
    print(
        "\n== B17: one segment's port against two landing points on it (per-string point weights)"
    )
    pts = bs.landing_points(b.spec.plate, b.spec.bridges, bs.default_lengths())
    f = np.geomspace(30, 1500, 1200)
    centres = 2.0 ** (np.arange(math.log2(40), math.log2(1400), 1 / 3))
    out = []
    for k, s in enumerate(b.segments):
        a, c = s.notes[0] - bs.LOWEST_NOTE, s.notes[-1] - bs.LOWEST_NOTE
        wa = bs.point_weights(b.modes, *pts[a])
        wc = bs.point_weights(b.modes, *pts[c])
        y12 = np.abs(bs.mobility(b.modes, wa, wc, f))
        yseg = np.abs(bs.mobility(b.modes, b.weights[k], b.weights[k], f))
        hit = float("nan")
        for fc in centres:
            sel = (f >= fc * 2 ** (-1 / 6)) & (f < fc * 2 ** (1 / 6))
            d = 20 * math.log10(yseg[sel].mean() / y12[sel].mean())
            if abs(d) > 3.0:
                hit = fc
                break
        dist = math.hypot(*(pts[c] - pts[a]))
        out.append(hit)
        print(
            f"   seg {k:2d}: keys {s.notes[0]}-{s.notes[-1]} ({100 * dist:.1f} cm apart):"
            f" third-octave"
            f" band means first differ by 3 dB at {hit:.0f} Hz"
        )
    print(f"   median {np.nanmedian(out):.0f} Hz")


def m2_sanity(b: bs.Board) -> None:
    print("\n== Mobility against the M2 lumped board (m 20 g, R 500 kg/s, k 2e5 N/m)")
    f = np.geomspace(100, 1400, 600)
    om = 2 * np.pi * f
    y2 = (1.0 / (500.0 + 2.0e5 / (1j * om) + 1j * om * 0.02)).real.mean()
    seg = [
        bs.mobility(b.modes, b.weights[k], b.weights[k], f).real.mean()
        for k in range(b.num_segments)
    ]
    print(
        f"   band mean Re Y, 100-1400 Hz: M2 {y2:.3e} s/kg; segments' vertical ports median"
        f" {np.median(seg):.3e} ({min(seg):.3e}-{max(seg):.3e}); 1/R = {1 / b.resistance_kg_s:.3e}"
    )


def main() -> int:
    b = bs.build_board()
    full = bs.plate_modes(b.spec.plate, 24000.0)
    summary(b)
    print(f"  full modal sum: {full.count} modes <= 24 kHz")
    kappa_table(b)
    connection_table(b, full)
    crossover_table(b, full)
    inband_shares(b)
    transfer_3db(b)
    m2_sanity(b)
    return 0


if __name__ == "__main__":
    sys.exit(main())
