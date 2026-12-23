# -- Render / Piano demo: the listening renders of the whole piano, with their numbers -------------
# OBJECT:    TAKES, the short MIDI performances the piano is judged by (single notes at three
#            velocities, a chord with pedal, fast repeated notes, the pedals, T19's two files, a
#            Bach prelude); main, which renders them and writes WAV, spectrogram, MIDI and INDEX.md.
# INVARIANT: a take's notes are a MIDI file, so any instrument can play it; every number in INDEX.md
#            is measured on the file it stands beside or was reported by the render that wrote it,
#            none is written by hand; each take's output gain stands beside its levels.
# ENFORCED:  test: tests/python/test_piano.py's "test_the_demo_takes_are_playable_midi" (each take's
#            events in order, on the keyboard, no key struck while it is down, every key released),
#            "test_the_heavy_board_is_the_default_one_times_three" and "test_a_take_is_measured_
#            from_its_files"; structural: INDEX.md is written from the .json files alone.
# SEE:       piano.py (render_piano); t19.py (the two seeded files); pmtools/analysis/features.py
#            (the measurements).
"""Listening renders of the whole piano: MIDI takes, their WAVs, spectrograms and numbers.

    uv run python -m pmtools.render.piano_demo --out artifacts/m3/piano [--only NAME] [--jobs 4]

A sound is judged by ear, but never by ear alone: each take's first AUDIT_S seconds are rendered
with the energy balance checked at every step, and its index entry says how loud it is, how hard the
output's limiter worked, and for single notes how their partials' pitch and decay compare with the
strings' own data. What can be heard is measured on the WAV file, so ``--measure-only`` does it
again without a render. The takes are chosen for what each one exposes:

- ``notes_pp``, ``notes_mf``, ``notes_ff``: ten notes from A0 to C8, one after another. The change
  of tone with velocity is the felt's; evenness across the range is the tables'.
- ``chord_pedal``: one wide chord, three times louder each time, left to ring under the pedal.
- ``repeated``: a key struck again and again while its strings still move, at 5, 9 and 13 a second.
- ``pedals``: one cadence dry, with the sustain pedal, and with sustain and una corda.
- ``t19_typical``, ``t19_dense``: the seeded random files the engine's load tests use (t19.py).
- ``bach_prelude``: J. S. Bach's Prelude in C major, BWV 846, written out here from the score's
  notes (a work of 1722, in the public domain): music, with every harmony caught in the pedal.
- ``bach_heavy_board``: the same performance with the soundboard's mass and stiffness three times
  what they are, so that it takes the strings' energy three times as slowly: what the placeholder
  board does to the sound, by comparison.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from collections.abc import Callable, Iterable
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

from pmtools.analysis import features as F
from pmtools.analysis.plots import save_spectrogram

from . import t19
from .midi import CONTROL, NOTE_OFF, NOTE_ON, MidiEvent, read_midi, write_midi
from .piano import build_piano_spec, render_piano
from .piano_scene import PLATE
from .scene import scene_events
from .wav import read_wav, write_wav

FS = 48000
SUSTAIN, UNA_CORDA = 64, 67  # the pedals' controllers
TAIL_S = 3.0  # after the last event, for the last notes to ring out in
LEVEL_DB = 0.0  # every take's output gain: the scene's default
AUDIT_S = 20.0  # how much of a take has its energy balance checked: it takes three times as long

# --------------------------------------------------------------------------- the takes


@dataclass(frozen=True)
class Take:
    """One performance: how its MIDI is made, what it is for, how long the render lasts after its
    last event, and the fields of the scene's piano it changes (none: the default piano)."""

    events: Callable[[], list[MidiEvent]]
    title: str
    listen_for: str
    tail_s: float = TAIL_S
    piano: dict[str, Any] = field(default_factory=dict)


def _note(t: float, key: int, velocity: int, length: float, release: int = 64) -> list[MidiEvent]:
    return [
        MidiEvent(t, NOTE_ON, 0, key, velocity),
        MidiEvent(t + length, NOTE_OFF, 0, key, release),
    ]


