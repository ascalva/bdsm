# -- Render / Piano: a scene's piano, from its JSON to bdsmcore's spec to audio --------------------
# OBJECT:    build_piano_spec, the scene's piano assembly as a bdsmcore.PianoSpec; computed_board,
#            the soundboard of a scene that asks for a computed one; render_piano, the scene's MIDI
#            played on it: engine.py's renderer for scenes of type "piano".
# INVARIANT: every field piano_scene.py defines reaches the spec, or is named in NOT_BUILT with what
#            happens instead; nothing here computes sound; a value the engine refuses raises
#            SceneError.
# ENFORCED:  test: tests/python/test_piano.py's "test_every_scene_field_reaches_the_spec" (every
#            field, changed, must change the spec or stand in NOT_BUILT),
#            "test_the_default_scene_is_the_default_piano", "test_a_render_is_the_piano_played",
#            "test_a_scene_on_the_pianos_own_board" and
#            "test_a_scene_the_engine_refuses_names_the_field".
# SEE:       piano_scene.py (the fields, limits and defaults); keyboard.py (an event's MIDI bytes);
#            bindings/python/piano.cpp (PianoSpec, Piano, FullBoard); body/table.py (the table of a
#            piano's own soundboard); fem/board_table.py (the plate's); fem/live_board.py (the live
#            board's); ADR-0002 8.3 (what each field decides).
"""A scene's piano: its JSON made a ``bdsmcore.PianoSpec``, and its MIDI rendered.

The scene describes the instrument in the words of ADR-0002 (a pedal's bite, a case's level in
decibels); the engine takes a ``PianoSpec``. :func:`build_piano_spec` starts from the piano the
scene names, ``bdsmcore.default_piano_spec`` of its model at the render's sample rate, and writes
every field of the resolved scene (``piano_scene.piano_config``) over it, so the default scene is
the default piano.

:func:`render_piano` then plays the events through ``Piano.render`` in stretches of
:data:`STRETCH_S`, each event at its sample. The length of a stretch changes no sample of the
output; it sets how often the telemetry reads the stored energy and how soon Ctrl-C is noticed.

A piano renders slower than real time on one core for now: 88 keys take about 75 us a sample on an
M2 Pro at 48 kHz, 3.6 times the sample's own length.

A scene whose ``board.model`` is ``"full"`` plays on a soundboard that was computed beforehand, with
every mode up to 21.6 kHz and a place for each string. Its table lies in :data:`TABLES` and serves
every sample rate; such a render takes about a hundred times as long as a simple board's. Which
soundboard that is, ``board.body`` says:

- ``"own"``, the default: the piano's own, with its ribs, bridges and crown, by finite elements
  (ADR-0010). Its table takes hours, so a render never makes one (:func:`own_body_table`); that is
  ``python -m bdsmtools.body.table``'s to do.
- ``"plate"``: ADR-0004's, the plate and the bridges of the simple board. Its table is made by the
  first render that needs it, in about ten minutes and 14 GB of memory (:func:`plate_table`).

``"live"`` is ADR-0012's soundboard for live playing (:func:`live_board_table`), made from the full
one's table in half a minute and held against it. Here it plays written out for every string, so
that one can hear and measure what the plugin plays: half the full board's time.
"""

from __future__ import annotations

import json
import re
import sys
import time
from collections.abc import Sequence
from dataclasses import fields
from pathlib import Path
from typing import Any

import numpy as np

from .keyboard import message
from .overrides import apply_overrides, apply_string_overrides
from .piano_scene import OCTAVES, TONICS, piano_config
from .scene import SceneError, SceneEvent, frame_index

STRETCH_S = 0.1  # one Piano.render call: about a third of a second of work

#: Where the tables of computed boards lie, from the folder that a render is started in; not in git.
TABLES = Path("tables/generated")

#: Scene fields the engine has nothing for yet, and what a render does instead (none today).
NOT_BUILT: dict[str, str] = {}


def _gain(level_db: float) -> float:
    return 10.0 ** (level_db / 20.0)


