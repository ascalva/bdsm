# -- Render / Command line: bdsmrender, a scene and a MIDI file in, a WAV file out -----------------
# OBJECT:    the options, how long a render lasts, the files that it writes, and what the command
#            says when something is wrong.
# INVARIANT: the same scene and the same options give the same files, at every number of threads; a
#            usage error or a render that is not finite creates and changes no file, and a write
#            that fails leaves the files that were there.
# ENFORCED:  test: tests/python/test_render.py, tests/python/test_piano.py.
# SEE:       scene.py (the scene file), engine.py and piano.py (who renders), wav.py (the file);
#            DESIGN.md, "HQ mode"; ADR-0012 section 8 (--board).
"""``bdsmrender``: render a scene (plus optional MIDI) to a WAV file.

    bdsmrender scene.json --midi in.mid --out out.wav --fs 48000 [--hq]

A piano scene plays the file on all 88 keys with its pedals, slower than real time: a minute of
music takes about four on one core (piano.py). ``--threads N`` lets the engine share the render's
work among N threads; the files are the same to the bit at every N (ADR-0003 9.1). One thread is the
default: a single key has too little work per sample for others to gain on, and the piano's step
does not run on several yet. ``--board MODEL`` plays a piano scene on another soundboard than the
one it names: "standin", the simple one, "live" or "full" (ADR-0012).

``--hq`` renders at twice the sample rate and decimates the audio (DESIGN.md "HQ mode");
a string_key's telemetry stays at the internal rate, which the .npz records as ``fs`` (a
piano's has one value per tenth of a second). A string_key scene plays one key, its
``assembly.note``: events for other notes, scripted or from ``--midi``, are dropped and reported
on stderr.

Exit status: 0 on success; 2 for a usage error (bad arguments, an output path that cannot
be written, a scene or MIDI file that cannot be read, is not valid, or has a value the
engine rejects); 1 when the render is not finite (a NaN or inf sample). With a usage error
or a non-finite render, no output file is created or changed.

Outputs are written to new temporary files next to their destinations and renamed over them
only once every output has been written, so a write that fails (a full disk) leaves no
partial file and keeps the files that were there. A symbolic link is followed: the link
stays and the file it points to is replaced. A device or a pipe, such as ``--out
/dev/null``, is written in place and never removed.
"""

from __future__ import annotations

import argparse
import contextlib
import errno
import math
import os
import secrets
import stat
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .midi import MidiError, read_midi
from .piano_scene import BOARD_MODELS
from .scene import (
    FS_RANGE_HZ,
    NOTE_RANGE,
    SceneError,
    SceneEvent,
    frame_index,
    load_scene,
    scene_events,
)
from .wav import write_wav

# A strike at one of the last LATE_FRAMES frames cannot reach the strings before the end:
# the hammer starts two samples of travel away (StringKey::strike).
LATE_FRAMES = 2

_F32_MAX = float(np.finfo(np.float32).max)  # the largest sample a float32 WAV can hold

MAX_THREADS = 64  # the most threads a render may use: bdsmcore.MAX_THREADS (a test compares them)


class NonFiniteRenderError(RuntimeError):
    """The render holds a NaN or inf sample: the key went unstable, and no WAV of it is
    worth writing."""


def check_finite(audio: np.ndarray, fs: int) -> None:
    """Raise NonFiniteRenderError when audio (frames x channels at fs) holds a NaN, an inf
    or a value past the float32 range (inf once written), naming the first such frame."""
    bad = ~(np.abs(audio) <= _F32_MAX).all(axis=1)  # NaN fails the comparison too
    if bad.any():
        first = int(np.argmax(bad))
        raise NonFiniteRenderError(
            f"the render is not finite: {int(bad.sum())} of {audio.shape[0]} frames at "
            f"{fs} Hz hold a NaN or inf sample, the first at {first / fs:.6g} s. A scene "
            "value far outside its physical range can make the key unstable"
        )


def _seconds(text: str) -> float:
    """--duration: a finite number of seconds > 0."""
    try:
        value = float(text)
    except ValueError:
        value = math.nan
    if not (math.isfinite(value) and value > 0.0):
        raise argparse.ArgumentTypeError(f"must be a finite number of seconds > 0, got {text!r}")
    return value


def _threads(text: str) -> int:
    """--threads: an integer in 1..MAX_THREADS."""
    try:
        value = int(text)
    except ValueError:
        value = 0
    if not 1 <= value <= MAX_THREADS:
        raise argparse.ArgumentTypeError(f"must be an integer in 1..{MAX_THREADS}, got {text!r}")
    return value


