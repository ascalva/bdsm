"""Synthetic MIDI files for the piano part of T19 (ADR-0002 9.6), seeded and deterministic.

    typical  30 s, about 8 notes/s over C2-C6 (36-84), velocities 40-90, keys held
             0.1-0.5 s, sustain (CC64) 1.5 s down and 0.5 s up, release velocity 64
    dense    10 s, sustain down throughout, 20 notes/s ff (112-127) across the keyboard
             (21-108) held 50-200 ms, plus a 10-note ff chord (two hands of 5 within an
             octave each) held 0.5 s at 1, 3, 5, 7 and 9 s; release velocity 64

    python -m bdsmtools.render.t19 --out DIR [--seed N] [--scenario typical|dense]

writes t19_<scenario>.mid. Everything is integer arithmetic on a 1920-ticks-per-second grid
(960 per quarter at 120 BPM: 25 samples per tick at 48 kHz) from a SplitMix64 stream, so a
seed gives the same bytes on every platform and Python version (Python's random module
promises a stable stream only for random()). A key held down is never struck again before
its note-off, so neither file restrikes; every note lies in 21-108. The tests regenerate the
committed copies (tests/python/data/) byte for byte.
"""

from __future__ import annotations

import argparse
import hashlib
from collections.abc import Callable, Sequence
from dataclasses import dataclass
from pathlib import Path

from .midi import CONTROL, NOTE_OFF, NOTE_ON, MidiEvent, write_midi

TICKS_PER_QUARTER = 960
TEMPO_US = 500_000  # 120 BPM
TICKS_PER_S = TICKS_PER_QUARTER * 1_000_000 // TEMPO_US  # 1920
DEFAULT_SEED = 19
SUSTAIN = 64
RELEASE_VELOCITY = 64
_MASK64 = (1 << 64) - 1


class SplitMix64:
    """Steele, Lea and Flood's SplitMix64 (the reference splitmix64.c), on Python ints."""

    def __init__(self, seed: int) -> None:
        self.state = seed & _MASK64

    def next(self) -> int:
        self.state = (self.state + 0x9E3779B97F4A7C15) & _MASK64
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & _MASK64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & _MASK64
        return z ^ (z >> 31)

    def below(self, n: int) -> int:
        """Uniform in 0..n-1, without bias (rejection of the incomplete top range)."""
        if n <= 0:
            raise ValueError(f"no integer below {n}")
        limit = (1 << 64) - (1 << 64) % n
        while True:
            x = self.next()
            if x < limit:
                return x % n

    def integer(self, lo: int, hi: int) -> int:
        """Uniform in lo..hi."""
        return lo + self.below(hi - lo + 1)

    def sample(self, items: Sequence[int], k: int) -> list[int]:
        """k distinct items in drawn order (a partial Fisher-Yates shuffle)."""
        pool = list(items)
        if not 0 <= k <= len(pool):
            raise ValueError(f"cannot draw {k} of {len(pool)} items")
        for i in range(k):
            j = i + self.below(len(pool) - i)
            pool[i], pool[j] = pool[j], pool[i]
        return pool[:k]


@dataclass(frozen=True)
class Note:
    on: int  # tick
    off: int
    key: int
    velocity: int


class _Keys:
    """Notes placed so far, and which keys are down at a tick."""

    def __init__(self) -> None:
        self.notes: list[Note] = []
        self.release: dict[int, int] = {}  # key -> tick of its latest note-off

    def free(self, tick: int, keys: Sequence[int]) -> list[int]:
        return [k for k in keys if self.release.get(k, -1) <= tick]

    def play(self, on: int, length: int, key: int, velocity: int) -> None:
        self.notes.append(Note(on, on + length, key, velocity))
        self.release[key] = on + length


def _run(
    rng: SplitMix64,
    keys: _Keys,
    tick: int,
    span: tuple[int, int],
    vel: tuple[int, int],
    length: tuple[int, int],
) -> None:
    """One note at tick: a free key in span, then its length and velocity."""
    free = keys.free(tick, range(span[0], span[1] + 1))
    if not free:
        raise RuntimeError(f"every key of {span} is down at tick {tick}")
    key = free[rng.below(len(free))]
    keys.play(tick, rng.integer(*length), key, rng.integer(*vel))