def _set_pedals(control: Any, pedals: dict[str, Any], bdsmcore: Any) -> None:
    sustain, sostenuto, shift = control.pedals
    cfg = pedals["sustain"]
    sustain.controller = cfg["controller"]
    sustain.curve.bite = cfg["bite"]
    sustain.curve.width = cfg["width"]
    sustain.smoothing_s = cfg["smoothing_s"]
    cfg = pedals["sostenuto"]
    sostenuto.controller = cfg["controller"]
    sostenuto.on_value = cfg["on_value"]
    params = control.params
    params.sostenuto_mode = getattr(bdsmcore.SostenutoMode, cfg["mode"])
    params.sostenuto_catch_lift = cfg["catch_lift"]
    params.sostenuto_release_velocity14 = cfg["release_velocity"] << 7
    cfg = pedals["una_corda"]
    shift.controller = cfg["controller"]
    shift.on_value = cfg["on_value"]


def _set_board(
    board: Any, cfg: dict[str, Any], mics: list[dict[str, float]], bdsmcore: Any
) -> None:
    for name, value in cfg["plate"].items():
        setattr(board.plate, name, value)
    for name, value in cfg["bridges"].items():
        if name == "string_dir":
            board.bridges.string_dir_x, board.bridges.string_dir_y = value
        else:
            setattr(board.bridges, name, value)
    board.air_density_kg_m3 = cfg["air_density_kg_m3"]
    board.sound_speed_m_s = cfg["sound_speed_m_s"]
    board.mics = [bdsmcore.VirtualMicSpec(**m) for m in mics]


def _set_keys(spec: Any, cfg: dict[str, Any]) -> None:
    """The keys' strings and hammers: the scene's values for every key, then those of one key. A
    count of strings brings its own detunes, the note's for so many, scaled to the scene's
    unison_detuning_cents; a key's detune_cents then replaces them, as it stands."""

    def apply(key: Any, block: dict[str, Any], path: str) -> None:
        for name in ("v_min_mps", "v_max_mps"):  # a key's own are StringKey's: a piano reads none
            if name in block.get("hammer", {}):
                raise SceneError(
                    f"{path}.hammer.{name}: a piano's hammer speeds are $.assembly.touch's"
                )
        if block.get("string"):
            strings = key.key.strings
            for s in strings:
                apply_string_overrides(s, block["string"], f"{path}.string")
            key.key.strings = strings
        if block.get("hammer"):
            apply_overrides(key.key.hammer, block["hammer"], f"{path}.hammer")
        if block.get("hammer_gap_m") is not None:
            key.hammer_gap_m = block["hammer_gap_m"]

    detuning = cfg["unison_detuning_cents"]
    for i, key in enumerate(spec.keys):
        key.set_unison(key.key.unison if cfg["unison"] == "table" else cfg["unison"], detuning)
        apply(key, cfg, "$.assembly.keys")
        one = cfg["overrides"].get(21 + i)
        if one is not None:
            path = f"$.assembly.keys.overrides.{21 + i}"
            if one.get("unison") is not None:
                key.set_unison(one["unison"], detuning)
            if one.get("detune_cents") is not None:
                key.key.detune_cents = one["detune_cents"]
            apply(key, one, path)


def _listed(keys: list[int]) -> str:
    """MIDI notes in a row, for a sentence."""
    return ", ".join(map(str, keys))