def build_parser() -> argparse.ArgumentParser:
    """The options that the overview describes, with their help."""
    p = argparse.ArgumentParser(prog="bdsmrender", description=__doc__.splitlines()[0])
    p.add_argument("scene", type=Path, help="scene JSON file")
    p.add_argument(
        "--midi",
        type=Path,
        default=None,
        help="Standard MIDI File with notes and control changes; the render lasts at least "
        "to its last event plus the scene's tail_s. A string_key scene plays only its "
        "assembly.note: notes for other keys are dropped and reported on stderr "
        "(scenes/string_key_c4_midi.json is a C4 key with no scripted strike of its own), "
        "and it has no pedals, so control changes do nothing. A piano plays notes 21-108",
    )
    p.add_argument("--out", type=Path, required=True, help="output WAV path")
    p.add_argument(
        "--board",
        choices=BOARD_MODELS,
        default=None,
        help="a piano's soundboard, instead of the one that the scene names (its board.model)",
    )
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
        "--threads",
        type=_threads,
        default=1,
        metavar="N",
        help=f"threads that share the render's work, 1..{MAX_THREADS} (default: 1); the output is "
        "the same at every count. A single key renders slower on more than 1: it has too little "
        "work a sample to share. A piano renders on 1 whatever N says, for now. Batch renders in "
        "several processes should keep to 1 each",
    )
    p.add_argument(
        "--telemetry",
        type=Path,
        default=None,
        help="write telemetry to this .npz (.npz is appended when missing): a string_key's sampled "
        "at the internal rate (2x fs with --hq), a piano's once in a tenth of a second; the file's "
        "'fs' is the internal rate",
    )
    p.add_argument(
        "--spectrogram",
        type=Path,
        default=None,
        help="write a spectrogram PNG (.png is appended when there is no extension; another "
        "extension matplotlib writes, such as .pdf, picks that format)",
    )
    return p


def render_scene(
    scene: dict,
    midi_path: Path | None,
    fs: int,
    hq: bool = False,
    duration_s: float | None = None,
    threads: int = 1,
) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """Render to (frames x channels) float64 audio at fs and a telemetry dict.

    Length: ``duration_s`` when given (``--duration``); else the scene's render.duration_s,
    extended to the last MIDI event + tail_s when there is MIDI; else the last event +
    tail_s. Events in the last two frames or later cannot sound (a strike needs three
    samples to reach the strings), and are reported on stderr, as are strikes and note-ons
    for other notes than a string_key scene's assembly.note, which it does not play.

    A string_key's telemetry is sampled at the internal rate (2 fs with hq), stored as
    ``telemetry["fs"]`` (a 0-d integer array) so a saved .npz says how to read it; a piano's
    holds the times of its own values (render_piano).

    threads (``--threads``): the threads the engine shares the work among; the result is the
    same at every count.

    Raises SceneError for a scene value the engine rejects, MidiError for a bad MIDI file,
    OSError for one that cannot be read, and NonFiniteRenderError when the render holds a
    NaN or inf sample.
    """
    from . import engine

    midi = read_midi(midi_path) if midi_path is not None else None
    events = scene_events(scene, midi)
    if scene["assembly"]["type"] != "piano":
        # No pedals: a MIDI file's control changes do nothing here, and neither set the
        # render's length nor count as late events, as before scene_events passed them on.
        events = [e for e in events if e.kind != "control"]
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
    # With --hq the limiter waits for the decimation, whose filter overshoots what it had bent.
    audio, telemetry = engine.render(
        scene, events, internal_fs, duration_s, channels, threads, limiter=not hq
    )
    check_finite(audio, internal_fs)  # before filtfilt, which smears a NaN over the take
    _warn_late_events(events, internal_fs, duration_s)  # after render() checked the length
    _warn_unplayed_notes(scene, events)
    if hq:
        audio = engine.decimate_by_two(audio)
        check_finite(audio, fs)  # the filter's gain may still push a huge sample past float32
        audio = engine.limit_output(scene, audio, telemetry)
    telemetry["fs"] = np.array(internal_fs)
    return audio, telemetry


