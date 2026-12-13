#!/usr/bin/env python3
"""Digests for Level 0 (ADR-0003 2.1): a change that claims bit-identity is checked by the
digests of every test and every render scene, before and after it, in double and in float.

    digests.py ctest --build DIR --out FILE.json [-j N] [--include-label L]
        Run every test registered in a CMake build tree (ctest --show-only), each in its own
        process with its registered command, working directory and environment, plus
        PM_KERNEL_DIGEST_FILE: a build made with kernel_digest.patch and -DPM_KERNEL_DIGEST=1
        writes the digest of every string-kernel pass the test made (the state and flows each
        pass wrote, kernel_digest.hpp: "<passes> <sum> <raw sum>", the sum with every NaN as one
        value, the raw sum with every bit). Tests labelled fuzz-full are left out, as the
        presets do. Records each test's exit status and digest.

    digests.py render --out FILE.json [--scenes DIR] [--midi FILE ...] [--fs HZ]
        Render every reference scene of DIR (default: the repository's scenes/) with the pmcore
        this interpreter imports, in double and in float wherever the scene's assembly has a
        precision, and each scene that plays MIDI with each --midi file. Records the SHA-256 of
        the float64 output and of every telemetry array, or the error a scene raised.

    digests.py compare A.json B.json [--nan-bits] [--allow-added]
        Compare two such files key by key: exit 0 when both hold the same keys and every key has
        the same record, 1 otherwise, a NaN compared as a NaN. A key in one file only is listed
        and fails: a test or scene that disappeared would otherwise pass. --allow-added lets the
        keys of B alone pass, still listed (the tests a working tree adds, when A is its base);
        a key of A alone fails always. A test whose digests differ in the raw sum alone differs
        in NaN bits only (a NaN's sign or payload, which no source form pins: simd.hpp's
        "Bits"): such tests are listed and counted apart, and fail only with --nan-bits, which
        holds every bit (ADR-0003 2.1's letter; docs/PROGRESS.md, P5a, question 2).

scripts/level0/run.sh builds the trees and runs these for a base commit and the working tree.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def _properties(test: dict) -> dict:
    return {p["name"]: p["value"] for p in test.get("properties", [])}


def ctest_digests(build: Path, out: Path, jobs: int, include_label: str | None) -> int:
    listing = json.loads(
        subprocess.run(
            ["ctest", "--test-dir", str(build), "--show-only=json-v1"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
    )
    tests = []
    for t in listing.get("tests", []):
        props = _properties(t)
        labels = props.get("LABELS", [])
        if "fuzz-full" in labels or (include_label and include_label not in labels):
            continue
        if not t.get("command"):
            continue
        tests.append((t["name"], t["command"], props))
    results: dict[str, dict] = {}
    with tempfile.TemporaryDirectory() as tmp:

        def run_one(index: int, name: str, command: list[str], props: dict) -> tuple[str, dict]:
            env = dict(os.environ)
            for kv in props.get("ENVIRONMENT", []):
                k, _, v = kv.partition("=")
                env[k] = v
            digest_file = Path(tmp) / f"{index}.txt"
            env["PM_KERNEL_DIGEST_FILE"] = str(digest_file)
            start = time.monotonic()
            proc = subprocess.run(
                command,
                cwd=props.get("WORKING_DIRECTORY", str(build)),
                env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=False,
            )
            digest = digest_file.read_text().strip() if digest_file.exists() else None
            return name, {
                "rc": proc.returncode,
                "digest": digest,
                "seconds": round(time.monotonic() - start, 2),
            }

        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            futures = [pool.submit(run_one, i, *t) for i, t in enumerate(tests)]
            for f in concurrent.futures.as_completed(futures):
                name, rec = f.result()
                results[name] = rec
    out.write_text(json.dumps(dict(sorted(results.items())), indent=1) + "\n")
    failed = sum(1 for r in results.values() if r["rc"] != 0)
    hooked = sum(1 for r in results.values() if r["digest"] and not r["digest"].startswith("0 "))
    print(f"{build}: {len(results)} tests, {failed} failed, {hooked} with kernel passes -> {out}")
    return 0


def _sha(a) -> str:
    import numpy as np

    arr = np.ascontiguousarray(a)
    return f"{arr.dtype}{list(arr.shape)}:" + hashlib.sha256(arr.tobytes()).hexdigest()


def render_digests(out: Path, scenes: Path, midis: list[Path], fs: int) -> int:
    import pmcore  # the build under test
    from pmtools.render.cli import render_scene
    from pmtools.render.scene import load_scene

    results: dict[str, dict] = {"_pmcore": {"sample_type": pmcore.sample_type()}}
    for path in sorted(scenes.glob("*.json")):
        base = load_scene(path)
        asm = base["assembly"]
        precisions = ["double", "float"] if asm["type"] in ("string_key", "piano") else [None]
        plays_midi = not base.get("events")
        inputs: list[Path | None] = list(midis) if plays_midi else [None]
        for precision in precisions:
            for midi in inputs:
                scene = json.loads(json.dumps(base))
                if precision is not None:
                    scene["assembly"]["precision"] = precision
                key = f"{path.name} {precision or '-'} {midi.name if midi else '-'}"
                try:
                    audio, telemetry = render_scene(scene, midi, fs)
                    rec = {"audio": _sha(audio), "frames": int(audio.shape[0])}
                    for name in sorted(telemetry):
                        rec[f"telemetry.{name}"] = _sha(telemetry[name])
                except Exception as e:  # recorded: both trees must fail alike
                    rec = {"error": f"{type(e).__name__}: {e}"}
                results[key] = rec
                print(f"{key}: {rec.get('audio', rec.get('error'))}")
    out.write_text(json.dumps(results, indent=1) + "\n")
    return 0


def _record(r: dict) -> tuple[dict, str | None]:
    """A record without its timing and its test digest's raw sum, and that raw sum (None for a
    render record, or a digest written without one)."""
    rec = {k: v for k, v in r.items() if k != "seconds"}
    digest = rec.get("digest")
    if isinstance(digest, str):
        fields = digest.split()
        if len(fields) == 3:
            rec["digest"] = " ".join(fields[:2])
            return rec, fields[2]
    return rec, None


def compare(a_path: Path, b_path: Path, nan_bits: bool = False, allow_added: bool = False) -> int:
    a = json.loads(a_path.read_text())
    b = json.loads(b_path.read_text())

    common = sorted(set(a) & set(b))
    differ: list[str] = []
    nan_only: list[str] = []
    for k in common:
        (ra, raw_a), (rb, raw_b) = _record(a[k]), _record(b[k])
        if ra != rb:
            differ.append(k)
            print(f"DIFFERS {k}: {ra} != {rb}")
        elif raw_a is not None and raw_b is not None and raw_a != raw_b:
            nan_only.append(k)
            print(f"NaN BITS ONLY {k}: raw sums {raw_a} != {raw_b}")
    only_a = sorted(set(a) - set(b))
    only_b = sorted(set(b) - set(a))
    for k in only_a:
        print(f"only in {a_path.name}: {k}")
    for k in only_b:
        print(f"only in {b_path.name}: {k}{' (added: --allow-added)' if allow_added else ''}")
    failing_unmatched = only_a + ([] if allow_added else only_b)
    print(
        f"{len(common)} common keys, {len(differ)} differ, {len(nan_only)} differ in NaN bits"
        f" only ({'failures: --nan-bits' if nan_bits else 'a NaN compared as a NaN'}),"
        f" {len(only_a)} + {len(only_b)} unmatched ({len(failing_unmatched)} failing)"
    )
    return 1 if differ or failing_unmatched or (nan_bits and nan_only) else 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("ctest")
    c.add_argument("--build", type=Path, required=True)
    c.add_argument("--out", type=Path, required=True)
    c.add_argument("-j", type=int, default=6)
    c.add_argument("--include-label", default=None)
    r = sub.add_parser("render")
    r.add_argument("--out", type=Path, required=True)
    r.add_argument("--scenes", type=Path, default=Path(__file__).resolve().parents[2] / "scenes")
    r.add_argument("--midi", type=Path, action="append", default=[])
    r.add_argument("--fs", type=int, default=48000)
    m = sub.add_parser("compare")
    m.add_argument("a", type=Path)
    m.add_argument("b", type=Path)
    m.add_argument("--nan-bits", action="store_true")
    m.add_argument("--allow-added", action="store_true")
    args = p.parse_args(argv)
    if args.cmd == "ctest":
        return ctest_digests(args.build, args.out, args.j, args.include_label)
    if args.cmd == "render":
        return render_digests(args.out, args.scenes, args.midi, args.fs)
    return compare(args.a, args.b, args.nan_bits, args.allow_added)


if __name__ == "__main__":
    sys.exit(main())