def _tune(spec: Any, tuning: dict[str, Any] | None) -> None:
    """The strings' tensions, by the scene's tuning; without one they stay as the piano's tables and
    the scene's strings have them. Says on stderr which keys are left out, and which strings bear
    more than a real wire should."""
    import bdsmcore

    if tuning is None:
        return
    where = "$.assembly.tuning"

    def text_of(name: str) -> bytes:
        if "file" in tuning[name]:
            raise SceneError(f"{where}.{name}.file: only load_scene reads a scene's files")
        return tuning[name]["text"].encode("utf-8")

    if "scale" in tuning or "key_map" in tuning:
        try:
            equal = [100.0 * step for step in range(1, 13)]
            cents = bdsmcore.read_scl(text_of("scale")) if "scale" in tuning else equal
            key_map = bdsmcore.KeyMap()  # the scale begins on middle C, at 261.63 Hz
            if "key_map" in tuning:
                key_map = bdsmcore.read_kbm(text_of("key_map"))
            if "tonic" in tuning:
                key_map.middle = 60 + TONICS.index(tuning["tonic"])
            if "a4_hz" in tuning:
                key_map.reference_key, key_map.reference_hz = 69, tuning["a4_hz"]
            pitches = bdsmcore.scale_pitches(cents, key_map)
            if "a4_hz" in tuning:
                pitches.fixed_hz = tuning["a4_hz"]  # the stretch leaves the A4 that one sets alone
        except ValueError as e:  # the reader's words: which text, the line and the reason
            raise SceneError(f"{where}: {e}") from None
    else:
        pitches = bdsmcore.temperament_pitches(
            tuning["temperament"], TONICS.index(tuning["tonic"]), tuning["a4_hz"]
        )
    key_cents = [tuning["key_cents"].get(21 + i, 0.0) for i in range(88)]
    try:
        tuned = bdsmcore.tune_piano(
            spec,
            pitches,
            stretch=tuning["stretch"],
            pairs=[OCTAVES.index(tuning["octaves"])] * 76,
            key_cents=key_cents,
            keep_strings=tuning["keep_strings"],
        )
    except ValueError as e:
        raise SceneError(f"{where}: {e}") from None

    left_out = [21 + i for i, hz in enumerate(tuned["hz"]) if np.isnan(hz)]
    without = [key for key in left_out if np.isnan(pitches.hz[key])]
    beyond = [key for key in left_out if key not in without]
    if without:
        print(f"bdsmrender: note: no pitch for the keys {_listed(without)}", file=sys.stderr)
    if beyond:
        print(
            f"bdsmrender: note: the keys {_listed(beyond)} are left out: their strings cannot have "
            "the pitch, at any tension or at this sample rate",
            file=sys.stderr,
        )
    share, limit = tuned["strength_share"], bdsmcore.STRENGTH_WARNING
    too_taut = [21 + int(i) for i in np.flatnonzero(share > limit)]
    if too_taut:
        most = int(np.nanargmax(share))
        print(
            f"bdsmrender: note: the strings of the keys {_listed(too_taut)} are pulled with more "
            f"than {limit:.0%} of what their wires bear, key {21 + most} with {share[most]:.0%}: "
            "real ones would soon break",
            file=sys.stderr,
        )


# What the engine's refusal of a part means in the scene's own fields, for the parts it makes from
# several of them.
_REFUSED = {
    "board": (
        "board.plate must have modes below its max_freq_hz but fewer than a million, that limit "
        "below 0.45 of the sample rate, its loss_factor at most 1; and every segment of "
        "board.bridges needs a key: the bridges run where the strings end, so a string length far "
        "out of line with its neighbors', or one length for all keys, leaves some without"
    ),
    "fdn": (
        "the network behind the soundboard needs a board.plate with a loss_factor above 0; "
        "fdn.enabled false leaves the network out"
    ),
    "case": (
        "case.max_freq_hz must be below 0.45 of the sample rate, both loss factors below 1, and "
        "every mic at least 1 cm from the case"
    ),
    "case_delay": (
        "a mic is so much farther from the case than from the board, or board.sound_speed_m_s so "
        "low, that the case is heard more than a second late"
    ),
}


def _why(error: Exception) -> str:
    """The engine's refusal of a spec, with what it means in the scene where that is not plain."""
    found = re.search(r"PianoSpec: (\w+) is out of range", str(error))
    meaning = _REFUSED.get(found[1]) if found else None
    return f"{error} ({meaning})" if meaning else str(error)


