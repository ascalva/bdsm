"""How a piano's keyboard reads a scene's events: the rules of the control layer's MIDI
decoder and key state (core/include/bdsm/control/midi.hpp, control_layer.hpp), mirrored on the
render path for its reports and tests (ADR-0002 B4, B11, B25).

- Omni: every channel plays the one keyboard.
- Notes outside lowest..highest (21-108) are ignored and reported. They are note messages
  all the same, so one consumes its channel's CC88 prefix.
- CC88, High Resolution Velocity Prefix: the lower seven bits of the 14-bit velocity of the
  next note message on its channel, whose velocity byte gives the upper seven. That message
  consumes the prefix, which returns to 0 (none).
- A note-on with velocity 0 is a note-off with release velocity 64 (64 x 128 in 14 bits); it
  consumes a waiting prefix without using it.
- A note-on on a key already down restrikes it (a key-down with ``restrike``); the first
  note-off releases the key; a note-off for a key that is up does nothing.
- CC120 (All Sound Off) silences without changing the keys; CC121 (Reset All Controllers)
  resets the pedals and clears its channel's prefix; CC122 (Local Control) is ignored;
  CC123 (All Notes Off) and the mode messages CC124-127 release every key down, lowest
  first, at release velocity 64.
- Every other controller passes through to the pedal map.

A strike (a string_key scene's hammer speed) is not a MIDI message: it resolves to nothing.
:func:`message` gives the MIDI 1.0 bytes of an event, as the render path will push them to
the engine facade, whose decoder applies the same rules.
"""

from __future__ import annotations

from collections import Counter
from collections.abc import Sequence
from dataclasses import dataclass, field

from .scene import NOTE_RANGE, SceneEvent

KEY_DOWN = "key_down"
KEY_UP = "key_up"
CONTROL = "control"
ALL_SOUND_OFF = "all_sound_off"
RESET_CONTROLLERS = "reset_controllers"

CC_HIGH_RES_VELOCITY = 88
CC_ALL_SOUND_OFF = 120
CC_RESET_ALL_CONTROLLERS = 121
CC_LOCAL_CONTROL = 122
CC_ALL_NOTES_OFF = 123  # and the mode messages up to 127
RELEASE_VELOCITY_DEFAULT = 64  # of a note-on with velocity 0, and of CC123's releases
VELOCITY14_FULL = 127 * 128  # velocity byte 127 with no prefix: the top of the touch curve


def velocity14(velocity7: int, prefix7: int = 0) -> int:
    """The 14-bit velocity of a velocity byte (upper seven bits) and a CC88 prefix (lower)."""
    return ((velocity7 & 0x7F) << 7) | (prefix7 & 0x7F)


def velocity_fraction(v14: int) -> float:
    """u = min(1, v14 / (127 x 128)), the touch curve's input (bdsm/control/curves.hpp)."""
    return min(1.0, v14 / VELOCITY14_FULL)


def message(event: SceneEvent) -> bytes:
    """The MIDI 1.0 message of a note or control event. ValueError for a strike."""
    ch = event.channel & 0x0F
    if event.kind == "note_on":
        return bytes((0x90 | ch, event.note & 0x7F, event.velocity & 0x7F))
    if event.kind == "note_off":
        return bytes((0x80 | ch, event.note & 0x7F, event.velocity & 0x7F))
    if event.kind == "control":
        return bytes((0xB0 | ch, event.controller & 0x7F, event.value & 0x7F))
    raise ValueError(f"a {event.kind} event has no MIDI message")


def event_from_message(data: bytes | Sequence[int], time_s: float = 0.0) -> SceneEvent | None:
    """The scene event of a MIDI 1.0 note or control message as it was sent (a note-on with
    velocity 0 stays one); None for any other message or a malformed one."""
    if len(data) < 3 or not 0x80 <= data[0] < 0xF0 or data[1] > 0x7F or data[2] > 0x7F:
        return None
    kind = {0x80: "note_off", 0x90: "note_on", 0xB0: "control"}.get(data[0] & 0xF0)
    ch = data[0] & 0x0F
    if kind == "control":
        return SceneEvent(time_s, kind, channel=ch, controller=data[1], value=data[2])
    if kind is not None:
        return SceneEvent(time_s, kind, data[1], data[2], channel=ch)
    return None