def typical(seed: int = DEFAULT_SEED) -> tuple[list[Note], list[tuple[int, int]]]:
    """The typical scenario: (notes, pedal events as (tick, CC64 value))."""
    rng = SplitMix64(seed)
    end = 30 * TICKS_PER_S
    keys = _Keys()
    longest = TICKS_PER_S // 2
    tick = 0
    while tick + longest <= end:
        _run(rng, keys, tick, (36, 84), (40, 90), (TICKS_PER_S // 10, longest))
        tick += rng.integer(TICKS_PER_S // 16, 3 * TICKS_PER_S // 16)  # 62.5-187.5 ms
    cycle, down = 2 * TICKS_PER_S, 3 * TICKS_PER_S // 2
    pedal = []
    for start in range(0, end, cycle):
        pedal += [(start, 127), (start + down, 0)]
    return keys.notes, pedal


def dense(seed: int = DEFAULT_SEED) -> tuple[list[Note], list[tuple[int, int]]]:
    """The dense scenario: (notes, pedal events as (tick, CC64 value))."""
    rng = SplitMix64(seed)
    end = 10 * TICKS_PER_S
    keys = _Keys()
    longest = TICKS_PER_S // 5  # 200 ms
    chord_ticks = [(2 * k + 1) * TICKS_PER_S for k in range(5)]
    tick = 0
    while tick + longest <= end:
        while chord_ticks and chord_ticks[0] <= tick:
            _chord(rng, keys, chord_ticks.pop(0))
        _run(rng, keys, tick, (21, 108), (112, 127), (TICKS_PER_S // 20, longest))
        tick += rng.integer(TICKS_PER_S // 40, 3 * TICKS_PER_S // 40)  # 25-75 ms
    for t in chord_ticks:
        _chord(rng, keys, t)
    return keys.notes, [(0, 127)]


def _chord(rng: SplitMix64, keys: _Keys, tick: int) -> None:
    """Ten keys at once, held 0.5 s: five in an octave of the left hand's range (21-63),
    five in an octave of the right hand's (60-108). A window with fewer than five free keys
    widens upward to its hand's top, then downward."""
    for lo_min, lo_max, top in ((21, 52, 63), (60, 97, 108)):
        lo = rng.integer(lo_min, lo_max)
        hi = lo + 11
        while len(keys.free(tick, range(lo, hi + 1))) < 5:
            if hi < top:
                hi += 1
            elif lo > 21:
                lo -= 1
            else:
                raise RuntimeError(f"no five free keys for a chord at tick {tick}")
        for key in rng.sample(keys.free(tick, range(lo, hi + 1)), 5):
            keys.play(tick, TICKS_PER_S // 2, key, rng.integer(112, 127))


SCENARIOS: dict[str, Callable[[int], tuple[list[Note], list[tuple[int, int]]]]] = {
    "typical": typical,
    "dense": dense,
}


def midi_events(notes: Sequence[Note], pedal: Sequence[tuple[int, int]]) -> list[MidiEvent]:
    """The scenario as MIDI events on channel 1 (times on the tick grid)."""
    out = [MidiEvent(t / TICKS_PER_S, CONTROL, 0, SUSTAIN, v) for t, v in pedal]
    for n in notes:
        out.append(MidiEvent(n.on / TICKS_PER_S, NOTE_ON, 0, n.key, n.velocity))
        out.append(MidiEvent(n.off / TICKS_PER_S, NOTE_OFF, 0, n.key, RELEASE_VELOCITY))
    return out


def write(scenario: str, path: str | Path, seed: int = DEFAULT_SEED) -> Path:
    """Write the scenario's file (format 0, 960 ticks per quarter, 120 BPM) and return it.
    write_midi orders events at one tick by kind: the pedal, then note-offs, then note-ons."""
    notes, pedal = SCENARIOS[scenario](seed)
    path = Path(path)
    write_midi(path, midi_events(notes, pedal), TICKS_PER_QUARTER, TEMPO_US)
    return path


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(
        prog="python -m bdsmtools.render.t19", description=__doc__.split("\n")[0]
    )
    p.add_argument("--out", type=Path, required=True, help="directory for t19_<scenario>.mid")
    p.add_argument("--seed", type=int, default=DEFAULT_SEED, help=f"default {DEFAULT_SEED}")
    p.add_argument("--scenario", choices=sorted(SCENARIOS), action="append", help="default: all")
    args = p.parse_args(argv)
    for name in args.scenario or SCENARIOS:
        path = write(name, args.out / f"t19_{name}.mid", args.seed)
        notes, _ = SCENARIOS[name](args.seed)
        span = max(n.off for n in notes) / TICKS_PER_S
        digest = hashlib.sha256(path.read_bytes()).hexdigest()[:16]
        print(
            f"{path}: {len(notes)} notes in {span:.2f} s, {path.stat().st_size} bytes, "
            f"sha256 {digest}"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