def build_piano_spec(assembly: dict[str, Any], fs: int) -> Any:
    """The ``bdsmcore.PianoSpec`` of a scene's piano assembly at sample rate fs [Hz]: the piano of
    its model with every field of the scene written over it. A tuned string is at its pitch by
    itself: what a computed board does to it is taken out when the board is there
    (render_piano).
    Raises SceneError for a field the scene's rules refuse or an override that is no field of a
    string or a hammer. Whether the engine can build it is ``bdsmcore.Piano``'s to say."""
    import bdsmcore

    cfg = piano_config(assembly)
    spec = bdsmcore.default_piano_spec(float(fs), getattr(bdsmcore.PianoModel, cfg["model"]))
    _set_keys(spec, cfg["keys"])
    _tune(spec, cfg.get("tuning"))
    spec.set_board_keys()  # the bridges where the strings now end

    touch = spec.control.params.touch
    touch.gamma = cfg["touch"]["gamma"]
    touch.v_min_mps = cfg["touch"]["v_min_mps"]
    touch.v_max_mps = cfg["touch"]["v_max_mps"]
    spec.set_highest_damped_note(cfg["dampers"]["highest_damped_note"])
    spec.damper_strength = cfg["dampers"]["strength_scale"]
    spec.control.params.release.slow_s = cfg["dampers"]["release_slow_s"]
    spec.control.params.release.fast_s = cfg["dampers"]["release_fast_s"]
    _set_pedals(spec.control, cfg["pedals"], bdsmcore)
    spec.una_corda_felt_scale = cfg["pedals"]["una_corda"]["felt_scale"]
    _set_board(spec.board, cfg["board"], cfg["mics"], bdsmcore)

    case = cfg["case"]
    spec.case_noise = case["enabled"]
    spec.case_gain = _gain(case["level_db"])
    bank = spec.case_spec.bank
    bank.modes = case["modes"]
    bank.min_freq_hz = case["min_freq_hz"]
    bank.max_freq_hz = case["max_freq_hz"]
    bank.loss_low = case["loss_factor_min"]
    bank.loss_high = case["loss_factor_max"]
    spec.case_spec.action_ratio = case["action_ratio"]
    spec.key_bottoming = case["key_bottoming"]
    spec.hammer_return = case["hammer_return"]
    spec.pedal_lyre = case["pedal_lyre"]

    if cfg["board"]["model"] != "standin":  # the computed boards have those modes themselves
        spec.high_band = False
    spec.fdn = cfg["fdn"]["enabled"]
    spec.fdn_calibration.level_scale = _gain(cfg["fdn"]["level_db"])
    spec.fdn_params.seed = cfg["fdn"]["seed"]
    spec.output_gain = _gain(cfg["output_gain_db"])
    spec.sleep = cfg["sleep"]["enabled"]
    return spec


def full_board_recipe(spec: Any) -> Any:
    """The recipe (``fem.board_table.BoardTableSpec``) of the full board that a
    ``bdsmcore.PianoSpec`` describes: its plate, its bridges, its strings' lengths and numbers, its
    microphones."""
    from bdsmtools.fem import board_table
    from bdsmtools.fem.board_standin import BridgeSpec, MicSpec, PlateSpec
    from bdsmtools.fem.bridged_board import BridgedBoardSpec

    def same(kind: Any, of: Any, but: tuple[str, ...] = ()) -> dict[str, Any]:
        return {f.name: getattr(of, f.name) for f in fields(kind) if f.name not in but}

    board = spec.board
    bridges = same(BridgeSpec, board.bridges, ("string_dir",))
    direction = (board.bridges.string_dir_x, board.bridges.string_dir_y)
    return board_table.BoardTableSpec(
        board=BridgedBoardSpec(
            plate=PlateSpec(**same(PlateSpec, board.plate)),
            layout=BridgeSpec(**bridges, string_dir=direction),
        ),
        length_m=tuple(board.bridges.key_length_m),
        strings=tuple(board.bridges.key_strings),
        mics=tuple(MicSpec(m.dx_m, m.dy_m, m.z_m) for m in board.mics),
        air_density_kg_m3=board.air_density_kg_m3,
        sound_speed_m_s=board.sound_speed_m_s,
    )


def plate_table(spec: Any) -> Path:
    """The file with the table of ADR-0004's board, of the plate and the bridges that a
    ``bdsmcore.PianoSpec`` describes: in TABLES, computed and put there first if it is not there
    yet. One table serves every rate: its modes end at 21.6 kHz, as far as the engine asks for them
    at any (full_board.hpp)."""
    from bdsmtools.fem import board_table, mode_table

    recipe = full_board_recipe(spec)
    path = TABLES / recipe.file_name()
    if not path.exists():
        print(
            "bdsmrender: computing the full soundboard, once: about ten minutes and 14 GB of "
            f"memory ({path})",
            file=sys.stderr,
        )
        path.parent.mkdir(parents=True, exist_ok=True)
        mode_table.write(path, board_table.make_table(recipe))
    return path


def own_body_table(model: str) -> Path:
    """The file with the table of the own soundboard of a piano (ADR-0010), by its model's name: the
    one in TABLES that ``python -m bdsmtools.body.table`` would make of the model's numbers today,
    whole and with the air around it under an open lid. Raises SceneError, which says how to make
    one, if there is none."""
    from bdsmtools.body import table as body
    from bdsmtools.body.pianos import Piano

    numbers = Piano.read(model).numbers
    for path in sorted(TABLES.glob(f"board-{model}-*.bdsmt")):
        about = path.with_suffix(".json")
        recipe = json.loads(about.read_text())["recipe"] if about.exists() else {}
        # One of a tool or of numbers that have changed since is another board's.
        now = recipe.get("generator") == body.GENERATOR and recipe.get("piano") == numbers
        whole = now and recipe["up_to_hz"] >= body.BodyTableSpec.up_to_hz
        if whole and (recipe["air"] or {}).get("lid") == "open":
            return path
    raise SceneError(
        f"$.assembly.board.body: there is no table of the {model}'s own soundboard in {TABLES}. "
        "Computing one takes hours: python -m bdsmtools.body.table "
        f"{TABLES} {model} --slices FOLDER --air FOLDER (its --help says more). board.body "
        "'plate' plays a plate instead, whose table a render makes itself in ten minutes"
    )