def _pedal(t: float, controller: int, down: bool, travel_s: float = 0.12) -> list[MidiEvent]:
    """A pedal's stroke from t on: eight values over travel_s, as a foot moves it. A jump from 0
    to 127 would land on the pedal's stop as fast as the engine lets a pedal move."""
    steps = 8
    values = [round(127 * k / steps) for k in range(1, steps + 1)]
    if not down:
        values = [127 - v for v in values]
    return [
        MidiEvent(t + travel_s * k / steps, CONTROL, 0, controller, v)
        for k, v in enumerate(values, 1)
    ]


NOTES = (21, 33, 45, 57, 60, 69, 81, 93, 105, 108)  # A0 A1 A2 A3 C4 A4 A5 A6 A7 C8
NOTE_NAMES = ("A0", "A1", "A2", "A3", "C4", "A4", "A5", "A6", "A7", "C8")
NOTE_EVERY_S = 4.0
NOTE_START_S = 0.1
NOTE_HELD_S = 3.4


def single_notes(velocity: int) -> list[MidiEvent]:
    ev: list[MidiEvent] = []
    for i, key in enumerate(NOTES):
        ev += _note(NOTE_START_S + i * NOTE_EVERY_S, key, velocity, NOTE_HELD_S)
    return ev


CHORD = (36, 43, 52, 55, 60, 64, 67, 72)  # C2 G2 E3 G3 C4 E4 G4 C5


def chord_pedal() -> list[MidiEvent]:
    ev: list[MidiEvent] = []
    for i, velocity in enumerate((45, 80, 112)):
        t = 0.1 + 7.0 * i
        ev += _pedal(t, SUSTAIN, True)
        for key in CHORD:
            ev += _note(t + 0.3, key, velocity, 0.6)
        ev += _pedal(t + 6.2, SUSTAIN, False)
    return ev


