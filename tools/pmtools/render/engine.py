"""Bridge between scenes and the pmcore bindings: one render function per assembly type."""

from __future__ import annotations

from collections.abc import Callable, Sequence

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


RENDERERS: dict[str, Renderer] = {
    "silence": _render_silence,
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