def live_board_table(full_path: Path, spec: Any, body: str) -> Path:
    """The file with the live board's table (ADR-0012) of the full one in full_path: beside it, made
    from it and held against it first if it is not there yet, with the strings of a
    ``bdsmcore.PianoSpec``. Of the "plate", one that misses a limit is not written: SceneError names
    the limits. No live board of a piano's "own" body holds them all yet; the owner plays it as a
    first version (26 December 2026), so it is written, and the limits it misses are printed."""
    from bdsmtools.fem import live_board as live
    from bdsmtools.fem import mode_table

    full = mode_table.read(full_path)
    path = live.path_beside(full_path, full)
    if path.exists():
        return path
    print(f"bdsmrender: making the live board's table, once ({path})", file=sys.stderr)
    try:
        table = live.checked_table(full, piano=spec)
    except live.TooFar as missed:
        if body == "plate":
            raise SceneError(
                "$.assembly.board.model: the live board comes out too far from this scene's full "
                f"board (ADR-0012, section 9):\n{missed}"
            ) from None
        print(
            "bdsmrender: note: a first version of this live board. It misses these limits of "
            f"ADR-0012, section 9, each against the full board:\n{missed}",
            file=sys.stderr,
        )
        table = missed.table
    mode_table.write(path, table)
    return path


def computed_board(assembly: dict[str, Any], spec: Any, fs: int) -> Any:
    """The soundboard that a scene's piano assembly names, as a ``bdsmcore.FullBoard`` at sample
    rate fs [Hz]; None for the simple one, which the engine builds itself. spec: that assembly's
    ``bdsmcore.PianoSpec``."""
    import bdsmcore

    cfg = piano_config(assembly)
    model, body = cfg["board"]["model"], cfg["board"]["body"]
    if model == "standin":
        return None
    path = own_body_table(cfg["model"]) if body == "own" else plate_table(spec)
    if model == "live":
        path = live_board_table(path, spec, body)
    return bdsmcore.FullBoard(path.read_bytes(), float(fs))


def _events_by_frame(events: Sequence[SceneEvent], fs: int, frames: int) -> list[tuple[int, bytes]]:
    """(frame, MIDI message) of every event that falls in the render, in their order."""
    return [(frame, message(e)) for e in events if (frame := frame_index(e.time_s, fs)) < frames]


class _Progress:
    """How far a long render has come, on one line of stderr that it keeps writing over: a piece of
    two minutes takes seven or eight. Silent unless stderr is a terminal."""

    EVERY_S = 2.0  # wall-clock time between two updates, and before the first

    def __init__(self, duration_s: float) -> None:
        self._duration_s = duration_s
        self._started = self._shown = time.monotonic()
        self._width = 0  # of the line on the screen, to blank it

    def at(self, done_s: float) -> None:
        """done_s seconds of audio exist now."""
        now = time.monotonic()
        if now - self._shown < self.EVERY_S or not sys.stderr.isatty():
            return
        self._shown = now
        left_s = (now - self._started) * (self._duration_s / done_s - 1.0)
        text = f"bdsmrender: {done_s:.0f} of {self._duration_s:.0f} s, about {left_s:.0f} s to go"
        print(f"\r{text:<{self._width}}", end="", file=sys.stderr, flush=True)
        self._width = len(text)

    def end(self) -> None:
        if self._width:
            print(f"\r{'':<{self._width}}\r", end="", file=sys.stderr, flush=True)


def _books(piano: Any, audited_s: float) -> dict[str, np.ndarray]:
    """The energy books of a piano audited from its first sample to audited_s, as telemetry."""
    books = piano.books
    return {
        "audited_s": np.array(audited_s),
        "max_step_error": np.array(books.pop("max_step_error")),
        "books_stored": np.array(piano.energy),
        **{f"books_{name}": np.array(value) for name, value in books.items()},
    }


