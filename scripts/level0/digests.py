#!/usr/bin/env python3
"""Digests for Level 0 (ADR-0003 2.1): a change that claims bit-identity is checked by the
digests of every test and every render scene, before and after it, in double and in float.

    digests.py ctest --build DIR --out FILE.json [-j N] [--include-label L]
        Run every test registered in a CMake build tree (ctest --show-only), each in its own
        process with its registered command, working directory and environment, plus
        PM_KERNEL_DIGEST_FILE: a build made with kernel_digest.patch and -DPM_KERNEL_DIGEST=1
        writes the digest of every string-kernel pass the test made (the state and flows each
        pass wrote, kernel_digest.hpp: "<passes> <sum> <raw sum> <zero sum>", the sum with every
        NaN as one value, the raw sum with every bit, the zero sum with every NaN as one value and
        every zero as +0). Tests labelled fuzz-full are left out, as the presets do. Records each
        test's exit status and digest under its name; a name that more than one binary registers
        (test_simd and test_simd_avx2 on x86: the same sources at two levels) is recorded as
        "<name> [<binary>]" for each, so no record replaces another, and two tests that would
        still share a key (one name from two binaries of one file name) stop the run with no file
        written.

    digests.py render --out FILE.json [--scenes DIR] [--midi FILE ...] [--fs HZ]
        Render every reference scene of DIR (default: the repository's scenes/) with the pmcore
        this interpreter imports, in double and in float wherever the scene's assembly has a
        precision, and each scene that plays MIDI with each --midi file. Records the SHA-256 of
        the float64 output and of every telemetry array, and of each with every zero as +0 and
        every NaN as one value (the ".values" fields), or the error a scene raised.

    digests.py compare A.json B.json [--nan-bits] [--allow-added] [--zero-signs]
        Compare two such files key by key: exit 0 when both hold the same keys and every key has
        the same record, 1 otherwise, a NaN compared as a NaN. A key in one file only is listed
        and fails: a test or scene that disappeared would otherwise pass. --allow-added lets the
        keys of B alone pass, still listed (the tests a working tree adds, when A is its base),
        unless their record shows a failure: a test's exit status other than 0 (a skip too: the
        test did not run) or a scene's error, which fails as in a common key; a key of A alone
        fails always. A test whose digests differ in the raw sum alone differs
        in NaN bits only (a NaN's sign or payload, which no source form pins: simd.hpp's
        "Bits"): such tests are listed and counted apart, and fail only with --nan-bits, which
        holds every bit (ADR-0003 2.1's letter; docs/PROGRESS.md, P5a, question 2). A test whose
        sums differ while its zero sums agree, or a render whose SHA-256s differ while their
        ".values" agree, differs in the signs of zeros alone (a render's in NaN bits too): listed
        and counted apart, failures unless --zero-signs, which lets them pass (a Level-1 step of
        signed zeros, docs/PROGRESS.md, P5b: its values must stay every bit).

scripts/level0/run.sh builds the trees and runs these for a base commit and the working tree;
scripts/level0/make_patch.py makes the digest patch (kernel_digest.patch) for the current call
sites.
"""

from __future__ import annotations

import argparse
import collections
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


def _keys(tests: list[tuple[str, list[str], dict]]) -> list[str] | None:
    """Each test's record key: its name, or "<name> [<binary>]" (the file name of its command's
    program) for a name that more than one test registers. None, with each clash on stderr, if
    two keys are still one."""
    names = collections.Counter(name for name, _, _ in tests)
    keys = [n if names[n] == 1 else f"{n} [{Path(cmd[0]).name}]" for n, cmd, _ in tests]
    clashes = sorted(k for k, count in collections.Counter(keys).items() if count > 1)
    for k in clashes:
        print(
            f"digests.py: more than one test would be recorded as {k!r} (one test name from"
            " binaries of one file name): no record written",
            file=sys.stderr,
        )
    return None if clashes else keys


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
    keys = _keys(tests)
    if keys is None:
        return 1
    results: dict[str, dict] = {}
    with tempfile.TemporaryDirectory() as tmp:

        def run_one(index: int, key: str, command: list[str], props: dict) -> tuple[str, dict]:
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
            return key, {
                "rc": proc.returncode,
                "digest": digest,
                "seconds": round(time.monotonic() - start, 2),
            }

        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            futures = [
                pool.submit(run_one, i, keys[i], cmd, props)
                for i, (_, cmd, props) in enumerate(tests)
            ]
            for f in concurrent.futures.as_completed(futures):
                key, rec = f.result()
                assert key not in results, key  # _keys made them unique
                results[key] = rec
    out.write_text(json.dumps(dict(sorted(results.items())), indent=1) + "\n")
    failed = sum(1 for r in results.values() if r["rc"] != 0)
    hooked = sum(1 for r in results.values() if r["digest"] and not r["digest"].startswith("0 "))
    print(f"{build}: {len(results)} tests, {failed} failed, {hooked} with kernel passes -> {out}")
    return 0


