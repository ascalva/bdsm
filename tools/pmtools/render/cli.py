"""``pmrender``: render a scene (plus optional MIDI) to a WAV file.

    pmrender scene.json --midi in.mid --out out.wav --fs 48000 [--hq]

``--hq`` renders at twice the sample rate and decimates the audio (DESIGN.md "HQ mode");
telemetry stays at the internal rate, which the .npz records as ``fs``.

Exit status: 0 on success; 2 for a usage error (bad arguments, a scene or MIDI file that
cannot be read, is not valid, or has a value the engine rejects).
"""

from __future__ import annotations

import argparse
import math
import sys
from collections.abc import Sequence
from pathlib import Path

import numpy as np

from .midi import MidiError, read_midi
from .scene import FS_RANGE_HZ, SceneError, SceneEvent, frame_index, load_scene, scene_events
from .wav import write_wav

# A strike at one of the last LATE_FRAMES frames cannot reach the strings before the end:
# the hammer starts two samples of travel away (StringKey::strike).
LATE_FRAMES = 2


def _seconds(text: str) -> float:
    """--duration: a finite number of seconds > 0."""
    try:
        value = float(text)
    except ValueError:
        value = math.nan
    if not (math.isfinite(value) and value > 0.0):
        raise argparse.ArgumentTypeError(f"must be a finite number of seconds > 0, got {text!r}")
    return value


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="pmrender", description=__doc__.splitlines()[0])
    p.add_argument("scene", type=Path, help="scene JSON file")
    p.add_argument(
        "--midi",
        type=Path,
        default=None,
        help="Standard MIDI File with notes; the render lasts at least to its last event "
        "plus the scene's tail_s",
    )
    p.add_argument("--out", type=Path, required=True, help="output WAV path")
    p.add_argument(
        "--fs",
        type=int,
        default=None,
        help=f"sample rate, {FS_RANGE_HZ[0]}..{FS_RANGE_HZ[1]} Hz (default: scene or 48000)",
    )
    p.add_argument(
        "--hq", action="store_true", help="render at 2x and decimate the audio (telemetry stays 2x)"
    )
    p.add_argument(
        "--duration",
        type=_seconds,
        default=None,
        help="render exactly this many seconds, > 0 (overrides the scene and the MIDI length)",
    )
    p.add_argument("--bits", type=int, choices=(16, 24, 32), default=32, help="WAV sample format")
    p.add_argument(
        "--telemetry",
        type=Path,
        default=None,
        help="write telemetry to this .npz, sampled at the internal rate (2x fs with --hq) "
        "and stored with it as 'fs'",
    )
    p.add_argument("--spectrogram", type=Path, default=None, help="write a spectrogram PNG")
    return p


def render_scene(
    scene: dict, midi_path: Path | None, fs: int, hq: bool = False, duration_s: float | None = None
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Render to (frames x channels) float64 audio at fs and a telemetry dict.

    Length: ``duration_s`` when given (``--duration``); else the scene's render.duration_s,
    extended to the last MIDI event + tail_s when there is MIDI; else the last event +
    tail_s. Events in the last two frames or later cannot sound (a strike needs three
    samples to reach the strings), and are reported on stderr.

    Telemetry is sampled at the internal rate (2 fs with hq), stored as ``telemetry["fs"]``
    (a 0-d integer array) so a saved .npz says how to read it.

    Raises SceneError for a scene value the engine rejects, MidiError for a bad MIDI file
    and OSError for one that cannot be read.
    """
    from . import engine

    midi = read_midi(midi_path) if midi_path is not None else None
    events = scene_events(scene, midi)
    render_cfg = scene.get("render", {})
    tail_s = float(render_cfg.get("tail_s", 3.0))
    if duration_s is None:
        scene_s = render_cfg.get("duration_s")
        if scene_s is None:
            duration_s = max((e.time_s for e in events), default=0.0) + tail_s
        elif midi is not None and midi.events:
            duration_s = max(float(scene_s), midi.duration_s + tail_s)
        else:
            duration_s = float(scene_s)
    channels = int(render_cfg.get("channels", 2))
    internal_fs = 2 * fs if hq else fs
    audio, telemetry = engine.render(scene, events, internal_fs, duration_s, channels)
    _warn_late_events(events, internal_fs, duration_s)  # after render() checked the length
    if hq:
        audio = engine.decimate_by_two(audio)
    telemetry["fs"] = np.array(internal_fs)
    return audio, telemetry


def _warn_late_events(events: Sequence[SceneEvent], fs: int, duration_s: float) -> None:
    """Report events the renderer would apply in the last LATE_FRAMES frames or later,
    where a strike cannot reach the strings before the render ends."""
    frames = frame_index(duration_s, fs)
    late = [e for e in events if frame_index(e.time_s, fs) >= frames - LATE_FRAMES]
    if late:
        print(
            f"pmrender: warning: {len(late)} event(s) in the last {LATE_FRAMES} samples or "
            f"later are dropped (the render ends at {duration_s:.3f} s, the last event is at "
            f"{late[-1].time_s:.3f} s); raise render.duration_s or --duration",
            file=sys.stderr,
        )


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        scene = load_scene(args.scene)
    except (SceneError, OSError) as e:
        parser.error(f"{args.scene}: {e}")
    fs = args.fs if args.fs is not None else int(scene.get("render", {}).get("fs", 48000))
    if not FS_RANGE_HZ[0] <= fs <= FS_RANGE_HZ[1]:
        parser.error(f"--fs must be {FS_RANGE_HZ[0]}..{FS_RANGE_HZ[1]} Hz, got {fs}")
    try:
        audio, telemetry = render_scene(scene, args.midi, fs, hq=args.hq, duration_s=args.duration)
    except SceneError as e:
        parser.error(f"{args.scene}: {e}")
    except (MidiError, OSError) as e:  # only the MIDI file is read while rendering
        parser.error(f"--midi: {e}")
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
