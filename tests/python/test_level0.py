"""scripts/level0's comparison (ADR-0003 2.1's Level 0; docs/PROGRESS.md, P5a).

The digest hook (kernel_digest.patch) writes "<passes> <sum> <raw sum>" per test: the sum hashes
every NaN as one value, the raw sum every bit. No source form pins a NaN's sign bit (simd.hpp's
"Bits"), so `digests.py compare` compares a NaN as a NaN and lists the tests whose NaN bits
alone differ, apart from every other difference; `--nan-bits` holds every bit. Nothing here
builds the hook: the records stand in for its output.
"""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "level0" / "digests.py"


def compare(tmp_path: Path, a: dict, b: dict, *extra: str) -> subprocess.CompletedProcess:
    (tmp_path / "a.json").write_text(json.dumps(a))
    (tmp_path / "b.json").write_text(json.dumps(b))
    paths = [str(tmp_path / "a.json"), str(tmp_path / "b.json")]
    return subprocess.run(
        [sys.executable, str(SCRIPT), "compare", *paths, *extra],
        capture_output=True,
        text=True,
        check=False,
    )


def test_nan_bits_alone_are_listed_apart_and_fail_only_with_nan_bits(tmp_path: Path) -> None:
    a = {"t": {"rc": 0, "digest": "7 00000000000000aa 00000000000000bb", "seconds": 1.0}}
    b = {"t": {"rc": 0, "digest": "7 00000000000000aa 00000000000000cc", "seconds": 2.0}}
    r = compare(tmp_path, a, b)
    assert r.returncode == 0, r.stdout
    assert "NaN BITS ONLY t" in r.stdout
    assert "1 common keys, 0 differ, 1 differ in NaN bits only" in r.stdout
    strict = compare(tmp_path, a, b, "--nan-bits")
    assert strict.returncode == 1, strict.stdout
    assert "NaN BITS ONLY t" in strict.stdout


def test_any_other_difference_fails(tmp_path: Path) -> None:
    same = "7 00000000000000aa 00000000000000bb"
    a = {"value": {"rc": 0, "digest": same}, "status": {"rc": 0, "digest": same}}
    b = {
        "value": {"rc": 0, "digest": "7 00000000000000ab 00000000000000bb"},
        "status": {"rc": 1, "digest": same},
    }
    r = compare(tmp_path, a, b)
    assert r.returncode == 1, r.stdout
    assert "DIFFERS value" in r.stdout
    assert "DIFFERS status" in r.stdout
    assert "2 common keys, 2 differ, 0 differ in NaN bits only" in r.stdout


def test_identical_records_pass_every_bit(tmp_path: Path) -> None:
    rec = {
        "t": {"rc": 0, "digest": "7 00000000000000aa 00000000000000bb", "seconds": 1.0},
        "no passes": {"rc": 0, "digest": "0 0000000000000000 0000000000000000"},
        "not hooked": {"rc": 0, "digest": None},
        "scene.json double -": {"audio": "float64[48]:ab", "frames": 48},
    }
    r = compare(tmp_path, rec, json.loads(json.dumps(rec)), "--nan-bits")
    assert r.returncode == 0, r.stdout
    assert "4 common keys, 0 differ, 0 differ in NaN bits only" in r.stdout


def test_a_digest_without_a_raw_sum_compares_its_sum(tmp_path: Path) -> None:
    # Files written before the raw sums: "<passes> <sum>" against "<passes> <sum> <raw sum>".
    a = {"t": {"rc": 0, "digest": "7 00000000000000aa"}}
    b = {"t": {"rc": 0, "digest": "7 00000000000000aa 00000000000000cc"}}
    assert compare(tmp_path, a, b, "--nan-bits").returncode == 0
    c = {"t": {"rc": 0, "digest": "7 00000000000000ab 00000000000000cc"}}
    assert compare(tmp_path, a, c).returncode == 1


def test_a_key_in_one_file_only_fails(tmp_path: Path) -> None:
    # A test or scene that one file lacks must not pass unnoticed: one that disappeared from the
    # second file fails always, one the second file adds fails unless --allow-added (run.sh's
    # comparison of the base with a working tree that adds tests), and both are listed.
    rec = {"rc": 0, "digest": "7 00000000000000aa 00000000000000bb"}
    both = {"t": rec}
    more = {"t": rec, "u": rec}
    for extra in ((), ("--allow-added",)):
        lost = compare(tmp_path, more, both, *extra)
        assert lost.returncode == 1, lost.stdout
        assert "only in a.json: u" in lost.stdout
        assert "1 common keys, 0 differ, 0 differ in NaN bits only" in lost.stdout
    added = compare(tmp_path, both, more)
    assert added.returncode == 1, added.stdout
    assert "only in b.json: u" in added.stdout
    allowed = compare(tmp_path, both, more, "--allow-added")
    assert allowed.returncode == 0, allowed.stdout
    assert "only in b.json: u" in allowed.stdout
