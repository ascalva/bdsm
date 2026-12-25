# -- FEM / Stand-in tables: ADR-0002's numbers about the board, computed on the board as built -----
# OBJECT:    a script that prints the tables on which ADR-0002 rests the piano's bridge and its high
#            band (its sections 4.2, 5.2, 5.3 and 5.5), and two checks beside them, for the board
#            stand-in as it was built. The ADR's own numbers came from an earlier draft of it.
# INVARIANT: it only prints: it writes no file and runs nothing of the engine. It computes with
#            board_standin.py's formulas, on the default board (build_board) and on the same plate's
#            modes up to 24 kHz.
# ENFORCED:  test: tests/python/test_board_standin.py's test_tables_script_runs (summary,
#            kappa_table and inband_shares run and print); structural: it opens no file and does not
#            import bdsmcore. By convention alone: that the other tables run, and that
#            docs/PROGRESS.md, "Board stand-in", holds the numbers they give.
# SEE:       ADR-0002 4.2, 5.2, 5.3 and 5.5 (the tables, with the draft's numbers) and the end of
#            its section 10 (why they were computed again); docs/PROGRESS.md, "Board stand-in" (the
#            old and the new numbers side by side); board_standin.py (the board, and what a mobility
#            is).
"""ADR-0002's tables about the board stand-in, computed again on the board as it is built.

    uv run python -m bdsmtools.fem.standin_tables

What it is for
--------------
The engine's board has modes up to 1.5 kHz, and a resistance at the bridge stands for those above.
ADR-0002 designed both, the bridge and the resistance, with numbers computed on a first draft of the
board: a plate of 1.9 x 1.3 m with 182 modes, bridge segment 0 off the plate, and 428 kg/s for the
modes left out. The board in use is another one: 2.1 x 1.45 m, every landing point on the plate, and
since 2026-12-23 seven times as stiff as plain spruce (ADR-0012, question 6), with 81 modes and 1003
kg/s. Before that it had 227 modes and 379 kg/s. This script prints the same tables for it, so that
what the ADR argues from them can be checked on the board in use. A run takes about 7 s of processor
time.

The 1003 kg/s are the smooth plate's, and the tables keep to them. The piano's elements resist three
times as much since the same day, since a grand's bridge gives way less up there than such a plate
(kStandinHighBandScale, in core/include/bdsm/assemblies/board_standin.hpp, says why).

Each table answers one question, most of them about the conductance Re Y [s/kg] at the bridge, the
real part of the mobility: how much of a string's vibration the board takes at a frequency
(board_standin.py, "Mobilities"). The numbers in brackets are the sections of ADR-0002.

    summary            what are the board's own numbers?
    kappa_table        how much does a segment's cap move sideways, against up and down?   (4.2)
    connection_table   how must the resistance for the missing modes be connected?         (5.2)
    crossover_table    at which frequency should it take over from the modes?              (5.3)
    inband_shares      how much does it take below that, where no mode is missing?         (5.5)
    transfer_3db       up to which frequency does one port do for a segment's strings?     (4.7)
    m2_sanity          is it about as mobile as the one-mode board of the first key built?

How the numbers are made
------------------------
The "truth" is the same plate with all its modes up to 24 kHz: 1425 of them, the crown included. The
engine's board stops at f_N = 1.5 kHz, and the tables show how close it comes to this one.

Conductances are compared as means over bands of frequency. A plate's conductance leaps from one
mode to the next, so its value at a single frequency only says where a mode happens to lie, while
its mean over a band says how much the board takes there. The frequencies are spaced evenly in
log f, so every octave of a band counts the same.

What stands for the missing modes is an element with a resistance R [kg/s], a spring k_c [N/m] and a
mass m_c [kg],

    Y_E = 1 / (R + k_c / (i omega) + i omega m_c),    omega = 2 pi f.

As adopted (5.1, 5.3), R = 4 M / n, from the board's mass M and the modal density n of an
orthotropic plate; on the horizontal axis it is R / kappa_hb, by bridge; k_c = 2 pi f_N R, so that
the spring holds the resistance still below f_N and lets it go above; and m_c is what element_mass,
in board_standin.py, gives for 48 kHz. The element is computed in continuous time here. In the
engine, which steps it at 48 kHz, its conductance falls off sooner at the very top: at 16 kHz
R Re Y_E is 0.53 there and 0.79 here.

The methods are those of the scripts that gave the ADR its numbers: tensor_and_highband.py and
segment_vs_point.py in artifacts/m3-design/bridge-hb/ and b2_kv_band_fdn.py in artifacts/m3-design/
verify-energy/r2/. (Git ignores artifacts/, so they exist only on the machine that ran them.) Beside
the plate (the draft's had no crown), the landing points and R, three things differ:

- a segment's weights are exact averages along its line, where the draft took the mean of nine
  points;
- its rocking has the sign of the board's own frame, which turns the signs of rho and changes
  neither kappa_h nor |rho|;
- the element is the adopted one, and its horizontal resistance is each bridge's own, where the
  draft took R / 0.42 for both; the draft's rule, k_c = pi^2 f_N R without a mass, is shown beside
  it in connection_table.

A key's fundamental is that of equal temperament (midi_hz). The draft read it from the string model,
whose first partial the key table tunes to equal temperament: the numbers are the same.
"""

