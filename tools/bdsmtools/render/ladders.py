"""M2 listening renders: velocity ladders on A0, C4 and C7, the loudness-normalized C4
ladder, spectrograms, a feature table and the 1x/2x contact-aliasing comparison.

    python -m bdsmtools.render.ladders --out artifacts/m2

Every take is a fresh key (single string, two polarizations, hammer, one bridge segment
on the lumped board) struck once; there are no dampers before M3, so takes are rendered
separately and concatenated with a 50 ms fade at each boundary (a listening convenience
only: the individual takes are written unfaded).
"""

from __future__ import annotations

import argparse
import itertools
import json
import math
import sys
from pathlib import Path

import numpy as np

from bdsmtools.analysis import features as F
from bdsmtools.analysis.plots import save_spectrogram

from .cli import render_scene
from .wav import write_wav

VELOCITIES = (10, 30, 50, 70, 90, 110, 127)
NOTES = {"A0": (21, 6.0), "C4": (60, 4.0), "C7": (96, 2.5)}
STRIKE_AT_S = 0.01


def take(
    note: int,
    velocity: int,
    seconds: float,
    fs: int,
    hq: bool = False,
    substeps: int = 0,
    hammer: dict[str, float] | None = None,
    string: dict[str, float] | None = None,
) -> tuple[np.ndarray, dict]:
    """One strike of a single-string key. substeps: the hammer contact's sub-steps per sample
    (ADR-0002 section 6; 0 the host rate). hammer and string: overrides of the table's HammerSpec
    and StringPhysics fields, as a scene's (hammer width_m 0: the point contact of M2)."""
    assembly: dict = {"type": "string_key", "note": note, "unison": 1}
    if substeps:
        assembly["substeps"] = substeps
    if hammer is not None:
        assembly["hammer"] = dict(hammer)
    if string is not None:
        assembly["string"] = dict(string)
    scene = {
        "schema": "bdsm-scene/1",
        "name": f"note{note}_v{velocity}",
        "assembly": assembly,
        "events": [{"time_s": STRIKE_AT_S, "type": "strike", "velocity": velocity}],
        "render": {"duration_s": seconds, "channels": 1},
    }
    audio, tel = render_scene(scene, None, fs, hq=hq)
    return audio[:, 0], tel


def concatenate(takes: list[np.ndarray], fs: int, fade_s: float = 0.05) -> np.ndarray:
    n_fade = int(fade_s * fs)
    ramp = 0.5 * (1.0 + np.cos(np.linspace(0.0, np.pi, n_fade)))
    out = []
    for x in takes:
        y = x.copy()
        y[-n_fade:] *= ramp
        out.append(y)
    return np.concatenate(out)


BANDS_HZ = (250, 500, 1000, 2000, 4000, 8000, 12000, 16000)


def lumped_board_level(freq_hz: np.ndarray, fs: float) -> np.ndarray:
    """How much too large the lumped board's velocity comes out for the force on it: x / sin x,
    x = pi freq_hz / fs, with fs [Hz] the rate at which the board is stepped.

    Far above its resonance the board is a mass, and the trapezoidal rule takes the acceleration of
    a sine for sin x / x of what it is: 1.1 dB at 13 kHz and 48 kHz, 0.3 at 96. The strings' push on
    the board used to be too small by the same factor, so the two cancelled. Since 2026-12-23 the
    push is right (ADR-0004's question 9), and the board's own share is left."""
    x = np.pi * np.maximum(np.asarray(freq_hz, dtype=float), 1e-9) / fs
    return x / np.sin(x)


def aliasing_comparison(
    note: int,
    velocity: int,
    fs: int,
    seconds: float = 0.5,
    substeps: int = 0,
    hammer: dict[str, float] | None = None,
    string: dict[str, float] | None = None,
) -> dict:
    """Render at fs and at 2 fs (decimated): how much does the contact discretization move
    the result? Band levels (Welch) are the meaningful measure, once the lumped board's own
    error at each rate is taken out (lumped_board_level); the waveform difference holds that
    error and also counts tiny coupled-frequency phase drift. substeps: the fs render's sub-steps
    (ADR-0002 section 6; the 2 fs render stays at its own rate); hammer and string as take()."""
    from scipy import signal

    x1, t1 = take(note, velocity, seconds, fs, substeps=substeps, hammer=hammer, string=string)
    x2, t2 = take(note, velocity, seconds, fs, hq=True, hammer=hammer, string=string)
    n = min(len(x1), len(x2))
    x1, x2 = x1[:n], x2[:n]
    f, p1 = signal.welch(x1, fs=fs, nperseg=4096)
    _, p2 = signal.welch(x2, fs=fs, nperseg=4096)
    inside = f < BANDS_HZ[-1]  # the factor grows without bound toward fs
    p1, p2, f = p1[inside], p2[inside], f[inside]
    p1 = p1 / lumped_board_level(f, fs) ** 2
    p2 = p2 / lumped_board_level(f, 2 * fs) ** 2
    bands = {}
    for lo, hi in itertools.pairwise(BANDS_HZ):
        b = (f >= lo) & (f < hi)
        bands[f"{lo}-{hi}"] = float(10 * np.log10(p1[b].sum() / p2[b].sum()))
    return {
        "note": note,
        "velocity": velocity,
        # Telemetry is sampled at the internal rate (2 fs for the HQ take), stored as "fs".
        "contact_ms_1x": 1e3 * F.contact_duration(t1["force"], int(t1["fs"])),
        "contact_ms_2x": 1e3 * F.contact_duration(t2["force"], int(t2["fs"])),
        "band_level_diff_db": bands,
        "waveform_difference_db": float(10 * np.log10(np.sum((x1 - x2) ** 2) / np.sum(x2**2))),
    }