def _sha(a) -> str:
    import numpy as np

    arr = np.ascontiguousarray(a)
    return f"{arr.dtype}{list(arr.shape)}:" + hashlib.sha256(arr.tobytes()).hexdigest()


def _sha_values(a) -> str:
    """_sha of a with every zero as +0 and every NaN as one value (in a floating-point array)."""
    import numpy as np

    arr = np.array(a, copy=True)
    if np.issubdtype(arr.dtype, np.floating):
        arr[arr == 0] = 0
        arr[np.isnan(arr)] = np.nan
    return _sha(arr)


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
                    rec = {"audio": _sha(audio), "audio.values": _sha_values(audio)}
                    rec["frames"] = int(audio.shape[0])
                    for name in sorted(telemetry):
                        rec[f"telemetry.{name}"] = _sha(telemetry[name])
                        rec[f"telemetry.{name}.values"] = _sha_values(telemetry[name])
                except Exception as e:  # recorded: both trees must fail alike
                    rec = {"error": f"{type(e).__name__}: {e}"}
                results[key] = rec
                print(f"{key}: {rec.get('audio', rec.get('error'))}")
    out.write_text(json.dumps(results, indent=1) + "\n")
    return 0


def _record(r: dict) -> tuple[dict, str | None, dict | None]:
    """A record without its timing, its test digest's raw and zero sums and a render's ".values"
    fields; that raw sum (None for a render record, or a digest written without one); and the
    record with every zero as +0 (the test digest's zero sum in place of its sum, or the render's
    ".values" fields in place of its SHA-256s), None for a record without them."""
    rec = {k: v for k, v in r.items() if k != "seconds" and not k.endswith(".values")}
    digest = rec.get("digest")
    if isinstance(digest, str):
        fields = digest.split()
        if len(fields) >= 3:
            rec["digest"] = " ".join(fields[:2])
            zeros = {**rec, "digest": f"{fields[0]} {fields[3]}"} if len(fields) == 4 else None
            return rec, fields[2], zeros
        return rec, None, None
    values = {k[: -len(".values")]: v for k, v in r.items() if k.endswith(".values")}
    return rec, None, ({**rec, **values} if values else None)


def _failure(r: dict) -> str | None:
    """What a record shows failing: a test's exit status other than 0 (a skip too: the test did
    not run) or the error a scene raised; None if nothing."""
    if "error" in r:
        return str(r["error"])
    rc = r.get("rc", 0)
    return None if rc == 0 else f"exit status {rc}"


def compare(
    a_path: Path,
    b_path: Path,
    nan_bits: bool = False,
    allow_added: bool = False,
    zero_signs: bool = False,
) -> int:
    a = json.loads(a_path.read_text())
    b = json.loads(b_path.read_text())

    common = sorted(set(a) & set(b))
    differ: list[str] = []
    nan_only: list[str] = []
    zero_only: list[str] = []
    for k in common:
        (ra, raw_a, za), (rb, raw_b, zb) = _record(a[k]), _record(b[k])
        if ra != rb:
            if za is not None and zb is not None and za == zb:
                zero_only.append(k)
                print(f"ZERO SIGNS ONLY {k}: {ra} != {rb}")
            else:
                differ.append(k)
                print(f"DIFFERS {k}: {ra} != {rb}")
        elif raw_a is not None and raw_b is not None and raw_a != raw_b:
            nan_only.append(k)
            print(f"NaN BITS ONLY {k}: raw sums {raw_a} != {raw_b}")
    only_a = sorted(set(a) - set(b))
    only_b = sorted(set(b) - set(a))
    for k in only_a:
        print(f"only in {a_path.name}: {k}")
    failing_added: list[str] = []
    for k in only_b:
        why = _failure(b[k])
        if allow_added:
            note = f" (added, failing: {why})" if why else " (added: --allow-added)"
        else:
            note = f" (failing: {why})" if why else ""
        if why or not allow_added:
            failing_added.append(k)
        print(f"only in {b_path.name}: {k}{note}")
    failing_unmatched = only_a + failing_added
    print(
        f"{len(common)} common keys, {len(differ)} differ, {len(nan_only)} differ in NaN bits"
        f" only ({'failures: --nan-bits' if nan_bits else 'a NaN compared as a NaN'}),"
        f" {len(zero_only)} in zero signs only"
        f" ({'passing: --zero-signs' if zero_signs else 'failures'}),"
        f" {len(only_a)} + {len(only_b)} unmatched ({len(failing_unmatched)} failing)"
    )
    nan_failed = nan_bits and nan_only
    zero_failed = zero_only and not zero_signs
    return 1 if differ or failing_unmatched or nan_failed or zero_failed else 0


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
    m.add_argument("--zero-signs", action="store_true")
    args = p.parse_args(argv)
    if args.cmd == "ctest":
        return ctest_digests(args.build, args.out, args.j, args.include_label)
    if args.cmd == "render":
        return render_digests(args.out, args.scenes, args.midi, args.fs)
    return compare(args.a, args.b, args.nan_bits, args.allow_added, args.zero_signs)


if __name__ == "__main__":
    sys.exit(main())