def _warn_late_events(events: Sequence[SceneEvent], fs: int, duration_s: float) -> None:
    """Report events the renderer would apply in the last LATE_FRAMES frames or later,
    where a strike cannot reach the strings before the render ends."""
    frames = frame_index(duration_s, fs)
    late = [e for e in events if frame_index(e.time_s, fs) >= frames - LATE_FRAMES]
    if late:
        print(
            f"bdsmrender: warning: {len(late)} event(s) in the last {LATE_FRAMES} samples or "
            f"later are dropped (the render ends at {duration_s:.3f} s, the last event is at "
            f"{late[-1].time_s:.3f} s); raise render.duration_s or --duration",
            file=sys.stderr,
        )


def _warn_unplayed_notes(scene: dict, events: Sequence[SceneEvent]) -> None:
    """Report the strikes and note-ons for other keys than the scene's: a string_key scene
    plays only its assembly.note, and bdsmrender --midi dropped every other note of
    a file without a word. A piano ignores the notes outside its keys, 21-108 (B25)."""
    from . import engine

    dropped = engine.unplayed_notes(scene, events)
    if dropped and scene["assembly"]["type"] == "piano":
        notes = ", ".join(str(n) for n in sorted({e.note for e in dropped}))
        print(
            f"bdsmrender: warning: {len(dropped)} note(s) outside the keyboard are ignored "
            f"(notes {notes}): a piano plays notes {NOTE_RANGE[0]}-{NOTE_RANGE[1]}",
            file=sys.stderr,
        )
    elif dropped:
        notes = ", ".join(str(n) for n in sorted({e.note for e in dropped}))
        print(
            f"bdsmrender: warning: {len(dropped)} note(s) for keys other than note "
            f"{scene['assembly']['note']} are dropped (notes {notes}): a string_key scene "
            "plays only its assembly.note",
            file=sys.stderr,
        )


# --------------------------------------------------------------------------- output files


@dataclass(frozen=True)
class Output:
    """A file bdsmrender writes."""

    option: str  # the option that names it
    path: Path  # the file as named, with the .npz or .png its writer adds
    dest: Path  # where it lands: path with symbolic links resolved, or path for a device
    in_place: bool  # a device or a pipe (/dev/null): written directly, never replaced


def _telemetry_file(path: Path) -> Path:
    """The file np.savez_compressed writes for path: it appends .npz when path lacks it."""
    return path if str(path).endswith(".npz") else Path(f"{path}.npz")


def _spectrogram_file(path: Path) -> Path:
    """The file the spectrogram goes to: path, or path.png when path has no extension (the
    name matplotlib's savefig gives a PNG)."""
    return path if os.path.splitext(path)[1][1:] else Path(str(path).rstrip(".") + ".png")


def _destination(path: Path) -> tuple[Path, bool] | str:
    """Where bdsmrender writes the file path and whether it writes it in place, or why it
    cannot write it.

    A file is written as a new file in its destination's directory and renamed over the
    destination, so that directory (or, when it is missing, its nearest existing ancestor:
    missing directories are created) must let this process create files. A symbolic link is
    followed, so the link stays and the file it points to is replaced; a broken one is
    refused. A device or a pipe, such as /dev/null, is written in place. os.path's checks
    are used throughout: they treat a path they may not stat as missing on every Python,
    where pathlib's raised PermissionError before 3.14."""
    if "\0" in str(path):
        return "the path holds a NUL character"
    try:
        for p in (path, *path.parents):
            if os.path.islink(p) and not os.path.exists(p):
                return f"{p} is a broken symbolic link"
        if os.path.isdir(path):
            return "it is a directory"
        if os.path.exists(path):
            if not os.access(path, os.W_OK):
                return "permission denied"
            if not os.path.isfile(path):  # a device or a pipe
                return path, True
        dest = Path(os.path.realpath(path))
        parent = dest.parent
        while not os.path.exists(parent) and parent != parent.parent:
            parent = parent.parent
        if not os.path.isdir(parent):
            return f"{parent} is not a directory"
        if not os.access(parent, os.W_OK | os.X_OK):
            return f"permission denied in {parent}"
    except (OSError, ValueError) as e:  # ValueError: a name the file system cannot encode
        return str(e)
    return dest, False


def _same_file(a: Path, b: Path) -> bool:
    """a and b are one file: one path once symbolic links are resolved, two names in one
    directory that differ only in letter case (one file on macOS and Windows), or two names
    of an existing file (a hard link)."""
    ra, rb = Path(os.path.realpath(a)), Path(os.path.realpath(b))
    if ra == rb or (ra.parent == rb.parent and ra.name.casefold() == rb.name.casefold()):
        return True
    try:
        return os.path.samefile(a, b)
    except OSError:  # one of them does not exist yet
        return False


# Formats matplotlib writes only with a program it does not ship.
_NEEDS_A_PROGRAM = {"pgf": "a TeX installation"}


