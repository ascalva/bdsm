"""Bridge between scenes and the pmcore bindings: one render function per assembly type."""

from __future__ import annotations

from collections.abc import Callable, Sequence
from typing import Any

import numpy as np
from scipy import signal

from .scene import SceneEvent

Renderer = Callable[
    [dict, Sequence[SceneEvent], int, float, int], tuple[np.ndarray, dict[str, np.ndarray]]
]


def _render_silence(
    scene: dict, events: Sequence[SceneEvent], fs: int, duration_s: float, channels: int
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    frames = round(duration_s * fs)
    return np.zeros((frames, channels)), {}


def _apply_overrides(obj: Any, overrides: dict[str, Any], what: str) -> None:
    for name, value in overrides.items():
        if not hasattr(obj, name):
            raise ValueError(f"unknown {what} parameter '{name}'")
        setattr(obj, name, value)


def build_string_key_spec(assembly: dict, fs: int):
    """StringKeySpec from the per-key defaults plus the scene's overrides."""
    import pmcore

    spec = pmcore.default_piano_key(int(assembly["note"]), float(fs))
    spec.unison = int(assembly.get("unison", 1))
    if "output_gain" in assembly:
        spec.output_gain = float(assembly["output_gain"])
    if "string" in assembly:
        strings = spec.strings
        for s in strings:
            _apply_overrides(s, assembly["string"], "string")
        spec.strings = strings
    if "hammer" in assembly:
        hammer = spec.hammer
        _apply_overrides(hammer, assembly["hammer"], "hammer")
        spec.hammer = hammer
    if "board" in assembly:
        board = spec.board
        _apply_overrides(board, assembly["board"], "board")
        spec.board = board
    if "coupling" in assembly:
        _apply_overrides(spec, assembly["coupling"], "coupling")
    return spec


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
    scene: dict, events: Sequence[SceneEvent], fs: int, duration_s: float, channels: int
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    import pmcore

    assembly = scene["assembly"]
    spec = build_string_key_spec(assembly, fs)
    key_cls = pmcore.StringKeyD if assembly.get("precision") == "double" else pmcore.StringKey
    key = key_cls(spec)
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
        advance(round(ev.time_s * fs))
        if ev.note != note:
            continue  # another key's event: a scene plays one key before M3
        if ev.kind == "strike" and ev.speed_mps is not None:
            key.strike(float(ev.speed_mps))
        elif ev.kind in ("strike", "note_on") and ev.velocity > 0:
            key.strike_velocity(float(ev.velocity))
        # note_off: no dampers before M3.
    advance(frames)
    tel["newton_failures"] = np.array([key.newton_failures])
    audio = np.repeat(out.astype(np.float64)[:, None], channels, axis=1)
    return audio, tel


RENDERERS: dict[str, Renderer] = {
    "silence": _render_silence,
    "string_key": _render_string_key,
}


def render(
    scene: dict, events: Sequence[SceneEvent], fs: int, duration_s: float, channels: int
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    kind = scene["assembly"]["type"]
    try:
        renderer = RENDERERS[kind]
    except KeyError:
        raise ValueError(f"no renderer for assembly type '{kind}'") from None
    return renderer(scene, events, fs, duration_s, channels)


def decimate_by_two(audio: np.ndarray) -> np.ndarray:
    """Linear-phase FIR decimation by 2 (offline HQ renders only)."""
    # Cutoff at 0.45 of the input Nyquist = 0.9 of the output Nyquist; Kaiser beta 10
    # reaches about -100 dB by the output Nyquist, and filtfilt squares it (zero phase).
    taps = signal.firwin(255, 0.45, window=("kaiser", 10.0))
    if audio.shape[0] <= 3 * len(taps):
        return audio[::2]
    return signal.filtfilt(taps, [1.0], audio, axis=0)[::2]
