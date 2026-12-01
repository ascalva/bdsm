"""Standard MIDI File reader and writer (formats 0 and 1), no dependencies.

Only what rendering needs: note on/off with velocity, control change, channel and
poly aftertouch, pitch bend, tempo. Times are converted to seconds with the full
tempo map. Note on with velocity 0 is reported as note off.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field
from pathlib import Path

NOTE_OFF = "note_off"
NOTE_ON = "note_on"
CONTROL = "control"
POLY_AFTERTOUCH = "poly_aftertouch"
CHANNEL_AFTERTOUCH = "channel_aftertouch"
PITCH_BEND = "pitch_bend"


@dataclass(frozen=True, order=True)
class MidiEvent:
    time_s: float
    kind: str
    channel: int = 0
    data1: int = 0  # note or controller number
    data2: int = 0  # velocity, controller value, pressure; pitch bend uses value14


@dataclass
class MidiFile:
    ticks_per_quarter: int
    events: list[MidiEvent] = field(default_factory=list)

    @property
    def duration_s(self) -> float:
        return max((e.time_s for e in self.events), default=0.0)


class MidiError(ValueError):
    """The file is not a Standard MIDI File this reader supports, or is truncated."""


# A variable-length quantity (delta time, meta or sysex length) has at most 4 bytes in a
# Standard MIDI File, so its largest value is 0x0FFFFFFF.
VARLEN_MAX = 0x0FFFFFFF
_VARLEN_MAX_BYTES = 4


def _read_varlen(buf: bytes, pos: int) -> tuple[int, int]:
    """The variable-length quantity at buf[pos] and the position after it. Raises MidiError
    for one longer than 4 bytes: a run of 160 bytes >= 0x80 read as a delta time past the
    double range, and converting it to seconds raised OverflowError."""
    value = 0
    for i in range(_VARLEN_MAX_BYTES):
        b = buf[pos + i]
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            return value, pos + i + 1
    raise MidiError(f"variable-length quantity at byte {pos} is longer than 4 bytes")


def read_midi(path: str | Path) -> MidiFile:
    """Read a format 0 or 1 file. Raises MidiError for anything else or a malformed or
    truncated file (a chunk, an event or a meta or sysex length that runs past its track
    or the file), and OSError when the file cannot be read."""
    blob = Path(path).read_bytes()
    try:
        return _parse_midi(blob)
    except (IndexError, struct.error):  # a length or event running past the end
        raise MidiError(f"{path}: truncated or malformed MIDI file") from None
    except MidiError as e:
        raise MidiError(f"{path}: {e}") from None


def _within(stop: int, end: int, what: str, start: int, where: str) -> None:
    """Raise MidiError unless what, from byte start to stop, ends by byte end of where. A
    meta event whose 4-byte length ran past its track swallowed the rest of the track:
    every later note was dropped without an error."""
    if stop > end:
        raise MidiError(
            f"truncated or malformed MIDI file: {what} at byte {start} runs past the end of "
            f"{where} (byte {end})"
        )


def _parse_midi(blob: bytes) -> MidiFile:
    """The events of an SMF in blob. Raises MidiError (read_midi adds the file name)."""
    if blob[:4] != b"MThd":
        raise MidiError("not a Standard MIDI File")
    hlen = struct.unpack(">I", blob[4:8])[0]
    if hlen < 6:  # format, track count and division would be read from the next chunk
        raise MidiError(
            f"truncated or malformed MIDI file: header length {hlen} is shorter than its 6 "
            "bytes of fields"
        )
    fmt, ntracks, division = struct.unpack(">HHH", blob[8:14])
    if fmt not in (0, 1):
        raise MidiError(f"SMF format {fmt} is not supported")
    if division & 0x8000:
        raise MidiError("SMPTE time division is not supported")
    if division == 0:
        raise MidiError("0 ticks per quarter note")
    tpq = division

    raw: list[tuple[int, int, str, int, int, int]] = []  # (tick, order, kind, ch, d1, d2)
    tempos: list[tuple[int, int]] = [(0, 500_000)]  # (tick, microseconds per quarter)
    pos = 8 + hlen
    order = 0
    for track in range(ntracks):
        if blob[pos : pos + 4] != b"MTrk":
            raise MidiError(f"expected MTrk at byte {pos}")
        tlen = struct.unpack(">I", blob[pos + 4 : pos + 8])[0]
        p = pos + 8
        end = p + tlen
        _within(end, len(blob), f"track {track} ({tlen} bytes)", pos, "the file")
        tick = 0
        status = 0
        while p < end:
            start = p
            delta, p = _read_varlen(blob, p)
            _within(p + 1, end, "the event", start, "its track")
            tick += delta
            b = blob[p]
            if b & 0x80:
                status = b
                p += 1
            elif status == 0:
                raise MidiError("running status without a status byte")
            if status == 0xFF:  # meta event
                mtype = blob[p]
                mlen, p = _read_varlen(blob, p + 1)
                _within(p + mlen, end, f"a meta event of {mlen} bytes", start, "its track")
                if mtype == 0x51 and mlen == 3:
                    tempos.append((tick, int.from_bytes(blob[p : p + 3], "big")))
                p += mlen
                if mtype == 0x2F:
                    break
                status = 0
                continue
            if status in (0xF0, 0xF7):  # sysex: skip
                slen, p = _read_varlen(blob, p)
                _within(p + slen, end, f"a sysex event of {slen} bytes", start, "its track")
                p += slen
                status = 0
                continue
            hi = status & 0xF0
            ch = status & 0x0F
            if hi in (0xC0, 0xD0):
                d1 = blob[p]
                p += 1
                if hi == 0xD0:
                    raw.append((tick, order, CHANNEL_AFTERTOUCH, ch, d1, 0))
            else:
                d1, d2 = blob[p], blob[p + 1]
                p += 2
                if hi == 0x80 or (hi == 0x90 and d2 == 0):
                    raw.append((tick, order, NOTE_OFF, ch, d1, d2))
                elif hi == 0x90:
                    raw.append((tick, order, NOTE_ON, ch, d1, d2))
                elif hi == 0xA0:
                    raw.append((tick, order, POLY_AFTERTOUCH, ch, d1, d2))
                elif hi == 0xB0:
                    raw.append((tick, order, CONTROL, ch, d1, d2))
                elif hi == 0xE0:
                    raw.append((tick, order, PITCH_BEND, ch, d1 | (d2 << 7), 0))
            _within(p, end, "the event", start, "its track")
            order += 1
        pos = end

    # Stable sort by tick only: the implicit 120 BPM default stays first, and at equal ticks
    # the tempo that comes later in the file wins (a file tempo at tick 0 replaces the
    # default). Sorting the (tick, tempo) tuples would order same-tick tempos by value.
    tempos.sort(key=lambda t: t[0])
    # Collapse to a piecewise-linear tick -> seconds map.
    segments: list[tuple[int, float, int]] = []  # (start tick, start seconds, us per quarter)
    t_s = 0.0
    last_tick, last_tempo = 0, 500_000
    for tick, tempo in tempos:
        t_s += (tick - last_tick) * last_tempo / (1e6 * tpq)
        segments.append((tick, t_s, tempo))
        last_tick, last_tempo = tick, tempo

    def to_seconds(tick: int) -> float:
        start_tick, start_s, tempo = segments[0]
        for seg in segments:
            if seg[0] <= tick:
                start_tick, start_s, tempo = seg
            else:
                break
        return start_s + (tick - start_tick) * tempo / (1e6 * tpq)

    raw.sort(key=lambda r: (r[0], r[1]))
    events = [MidiEvent(to_seconds(t), kind, ch, d1, d2) for t, _, kind, ch, d1, d2 in raw]
    return MidiFile(ticks_per_quarter=tpq, events=events)


def _varlen(value: int) -> bytes:
    """value as a variable-length quantity. Raises ValueError outside 0..VARLEN_MAX, which
    the reader would refuse (and a negative value looped forever)."""
    if not 0 <= value <= VARLEN_MAX:
        raise ValueError(f"{value} is outside 0..{VARLEN_MAX:#x}, a MIDI variable-length range")
    out = [value & 0x7F]
    value >>= 7
    while value > 0:
        out.append(0x80 | (value & 0x7F))
        value >>= 7
    return bytes(reversed(out))


def write_midi(
    path: str | Path, events: list[MidiEvent], ticks_per_quarter: int = 960, tempo_us: int = 500_000
) -> None:
    """Write a format-0 file at a fixed tempo (used to make test and ladder inputs). Raises
    ValueError for an event at a time that is not finite (inf raised OverflowError from
    round()), before 0 s, or more than VARLEN_MAX ticks after the last event."""
    for ev in events:
        if not math.isfinite(ev.time_s):
            raise ValueError(
                f"event time {ev.time_s} s is not finite, outside the MIDI variable-length range"
            )
    sec_per_tick = tempo_us / (1e6 * ticks_per_quarter)
    track = bytearray()
    track += _varlen(0) + b"\xff\x51\x03" + tempo_us.to_bytes(3, "big")
    last_tick = 0
    for ev in sorted(events):
        tick = round(ev.time_s / sec_per_tick)
        track += _varlen(tick - last_tick)
        last_tick = tick
        ch = ev.channel & 0x0F
        if ev.kind == NOTE_ON:
            track += bytes([0x90 | ch, ev.data1 & 0x7F, ev.data2 & 0x7F])
        elif ev.kind == NOTE_OFF:
            track += bytes([0x80 | ch, ev.data1 & 0x7F, ev.data2 & 0x7F])
        elif ev.kind == CONTROL:
            track += bytes([0xB0 | ch, ev.data1 & 0x7F, ev.data2 & 0x7F])
        elif ev.kind == POLY_AFTERTOUCH:
            track += bytes([0xA0 | ch, ev.data1 & 0x7F, ev.data2 & 0x7F])
        elif ev.kind == CHANNEL_AFTERTOUCH:
            track += bytes([0xD0 | ch, ev.data1 & 0x7F])
        elif ev.kind == PITCH_BEND:
            track += bytes([0xE0 | ch, ev.data1 & 0x7F, (ev.data1 >> 7) & 0x7F])
        else:
            raise ValueError(f"unknown event kind {ev.kind}")
    track += _varlen(0) + b"\xff\x2f\x00"
    header = b"MThd" + struct.pack(">IHHH", 6, 0, 1, ticks_per_quarter)
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(header + b"MTrk" + struct.pack(">I", len(track)) + bytes(track))