from __future__ import annotations

import math
import sys

import numpy as np

from bdsmtools.fem import board_standin as bs

# The top of the board bank's band [Hz]. It repeats PlateSpec.max_freq_hz's default: a board built
# with another limit needs this changed with it.
F_N = 1500.0
# The sample rate [Hz] the element's mass is sized for, and at which summary counts the delay of the
# feedback delay network, the reverberator that rings in place of the missing modes.
FS = 48000.0


def midi_hz(note: int) -> float:
    """The fundamental [Hz] of a MIDI note in equal temperament, A4 (note 69) at 440 Hz."""
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def band_means(y: np.ndarray, f: np.ndarray, bands) -> np.ndarray:
    """The mean of y over the frequencies f [Hz] that lie in each band (lo, hi), lo <= f < hi."""
    return np.array([y[(f >= lo) & (f < hi)].mean() for lo, hi in bands])


# ==================================================================================================
# The board itself
# ==================================================================================================


def summary(b: bs.Board) -> None:
    """Print the board's own numbers: the plate, its stiffnesses, its modes, R, and the segments.

    Two lines check R = 4 M / n. One counts the plate's modes between f_N and 2 f_N, just above the
    bank's, beside n f_N, the number the modal density predicts (they are to agree within 5%:
    ADR-0002 9.3). The other gives 8 sqrt(rho h) (D_x D_y)^(1/4), the formula behind the draft's
    428 kg/s. It holds only for a plate whose H is sqrt(D_x D_y); here it would give 1139 kg/s where
    R is 1003.

    n fs is the total delay, in samples, of the feedback delay network (FDN), the reverberator that
    rings in place of the missing modes. Delay lines of N samples in all, in a loop, have N / fs
    modes per Hz, so with n fs samples the network's modes lie as close as the plate's (ADR-0002
    5.7)."""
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


# ==================================================================================================
# ADR-0002's four tables
# ==================================================================================================