@dataclass(frozen=True)
class KeyAction:
    """What one event does to the keyboard. event: its index in resolve()'s input."""

    event: int
    time_s: float
    kind: str  # KEY_DOWN, KEY_UP, CONTROL, ALL_SOUND_OFF, RESET_CONTROLLERS
    note: int = -1  # key actions
    velocity14: int = 0  # key actions: the 14-bit velocity or release velocity
    restrike: bool = False  # KEY_DOWN on a key already down
    channel: int = 0
    controller: int = -1  # CONTROL
    value: int = 0  # CONTROL


@dataclass
class KeyboardReport:
    """Counts over the events resolve() read."""

    key_downs: int = 0  # strikes, restrikes included
    restrikes: int = 0
    releases: int = 0  # keys released, by note-offs and by CC123-127
    releases_of_keys_up: int = 0  # note-offs (or velocity-0 note-ons) of keys that were up
    ignored_notes: Counter[int] = field(default_factory=Counter)  # note-ons outside the keys
    ignored_note_offs: int = 0  # note-offs outside the keys
    prefixes: int = 0  # CC88 messages
    controls: Counter[int] = field(default_factory=Counter)  # controller -> pedal-map messages
    sound_offs: int = 0
    resets: int = 0
    notes_offs: int = 0  # CC123-127 messages
    local_control: int = 0  # CC122 messages (ignored)
    not_midi: int = 0  # strikes
    keys_down_at_end: tuple[int, ...] = ()


@dataclass
class Keyboard:
    actions: list[KeyAction]
    report: KeyboardReport


def resolve(
    events: Sequence[SceneEvent], lowest: int = NOTE_RANGE[0], highest: int = NOTE_RANGE[1]
) -> Keyboard:
    """The keyboard's actions for events (in the order given) and a report of what it
    ignored. lowest..highest: the keys (the piano's 88 by default)."""
    if not 0 <= lowest <= highest <= 127:
        raise ValueError(f"keys {lowest}..{highest} are not MIDI notes in order")
    prefix = [0] * 16
    down: set[int] = set()
    actions: list[KeyAction] = []
    rep = KeyboardReport()

    def release(i: int, ev: SceneEvent, note: int, v14: int) -> None:
        if note not in down:
            rep.releases_of_keys_up += 1
            return
        down.discard(note)
        rep.releases += 1
        actions.append(KeyAction(i, ev.time_s, KEY_UP, note, v14, channel=ev.channel))

    for i, ev in enumerate(events):
        ch = ev.channel & 0x0F
        if ev.kind in ("note_on", "note_off"):
            p, prefix[ch] = prefix[ch], 0  # the next note message consumes the prefix
            on = ev.kind == "note_on" and ev.velocity > 0
            if not lowest <= ev.note <= highest:
                if on:
                    rep.ignored_notes[ev.note] += 1
                else:
                    rep.ignored_note_offs += 1
                continue
            if on:
                restrike = ev.note in down
                down.add(ev.note)
                rep.key_downs += 1
                rep.restrikes += restrike
                actions.append(
                    KeyAction(
                        i,
                        ev.time_s,
                        KEY_DOWN,
                        ev.note,
                        velocity14(ev.velocity, p),
                        restrike=restrike,
                        channel=ev.channel,
                    )
                )
            elif ev.kind == "note_on":  # velocity 0: the prefix is consumed without effect
                release(i, ev, ev.note, velocity14(RELEASE_VELOCITY_DEFAULT))
            else:
                release(i, ev, ev.note, velocity14(ev.velocity, p))
        elif ev.kind == "control":
            cc = ev.controller
            if cc == CC_HIGH_RES_VELOCITY:
                prefix[ch] = ev.value & 0x7F
                rep.prefixes += 1
            elif cc == CC_ALL_SOUND_OFF:
                rep.sound_offs += 1
                actions.append(KeyAction(i, ev.time_s, ALL_SOUND_OFF, channel=ev.channel))
            elif cc == CC_RESET_ALL_CONTROLLERS:
                prefix[ch] = 0
                rep.resets += 1
                actions.append(KeyAction(i, ev.time_s, RESET_CONTROLLERS, channel=ev.channel))
            elif cc == CC_LOCAL_CONTROL:
                rep.local_control += 1
            elif cc >= CC_ALL_NOTES_OFF:
                rep.notes_offs += 1
                for note in sorted(down):
                    release(i, ev, note, velocity14(RELEASE_VELOCITY_DEFAULT))
            else:
                rep.controls[cc] += 1
                actions.append(
                    KeyAction(
                        i, ev.time_s, CONTROL, channel=ev.channel, controller=cc, value=ev.value
                    )
                )
        else:
            rep.not_midi += 1
    rep.keys_down_at_end = tuple(sorted(down))
    return Keyboard(actions, rep)
