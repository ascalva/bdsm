#!/usr/bin/env python3
"""Digests for Level 0 (ADR-0003 2.1): a change that claims bit-identity is checked by the
digests of every test and every render scene, before and after it, in double and in float.

    digests.py ctest --build DIR --out FILE.json [-j N] [--include-label L]
        Run every test registered in a CMake build tree (ctest --show-only), each in its own
        process with its registered command, working directory and environment, plus
        BDSM_KERNEL_DIGEST_FILE: a build made with kernel_digest.patch and -DBDSM_KERNEL_DIGEST=1
        writes the digest of every string-kernel pass the test made (the state and flows each
        pass wrote, kernel_digest.hpp: "<passes> <sum> <raw sum> <zero sum>", the sum with every
        NaN as one value, the raw sum with every bit, the zero sum with every NaN as one value and
        every zero as +0). Tests labelled fuzz-full (the nightly's) or exit-matrix (P3's exit)
        are left out, as the presets do. Records each
        test's exit status and digest under its name; a name that more than one binary registers
        (test_simd and test_simd_avx2 on x86: the same sources at two levels) is recorded as
        "<name> [<binary>]" for each, so no record replaces another, and two tests that would
        still share a key (one name from two binaries of one file name) stop the run with no file
        written. A test ctest expects to fail (its WILL_FAIL property) is recorded with
        "will_fail": true, and a test labelled timing-dependent (its work, and so its digest,
        depends on thread timing; its Catch2 tag [timing-dependent] becomes the label in
        tests/cpp/CMakeLists.txt) with "timing_dependent": true; compare reads both. The count of
        failed tests is ctest's: an expected failure counts as failed when it passes. A test ctest
        runs alone (its RUN_SERIAL property: the threaded tests, whose workers want the cores to
        themselves) runs alone here too, one at a time after the others' parallel batch, -j or
        not: beside other tests its workers get fewer cores, and a check of what a test covers
        within a bound can fail on that alone (test_cluster_plan.cpp's straggler case did, beside
        seven others).

    digests.py render --out FILE.json [--scenes DIR] [--midi FILE ...] [--fs HZ]
        Render every reference scene of DIR (default: the repository's scenes/) with the bdsmcore
        this interpreter imports, in double and in float wherever the scene's assembly has a
        precision, and each scene that plays MIDI with each --midi file. Records the SHA-256 of
        the float64 output and of every telemetry array, and of each with every zero as +0 and
        every NaN as one value (the ".values" fields), or the error a scene raised.

    digests.py scenes --binary BIN --out FILE.json [--length quick|tsan|full] [-j N]
        Run Leg B's scene digest (scene_digest.cpp, built against one tree) once per scene of T21's
        library (BIN --list), precision (double, float) and mode (ieee, ftz), in parallel, and
        record each run under "<scene> <length> <precision> <mode>": its exit status, its digest
        as a test digest's four fields ("<values> <nan1> <raw> <zero>": compare reads nan1 as the
        sum), its samples and the events it applied of those scheduled; a run that printed no
        digest records its error. An assembly scene on a tree whose process() takes an observer
        (P3.3 on) prints a second digest of the same form, "observed", of the doubles process()
        hands its observer (the outputs before their cast to float), recorded as "observed". Exit
        status 1 if any run failed: a scene that fails in both trees would compare equal, yet
        nothing of it was compared.

    digests.py localize A.json B.json --a-binary BIN_A --b-binary BIN_B [--limit N]
        For the first N (default 3) scene records of A and B that differ in any bit, run both
        binaries on that configuration with --trace values and print the first value they
        disagree on: the sample, the quantity, its index and both values in hex (P3.1: "a hash
        mismatch is localized by re-running that configuration with full records").

    digests.py compare A.json B.json [--nan-bits] [--allow-added] [--zero-signs]
                       [--timing-from C.json ...]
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
        A test marked timing-dependent in either record, or in a --timing-from file's record of the
        same key, is compared by its exit status alone (its digest is a run's, not the build's):
        run.sh passes the working tree's records, so that the base's two runs compare so too when
        the base predates the label. A test ctest expects to fail is compared as failed or passed,
        not by its exit status (it may end in any of several checks, whichever timing reaches
        first: P3.2's mutant_M6a_straggler exits 3 or 42), and one that B adds fails the
        comparison when it passed. Both counts are in the summary line.
        A scene record's "observed" digest is compared when both records carry it, as the digest
        is (NaN bits and zero signs alone apart). A record that alone carries it is listed: in B
        alone it passes (a base from before the observer: nothing to compare), in A alone it fails
        (the working tree no longer shows those doubles). The summary line counts the three.

scripts/level0/run.sh builds the trees and runs these for a base commit and the working tree;
scripts/level0/make_patch.py makes the digest patch (kernel_digest.patch) for the current call
sites; scripts/level0/CMakeLists.txt builds the scene digest against a tree.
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

# A record's four-field digests, "<count> <sum> <raw sum> <zero sum>": a test's kernel digest and a
# scene's (digest), and a scene's observed doubles (observed, P3.3 on). compare reads each alike.
DIGEST_FIELDS = ("digest", "observed")
# The fields a tree may lack where another has them: compared only when both records carry them.
OPTIONAL_FIELDS = ("observed",)

# The ctest label of a test whose work depends on thread timing, so that no two runs share its
# digest (tests/cpp/CMakeLists.txt makes it from the test's Catch2 tag [timing-dependent]):
# compare holds its exit status alone.
TIMING_LABEL = "timing-dependent"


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
        if {"fuzz-full", "exit-matrix"} & set(labels):
            continue
        if include_label and include_label not in labels:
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
            env["BDSM_KERNEL_DIGEST_FILE"] = str(digest_file)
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
            rec = {
                "rc": proc.returncode,
                "digest": digest,
                "seconds": round(time.monotonic() - start, 2),
            }
            # What compare must know of the test beyond its run: ctest's expected failure, and the
            # label of a test whose work depends on thread timing (the module docstring).
            if props.get("WILL_FAIL") is True:
                rec["will_fail"] = True
            if TIMING_LABEL in props.get("LABELS", []):
                rec["timing_dependent"] = True
            return key, rec

        # The tests ctest runs alone (RUN_SERIAL) wait for the parallel batch, then run one at a
        # time with nothing beside them, as ctest runs them (the module docstring).
        alone = {i for i, (_, _, props) in enumerate(tests) if props.get("RUN_SERIAL") is True}
        batch = [i for i in range(len(tests)) if i not in alone]
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            futures = [pool.submit(run_one, i, keys[i], tests[i][1], tests[i][2]) for i in batch]
            for f in concurrent.futures.as_completed(futures):
                key, rec = f.result()
                assert key not in results, key  # _keys made them unique
                results[key] = rec
        for i in sorted(alone):
            key, rec = run_one(i, keys[i], tests[i][1], tests[i][2])
            assert key not in results, key
            results[key] = rec
    out.write_text(json.dumps(dict(sorted(results.items())), indent=1) + "\n")
    failed = sum(1 for r in results.values() if _failure(r))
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
    import bdsmcore  # the build under test
    from bdsmtools.render.cli import render_scene
    from bdsmtools.render.scene import load_scene

    results: dict[str, dict] = {"_bdsmcore": {"sample_type": bdsmcore.sample_type()}}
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


SCENE_PRECISIONS = ("double", "float")
SCENE_MODES = ("ieee", "ftz")


def parse_scene_line(line: str) -> tuple[str, dict] | None:
    """A scene digest's "SCENE <name> <length> <precision> <mode> k=v ..." line: its key
    "<name> <length> <precision> <mode>" and its record; None for any other line."""
    fields = line.split()
    if len(fields) < 6 or fields[0] != "SCENE":
        return None
    key = " ".join(fields[1:5])
    values = dict(f.split("=", 1) for f in fields[5:] if "=" in f)
    if "error" in values:
        return key, {"error": values["error"]}
    digest = values.get("digest", "").split(":")
    if len(digest) != 4:
        return key, {"error": f"unreadable line: {line.strip()}"}
    stats = " ".join(f"{k}={values[k]}" for k in ("nans", "negz", "subn") if k in values)
    rec = {"digest": " ".join(digest)}
    if "observed" in values:  # the observed doubles' digest: a tree whose process() takes one
        observed = values["observed"].split(":")
        if len(observed) != 4:
            return key, {"error": f"unreadable line: {line.strip()}"}
        rec["observed"] = " ".join(observed)
    rec.update(samples=values.get("samples"), events=values.get("events"), stats=stats)
    return key, rec


def scene_digests(binary: Path, out: Path, length: str, jobs: int) -> int:
    listing = subprocess.run([str(binary), "--list"], check=True, capture_output=True, text=True)
    names = listing.stdout.split()
    if not names:
        print(f"digests.py: {binary} --list names no scene", file=sys.stderr)
        return 1
    configs = [(n, p, m) for n in names for p in SCENE_PRECISIONS for m in SCENE_MODES]

    def run_one(config: tuple[str, str, str]) -> tuple[str, dict]:
        name, precision, mode = config
        key = f"{name} {length} {precision} {mode}"
        args = ["--length", length, "--scene", name, "--precision", precision, "--fp", mode]
        start = time.monotonic()
        proc = subprocess.run([str(binary), *args], capture_output=True, text=True, check=False)
        seconds = round(time.monotonic() - start, 2)
        parsed = [parse_scene_line(line) for line in proc.stdout.splitlines()]
        found = [p for p in parsed if p is not None]
        if len(found) != 1 or found[0][0] != key:
            tail = (proc.stdout + proc.stderr).strip().splitlines()[-1:] or ["no output"]
            return key, {
                "rc": proc.returncode,
                "error": f"no digest line: {tail[0]}",
                "seconds": seconds,
            }
        return key, {"rc": proc.returncode, **found[0][1], "seconds": seconds}

    results: dict[str, dict] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for key, rec in pool.map(run_one, configs):
            results[key] = rec
    out.write_text(json.dumps(dict(sorted(results.items())), indent=1) + "\n")
    failed = sorted(k for k, r in results.items() if _failure(r))
    for k in failed:
        print(f"FAILED {k}: {_failure(results[k])}")
    print(f"{binary}: {len(results)} scene runs, {len(failed)} failed -> {out}")
    return 1 if failed else 0


def _trace(binary: Path, key: str) -> subprocess.Popen:
    name, length, precision, mode = key.split()
    args = ["--length", length, "--scene", name, "--precision", precision, "--fp", mode]
    return subprocess.Popen(
        [str(binary), *args, "--trace", "values"],
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
    )


def first_difference(a_lines, b_lines) -> tuple[int, str | None, str | None] | None:
    """The first line (1-based) where two traces differ, with both lines (None past an end);
    None if they agree to the end."""
    import itertools

    for n, (x, y) in enumerate(itertools.zip_longest(a_lines, b_lines), start=1):
        if x != y:
            return n, x, y
    return None


def _describe(line: str | None) -> str:
    """A trace line "V <sample> <label> <index> <bits>" in words."""
    if line is None:
        return "(the trace ended)"
    f = line.split()
    if len(f) == 5 and f[0] == "V":
        where = {"-1": "after the build", "-2": "at the end"}.get(f[1], f"sample {f[1]}")
        return f"{where}, {f[2]}[{f[3]}] = {f[4]}"
    return line.strip()


def _traced(lines, observed: bool):
    """A trace's lines, without its observed values' lines unless `observed` (both records carry
    them: a tree whose process() takes no observer prints none, which would shift every line)."""
    for line in lines:
        f = line.split()
        if not observed and len(f) >= 3 and f[0] in ("V", "T") and f[2] == "observed":
            continue
        yield line


def localize(a_path: Path, b_path: Path, a_binary: Path, b_binary: Path, limit: int) -> int:
    a = json.loads(a_path.read_text())
    b = json.loads(b_path.read_text())
    differing = []
    for k in sorted(set(a) & set(b)):
        ra, rb, _ = _common_fields(a[k], b[k])
        if _record(ra)[0:2] != _record(rb)[0:2]:
            differing.append(k)
    for key in differing[:limit]:
        observed = all(f in a[key] and f in b[key] for f in OPTIONAL_FIELDS)
        pa, pb = _trace(a_binary, key), _trace(b_binary, key)
        try:
            found = first_difference(_traced(pa.stdout, observed), _traced(pb.stdout, observed))
        finally:
            for proc in (pa, pb):
                proc.kill()
                proc.wait()
        if found is None:
            print(
                f"LOCALIZE {key}: the traces agree (the digests differ in a run, not in a value?)"
            )
            continue
        line, x, y = found
        print(f"LOCALIZE {key}: first difference at trace line {line}:")
        print(f"  {a_path.name}: {_describe(x)}")
        print(f"  {b_path.name}: {_describe(y)}")
    if len(differing) > limit:
        print(f"LOCALIZE: {len(differing) - limit} more differing records not traced (--limit)")
    return 0


def _record(r: dict, status_only: bool = False) -> tuple[dict, str | None, dict | None]:
    """A record without its timing (and a scene run's counts of NaNs, negative zeros and
    subnormals, which a NaN's bits or a zero's sign move), its test digest's raw and zero sums and
    a render's ".values" fields; that raw sum (None for a render record, or a digest written
    without one); and the record with every zero as +0 (the test digest's zero sum in place of its
    sum, or the render's ".values" fields in place of its SHA-256s), None for a record without
    them. A test's marks (will_fail, timing_dependent) are left out: an expected failure's exit
    status reads "failed" or "passed", and with status_only (a timing-dependent test) the digest
    is left out too, so that its exit status alone is compared. Every digest of DIGEST_FIELDS the
    record has is read so (a scene's observed doubles beside its digest): the raw sums joined in
    that order, the zero sums put in place of every sum."""
    rec = {
        k: v
        for k, v in r.items()
        if k not in ("seconds", "stats", "will_fail", "timing_dependent")
        and not k.endswith(".values")
    }
    if r.get("will_fail") and isinstance(rec.get("rc"), int):
        # ctest's verdict, not the check that ended the run: an expected failure's hang may end in
        # any of several checks, whichever its timing reaches first.
        rec["rc"] = "failed" if rec["rc"] != 0 else "passed"
    if status_only:
        for f in DIGEST_FIELDS:
            rec.pop(f, None)
    raws: list[str] = []
    zero_sums: dict[str, str] | None = {}
    hashed = False
    for f in DIGEST_FIELDS:
        digest = rec.get(f)
        if not isinstance(digest, str):
            continue
        hashed = True
        fields = digest.split()
        if len(fields) < 3:  # written before the raw sums: compared as written
            zero_sums = None
            continue
        rec[f] = " ".join(fields[:2])
        raws.append(fields[2])
        if len(fields) == 4 and zero_sums is not None:
            zero_sums[f] = f"{fields[0]} {fields[3]}"
        else:
            zero_sums = None
    if hashed:
        return rec, " ".join(raws) or None, ({**rec, **zero_sums} if zero_sums else None)
    values = {k[: -len(".values")]: v for k, v in r.items() if k.endswith(".values")}
    return rec, None, ({**rec, **values} if values else None)


def _failure(r: dict) -> str | None:
    """What a record shows failing: a test's exit status other than 0 (a skip too: the test did
    not run), or 0 for a test ctest expects to fail (will_fail), or the error a scene raised; None
    if nothing."""
    if "error" in r:
        return str(r["error"])
    rc = r.get("rc", 0)
    if r.get("will_fail"):
        return "exit status 0, an expected failure" if rc == 0 else None
    return None if rc == 0 else f"exit status {rc}"


def _common_fields(ra: dict, rb: dict) -> tuple[dict, dict, str | None]:
    """ra and rb without an optional field (OPTIONAL_FIELDS) that one of them carries alone, and
    which one did: "a", "b", or None (both or neither)."""
    alone = None
    for f in OPTIONAL_FIELDS:
        if (f in ra) != (f in rb):
            alone = "a" if f in ra else "b"
            ra = {k: v for k, v in ra.items() if k != f}
            rb = {k: v for k, v in rb.items() if k != f}
    return ra, rb, alone


def _timing_dependent(*files: dict) -> set[str]:
    """The keys any of these files' records mark timing-dependent."""
    return {k for f in files for k, r in f.items() if r.get("timing_dependent")}


def compare(
    a_path: Path,
    b_path: Path,
    nan_bits: bool = False,
    allow_added: bool = False,
    zero_signs: bool = False,
    timing_from: list[Path] | None = None,
) -> int:
    a = json.loads(a_path.read_text())
    b = json.loads(b_path.read_text())
    # A mark in either file, or in another file's record of the key (the working tree's, for a base
    # that predates the label), makes the key's exit status alone count.
    timing = _timing_dependent(a, b, *(json.loads(p.read_text()) for p in timing_from or []))

    common = sorted(set(a) & set(b))
    differ: list[str] = []
    nan_only: list[str] = []
    zero_only: list[str] = []
    by_status = [k for k in common if k in timing]
    observed_both = [k for k in common if all(f in a[k] and f in b[k] for f in OPTIONAL_FIELDS)]
    observed_alone: dict[str, list[str]] = {"a": [], "b": []}
    for k in common:
        status_only = k in timing
        ra_k, rb_k, alone = _common_fields(a[k], b[k])
        if alone == "b":
            observed_alone["b"].append(k)
            print(f"OBSERVED NOT COMPARED {k}: in {b_path.name} only (none in the other tree)")
        elif alone == "a":
            observed_alone["a"].append(k)
            print(f"OBSERVED LOST {k}: in {a_path.name} only (unseen in {b_path.name}'s tree)")
        (ra, raw_a, za), (rb, raw_b, zb) = _record(ra_k, status_only), _record(rb_k, status_only)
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
    timing_note = f", {len(by_status)} compared by exit status alone (timing-dependent)"
    observed_note = (
        f"; observed doubles: {len(observed_both)} compared, {len(observed_alone['b'])} in"
        f" {b_path.name} only, {len(observed_alone['a'])} in {a_path.name} only"
    )
    print(
        f"{len(common)} common keys, {len(differ)} differ, {len(nan_only)} differ in NaN bits"
        f" only ({'failures: --nan-bits' if nan_bits else 'a NaN compared as a NaN'}),"
        f" {len(zero_only)} in zero signs only"
        f" ({'passing: --zero-signs' if zero_signs else 'failures'}),"
        f" {len(only_a)} + {len(only_b)} unmatched ({len(failing_unmatched)} failing)"
        + (timing_note if by_status else "")
        + (observed_note if observed_both or observed_alone["a"] or observed_alone["b"] else "")
    )
    nan_failed = nan_bits and nan_only
    zero_failed = zero_only and not zero_signs
    lost = observed_alone["a"]
    return 1 if differ or failing_unmatched or nan_failed or zero_failed or lost else 0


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
    s = sub.add_parser("scenes")
    s.add_argument("--binary", type=Path, required=True)
    s.add_argument("--out", type=Path, required=True)
    s.add_argument("--length", choices=("quick", "tsan", "full"), default="quick")
    s.add_argument("-j", type=int, default=6)
    lo = sub.add_parser("localize")
    lo.add_argument("a", type=Path)
    lo.add_argument("b", type=Path)
    lo.add_argument("--a-binary", type=Path, required=True)
    lo.add_argument("--b-binary", type=Path, required=True)
    lo.add_argument("--limit", type=int, default=3)
    m = sub.add_parser("compare")
    m.add_argument("a", type=Path)
    m.add_argument("b", type=Path)
    m.add_argument("--nan-bits", action="store_true")
    m.add_argument("--allow-added", action="store_true")
    m.add_argument("--zero-signs", action="store_true")
    m.add_argument("--timing-from", type=Path, action="append", default=[])
    args = p.parse_args(argv)
    if args.cmd == "ctest":
        return ctest_digests(args.build, args.out, args.j, args.include_label)
    if args.cmd == "render":
        return render_digests(args.out, args.scenes, args.midi, args.fs)
    if args.cmd == "scenes":
        return scene_digests(args.binary, args.out, args.length, args.j)
    if args.cmd == "localize":
        return localize(args.a, args.b, args.a_binary, args.b_binary, args.limit)
    return compare(
        args.a, args.b, args.nan_bits, args.allow_added, args.zero_signs, args.timing_from
    )


if __name__ == "__main__":
    sys.exit(main())
