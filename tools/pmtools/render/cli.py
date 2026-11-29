"""``pmrender``: render a scene (plus optional MIDI) to a WAV file.

    pmrender scene.json --midi in.mid --out out.wav --fs 48000 [--hq]

``--hq`` renders at twice the sample rate and decimates (DESIGN.md "HQ mode").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

from .midi import read_midi
from .scene import load_scene, scene_events
from .wav import write_wav


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="pmrender", description=__doc__.splitlines()[0])
    p.add_argument("scene", type=Path, help="scene JSON file")
    p.add_argument("--midi", type=Path, default=None, help="Standard MIDI File with notes")
    p.add_argument("--out", type=Path, required=True, help="output WAV path")
    p.add_argument("--fs", type=int, default=None, help="sample rate (default: scene or 48000)")
    p.add_argument("--hq", action="store_true", help="render at 2x and decimate")
    p.add_argument("--duration", type=float, default=None, help="override duration in seconds")
    p.add_argument("--bits", type=int, choices=(16, 24, 32), default=32, help="WAV sample format")
    p.add_argument("--telemetry", type=Path, default=None, help="write telemetry to this .npz")
    p.add_argument("--spectrogram", type=Path, default=None, help="write a spectrogram PNG")
    return p


def render_scene(
    scene: dict, midi_path: Path | None, fs: int, hq: bool = False, duration_s: float | None = None
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Render to (frames x channels) float64 audio and a telemetry dict."""
    from . import engine

    midi = read_midi(midi_path) if midi_path is not None else None
    events = scene_events(scene, midi)
    render_cfg = scene.get("render", {})
    if duration_s is None:
        duration_s = render_cfg.get("duration_s")
    if duration_s is None:
        last = max((e.time_s for e in events), default=0.0)
        duration_s = last + float(render_cfg.get("tail_s", 3.0))
    channels = int(render_cfg.get("channels", 2))
    internal_fs = 2 * fs if hq else fs
    audio, telemetry = engine.render(scene, events, internal_fs, duration_s, channels)
    if hq:
        audio = engine.decimate_by_two(audio)
    return audio, telemetry


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    scene = load_scene(args.scene)
    fs = args.fs or int(scene.get("render", {}).get("fs", 48000))
    audio, telemetry = render_scene(scene, args.midi, fs, hq=args.hq, duration_s=args.duration)
    write_wav(args.out, audio, fs, bits=args.bits)
    if args.telemetry is not None:
        args.telemetry.parent.mkdir(parents=True, exist_ok=True)
        np.savez_compressed(args.telemetry, **telemetry)
    if args.spectrogram is not None:
        from pmtools.analysis.plots import save_spectrogram

        save_spectrogram(args.spectrogram, audio.mean(axis=1), fs, title=scene["name"])
    peak = float(np.max(np.abs(audio))) if audio.size else 0.0
    peak_db = 20 * np.log10(peak) if peak > 0 else float("-inf")
    print(
        f"pmrender: {args.out} ({audio.shape[0] / fs:.2f} s, {audio.shape[1]} ch, "
        f"{fs} Hz, peak {peak_db:.1f} dBFS)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