def _spectrogram_format_error(path: Path) -> str | None:
    """Why bdsmrender cannot save a figure as path: an extension matplotlib has no writer
    for, or one whose writer needs an outside program (pgf runs xelatex, which stock CI
    runners lack: it failed after the WAV was written)."""
    from matplotlib.backend_bases import FigureCanvasBase

    formats = sorted(set(FigureCanvasBase.get_supported_filetypes()) - set(_NEEDS_A_PROGRAM))
    ext = os.path.splitext(path)[1][1:].lower()
    if ext in formats:
        return None
    if ext in _NEEDS_A_PROGRAM:
        return f"'.{ext}' needs {_NEEDS_A_PROGRAM[ext]} (bdsmrender writes {', '.join(formats)})"
    return f"no image format '.{ext}' (bdsmrender writes {', '.join(formats)})"


def _check_outputs(parser: argparse.ArgumentParser, args: argparse.Namespace) -> list[Output]:
    """The file each output option writes. One that cannot be written is a usage error
    (exit 2) here, before the render: an --out that named a directory, or a --telemetry in
    a read-only directory, used to end in a traceback after the render, with the WAV
    already written. So are two outputs that are one file (--out x.npz --telemetry x): the
    second replaced the first, and bdsmrender named the telemetry as its WAV."""
    named = [("--out", args.out)]
    if args.telemetry is not None:
        named.append(("--telemetry", _telemetry_file(args.telemetry)))
    if args.spectrogram is not None:
        named.append(("--spectrogram", _spectrogram_file(args.spectrogram)))
    outputs: list[Output] = []
    for option, path in named:
        plan = _destination(path)
        if isinstance(plan, str):
            parser.error(f"argument {option}: cannot write {path}: {plan}")
        if option == "--spectrogram" and (reason := _spectrogram_format_error(path)):
            parser.error(f"argument {option}: cannot write {path}: {reason}")
        dest, in_place = plan
        for other in outputs:
            if _same_file(dest, other.dest):
                parser.error(
                    f"argument {option}: cannot write {path}: it is the file {other.option} "
                    f"writes ({other.path})"
                )
        outputs.append(Output(option, path, dest, in_place))
    return outputs


def _make_dirs(directory: Path, made: list[Path]) -> None:
    """Create directory and its missing parents, appending each one made to made."""
    missing = []
    while not os.path.lexists(directory) and directory != directory.parent:
        missing.append(directory)
        directory = directory.parent
    for d in reversed(missing):
        os.mkdir(d)
        made.append(d)


def _new_temp(dest: Path, temps: list[Path], made: list[Path]) -> Path:
    """Create an empty file next to dest, with dest's mode when dest exists (else the mode
    a new file gets), and append it to temps. The missing directories created on the way
    are appended to made. Both are this run's own, the only paths it may remove."""
    _make_dirs(dest.parent, made)
    for _ in range(100):
        temp = dest.parent / f".{dest.name[:32]}.{secrets.token_hex(6)}.bdsmrender-tmp"
        try:
            os.close(os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o666))
        except FileExistsError:
            continue
        temps.append(temp)
        if os.path.isfile(dest):
            os.chmod(temp, stat.S_IMODE(os.stat(dest).st_mode))
        return temp
    raise FileExistsError(f"no free temporary file name in {dest.parent}")


def _check_replaceable(dest: Path) -> None:
    """Raise OSError unless a file in dest's directory can still be renamed over dest. A
    render takes long enough for dest to turn into a directory, or for its directory to
    turn read-only, after _check_outputs; checking every output before the first rename
    keeps the outputs renamed before a failing one from staying in place."""
    if os.path.isdir(dest):
        raise IsADirectoryError(errno.EISDIR, "it is now a directory", str(dest))
    if not os.access(dest.parent, os.W_OK | os.X_OK):
        raise PermissionError(errno.EACCES, f"permission denied in {dest.parent}", str(dest))


def _write(
    out: Output,
    target: Path,
    scene: dict,
    audio: np.ndarray,
    telemetry: dict[str, np.ndarray],
    fs: int,
    bits: int,
) -> None:
    """Write out's content to target: its temporary file, or out.path for a device."""
    if out.option == "--out":
        write_wav(target, audio, fs, bits=bits)
    elif out.option == "--telemetry":
        with open(target, "wb") as f:  # a file object: numpy appends .npz to a name
            np.savez_compressed(f, **telemetry)
    else:
        from bdsmtools.analysis.plots import save_spectrogram

        image_format = os.path.splitext(out.path)[1][1:].lower()
        save_spectrogram(
            target, audio.mean(axis=1), fs, title=scene["name"], image_format=image_format
        )


