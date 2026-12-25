"""Listening render of the case noise (ADR-0002 step I7): a few action impacts on the placeholder
case bank, as the board stand-in's two virtual mics hear them.

    uv run python -m bdsmtools.render.case_demo --out artifacts/m3-case

Writes case_impacts.wav (stereo: the two mics, float32, scaled to full scale by --gain or
normalised to -6 dBFS), a spectrogram PNG per mic, and case_impacts.json with the numbers that
describe each event, each rendered alone on a fresh case: peak contact force, contact duration,
peak pressure, radiated energy over the first 30 ms, and the case's share of the impact energy,
plus the energy books of the whole render.
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

import numpy as np

FS = 48000


def hammer_speed(velocity: float) -> float:
    """HammerSpec's default curve: 0.5 * 12^(velocity / 127) m/s."""
    return 0.5 * 12.0 ** (velocity / 127.0)


def events(cn) -> list[dict]:
    """The scene: (time [s], kind, index, speed [m/s], mass [kg], label)."""
    ev: list[dict] = []
    for i, vel in enumerate((20.0, 50.0, 80.0, 110.0, 127.0)):
        ev.append(
            dict(
                t=0.2 + 0.5 * i,
                kind="key",
                index=60,
                speed=cn.key_speed_for_hammer(hammer_speed(vel)),
                label=f"key C4 vel {vel:.0f}",
            )
        )
    chord = (48, 55, 60, 64, 67, 72)
    for note in chord:
        ev.append(
            dict(
                t=3.0,
                kind="key",
                index=note,
                speed=cn.key_speed_for_hammer(hammer_speed(100.0)),
                label="chord vel 100",
            )
        )
    for i, note in enumerate(chord):  # the chord's hammers caught by their backchecks
        ev.append(
            dict(
                t=3.02 + 0.0007 * i,
                kind="hammer",
                index=note,
                speed=2.5,
                mass=0.009,
                label="chord hammer returns",
            )
        )
    for i, v in enumerate((0.5, 1.5, 3.0)):
        ev.append(
            dict(
                t=4.0 + 0.4 * i,
                kind="hammer",
                index=60,
                speed=v,
                mass=0.008,
                label=f"hammer return {v} m/s",
            )
        )
    ev.append(dict(t=5.5, kind="press", index=2, speed=0.25, label="damper pedal press 0.25 m/s"))
    ev.append(dict(t=6.5, kind="release", index=2, speed=0.3, label="damper pedal release 0.3 m/s"))
    ev.append(dict(t=7.5, kind="press", index=0, speed=0.15, label="una corda press 0.15 m/s"))
    ev.append(dict(t=8.2, kind="release", index=0, speed=0.15, label="una corda release 0.15 m/s"))
    return sorted(ev, key=lambda e: e["t"])


def push(cn, e: dict, offset: int) -> bool:
    if e["kind"] == "key":
        return cn.key_bottom(e["index"], e["speed"], offset)
    if e["kind"] == "hammer":
        return cn.hammer_return(e["index"], e["mass"], e["speed"], offset)
    return cn.pedal_impact(e["index"], e["kind"] == "press", e["speed"], offset)


def render(cn, evs: list[dict], seconds: float, block: int = 256) -> tuple[np.ndarray, np.ndarray]:
    n = int(seconds * FS)
    mics, force = [], []
    nxt = 0
    t = 0
    while t < n:
        m = min(block, n - t)
        while nxt < len(evs) and round(evs[nxt]["t"] * FS) < t + m:
            assert push(cn, evs[nxt], round(evs[nxt]["t"] * FS) - t)
            nxt += 1
        out = cn.process(m, telemetry=True, audit=True)
        mics.append(out["mics"])
        force.append(out["force"])
        t += m
    return np.concatenate(mics, axis=1), np.concatenate(force)