def render_piano(
    scene: dict[str, Any],
    events: Sequence[SceneEvent],
    fs: int,
    duration_s: float,
    channels: int,
    threads: int,
    audit_s: float = 0.0,
    limiter: bool = True,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Play events on the scene's piano for duration_s at fs [Hz]: (frames x channels) float64
    audio, after the safety limiter (one channel: the first mic), and telemetry. limiter False
    leaves the limiter to the caller, who changes the audio first (engine.limit_output).

    Should the piano go unstable, the stretch where its sound stopped being finite and all that
    follows are NaN, and the render ends there: the limiter alone would write silence.

    Telemetry, one value per stretch of STRETCH_S unless said otherwise: ``stretch_end_s`` [s];
    ``energy`` [J] stored in strings, board, hammers and FDN at its end; ``peak``, its largest
    sample. For the whole render, 0-d: ``solver_failures`` (contact solves that missed their
    tolerance: none is expected), ``limiter_over_knee`` (samples above -1 dBFS, which the limiter
    bends: 0 without it) and ``limiter_peak_in`` (the loudest sample before it).

    audit_s: check the energy balance of every step in the first audit_s seconds, rounded up to a
    stretch, which makes those take three times as long; the audio is the same. The telemetry then
    also has ``audited_s``, ``max_step_error`` (the worst step's error, relative) and ``books_*``,
    where the energy had gone [J] at the end of them (``bdsmcore.Piano.books``), with
    ``books_stored``, what the piano held.

    threads is taken for engine.py's interface: a piano steps on the calling thread for now, which
    is reported on stderr when more were asked for. Raises SceneError for a scene the engine
    cannot build a piano from."""
    import bdsmcore

    assembly = scene["assembly"]
    precision = assembly.get("precision", "double")
    piano_class = {"float": bdsmcore.PianoF, "double": bdsmcore.PianoD}[precision]
    try:
        spec = build_piano_spec(assembly, fs)
        board = computed_board(assembly, spec, fs)
        if board is not None and (piano_config(assembly).get("tuning") or {}).get("as_it_sounds"):
            bdsmcore.tune_on_board(spec, board)
        piano = piano_class(spec, board)
    except (ValueError, RuntimeError) as e:  # a field out of range, or init failed
        if isinstance(e, SceneError):
            raise
        raise SceneError(f"$.assembly: the piano cannot be built: {_why(e)}") from None
    if threads > 1:
        print(
            "bdsmrender: note: a piano renders on one thread for now (its step on several is a "
            "later one); the output is the same",
            file=sys.stderr,
        )
    mics = len(assembly.get("mics", ()))
    if mics > 2:
        print(
            f"bdsmrender: note: the first two of the scene's {mics} mics are heard, left and right",
            file=sys.stderr,
        )
    frames = round(duration_s * fs)
    stretch = max(1, round(STRETCH_S * fs))
    midi = _events_by_frame(events, fs, frames)
    out = np.zeros((frames, 2), dtype=np.float32)
    ends, energies, peaks = [], [], []
    audited: dict[str, np.ndarray] = {}
    progress = _Progress(duration_s)
    at = 0  # the next event
    for start in range(0, frames, stretch):
        n = min(stretch, frames - start)
        now = []
        while at < len(midi) and midi[at][0] < start + n:
            now.append((midi[at][0] - start, midi[at][1]))
            at += 1
        audit = start < audit_s * fs
        block = piano.render(n, now, audit=audit, limiter=limiter)["out"]
        if audit:  # the books hold only while every step since the start was audited
            audited = _books(piano, (start + n) / fs)
        out[start : start + n] = block.T
        ends.append((start + n) / fs)
        energies.append(piano.energy)
        peaks.append(float(np.max(np.abs(block))))
        progress.at((start + n) / fs)
        if not np.isfinite(block).all() or piano.limiter["nonfinite"] > 0:
            out[start:] = np.nan
            break
    progress.end()
    limited = piano.limiter
    telemetry = {
        "stretch_end_s": np.array(ends),
        "energy": np.array(energies),
        "peak": np.array(peaks),
        "solver_failures": np.array(piano.solver_failures),
        "limiter_over_knee": np.array(limited["over_knee"]),
        "limiter_peak_in": np.array(limited["peak_in"]),
        **audited,
    }
    audio = out.astype(np.float64)
    return (audio if channels == 2 else audio[:, :1]), telemetry
