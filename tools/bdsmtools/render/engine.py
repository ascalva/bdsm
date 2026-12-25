"""Bridge between scenes and the bdsmcore bindings: one render function per assembly type.

A scene value the engine cannot use (an unknown or mistyped override, a key the core
cannot build, a strike the key rejects, a render too long to address) raises SceneError,
naming the scene field where it can.
"""

from __future__ import annotations

from collections.abc import Callable, Iterable, Sequence
from typing import Any

import numpy as np
from scipy import signal

from .overrides import apply_overrides, apply_string_overrides
from .piano import render_piano
from .scene import (
    COUPLING_FIELDS,
    NOTE_RANGE,
    UNISON_DEFAULT,
    SceneError,
    SceneEvent,
    frame_index,
)

# (scene, events, fs, duration_s, channels, threads) to (audio, telemetry).
Renderer = Callable[
    [dict, Sequence[SceneEvent], int, float, int, int], tuple[np.ndarray, dict[str, np.ndarray]]
]

MAX_FRAMES = 2**31 - 1  # bdsmcore's render takes an int sample count


def _render_silence(
    scene: dict,
    events: Sequence[SceneEvent],
    fs: int,
    duration_s: float,
    channels: int,
    threads: int,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    frames = round(duration_s * fs)
    return np.zeros((frames, channels)), {}


def build_string_key_spec(assembly: dict, fs: int):
    """StringKeySpec from the per-key defaults plus the scene's overrides. Raises
    SceneError for an override that is not a field of its group (coupling takes only
    COUPLING_FIELDS) or that the binding refuses. A scene without unison gets
    UNISON_DEFAULT (1) strings, not the 1-3 of the piano table default_piano_key fills in."""
    import bdsmcore

    spec = bdsmcore.default_piano_key(int(assembly["note"]), float(fs))
    spec.unison = int(assembly.get("unison", UNISON_DEFAULT))
    if "output_gain" in assembly:
        spec.output_gain = float(assembly["output_gain"])
    if "substeps" in assembly:
        spec.substeps = int(assembly["substeps"])
    if "string" in assembly:
        strings = spec.strings
        for s in strings:
            apply_string_overrides(s, assembly["string"], "$.assembly.string")
        spec.strings = strings
    if "hammer" in assembly:
        hammer = spec.hammer
        apply_overrides(hammer, assembly["hammer"], "$.assembly.hammer")
        spec.hammer = hammer
    if "board" in assembly:
        board = spec.board
        apply_overrides(board, assembly["board"], "$.assembly.board")
        spec.board = board
    if "coupling" in assembly:
        apply_overrides(spec, assembly["coupling"], "$.assembly.coupling", COUPLING_FIELDS)
    return spec


def unplayed_notes(scene: dict, events: Iterable[SceneEvent]) -> list[SceneEvent]:
    """The strikes and note-ons (velocity above 0) the scene's assembly does not play: a
    string_key scene plays one key, its assembly.note, and _render_string_key
    skips the others; a piano plays the keys 21-108 and ignores notes outside them (ADR-0002
    B25, keyboard.py). A silence scene plays nothing by design, so none of its events count."""
    if scene["assembly"]["type"] == "piano":
        lo, hi = NOTE_RANGE
        return [
            e for e in events if e.kind == "note_on" and e.velocity > 0 and not lo <= e.note <= hi
        ]
    if scene["assembly"]["type"] != "string_key":
        return []
    note = int(scene["assembly"]["note"])
    return [
        e
        for e in events
        if e.note != note and (e.kind == "strike" or (e.kind == "note_on" and e.velocity > 0))
    ]


def key_class(bdsmcore: Any, precision: str | None) -> Any:
    """The bdsmcore key class for a string_key scene's precision: StringKeyF for "float",
    StringKeyD for "double", and without one bdsmcore's audio-path key (StringKey: double, or
    float when bdsmcore is the float configuration)."""
    if precision is None:
        return bdsmcore.StringKey
    return {"float": bdsmcore.StringKeyF, "double": bdsmcore.StringKeyD}[precision]


TELEMETRY_CHANNELS = (
    "force",
    "compression",
    "hammer_velocity",
    "iterations",
    "board_velocity",
    "bridge_force",
    "pickup",
    "energy",
)


def _render_string_key(
    scene: dict,
    events: Sequence[SceneEvent],
    fs: int,
    duration_s: float,
    channels: int,
    threads: int,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """The scene's key, struck by its events and rendered between them on `threads` threads (the
    key's own beside this one: bdsmcore's threads=), with every telemetry channel."""
    import bdsmcore

    assembly = scene["assembly"]
    spec = build_string_key_spec(assembly, fs)
    key_cls = key_class(bdsmcore, assembly.get("precision"))
    try:
        key = key_cls(spec, threads=threads)
    except (ValueError, RuntimeError) as e:  # a field out of range, init failed or no thread
        raise SceneError(f"$.assembly: the key cannot be built: {e}") from None
    frames = round(duration_s * fs)
    out = np.zeros(frames, dtype=np.float32)
    tel = {name: np.zeros(frames) for name in TELEMETRY_CHANNELS}
    pos = 0
    note = int(assembly["note"])

    def advance(to: int) -> None:
        nonlocal pos
        n = max(0, min(to, frames) - pos)
        if n == 0:
            return
        r = key.render(n, telemetry=True)
        out[pos : pos + n] = r["out"]
        for name in TELEMETRY_CHANNELS:
            tel[name][pos : pos + n] = r[name]
        pos += n

    for ev in events:
        if ev.kind == "control":
            continue  # it has no pedals; skipped before advance(), so the key renders in
            # the same runs as when scene_events dropped control changes
        advance(frame_index(ev.time_s, fs))
        if ev.note != note:
            continue  # another key's event: this scene plays one key (unplayed_notes)
        if ev.kind == "strike" and ev.speed_mps is not None:
            speed_mps = float(ev.speed_mps)
            struck = key.strike(speed_mps)
            source = "the event's speed_mps"
        elif ev.kind in ("strike", "note_on") and ev.velocity > 0:
            speed_mps = spec.hammer.speed_for_velocity(float(ev.velocity))
            struck = key.strike_velocity(float(ev.velocity))
            source = "the velocity map in $.assembly.hammer"
        else:
            continue  # note_off: this key has no damper
        if not struck:  # the core refuses this hammer speed (StringKey::strike says which)
            raise SceneError(
                f"the key rejected the {ev.kind} at {ev.time_s:.6g} s: it does not take a "
                f"hammer speed of {speed_mps!r} m/s (check {source})"
            )
    advance(frames)
    tel["newton_failures"] = np.array([key.newton_failures])
    audio = np.repeat(out.astype(np.float64)[:, None], channels, axis=1)
    return audio, tel


RENDERERS: dict[str, Renderer] = {
    "silence": _render_silence,
    "string_key": _render_string_key,
    "piano": render_piano,
}


def render(
    scene: dict,
    events: Sequence[SceneEvent],
    fs: int,
    duration_s: float,
    channels: int,
    threads: int = 1,
    limiter: bool = True,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Render the scene's assembly: (frames x channels) float64 audio at fs, and its telemetry.
    threads: how many threads the engine may use, 1..64; no sample depends on it. limiter False
    leaves out a piano's safety limiter, for a caller who still changes the audio: it must run last
    (limit_output)."""
    kind = scene["assembly"]["type"]
    try:
        renderer = RENDERERS[kind]
    except KeyError:
        raise ValueError(f"no renderer for assembly type '{kind}'") from None
    if not 0.0 <= duration_s * fs <= MAX_FRAMES:  # also NaN and inf
        raise SceneError(
            f"a {duration_s:.6g} s render at {fs} Hz is not 0..{MAX_FRAMES} frames long"
        )
    if renderer is render_piano:
        return render_piano(scene, events, fs, duration_s, channels, threads, limiter=limiter)
    return renderer(scene, events, fs, duration_s, channels, threads)


def limit_output(scene: dict, audio: np.ndarray, telemetry: dict[str, np.ndarray]) -> np.ndarray:
    """The last stage of an output rendered with limiter=False: audio through a piano's safety
    limiter, what it bent counted in the telemetry as render_piano does. Other assemblies have no
    limiter: their audio as it is."""
    if scene["assembly"]["type"] != "piano":
        return audio
    import bdsmcore

    limited, stats = bdsmcore.safety_limit(audio.astype(np.float32))
    telemetry["limiter_over_knee"] = np.array(stats["over_knee"])
    telemetry["limiter_peak_in"] = np.array(np.max(np.abs(audio), initial=0.0))
    return limited.astype(np.float64)


def decimate_by_two(audio: np.ndarray) -> np.ndarray:
    """Linear-phase FIR decimation by 2 (offline HQ renders only)."""
    # Cutoff at 0.45 of the input Nyquist = 0.9 of the output Nyquist; Kaiser beta 10
    # reaches about -100 dB by the output Nyquist, and filtfilt squares it (zero phase).
    taps = signal.firwin(255, 0.45, window=("kaiser", 10.0))
    if audio.shape[0] <= 3 * len(taps):
        return audio[::2]
    return signal.filtfilt(taps, [1.0], audio, axis=0)[::2]
