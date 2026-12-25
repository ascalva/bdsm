"""The M2 listening set's feature table: strict JSON, and a loudness below the gate."""

from __future__ import annotations

import json

import numpy as np
import pytest

from bdsmtools.analysis import features as F
from bdsmtools.render import ladders

FS = 48000


def _strict_loads(text: str):
    """json.loads as an RFC 8259 parser (jq, JSON.parse): NaN and Infinity are errors."""

    def refuse(constant: str):
        raise ValueError(f"non-standard JSON constant {constant}")

    return json.loads(text, parse_constant=refuse)


def _row(lufs: float | None) -> dict:
    return {
        "note": "C7",
        "velocity": 10,
        "hammer_speed_mps": 0.6,
        "contact_ms": 0.4,
        "peak_force_n": 3.0,
        "peak_dbfs": -42.5,
        "lufs": lufs,
        "centroid_hz": 2500.0,
        "newton_failures": 0,
    }


def test_a_loudness_below_the_gate_is_null_in_features_json() -> None:
    """BS.1770's -70 LUFS absolute gate drops every block of a quiet take (C7 at velocity
    10 peaks at -42.5 dBFS): loudness_lufs gives -inf, and features.json held
    '"lufs": -Infinity', which strict JSON parsers reject. It is null now, and the table
    reads 'gated'."""
    t = np.arange(2 * FS) / FS
    quiet = 1e-4 * np.sin(2 * np.pi * 1000.0 * t)  # -80 dBFS
    assert F.loudness_lufs(quiet, FS) == -np.inf
    assert ladders.loudness_or_none(quiet, FS) is None
    assert ladders.loudness_or_none(100 * quiet, FS) == pytest.approx(-43.0, abs=0.1)

    text = ladders.features_json({"fs": FS, "takes": [_row(None), _row(-43.04)]})
    takes = _strict_loads(text)["takes"]
    assert [take["lufs"] for take in takes] == [None, -43.04]
    table = ladders.features_table([_row(None), _row(-43.04)])
    assert table[2].split(" | ")[6] == "gated"
    assert table[3].split(" | ")[6] == "-43.0"


@pytest.mark.parametrize("value", [float("-inf"), float("inf"), float("nan")])
def test_features_json_refuses_a_number_json_cannot_hold(value: float) -> None:
    """Any other non-finite value is an error, not a file strict parsers reject."""
    with pytest.raises(ValueError, match="not JSON compliant"):
        ladders.features_json({"fs": FS, "takes": [{**_row(-30.0), "peak_dbfs": value}]})