def loudness_or_none(x: np.ndarray, fs: int) -> float | None:
    """Integrated loudness [LUFS], or None when BS.1770's -70 LUFS absolute gate drops every
    400 ms block: loudness_lufs gives -inf then (C7 at velocity 10), and json.dumps wrote
    that as -Infinity, which is not JSON."""
    lufs = F.loudness_lufs(x, fs)
    return lufs if math.isfinite(lufs) else None


def features_json(summary: dict) -> str:
    """summary as strict JSON (RFC 8259): a non-finite number raises ValueError instead of
    being written as NaN or -Infinity, which jq, JSON.parse and other strict parsers reject."""
    return json.dumps(summary, indent=2, allow_nan=False)


def features_table(rows: list[dict]) -> list[str]:
    """The feature table in Markdown, one line per take; a gated loudness reads 'gated'."""
    lines = [
        "| note | vel | v [m/s] | contact [ms] | F peak [N] | peak [dBFS] | LUFS | centroid [Hz] |",
        "| --- | --- | --- | --- | --- | --- | --- | --- |",
    ]
    for r in rows:
        lufs = "gated" if r["lufs"] is None else f"{r['lufs']:.1f}"
        lines.append(
            f"| {r['note']} | {r['velocity']} | {r['hammer_speed_mps']:.2f} "
            f"| {r['contact_ms']:.2f} | {r['peak_force_n']:.1f} | {r['peak_dbfs']:.1f} "
            f"| {lufs} | {r['centroid_hz']:.0f} |"
        )
    return lines


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, default=Path("artifacts/m2"))
    p.add_argument("--fs", type=int, default=48000)
    args = p.parse_args(argv)
    out, fs = args.out, args.fs
    (out / "takes").mkdir(parents=True, exist_ok=True)
    (out / "spectrograms").mkdir(parents=True, exist_ok=True)

    table = []
    for name, (note, seconds) in NOTES.items():
        takes = []
        for vel in VELOCITIES:
            x, tel = take(note, vel, seconds, fs)
            write_wav(out / "takes" / f"{name}_v{vel:03d}.wav", x, fs)
            takes.append(x)
            row = {
                "note": name,
                "velocity": vel,
                "hammer_speed_mps": float(np.max(tel["hammer_velocity"])),
                "contact_ms": 1e3 * F.contact_duration(tel["force"], int(tel["fs"])),
                "peak_force_n": float(np.max(tel["force"])),
                "peak_dbfs": float(20 * np.log10(np.max(np.abs(x)))),
                "lufs": loudness_or_none(x, fs),  # None (null): below the absolute gate
                "centroid_hz": F.spectral_centroid(F.normalize_loudness(x, fs), fs, 0.0, 1.0),
                "newton_failures": int(tel["newton_failures"][0]),
            }
            table.append(row)
            if name == "C4":
                save_spectrogram(
                    out / "spectrograms" / f"C4_v{vel:03d}.png",
                    F.normalize_loudness(x, fs),
                    fs,
                    title=f"C4 velocity {vel} (loudness-normalized)",
                    max_freq_hz=16000,
                )
        ladder = concatenate(takes, fs)
        write_wav(out / f"ladder_{name}.wav", ladder, fs)
        save_spectrogram(
            out / "spectrograms" / f"ladder_{name}.png",
            ladder,
            fs,
            title=f"{name} velocity ladder {VELOCITIES}",
            max_freq_hz=16000,
        )
        if name == "C4":
            normalized = [F.normalize_loudness(x, fs, -23.0) for x in takes]
            peak = max(float(np.max(np.abs(x))) for x in normalized)
            scale = min(1.0, 0.5 / peak)  # keep the loudest take below -6 dBFS
            ladder_n = concatenate([x * scale for x in normalized], fs)
            write_wav(out / "ladder_C4_normalized.wav", ladder_n, fs)
            save_spectrogram(
                out / "spectrograms" / "ladder_C4_normalized.png",
                ladder_n,
                fs,
                title="C4 velocity ladder, loudness-normalized",
                max_freq_hz=16000,
            )

    aliasing = [aliasing_comparison(n, 127, fs) for n in (60, 96)]
    summary = {"fs": fs, "takes": table, "aliasing_1x_vs_2x": aliasing}
    (out / "features.json").write_text(features_json(summary))

    lines = features_table(table)
    (out / "features.md").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    for a in aliasing:
        bands = " ".join(f"{k}:{v:+.1f}" for k, v in a["band_level_diff_db"].items())
        print(
            f"aliasing note {a['note']} v{a['velocity']}: contact "
            f"{a['contact_ms_1x']:.3f} ms (1x) vs {a['contact_ms_2x']:.3f} ms (2x); "
            f"band levels 1x-2x [dB] {bands}"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
