"""Bridge between scenes and the pmcore bindings: one render function per assembly type.

A scene value the engine cannot use (an unknown or mistyped override, a key the core
cannot build, a strike the key rejects, a render too long to address) raises SceneError,
naming the scene field where it can.
"""

from __future__ import annotations

from collections.abc import Callable, Iterable, Sequence
from typing import Any

import numpy as np
from scipy import signal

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

MAX_FRAMES = 2**31 - 1  # pmcore's render takes an int sample count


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


def spec_fields(obj: Any) -> tuple[str, ...]:
    """The data fields of a pmcore spec object: its properties with a setter. Methods
    (speed_for_velocity) and read-only values (mu, f0) are not fields."""
    return tuple(
        sorted(
            name
            for name, v in vars(type(obj)).items()
            if isinstance(v, property) and v.fset is not None and not name.startswith("_")
        )
    )


def _is_json_number(value: Any) -> bool:
    return isinstance(value, int | float) and not isinstance(value, bool)


def _same_kind(current: Any, value: Any) -> bool:
    """value can replace current: a bool for a bool, a number (not a bool) for a number, a
    list of numbers for a list (the binding checks its length; it took true as 1.0)."""
    if isinstance(current, bool):
        return isinstance(value, bool)
    if isinstance(current, int | float):
        return _is_json_number(value)
    if isinstance(current, list):
        return isinstance(value, list) and all(_is_json_number(v) for v in value)
    return True


def _json_kind(value: Any) -> str:
    if isinstance(value, bool):
        return "boolean"
    if isinstance(value, list):
        return "array of numbers"
    return {int: "integer", float: "number"}.get(type(value), type(value).__name__)


def _apply_overrides(
    obj: Any, overrides: Any, path: str, allowed: Iterable[str] | None = None
) -> None:
    """Set each scene override on obj, a pmcore spec object, or raise SceneError naming it.
    allowed: the field names to accept (default: every data field of obj)."""
    if not isinstance(overrides, dict):
        raise SceneError(f"{path}: must be an object")
    names = tuple(allowed) if allowed is not None else spec_fields(obj)
    for name, value in overrides.items():
        where = f"{path}.{name}"
        if name not in names:
            raise SceneError(f"{where}: unknown field (known: {', '.join(names)})")
        current = getattr(obj, name)
        if not _same_kind(current, value):
            raise SceneError(f"{where}: must be of type {_json_kind(current)}, got {value!r}")
        if isinstance(current, int) and not isinstance(current, bool) and isinstance(value, float):
            if not value.is_integer():
                raise SceneError(f"{where}: must be an integer, got {value!r}")
            value = int(value)
        try:
            setattr(obj, name, value)
        except (TypeError, ValueError) as e:  # the binding's own checks (detune length)
            reason = str(e).splitlines()[0] if str(e) else type(e).__name__
            raise SceneError(f"{where}: {value!r} is not accepted ({reason})") from None


def build_string_key_spec(assembly: dict, fs: int):
    """StringKeySpec from the per-key defaults plus the scene's overrides. Raises
    SceneError for an override that is not a field of its group (coupling takes only
    COUPLING_FIELDS) or that the binding refuses. A scene without unison gets
    UNISON_DEFAULT (1) strings, not the 1-3 of the piano table default_piano_key fills in."""
    import pmcore

    spec = pmcore.default_piano_key(int(assembly["note"]), float(fs))
    spec.unison = int(assembly.get("unison", UNISON_DEFAULT))
    if "output_gain" in assembly:
        spec.output_gain = float(assembly["output_gain"])
    if "substeps" in assembly:
        spec.substeps = int(assembly["substeps"])
    if "string" in assembly:
        strings = spec.strings
        for s in strings:
            _apply_overrides(s, assembly["string"], "$.assembly.string")
        spec.strings = strings
    if "hammer" in assembly:
        hammer = spec.hammer
        _apply_overrides(hammer, assembly["hammer"], "$.assembly.hammer")
        spec.hammer = hammer
    if "board" in assembly:
        board = spec.board
        _apply_overrides(board, assembly["board"], "$.assembly.board")
        spec.board = board
    if "coupling" in assembly:
        _apply_overrides(spec, assembly["coupling"], "$.assembly.coupling", COUPLING_FIELDS)
    return spec


def unplayed_notes(scene: dict, events: Iterable[SceneEvent]) -> list[SceneEvent]:
    """The strikes and note-ons (velocity above 0) the scene's assembly does not play: a
    string_key scene plays one key before M3, its assembly.note, and _render_string_key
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


def key_class(pmcore: Any, precision: str | None) -> Any:
    """The pmcore key class for a string_key scene's precision: StringKeyF for "float",
    StringKeyD for "double", and without one pmcore's audio-path key (StringKey: double, or
    float when pmcore is the float configuration)."""
    if precision is None:
        return pmcore.StringKey
    return {"float": pmcore.StringKeyF, "double": pmcore.StringKeyD}[precision]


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
    key's own beside this one: pmcore's threads=), with every telemetry channel."""
    import pmcore

    assembly = scene["assembly"]
    spec = build_string_key_spec(assembly, fs)
    key_cls = key_class(pmcore, assembly.get("precision"))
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
            continue  # no pedals before M3; skipped before advance(), so the key renders in
            # the same runs as when scene_events dropped control changes
        advance(frame_index(ev.time_s, fs))
        if ev.note != note:
            continue  # another key's event: a scene plays one key before M3 (unplayed_notes)
        if ev.kind == "strike" and ev.speed_mps is not None:
            speed_mps = float(ev.speed_mps)
            struck = key.strike(speed_mps)
            source = "the event's speed_mps"
        elif ev.kind in ("strike", "note_on") and ev.velocity > 0:
            speed_mps = spec.hammer.speed_for_velocity(float(ev.velocity))
            struck = key.strike_velocity(float(ev.velocity))
            source = "the velocity map in $.assembly.hammer"
        else:
            continue  # note_off: no dampers before M3.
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
}


def render(
    scene: dict,
    events: Sequence[SceneEvent],
    fs: int,
    duration_s: float,
    channels: int,
    threads: int = 1,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Render the scene's assembly: (frames x channels) float64 audio at fs, and its telemetry.
    threads: how many threads the engine may use, 1..64; no sample depends on it."""
    kind = scene["assembly"]["type"]
    if kind == "piano" and kind not in RENDERERS:
        raise SceneError(
            "$.assembly.type: pmrender cannot render a piano yet: the engine's piano and its "
            "bindings come with ADR-0002 steps A5 and A7"
        )
    try:
        renderer = RENDERERS[kind]
    except KeyError:
        raise ValueError(f"no renderer for assembly type '{kind}'") from None
    if not 0.0 <= duration_s * fs <= MAX_FRAMES:  # also NaN and inf
        raise SceneError(
            f"a {duration_s:.6g} s render at {fs} Hz is not 0..{MAX_FRAMES} frames long"
        )
    return renderer(scene, events, fs, duration_s, channels, threads)


def decimate_by_two(audio: np.ndarray) -> np.ndarray:
    """Linear-phase FIR decimation by 2 (offline HQ renders only)."""
    # Cutoff at 0.45 of the input Nyquist = 0.9 of the output Nyquist; Kaiser beta 10
    # reaches about -100 dB by the output Nyquist, and filtfilt squares it (zero phase).
    taps = signal.firwin(255, 0.45, window=("kaiser", 10.0))
    if audio.shape[0] <= 3 * len(taps):
        return audio[::2]
    return signal.filtfilt(taps, [1.0], audio, axis=0)[::2]