def describe(bdsmcore, evs: list[dict]) -> dict:
    """Events at one sample, alone on a fresh case (double precision): the case's share of the
    impact energy is read when the last impactor is caught."""
    cn = bdsmcore.CaseNoiseD()
    for e in evs:
        assert push(cn, e, 0)
    n30 = int(0.03 * FS)
    xs, fs = [], []
    share = float("nan")
    for _ in range(n30):
        out = cn.process(1, telemetry=True, audit=True)
        xs.append(out["mics"])
        fs.append(out["force"])
        if cn.active_impacts == 0 and math.isnan(share):
            share = cn.energy / cn.books["injected"] if cn.books["injected"] > 0.0 else 0.0
    x = np.concatenate(xs, axis=1).astype(np.float64)
    f = np.concatenate(fs)
    on = np.nonzero(f > 0.0)[0]
    return dict(
        label=evs[0]["label"],
        speed_mps=evs[0]["speed"],
        peak_force_n=float(np.max(f)),
        contact_ms=float((on[-1] - on[0] + 1) / FS * 1e3) if on.size else 0.0,
        peak_pa=float(np.max(np.abs(x))),
        energy_30ms_pa2s=float(np.sum(x * x) / FS),
        case_share=share,
        injected_j=cn.books["injected"],
    )


def main(argv: list[str] | None = None) -> int:
    import bdsmcore
    from bdsmtools.analysis.plots import save_spectrogram
    from bdsmtools.render.wav import write_wav

    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default="artifacts/m3-case", help="output directory")
    ap.add_argument("--seconds", type=float, default=11.0)
    ap.add_argument(
        "--gain", type=float, default=0.0, help="full scale per pascal (0: peak at -6 dBFS)"
    )
    args = ap.parse_args(argv)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    cn = bdsmcore.CaseNoise()
    evs = events(cn)
    x, _ = render(cn, evs, args.seconds)
    peak = float(np.max(np.abs(x)))
    gain = args.gain if args.gain > 0.0 else 10.0 ** (-6.0 / 20.0) / peak
    write_wav(out / "case_impacts.wav", (gain * x).T, FS)
    for m in range(x.shape[0]):
        save_spectrogram(
            out / f"case_impacts_mic{m}.png",
            gain * x[m],
            FS,
            title=f"Case noise, mic {m} (ADR-0002 I7)",
            max_freq_hz=8000.0,
            dynamic_range_db=90.0,
        )
    # One description per distinct label: an event alone, or the label's events that share its
    # first event's time (the chord, its hammer returns) together.
    per_event = []
    for label in dict.fromkeys(e["label"] for e in evs):
        group = [e for e in evs if e["label"] == label]
        per_event.append(describe(bdsmcore, [e for e in group if e["t"] == group[0]["t"]]))
    nonzero = np.nonzero(np.any(x != 0.0, axis=0))[0]
    numbers = dict(
        fs=FS,
        gain_fs_per_pa=gain,
        peak_pa=peak,
        peak_dbfs=20.0 * math.log10(peak * gain),
        asleep_after_s=float((nonzero[-1] + 1) / FS) if nonzero.size else 0.0,
        idle_at_end=bool(cn.idle),
        books=cn.books,
        solver_failures=int(cn.solver_failures),
        joint_solves=int(cn.joint_solves),
        events=per_event,
    )
    (out / "case_impacts.json").write_text(json.dumps(numbers, indent=2) + "\n")
    print(f"wrote {out / 'case_impacts.wav'} (gain {gain:.3g} FS/Pa, peak {peak * 1e3:.1f} mPa)")
    heads = ("v m/s", "F N", "ms", "mPa", "E30 dB", "case %")
    widths = (6, 7, 5, 7, 7, 7)
    print(f"{'event':34s} " + " ".join(f"{h:>{w}s}" for h, w in zip(heads, widths, strict=True)))
    for d in per_event:
        e30_db = 10 * math.log10(d["energy_30ms_pa2s"])
        print(
            f"{d['label']:34s} {d['speed_mps']:6.3f} {d['peak_force_n']:7.1f} "
            f"{d['contact_ms']:5.2f} {d['peak_pa'] * 1e3:7.2f} {e30_db:7.1f} "
            f"{100 * d['case_share']:7.3f}"
        )
    print(f"books: {cn.books}")
    print(f"asleep after {numbers['asleep_after_s']:.3f} s, idle at the end: {cn.idle}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