def kappa_table(b: bs.Board) -> None:
    """Print how readily a segment moves sideways, by rocking, against up and down (ADR-0002 4.2).

    A segment has two ports, the vertical v and the horizontal h. With < > a mean over a band,

        kappa_h = < Re Y_hh > / < Re Y_vv >
        rho     = < Re Y_vh > / sqrt( < Re Y_vv > < Re Y_hh > ).

    kappa_h says how much more slowly the board damps a string's horizontal vibration than its
    vertical one: 0.1 means ten times. rho, between -1 and 1, says how closely the two motions go
    together. Its sign depends on the frame: positive where the cap goes toward the treble as the
    board goes down (board_standin.py's overview). Only the modes count here, not the element.

    Two more lines are for C4's fundamental (261.63 Hz). The first is l^2 k_y^2 / 2, with l the
    treble bridge's lever arm [m] and k_y the wavenumber across the strings [rad/m]: about what
    kappa_h would be on a plate without edges (exactly that if its waves were as long in every
    direction; on this plate it would be 0.031, not 0.027). It grows with the frequency, as the
    table's kappa_h does. The second is |Y_vh| / |Y_vv| on C4's segment."""
    print("\n== 4.2: kappa_h and rho per band, medians over the 16 segments (modal part only)")
    bands = [(50, 100), (100, 200), (200, 400), (400, 800), (800, 1400)]
    f = np.geomspace(40, 1450, 1500)
    S = b.num_segments
    kap = np.zeros((S, len(bands)))
    rho = np.zeros((S, len(bands)))
    for k in range(S):
        wv, wh = b.weights[k], b.weights[S + k]  # the segment's ports: vertical, horizontal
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
    """Print how near each way of connecting the resistance R comes to the truth (ADR-0002 5.2).

    At the centre of each segment, taken as a point: the band mean of Re Y for a candidate, over
    that of all modes to 24 kHz (full). 1.00 is right. Printed are the median, the least and the
    largest over the 16 segments. With Y the mobility of the modes up to f_N, the candidates are

        truncated bank   Y                 nothing answers above f_N
        parallel R       1 / (1 / Y + R)   the port drags a dashpot along: the forces add
        series R         Y + 1 / R         the dashpot gives way beside the modes: velocities add
        KV adopted       Y + Y_E           the same, but a spring holds the dashpot below f_N (a
                                           Kelvin-Voigt element); with the mass m_c
        KV rule          Y + Y_E           the draft's: k_c = pi^2 f_N R and no mass

    On the default board the parallel dashpot halves the conductance inside the band and stops the
    port above it (0.01 of the truth at the top), and the series one doubles it inside the band,
    where it is counted on top of the modes. With the spring the medians are 1.12 to 1.32 inside and
    0.71 to 1.00 above.

    The last line is the reason for the draft's rule. Far below their own frequencies the missing
    modes give way like a spring, whose stiffness is one over the sum of w_n^2 / (m_n omega_n^2)
    over them; with the mean modal density that comes to pi^2 f_N R."""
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
        # What the missing modes give way together [m/N]: those from f_N to 24 kHz one by one, the
        # rest by the modal density, n modes per Hz with w^2 / m = 1 / M on average.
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
        med = np.median(r, axis=0)  # its first two bands lie inside the bank's, below f_N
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
    """Print what a string finds on its segment against its own point of the plate (ADR-0002 5.3).

    For each of the 88 keys: the band mean of Re Y at its segment's vertical port, over that of all
    modes to 24 kHz (full) at the key's own landing point; once without the element, then with the
    element taking over at three different frequencies, its corner f_c = k_c / (2 pi R), and always
    with the mass m_c. Printed are the median over the keys and, in brackets, the 10th and the 90th
    percentile.

    Why it is a question at all: a segment's port is an average along its line, and an average loses
    part of what a single point has. On the default board the segment alone gives, in the median,
    0.62 to 0.82 of the point's conductance from 354 to 1414 Hz. An element that takes over sooner
    gives more of that back: at pi f_N / 2, the corner of the draft's rule, it comes to 0.82 to
    0.87; at f_N to 0.93 to 1.09; at f_N / 2 it goes too far, to 1.17 to 1.43. The corner was chosen
    with plain spruce, whose shorter waves lose more to the average: on the plate and with the
    strings as they were until 2026-12-23, 0.55 to 0.76 without the element and 0.87 to 0.95 with
    its corner at f_N. Above f_N that corner is the nearer one too: from 1414 to 2828 Hz 0.68 and
    0.82, the draft's 0.44 and 0.58."""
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
    """Print which part of each key's loss to the bridge the element takes (ADR-0002 5.5).

    Below f_N no mode is missing, and the element should take nothing. But its spring does not hold
    the resistance quite still: far below f_N its conductance is still about (f / f_N)^2 / R. For
    every key whose fundamental f1 lies below f_N, on each axis, this is its share,

        < Re Y_E > / ( < Re Y > + < Re Y_E > ),

    Y the segment's modes and < > a mean from a semitone below f1 to a semitone above. Five keys are
    printed, then the median and the largest share of all of them.

    Why it matters: what the element takes drives the feedback delay network, which would go on
    ringing with it at the high band's decay. So the engine high-passes that drive at f_N, and the
    part below goes into heat. docs/PROGRESS.md, "Stand-in and FDN wired into the two-axis bridge",
    has these shares from the engine's own coefficients too."""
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
            # An element of resistance rk. Its spring and its mass scale with rk, so the corner is
            # f_N on both axes.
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


# ==================================================================================================
# Two checks beside them
# ==================================================================================================


def transfer_3db(b: bs.Board) -> None:
    """Print up to which frequency one port does for all the strings on a segment (ADR-0002 4.7).

    Strings on one segment share its velocity, so whatever one of them pushes moves the others as
    much as itself. On the plate a push at one landing point moves another one less and less as the
    frequency rises. For the first and the last key of each segment, this compares the transfer
    mobility between their two points of the plate with the segment's own mobility: magnitudes,
    averaged over third-octave bands with centres from 40 to 1280 Hz. It prints the first centre
    where they differ by more than 3 dB, and the median of those over the segments.

    ADR-0002 4.7 accepts this limit for a bridge of 16 segments. (B17, in the printed title, is
    the entry of its table 8.3 that chose weights averaged along a segment.)"""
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
        hit = float("nan")  # no band differs by that much: the median leaves the segment out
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
    """Print the segments' mean conductance beside that of the first key's board, a check of size.

    The first key the project built (milestone M2) stood on a board of one heavily damped mode: 20
    g, 500 kg/s and 2e5 N/m, the defaults of LumpedBoardSpec in
    core/include/bdsm/assemblies/string_key.hpp, on which a C4 string's vertical vibration falls by
    60 dB in about 3 s (ADR-0001 9.7). On a plate many times more or less mobile the strings would
    die far too fast or far too slowly. The means run over 100 to 1400 Hz, at the segments' vertical
    ports without the element; 1 / R, the mean over the whole plate that the theory gives, is
    printed beside them. The segments are half as mobile as that first board, 0.51 of it in the
    median. What they are held to is the impedance of a real bridge (test_board_standin.py's
    test_the_bridge_is_as_hard_to_move_as_an_uprights)."""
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


# ==================================================================================================
# The script
# ==================================================================================================


def main() -> int:
    """Build the board, and its plate's modes to 24 kHz, and print every table. Returns 0."""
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
