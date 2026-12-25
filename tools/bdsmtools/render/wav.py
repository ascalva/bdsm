"""Minimal RIFF/WAVE writer and reader: IEEE float32 and 16/24-bit PCM.

The standard library ``wave`` module cannot write float WAVs, and DESIGN.md names no
audio-file dependency, so this module does it with ``struct``.
"""

from __future__ import annotations

import struct
from pathlib import Path

import numpy as np

_WAVE_FORMAT_PCM = 1
_WAVE_FORMAT_IEEE_FLOAT = 3


def write_wav(path: str | Path, audio: np.ndarray, fs: int, bits: int = 32) -> None:
    """Write ``audio`` (frames x channels, or a 1-D mono array) to ``path``.

    ``bits=32`` writes IEEE float32 (no clipping); 16 and 24 write PCM with clipping
    to [-1, 1].
    """
    data = np.asarray(audio, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, None]
    if data.ndim != 2:
        raise ValueError("audio must be 1-D or 2-D (frames x channels)")
    frames, channels = data.shape
    if bits == 32:
        fmt_tag = _WAVE_FORMAT_IEEE_FLOAT
        payload = data.astype("<f4").tobytes()
    elif bits in (16, 24):
        fmt_tag = _WAVE_FORMAT_PCM
        full = float(2 ** (bits - 1) - 1)
        ints = np.round(np.clip(data, -1.0, 1.0) * full).astype("<i4")
        if bits == 16:
            payload = ints.astype("<i2").tobytes()
        else:
            raw = ints.reshape(-1).view(np.uint8).reshape(-1, 4)[:, :3]
            payload = raw.tobytes()
    else:
        raise ValueError("bits must be 16, 24 or 32")

    block_align = channels * bits // 8
    fmt_chunk = struct.pack(
        "<HHIIHH", fmt_tag, channels, int(fs), int(fs) * block_align, block_align, bits
    )
    chunks = b"fmt " + struct.pack("<I", len(fmt_chunk)) + fmt_chunk
    if fmt_tag == _WAVE_FORMAT_IEEE_FLOAT:
        # Non-PCM formats carry a fact chunk with the frame count.
        chunks += b"fact" + struct.pack("<II", 4, frames)
    chunks += b"data" + struct.pack("<I", len(payload)) + payload
    if len(payload) % 2:
        chunks += b"\x00"
    riff = b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(riff)


def read_wav(path: str | Path) -> tuple[np.ndarray, int]:
    """Read a WAV written by :func:`write_wav` (or any float32 / 16 / 24 / 32-bit PCM file).

    Returns ``(audio, fs)`` with audio as float64, shape (frames, channels).
    """
    blob = Path(path).read_bytes()
    if blob[:4] != b"RIFF" or blob[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")
    pos = 12
    fmt = None
    data = None
    while pos + 8 <= len(blob):
        cid = blob[pos : pos + 4]
        size = struct.unpack("<I", blob[pos + 4 : pos + 8])[0]
        body = blob[pos + 8 : pos + 8 + size]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
            if fmt[0] == 0xFFFE and len(body) >= 26:  # WAVE_FORMAT_EXTENSIBLE
                fmt = (struct.unpack("<H", body[24:26])[0], *fmt[1:])
        elif cid == b"data":
            data = body
        pos += 8 + size + (size % 2)
    if fmt is None or data is None:
        raise ValueError(f"{path}: missing fmt or data chunk")
    tag, channels, fs, _, _, bits = fmt
    if tag == _WAVE_FORMAT_IEEE_FLOAT and bits == 32:
        audio = np.frombuffer(data, dtype="<f4").astype(np.float64)
    elif tag == _WAVE_FORMAT_PCM and bits == 16:
        audio = np.frombuffer(data, dtype="<i2").astype(np.float64) / 32767.0
    elif tag == _WAVE_FORMAT_PCM and bits == 24:
        raw = np.frombuffer(data, dtype=np.uint8).reshape(-1, 3)
        ints = (
            raw[:, 0].astype(np.int32)
            | (raw[:, 1].astype(np.int32) << 8)
            | (raw[:, 2].astype(np.int32) << 16)
        )
        ints = np.where(ints & 0x800000, ints - (1 << 24), ints)
        audio = ints.astype(np.float64) / 8388607.0
    elif tag == _WAVE_FORMAT_PCM and bits == 32:
        audio = np.frombuffer(data, dtype="<i4").astype(np.float64) / 2147483647.0
    else:
        raise ValueError(f"{path}: unsupported WAV format tag={tag} bits={bits}")
    return audio.reshape(-1, channels), int(fs)