def _write_outputs(
    parser: argparse.ArgumentParser,
    outputs: list[Output],
    scene: dict,
    audio: np.ndarray,
    telemetry: dict[str, np.ndarray],
    fs: int,
    bits: int,
) -> None:
    """Write the outputs _check_outputs planned, changing no output file unless all of
    them can be written.

    Each file goes to a new temporary file next to its destination; devices and pipes are
    written in place after those; then, once every destination is checked again, the
    temporary files are renamed over their destinations. If a write fails (a full disk, a
    path changed since the check), or the spectrogram writer raises anything at all, the
    temporary files and the directories this run made are removed and bdsmrender exits 2.
    Only a rename that fails after that last check can leave the outputs renamed before it
    in place, and a temporary file in a directory that turned read-only cannot be removed;
    the message names both. The old backstop unlinked every output already written
    instead: the user's file, the symbolic link --out named, /dev/null; and it left the
    failing output's partial file."""
    temps: list[Path] = []
    made: list[Path] = []
    renamed: list[Output] = []
    current = outputs[0]
    try:
        files = [out for out in outputs if not out.in_place]
        for current in files:
            _write(current, _new_temp(current.dest, temps, made), scene, audio, telemetry, fs, bits)
        for current in outputs:
            if current.in_place:
                _write(current, current.path, scene, audio, telemetry, fs, bits)
        for current in files:
            _check_replaceable(current.dest)
        for current, temp in zip(files, list(temps), strict=True):
            os.replace(temp, current.dest)
            temps.remove(temp)
            renamed.append(current)
    except BaseException as e:
        left = []
        for temp in temps:
            try:
                os.unlink(temp)
            except FileNotFoundError:
                pass
            except OSError:  # its directory turned read-only
                left.append(temp)
        for d in reversed(made):  # only the empty ones go: an output renamed into one stays
            with contextlib.suppress(OSError):
                os.rmdir(d)
        spectrogram_error = isinstance(e, Exception) and current.option == "--spectrogram"
        if not (isinstance(e, OSError) or spectrogram_error):
            raise
        reason = str(e) if isinstance(e, OSError) else f"{type(e).__name__}: {e}"
        kept = "".join(f"; {out.path} was written" for out in renamed)
        kept += "".join(f"; {temp} could not be removed" for temp in left)
        parser.error(f"argument {current.option}: cannot write {current.path}: {reason}{kept}")


def main(argv: list[str] | None = None) -> int:
    """The command; returns its exit status, or ends the process with it on an error (overview)."""
    parser = build_parser()
    args = parser.parse_args(argv)
    outputs = _check_outputs(parser, args)
    try:
        scene = load_scene(args.scene)
    except (SceneError, OSError) as e:
        parser.error(f"{args.scene}: {e}")
    if args.board is not None:
        if scene["assembly"]["type"] != "piano":
            parser.error("--board: only a piano's scene has a soundboard to choose")
        scene["assembly"].setdefault("board", {})["model"] = args.board
    fs = args.fs if args.fs is not None else int(scene.get("render", {}).get("fs", 48000))
    if not FS_RANGE_HZ[0] <= fs <= FS_RANGE_HZ[1]:
        parser.error(f"--fs must be {FS_RANGE_HZ[0]}..{FS_RANGE_HZ[1]} Hz, got {fs}")
    try:
        audio, telemetry = render_scene(
            scene, args.midi, fs, hq=args.hq, duration_s=args.duration, threads=args.threads
        )
    except SceneError as e:
        parser.error(f"{args.scene}: {e}")
    except (MidiError, OSError) as e:  # only the MIDI file is read while rendering
        parser.error(f"--midi: {e}")
    except NonFiniteRenderError as e:  # not a usage error: exit 1, and write nothing
        parser.exit(1, f"{parser.prog}: error: {e}. Nothing was written.\n")
    _write_outputs(parser, outputs, scene, audio, telemetry, fs, args.bits)
    peak = float(np.max(np.abs(audio))) if audio.size else 0.0
    peak_db = 20 * np.log10(peak) if peak > 0 else float("-inf")
    print(
        f"bdsmrender: {args.out} ({audio.shape[0] / fs:.2f} s, {audio.shape[1]} ch, "
        f"{fs} Hz, peak {peak_db:.1f} dBFS)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