def repeated() -> list[MidiEvent]:
    """Bursts of 1.6 s on C2, C4 and C6 at 5, 9 and 13 strikes a second: the key goes down again
    half a period after it came up, sooner than its damper has stilled the strings."""
    ev: list[MidiEvent] = []
    t = 0.1
    for key in (36, 60, 84):
        for rate in (5, 9, 13):
            count = round(1.6 * rate)
            for k in range(count):
                ev += _note(t + k / rate, key, 60 + 40 * k // count, 0.5 / rate, 100)
            t += 1.6 + 0.6
    return ev


def pedals() -> list[MidiEvent]:
    """I-IV-V7-I in C, five voices, played dry, with the sustain pedal, and with both pedals."""
    cadence = (
        (48, 55, 64, 67, 72),
        (41, 53, 60, 65, 69),
        (43, 53, 59, 62, 67),
        (36, 52, 55, 60, 64),
    )
    ev: list[MidiEvent] = []
    for i, (sustain, soft) in enumerate(((False, False), (True, False), (True, True))):
        start = 0.1 + 7.0 * i
        if soft:
            ev += _pedal(start, UNA_CORDA, True)
        for k, chord in enumerate(cadence):
            t = start + 0.3 + 1.0 * k
            if sustain:  # legato: the dampers fall as the new chord sounds, and lift again
                if k > 0:
                    ev += _pedal(t - 0.02, SUSTAIN, False, 0.08)
                ev += _pedal(t + 0.12, SUSTAIN, True)
            for key in chord:
                ev += _note(t, key, 72 if key == chord[-1] else 62, 0.7 if k < 3 else 1.8)
        if sustain:
            ev += _pedal(start + 5.8, SUSTAIN, False)
        if soft:
            ev += _pedal(start + 6.2, UNA_CORDA, False)
    return ev


# BWV 846's prelude: bars 1 to 32 break one chord each, written low to high; the left hand holds
# the first two notes, the right hand plays the other three twice, and the half bar is repeated.
_BARS = (
    "C4 E4 G4 C5 E5|C4 D4 A4 D5 F5|B3 D4 G4 D5 F5|C4 E4 G4 C5 E5|"
    "C4 E4 A4 E5 A5|C4 D4 F#4 A4 D5|B3 D4 G4 D5 G5|B3 C4 E4 G4 C5|"
    "A3 C4 E4 G4 C5|D3 A3 D4 F#4 C5|G3 B3 D4 G4 B4|G3 Bb3 E4 G4 C#5|"
    "F3 A3 D4 A4 D5|F3 Ab3 D4 F4 B4|E3 G3 C4 G4 C5|E3 F3 A3 C4 F4|"
    "D3 F3 A3 C4 F4|G2 D3 G3 B3 F4|C3 E3 G3 C4 E4|C3 G3 Bb3 C4 E4|"
    "F2 F3 A3 C4 E4|F#2 C3 A3 C4 Eb4|Ab2 F3 B3 C4 D4|G2 F3 G3 B3 D4|"
    "G2 E3 G3 C4 E4|G2 D3 G3 C4 F4|G2 D3 G3 B3 F4|G2 Eb3 A3 C4 F#4|"
    "G2 E3 G3 C4 G4|G2 D3 G3 C4 F4|G2 D3 G3 B3 F4|C2 C3 G3 Bb3 E4"
).split("|")
# Bars 33 and 34: the left hand's two held notes, then the right hand's fourteen sixteenths.
_CODA = (
    ("C2 C3", "F3 A3 C4 F4 C4 A3 C4 A3 F3 A3 F3 D3 F3 D3"),
    ("C2 B2", "G4 B4 D5 F5 D5 B4 D5 B4 G4 B4 D4 F4 E4 D4"),
)
_LAST = "C2 C3 E4 G4 C5"
_STEPS = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
# How loud each bar is played (this performance's choice: the score has no dynamics).
_BAR_VELOCITY = (
    *(52, 54, 56, 54, 60, 58, 62, 56),
    *(54, 60, 58, 62, 60, 58, 56, 54),
    *(52, 54, 52, 56, 58, 62, 64, 60),
    *(58, 62, 66, 72, 76, 72, 68, 62),
)


def midi_note(name: str) -> int:
    """ "C4" is 60; "#" and "b" raise and lower by a semitone."""
    accidental = name.count("#") - name.count("b")
    return 12 * (int(name[-1]) + 1) + _STEPS[name[0]] + accidental


def bach_prelude(sixteenth_s: float = 0.205) -> list[MidiEvent]:
    """BWV 846, prelude, all 35 bars at 73 quarters a minute, slowing over the last two. The
    pedal is changed at every bar, where the harmony changes."""
    ev: list[MidiEvent] = []
    t = 0.2
    step = sixteenth_s

    def change_pedal(at: float) -> None:
        if at > 1.0:
            ev.extend(_pedal(at - 0.02, SUSTAIN, False, 0.09))
        ev.extend(_pedal(at + 0.11, SUSTAIN, True))

    for bar, loud in zip(_BARS, _BAR_VELOCITY, strict=True):
        low, second, *right = [midi_note(n) for n in bar.split()]
        change_pedal(t)
        for half in (0, 8):
            # The second half bar is an echo; the bass and the top note lead.
            v = loud - (3 if half else 0)
            ev += _note(t + half * step, low, v + 4, 7.8 * step)
            ev += _note(t + (half + 1) * step, second, v - 4, 6.8 * step)
            for k in range(6):
                v_right = v + (3 if k % 3 == 2 else -5)
                ev += _note(t + (half + 2 + k) * step, right[k % 3], v_right, 0.95 * step)
        t += 16 * step
    for (held, run), loud in zip(_CODA, (58, 54), strict=True):
        low, second = [midi_note(n) for n in held.split()]
        change_pedal(t)
        ev += _note(t, low, loud + 4, 15.5 * step)
        ev += _note(t + step, second, loud - 2, 14.5 * step)
        t += 2 * step
        for name in run.split():
            ev += _note(t, midi_note(name), loud - 4, 0.95 * step)
            t += step
            step *= 1.018  # the two bars slow down by 1.65 in all
    change_pedal(t)
    for k, name in enumerate(_LAST.split()):  # the last chord, rolled a little
        ev += _note(t + 0.03 * k, midi_note(name), 50, 4.5)
    ev += _pedal(t + 5.0, SUSTAIN, False, 0.3)
    return ev


HEAVIER = 3.0


def heavy_board() -> dict[str, Any]:
    """The default board with HEAVIER times the density and the moduli: the same modes at the same
    frequencies, each with HEAVIER times the mass, so the bridge moves that much less for a force.
    The output gain gives back the level this costs."""
    plate = PLATE.defaults()
    names = ("density_kg_m3", "youngs_x_pa", "youngs_y_pa", "shear_xy_pa", "crown_modulus_pa")
    return {
        "board": {"plate": {name: HEAVIER * plate[name] for name in names}},
        "output_gain_db": 20.0 * math.log10(HEAVIER),
    }


def _t19(scenario: str) -> Callable[[], list[MidiEvent]]:
    return lambda: sorted(t19.midi_events(*t19.SCENARIOS[scenario](t19.DEFAULT_SEED)))


TAKES: dict[str, Take] = {
    "notes_pp": Take(
        lambda: single_notes(30),
        "Ten notes from A0 to C8, velocity 30",
        "a soft, round attack; no note much louder or duller than its neighbors",
        1.0,
    ),
    "notes_mf": Take(
        lambda: single_notes(75), "The same ten notes, velocity 75", "as above, mezzo-forte", 1.0
    ),
    "notes_ff": Take(
        lambda: single_notes(120),
        "The same ten notes, velocity 120",
        "brighter, not only louder: the felt is stiffer the harder it is pressed",
        1.0,
    ),
    "chord_pedal": Take(
        chord_pedal,
        "C major over four octaves with the sustain pedal, velocities 45, 80 and 112",
        "a slow, even decay for 6 s, then the dampers when the pedal comes up",
    ),
    "repeated": Take(
        repeated,
        "C2, C4 and C6 repeated 5, 9 and 13 times a second, each burst getting louder",
        "every strike a little different, since the strings still move; no clicks",
    ),
    "pedals": Take(
        pedals,
        "One cadence three times: dry, with sustain, with sustain and una corda",
        "how fast the dampers stop the dry chords; the softer color of una corda",
    ),
    "t19_typical": Take(
        _t19("typical"),
        "The seeded test file 'typical': 8 random notes a second, velocity 40-90, pedal",
        "nothing musical: random notes; clicks or level jumps would be faults",
    ),
    "t19_dense": Take(
        _t19("dense"),
        "The seeded test file 'dense': 20 notes a second and ten-note chords, ff, pedal down",
        "the loudest load the engine is tested with",
    ),
    "bach_prelude": Take(
        bach_prelude,
        "J. S. Bach, Prelude in C major, BWV 846",
        "music in the middle of the keyboard: attack, ringing under the pedal, pedal noise",
    ),
    "bach_heavy_board": Take(
        bach_prelude,
        "The same Prelude on a board three times as heavy and as stiff, 9.5 dB more gain",
        "against bach_prelude: longer notes, a softer attack, purer pitch",
        piano=heavy_board(),
    ),
}

# --------------------------------------------------------------------------- the numbers

# A partial counts as found where its band holds this much more power than the bands beside it [dB]:
# of the ten notes' partials those one can hear stand out by 16 dB and more, those the hammer's
# knock covers by 9 at most (noise by 2); and where it sounds no farther than this from its string's
# own mode: the board pulls none by more than 14 cents (all measured on 2026-12-23).
FOUND_DB = 10.0
FOUND_CENTS = 50.0


def _db(x: float) -> float:
    return 20.0 * math.log10(x) if x > 0.0 else -math.inf


def _slope_db_per_s(x: np.ndarray, fs: int, t0: float, t1: float) -> float:
    """How fast x's level falls between t0 and t1 [dB/s]: a line through its RMS level [dB] in
    windows of 50 ms."""
    n = round(0.05 * fs)
    seg = x[round(t0 * fs) : round(t1 * fs)]
    count = len(seg) // n
    level = [_db(float(np.sqrt(np.mean(seg[k * n : (k + 1) * n] ** 2)))) for k in range(count)]
    return float(-np.polyfit(0.05 * np.arange(count), level, 1)[0])


def _stands_out_db(
    x: np.ndarray, fs: int, freq_hz: float, band_hz: float, t0: float, t1: float
) -> float:
    """How far the mean power within band_hz of freq_hz, between t0 and t1 [s], stands above that of
    the bands on both sides, out to three times as far [dB]."""
    segment = x[round(t0 * fs) : round(t1 * fs)]
    power = np.abs(np.fft.rfft(segment * np.hanning(len(segment)))) ** 2
    away = np.abs(np.fft.rfftfreq(len(segment), 1.0 / fs) - freq_hz)
    inside = float(np.mean(power[away <= band_hz]))
    beside = float(np.mean(power[(away > band_hz) & (away <= 3.0 * band_hz)]))
    return 0.5 * (_db(inside) - _db(beside))  # _db is of amplitudes, these are powers


def note_numbers(
    audio: np.ndarray, fs: int, spec: Any, note: int, onset_s: float
) -> dict[str, float | None]:
    """One note's numbers from a take's audio (frames x 2): its peak in the louder channel [dBFS];
    and of the two channels' mean, the spectral centroid of its first 0.5 s [Hz], how fast its level
    falls early and late [dB/s], and how far its strongest partial (of the first six) sounds from
    its strings' own modes, the middle of the unison [cents]: None when none of them is found, as
    where the hammer's knock covers a soft treble note (FOUND_DB)."""
    import pmcore

    x = audio.mean(axis=1)
    unison = spec.keys[note - 21].key.unison
    modes = [pmcore.piano_string(spec, note, u)["freq_hz"] for u in range(unison)]
    count = min(6, *(len(m) for m in modes))
    own = np.exp(np.mean([np.log(m[:count]) for m in modes], axis=0))
    own = own[own < 0.4 * fs]
    end = onset_s + NOTE_HELD_S
    # High notes are gone in half a second, low ones need seconds to separate their partials.
    last = min(end, onset_s + (3.2 if note < 84 else 0.8))
    # The band around a partial keeps out its neighbors, a fundamental away, and in the treble the
    # knock, which fills the space between them.
    band_hz = min(0.25 * float(own[0]), 40.0)
    best = 0.0
    cents: float | None = None
    for f in own:
        if _stands_out_db(x, fs, float(f), band_hz, onset_s + 0.05, last) < FOUND_DB:
            continue
        p = F.measure_partial(x, fs, float(f), band_hz, t0=onset_s + 0.05, t1=last)
        off = float(F.cents(p.freq_hz, float(f)))
        if p.amplitude > best and abs(off) < FOUND_CENTS:
            best, cents = p.amplitude, off
    late = onset_s + (1.0 if note < 84 else 0.3)
    return {
        "peak_dbfs": _db(float(np.max(np.abs(audio[round(onset_s * fs) : round(end * fs)])))),
        "centroid_hz": F.spectral_centroid(x, fs, onset_s, onset_s + 0.5),
        "early_db_per_s": _slope_db_per_s(x, fs, onset_s + 0.05, late),
        "late_db_per_s": _slope_db_per_s(x, fs, late, last),
        "cents": cents,
    }


def _assembly(name: str, level_db: float) -> dict[str, Any]:
    """The take's piano, at level_db above its own output gain."""
    assembly = {"type": "piano", **TAKES[name].piano}
    assembly["output_gain_db"] = level_db + assembly.get("output_gain_db", 0.0)
    return assembly


def render_take(
    name: str, out: Path, level_db: float = LEVEL_DB, audit_s: float = AUDIT_S, fs: int = FS
) -> dict[str, Any]:
    """Render one take into out: name.mid, .wav (24 bit), .png and .json, and return the numbers
    the .json holds. audit_s: how many of its seconds have their energy balance checked, > 0."""
    take = TAKES[name]
    write_midi(out / f"{name}.mid", take.events())
    midi = read_midi(out / f"{name}.mid")  # what pmrender --midi would play
    assembly = _assembly(name, level_db)
    scene = {"schema": "pm-scene/2", "name": name, "assembly": assembly}
    seconds = midi.duration_s + take.tail_s
    started = time.perf_counter()
    audio, tel = render_piano(scene, scene_events(scene, midi), fs, seconds, 2, 1, audit_s=audit_s)
    took = time.perf_counter() - started
    write_wav(out / f"{name}.wav", audio, fs, bits=24)
    save_spectrogram(
        out / f"{name}.png", audio.mean(axis=1), fs, title=take.title, max_freq_hz=10000.0
    )
    facts: dict[str, Any] = {
        "seconds": seconds,
        "notes": sum(e.kind == NOTE_ON for e in midi.events),
        "output_gain_db": assembly["output_gain_db"],
        "peak_before_limiter_dbfs": _db(float(tel["limiter_peak_in"])),
        "limited_samples": int(tel["limiter_over_knee"]),
        "solver_failures": int(tel["solver_failures"]),
        "audited_s": float(tel["audited_s"]),
        "worst_step_balance": float(tel["max_step_error"]),
        "books_error_j": abs(float(tel["books_stored"]) - float(tel["books_expected_energy"])),
        "books_thrown_j": float(tel["books_thrown"]),
        "stored_peak_j": float(np.max(tel["energy"])),
        "render_s": took,
    }
    (out / f"{name}.json").write_text(json.dumps(facts, indent=2) + "\n")
    return measure_take(name, out)


def measure_take(name: str, out: Path) -> dict[str, Any]:
    """Measure what can be heard on out's name.wav, put it into name.json beside what the render
    reported there, and return all of it."""
    path = out / f"{name}.json"
    numbers = json.loads(path.read_text())
    audio, fs = read_wav(out / f"{name}.wav")
    numbers["peak_dbfs"] = _db(float(np.max(np.abs(audio))))
    numbers["loudness_lufs"] = F.loudness_lufs(audio, fs)
    if name.startswith("notes_"):
        spec = build_piano_spec(_assembly(name, 0.0), fs)  # its strings: no level in them
        numbers["per_note"] = {
            label: note_numbers(audio, fs, spec, note, NOTE_START_S + i * NOTE_EVERY_S)
            for i, (label, note) in enumerate(zip(NOTE_NAMES, NOTES, strict=True))
        }
    path.write_text(json.dumps(numbers, indent=2) + "\n")
    return numbers


# --------------------------------------------------------------------------- the index


def write_index(out: Path, names: Iterable[str]) -> Path:
    """INDEX.md: what each take is, what to listen for, and its numbers, read from the .json files
    in out (so a run of one take keeps the others' rows)."""
    rows, per_note = [], []
    for name in names:
        path = out / f"{name}.json"
        if not path.exists():
            continue
        r = json.loads(path.read_text())
        take = TAKES[name]
        rows.append(
            f"| [{name}.wav]({name}.wav) | {take.title} | {take.listen_for} | {r['seconds']:.0f} | "
            f"{r['output_gain_db']:.1f} | {r['loudness_lufs']:.1f} | "
            f"{r['peak_before_limiter_dbfs']:.1f} | "
            f"{r['limited_samples']} | {r['solver_failures']} | {r['audited_s']:.0f} | "
            f"{r['worst_step_balance']:.1e} | {r['books_error_j']:.1e} of "
            f"{r['books_thrown_j']:.2f} |"
        )
        for label, n in r.get("per_note", {}).items():
            cents = "-" if n["cents"] is None else f"{n['cents']:+.2f}"
            per_note.append(
                f"| {name} | {label} | {n['peak_dbfs']:.1f} | {n['centroid_hz']:.0f} | "
                f"{n['early_db_per_s']:.1f} | {n['late_db_per_s']:.1f} | {cents} |"
            )
    text = [
        "# The whole piano: listening renders",
        "",
        "Written by `uv run python -m pmtools.render.piano_demo`. Each take has a `.mid` (what is",
        "played), a `.wav` (48 kHz, 24 bit, stereo: the two virtual mics), a `.png` (its",
        "spectrogram) and a `.json` (its numbers). Levels compare between takes of the same gain,",
        "the scene's `output_gain_db`.",
        "",
        "The last three columns say whether the model kept its energy in the seconds checked: the",
        "worst step's error, as a share of the energy in play, and how far the stored energy ends",
        "from the books of what came and went, beside what the hammers brought. Both should be",
        "rounding: about 1e-15 and 1e-13 J in double.",
        "",
        "| File | What | Listen for | s | Gain dB | LUFS | Peak dBFS before the limiter | "
        "Samples limited | Failed contact solves | s checked | Worst step | Books [J] |",
        "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |",
        *rows,
    ]
    if per_note:
        text += [
            "",
            "## Single notes",
            "",
            "The peak is the louder channel's; the rest is measured on the mean of both. Peak and",
            "centroid (the spectrum's mean frequency over the first 0.5 s) grow with velocity",
            "where the felt works. Decay is the fall of the note's level, early (the first second;",
            "0.3 s above C6) and after. Cents: how far the note's strongest partial sounds from",
            "that partial of its strings alone, their bridge ends held still (the middle of a",
            "unison). The fit weighs each moment by its loudness, so it tells the first, loud part",
            "of a note whose pitch settles as it decays. A dash: none of the first six partials",
            f"stands {FOUND_DB:g} dB out of the hammer's knock.",
            "",
            "| Take | Note | Peak dBFS | Centroid Hz | Decay early dB/s | late dB/s | Cents |",
            "| --- | --- | --- | --- | --- | --- | --- |",
            *per_note,
        ]
    path = out / "INDEX.md"
    path.write_text("\n".join(text) + "\n")
    return path


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(
        prog="python -m pmtools.render.piano_demo", description=__doc__.splitlines()[0]
    )
    p.add_argument("--out", type=Path, default=Path("artifacts/m3/piano"))
    p.add_argument("--only", action="append", choices=sorted(TAKES), help="default: every take")
    p.add_argument("--jobs", type=int, default=1, help="takes rendered at once, each on one core")
    p.add_argument(
        "--level-db",
        type=float,
        default=LEVEL_DB,
        help=f"output gain of every take [dB] (default {LEVEL_DB:g})",
    )
    p.add_argument(
        "--audit-s",
        type=float,
        default=AUDIT_S,
        help=f"seconds of each take with the energy balance checked, > 0 (default {AUDIT_S:g})",
    )
    p.add_argument(
        "--measure-only",
        action="store_true",
        help="render nothing: measure the takes in --out again and write INDEX.md",
    )
    args = p.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    if args.measure_only:
        for name in args.only or [n for n in TAKES if (args.out / f"{n}.json").exists()]:
            measure_take(name, args.out)
        print(write_index(args.out, TAKES))
        return 0
    names = args.only or list(TAKES)
    with ProcessPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        jobs = {
            n: pool.submit(render_take, n, args.out, args.level_db, args.audit_s) for n in names
        }
        for name, job in jobs.items():
            r = job.result()
            print(
                f"{name}: {r['seconds']:.1f} s, {r['loudness_lufs']:.1f} LUFS, peak "
                f"{r['peak_before_limiter_dbfs']:.1f} dBFS, worst step "
                f"{r['worst_step_balance']:.1e}, {r['solver_failures']} failed solves, "
                f"rendered in {r['render_s']:.0f} s",
                file=sys.stderr,
            )
    print(write_index(args.out, TAKES))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
