"""The synthetic T19 MIDI files (ADR-0002 9.6): deterministic, byte for byte, and what the
ADR names (rates, ranges, pedal, chords), read back through the render path."""

from __future__ import annotations

from collections import Counter
from pathlib import Path

import pytest

from bdsmtools.render import keyboard, midi, t19
from bdsmtools.render.scene import scene_events

DATA = Path(__file__).resolve().parent / "data"
PIANO = {"schema": "bdsm-scene/2", "name": "p", "assembly": {"type": "piano"}}


def test_splitmix64_is_the_reference_generator() -> None:
    """The first outputs of splitmix64.c from state 0 (Vigna's reference implementation)."""
    rng = t19.SplitMix64(0)
    assert [rng.next() for _ in range(3)] == [
        0xE220A8397B1DCDAF,
        0x6E789E6AA1B965F4,
        0x06C45D188009454F,
    ]


def test_draws_stay_in_range_and_samples_are_distinct() -> None:
    rng = t19.SplitMix64(5)
    draws = [rng.integer(3, 7) for _ in range(2000)]
    assert set(draws) == {3, 4, 5, 6, 7}
    assert max(Counter(draws).values()) < 1.25 * min(Counter(draws).values())
    picked = rng.sample(range(10), 10)
    assert sorted(picked) == list(range(10))
    with pytest.raises(ValueError):
        rng.sample(range(3), 4)
    with pytest.raises(ValueError):
        rng.below(0)


@pytest.mark.parametrize("name", sorted(t19.SCENARIOS))
def test_regenerating_gives_the_committed_files_byte_for_byte(tmp_path: Path, name: str) -> None:
    """The committed files (tests/python/data, about 2 KB each) are the generator's output
    for the default seed; a change to the generator or the MIDI writer shows here."""
    first = t19.write(name, tmp_path / "a.mid").read_bytes()
    again = t19.write(name, tmp_path / "b.mid").read_bytes()
    assert first == again == (DATA / f"t19_{name}.mid").read_bytes()
    assert t19.write(name, tmp_path / "c.mid", seed=20).read_bytes() != first


def _played(name: str):
    """The committed file read back: its scene events and the keyboard's reading of them."""
    events = scene_events(PIANO, midi.read_midi(DATA / f"t19_{name}.mid"))
    return events, keyboard.resolve(events)


def _common(events, kb) -> None:
    """Both files: every note plays (21-108), none restrikes a key down, every key is
    released at release velocity 64 by the end, and every event sits on the tick grid."""
    r = kb.report
    assert not r.ignored_notes and r.restrikes == 0 and r.releases_of_keys_up == 0
    assert r.keys_down_at_end == () and r.key_downs == r.releases
    assert {e.velocity for e in events if e.kind == "note_off"} == {t19.RELEASE_VELOCITY}
    for e in events:
        ticks = e.time_s * t19.TICKS_PER_S
        assert abs(ticks - round(ticks)) < 1e-6


def test_typical() -> None:
    """30 s, about 8 notes/s over C2-C6, velocities 40-90, sustain 1.5 s down and 0.5 s up."""
    events, kb = _played("typical")
    _common(events, kb)
    ons = [e for e in events if e.kind == "note_on"]
    assert 7.5 <= len(ons) / 30.0 <= 8.5
    assert {e.note for e in ons} <= set(range(36, 85)) and len({e.note for e in ons}) > 40
    assert min(e.velocity for e in ons) == 40 and max(e.velocity for e in ons) == 90
    assert max(e.time_s for e in events) <= 30.0
    assert max(Counter(e.time_s for e in ons).values()) == 1  # single notes
    pedal = [(e.time_s, e.controller, e.value) for e in events if e.kind == "control"]
    assert pedal == [(t, 64, v) for k in range(15) for t, v in ((2.0 * k, 127), (2.0 * k + 1.5, 0))]
    held = _held_s(events)
    assert min(held) >= 0.1 and max(held) <= 0.5


def test_dense() -> None:
    """10 s with the sustain pedal down, 20 notes/s ff across the keyboard and a 10-note ff
    chord every 2 s."""
    events, kb = _played("dense")
    _common(events, kb)
    ons = [e for e in events if e.kind == "note_on"]
    assert {e.velocity for e in ons} <= set(range(112, 128))
    assert min(e.note for e in ons) <= 24 and max(e.note for e in ons) >= 105
    assert [(e.time_s, e.controller, e.value) for e in events if e.kind == "control"] == [
        (0.0, 64, 127)
    ]
    assert max(e.time_s for e in events) <= 10.0
    at = Counter(e.time_s for e in ons)
    chords = sorted(t for t, n in at.items() if n >= 10)
    assert chords == [1.0, 3.0, 5.0, 7.0, 9.0]
    for t in chords:
        keys = sorted(e.note for e in ons if e.time_s == t)
        assert len(keys) in (10, 11)  # a run note may land on the chord's tick
    runs = len(ons) - 10 * len(chords)
    assert 19.0 <= runs / 10.0 <= 21.0
    held = _held_s(events)
    assert min(held) >= 0.05 and max(held) <= 0.5


def _held_s(events) -> list[float]:
    """How long each key was held: note-on to its note-off."""
    down: dict[int, float] = {}
    out = []
    for e in events:
        if e.kind == "note_on":
            down[e.note] = e.time_s
        elif e.kind == "note_off":
            out.append(e.time_s - down.pop(e.note))
    return out


def test_the_cli_writes_both_files(tmp_path: Path, capsys) -> None:
    assert t19.main(["--out", str(tmp_path)]) == 0
    lines = capsys.readouterr().out.splitlines()
    assert len(lines) == 2 and "239 notes" in lines[0] and "240 notes" in lines[1]
    for name in t19.SCENARIOS:
        assert (tmp_path / f"t19_{name}.mid").read_bytes() == (
            DATA / f"t19_{name}.mid"
        ).read_bytes()
