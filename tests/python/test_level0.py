"""scripts/level0's comparison (ADR-0003 2.1's Level 0; docs/PROGRESS.md, P5a).

The digest hook (kernel_digest.patch) writes "<passes> <sum> <raw sum> <zero sum>" per test: the
sum hashes every NaN as one value, the raw sum every bit, the zero sum every NaN as one value and
every zero as +0. No source form pins a NaN's sign bit (simd.hpp's "Bits"), so `digests.py
compare` compares a NaN as a NaN and lists the tests whose NaN bits alone differ, apart from every
other difference; `--nan-bits` holds every bit. Tests whose zero signs alone differ (the sums
differ, the zero sums agree; a render's SHA-256s differ, its ".values" agree) are listed apart too
and fail unless `--zero-signs` (a Level-1 step of signed zeros, docs/PROGRESS.md, P5b). Nothing
here builds the hook: the records stand in for its output.

P5b's question 7 (its blind spots): a test the working tree adds fails the comparison when it
fails; two binaries that register the same test names (`test_simd` and `test_simd_avx2` on x86)
keep a record each, `digests.py ctest` run on a stand-in for ctest; and `make_patch.py`, the one
generator of kernel_digest.patch, gives the committed patch's hooks on this tree.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "level0" / "digests.py"
GENERATOR = REPO / "scripts" / "level0" / "make_patch.py"
HOOKED = (
    "core/include/bdsm/resonators/modal_bank.hpp",
    "core/include/bdsm/resonators/string_layout.hpp",
)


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


def test_zero_signs_alone_are_listed_apart_and_pass_only_with_zero_signs(tmp_path: Path) -> None:
    a = {"t": {"rc": 0, "digest": "7 00000000000000aa 00000000000000bb 00000000000000dd"}}
    b = {"t": {"rc": 0, "digest": "7 00000000000000ab 00000000000000bc 00000000000000dd"}}
    r = compare(tmp_path, a, b)
    assert r.returncode == 1, r.stdout
    assert "ZERO SIGNS ONLY t" in r.stdout
    assert "1 common keys, 0 differ, 0 differ in NaN bits only" in r.stdout
    assert "1 in zero signs only (failures)" in r.stdout
    ok = compare(tmp_path, a, b, "--zero-signs")
    assert ok.returncode == 0, ok.stdout
    assert "1 in zero signs only (passing: --zero-signs)" in ok.stdout


def test_a_value_or_status_difference_fails_with_zero_signs(tmp_path: Path) -> None:
    base = "7 00000000000000aa 00000000000000bb 00000000000000dd"
    a = {"value": {"rc": 0, "digest": base}, "status": {"rc": 0, "digest": base}}
    b = {
        "value": {"rc": 0, "digest": "7 00000000000000ab 00000000000000bc 00000000000000de"},
        "status": {"rc": 1, "digest": "7 00000000000000ab 00000000000000bc 00000000000000dd"},
    }
    r = compare(tmp_path, a, b, "--zero-signs")
    assert r.returncode == 1, r.stdout
    assert "DIFFERS value" in r.stdout
    assert "DIFFERS status" in r.stdout
    assert "2 common keys, 2 differ" in r.stdout


def test_renders_compare_their_values_apart(tmp_path: Path) -> None:
    tel = {"telemetry.f": "p", "telemetry.f.values": "q"}
    a = {"s": {"audio": "x", "audio.values": "v", **tel}}
    signs = {"s": {"audio": "y", "audio.values": "v", **tel}}
    value = {"s": {"audio": "y", "audio.values": "w", **tel}}
    assert compare(tmp_path, a, json.loads(json.dumps(a)), "--nan-bits").returncode == 0
    r = compare(tmp_path, a, signs)
    assert r.returncode == 1 and "ZERO SIGNS ONLY s" in r.stdout, r.stdout
    assert compare(tmp_path, a, signs, "--zero-signs").returncode == 0
    v = compare(tmp_path, a, value, "--zero-signs")
    assert v.returncode == 1 and "DIFFERS s" in v.stdout, v.stdout


def test_a_test_the_working_tree_adds_fails_the_comparison_when_it_fails(tmp_path: Path) -> None:
    # --allow-added lets the keys of the second file alone pass, listed; one whose test exited
    # non-zero (a skip too: it did not run) or whose scene raised fails all the same, as a common
    # test that fails in one tree does (P5b's question 7: only the build lines saw it before).
    ok = {"rc": 0, "digest": "7 00000000000000aa 00000000000000bb 00000000000000dd"}
    base = {"t": ok}
    for rc in (1, 4, -11):
        r = compare(tmp_path, base, {"t": ok, "u": {**ok, "rc": rc}}, "--allow-added")
        assert r.returncode == 1, r.stdout
        assert f"only in b.json: u (added, failing: exit status {rc})" in r.stdout
        assert "0 + 1 unmatched (1 failing)" in r.stdout
    passing = compare(tmp_path, base, {"t": ok, "u": ok}, "--allow-added")
    assert passing.returncode == 0, passing.stdout
    assert "only in b.json: u (added: --allow-added)" in passing.stdout
    assert "0 + 1 unmatched (0 failing)" in passing.stdout
    scene = {"s": {"audio": "x", "audio.values": "v", "frames": 48}}
    raised = compare(tmp_path, scene, {**scene, "s2": {"error": "ValueError: no"}}, "--allow-added")
    assert raised.returncode == 1, raised.stdout
    assert "only in b.json: s2 (added, failing: ValueError: no)" in raised.stdout


def test_a_timing_dependent_test_compares_its_exit_status_alone(tmp_path: Path) -> None:
    # A test whose work depends on thread timing has a digest no two runs share: P3.3's binding
    # fuzz with threads runs rounds until a worker was held (146,332 kernel passes in one run,
    # 248,648 in the next), so Leg B's determinism check failed on every run whose base had it
    # (P3.3's round 1). ctest's timing-dependent label marks such a test, digests.py ctest records
    # the mark, and compare holds the test's exit status alone, its digest left out.
    a = {"rc": 0, "digest": "146332 00000000000000aa 00000000000000aa 00000000000000cc"}
    b = {"rc": 0, "digest": "248648 00000000000000bb 00000000000000bb 00000000000000dd"}
    marked_a, marked_b = {**a, "timing_dependent": True}, {**b, "timing_dependent": True}
    r = compare(tmp_path, {"t": marked_a}, {"t": marked_b}, "--nan-bits")
    assert r.returncode == 0, r.stdout
    assert "1 common keys, 0 differ" in r.stdout
    assert "1 compared by exit status alone (timing-dependent)" in r.stdout
    status = compare(tmp_path, {"t": marked_a}, {"t": {**marked_b, "rc": 42}})
    assert status.returncode == 1 and "DIFFERS t" in status.stdout, status.stdout
    # The mark in either record is enough: a base from before the label against a tree with it.
    assert compare(tmp_path, {"t": a}, {"t": marked_b}).returncode == 0
    # Unmarked, the digests count.
    assert compare(tmp_path, {"t": a}, {"t": b}).returncode == 1
    # --timing-from takes the marks of another file too (the working tree's records), for the
    # base's two runs when the base predates the label.
    marks = tmp_path / "marks.json"
    marks.write_text(json.dumps({"t": marked_b, "u": {"rc": 0, "digest": None}}))
    borrowed = compare(tmp_path, {"t": a}, {"t": b}, "--timing-from", str(marks))
    assert borrowed.returncode == 0, borrowed.stdout
    assert "1 compared by exit status alone (timing-dependent)" in borrowed.stdout


def test_an_expected_failure_compares_as_failed_or_passed(tmp_path: Path) -> None:
    # A test ctest expects to fail (WILL_FAIL: P3.2's mutant_M6a_straggler) may end in one of
    # several checks, whichever timing reaches first (its exit status 3, the watchdog, or 42,
    # Catch2's): compared as failed or passed, as ctest's verdict reads it.
    def rec(rc: int) -> dict:
        return {"t": {"rc": rc, "digest": None, "will_fail": True}}

    same = compare(tmp_path, rec(42), rec(3))
    assert same.returncode == 0, same.stdout
    passed = compare(tmp_path, rec(42), rec(0))
    assert passed.returncode == 1 and "DIFFERS t" in passed.stdout, passed.stdout
    # An expected failure the working tree adds fails the comparison when it passes.
    base = {"u": {"rc": 0, "digest": None}}
    assert compare(tmp_path, base, {**base, **rec(3)}, "--allow-added").returncode == 0
    added = compare(tmp_path, base, {**base, **rec(0)}, "--allow-added")
    assert added.returncode == 1, added.stdout
    assert "only in b.json: t (added, failing: exit status 0, an expected failure)" in added.stdout


def test_ctest_records_an_expected_failure_and_the_timing_dependent_label(tmp_path: Path) -> None:
    # digests.py ctest reads WILL_FAIL and the timing-dependent label from ctest's listing into
    # each record (will_fail, timing_dependent), so that compare can read them in either tree's
    # file; an expected failure counts as failed when it passes, as ctest counts it.
    d = "1 00000000000000aa 00000000000000aa 00000000000000aa"
    build, env = fake_ctest(
        tmp_path,
        {"tests/cpp/test_x": {"plain": (0, d), "timing": (0, d), "mutant": (3, d)}},
        {
            "timing": [{"name": "LABELS", "value": ["bind", "timing-dependent", "tsan"]}],
            "mutant": [{"name": "LABELS", "value": ["tsan"]}, {"name": "WILL_FAIL", "value": True}],
        },
    )
    r, out = run_ctest(tmp_path, build, env)
    assert r.returncode == 0, r.stdout + r.stderr
    records = json.loads(out.read_text())
    assert records["timing"].get("timing_dependent") is True, records
    assert records["mutant"].get("will_fail") is True, records
    assert "will_fail" not in records["timing"] and "timing_dependent" not in records["mutant"]
    assert "will_fail" not in records["plain"] and "timing_dependent" not in records["plain"]
    assert "3 tests, 0 failed" in r.stdout


def test_ctest_leaves_out_the_tests_no_preset_of_a_commit_runs(tmp_path: Path) -> None:
    # The nightly's (fuzz-full) and P3's exit (exit-matrix), hours of them, are no part of Leg B.
    d = "1 00000000000000aa 00000000000000aa 00000000000000aa"
    build, env = fake_ctest(
        tmp_path,
        {"tests/cpp/test_x": {"plain": (0, d), "nightly": (0, d), "exit": (0, d)}},
        {
            "plain": [{"name": "LABELS", "value": ["tsan"]}],
            "nightly": [{"name": "LABELS", "value": ["fuzz-full"]}],
            "exit": [{"name": "LABELS", "value": ["exit-matrix"]}],
        },
    )
    r, out = run_ctest(tmp_path, build, env)
    assert r.returncode == 0, r.stdout + r.stderr
    assert sorted(json.loads(out.read_text())) == ["plain"]


def fake_ctest(
    tmp_path: Path,
    binaries: dict[str, dict[str, tuple[int, str]]],
    properties: dict[str, list[dict]] | None = None,
    sleep_s: float = 0.0,
    spans: Path | None = None,
) -> tuple[Path, dict]:
    """A build directory, and an environment whose `ctest` lists the tests of stand-in binaries:
    `binaries` maps each binary's path in the build to its tests, each test's name to the exit
    status it returns and the digest it writes to BDSM_KERNEL_DIGEST_FILE; `properties` maps a
    test's name to more of its listed properties (ctest's json-v1 form: LABELS, WILL_FAIL,
    RUN_SERIAL). Each stand-in runs for `sleep_s` seconds and, given `spans`, appends "<name>
    <start> <end>" (wall-clock seconds) to that file, so that a test can see which runs
    overlapped."""
    build = tmp_path / "build"
    tools = tmp_path / "tools"
    tools.mkdir()
    tests = []
    for rel, cases in binaries.items():
        exe = build / rel
        exe.parent.mkdir(parents=True, exist_ok=True)
        script = exe.with_suffix(".py")
        record = (
            f"with open({str(spans)!r}, 'a') as f:\n"
            "    f.write(f'{sys.argv[1]} {start} {time.time()}\\n')\n"
            if spans
            else ""
        )
        script.write_text(
            "import os, sys, time\n"
            f"rc, digest = {cases!r}[sys.argv[1]]\n"
            "start = time.time()\n"
            f"time.sleep({sleep_s!r})\n"
            "with open(os.environ['BDSM_KERNEL_DIGEST_FILE'], 'w') as f:\n"
            "    f.write(digest + '\\n')\n" + record + "sys.exit(rc)\n"
        )
        exe.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{script}" "$@"\n')
        exe.chmod(0o755)
        for name in cases:
            props = [{"name": "WORKING_DIRECTORY", "value": str(build)}]
            props += (properties or {}).get(name, [])
            tests.append({"name": name, "command": [str(exe), name], "properties": props})
    listing = tmp_path / "listing.json"
    listing.write_text(json.dumps({"kind": "ctestInfo", "tests": tests}))
    ctest = tools / "ctest"
    ctest.write_text(f'#!/bin/sh\nexec cat "{listing}"\n')
    ctest.chmod(0o755)
    return build, {**os.environ, "PATH": f"{tools}{os.pathsep}{os.environ['PATH']}"}


def run_ctest(tmp_path: Path, build: Path, env: dict) -> tuple[subprocess.CompletedProcess, Path]:
    out = tmp_path / "out.json"
    cmd = [
        sys.executable,
        str(SCRIPT),
        "ctest",
        "--build",
        str(build),
        "--out",
        str(out),
        "-j",
        "2",
    ]
    return subprocess.run(cmd, capture_output=True, text=True, env=env, check=False), out


def test_ctest_runs_a_run_serial_test_alone_after_the_others(tmp_path: Path) -> None:
    # ctest runs a test with RUN_SERIAL alone, whatever -j says: the threaded tests' workers want
    # the cores to themselves, and a check of what such a test covers within a bound can fail beside
    # other tests (test_cluster_plan.cpp's straggler case did on 2026-12-20, run beside seven others
    # by digests.py ctest). So digests.py ctest runs those tests alone, after the parallel batch: no
    # other test's run overlaps theirs, while the others still run two at a time (-j 2).
    d = "1 00000000000000aa 00000000000000aa 00000000000000aa"
    spans = tmp_path / "spans.txt"
    build, env = fake_ctest(
        tmp_path,
        {"tests/cpp/test_x": {"p1": (0, d), "alone": (0, d), "p2": (0, d), "p3": (0, d)}},
        {"alone": [{"name": "RUN_SERIAL", "value": True}]},
        sleep_s=0.4,
        spans=spans,
    )
    r, out = run_ctest(tmp_path, build, env)
    assert r.returncode == 0, r.stdout + r.stderr
    assert "4 tests, 0 failed" in r.stdout
    assert sorted(json.loads(out.read_text())) == ["alone", "p1", "p2", "p3"]
    runs = {}
    for line in spans.read_text().splitlines():
        name, start, end = line.split()
        runs[name] = (float(start), float(end))
    assert sorted(runs) == ["alone", "p1", "p2", "p3"], runs

    def overlap(a: str, b: str) -> bool:
        return runs[a][0] < runs[b][1] and runs[b][0] < runs[a][1]

    assert not [n for n in runs if n != "alone" and overlap(n, "alone")], runs
    assert min(runs[n][0] for n in runs) == min(runs[n][0] for n in ("p1", "p2", "p3")), runs
    assert overlap("p1", "p2"), runs  # the batch is still parallel


def test_one_test_name_in_two_binaries_keeps_a_record_each(tmp_path: Path) -> None:
    # On x86, test_simd and test_simd_avx2 (the same sources at AVX2) register the same test
    # names; keyed by its name alone, one binary's record replaced the other's (P5b's question 7).
    # A name one binary registers keeps its key; a name several register gets a key per binary,
    # "<name> [<binary>]", in both trees alike.
    a = "1 00000000000000aa 00000000000000aa 00000000000000aa"
    b = "2 00000000000000bb 00000000000000bb 00000000000000bb"
    build, env = fake_ctest(
        tmp_path,
        {
            "tests/cpp/test_simd": {"dot": (0, a), "only here": (0, a)},
            "tests/cpp/test_simd_avx2": {"dot": (1, b)},
        },
    )
    r, out = run_ctest(tmp_path, build, env)
    assert r.returncode == 0, r.stdout + r.stderr
    records = json.loads(out.read_text())
    assert sorted(records) == ["dot [test_simd]", "dot [test_simd_avx2]", "only here"]
    assert (records["dot [test_simd]"]["rc"], records["dot [test_simd]"]["digest"]) == (0, a)
    assert (records["dot [test_simd_avx2]"]["rc"], records["dot [test_simd_avx2]"]["digest"]) == (
        1,
        b,
    )
    assert "3 tests, 1 failed" in r.stdout


def test_one_test_name_in_two_binaries_of_one_file_name_is_refused(tmp_path: Path) -> None:
    # Two binaries of one file name (in two directories) that register one test name cannot be
    # told apart by their keys: digests.py ctest refuses, rather than let one record replace the
    # other, and writes no file.
    d = "1 00000000000000aa 00000000000000aa 00000000000000aa"
    build, env = fake_ctest(tmp_path, {"a/test_x": {"case": (0, d)}, "b/test_x": {"case": (0, d)}})
    r, out = run_ctest(tmp_path, build, env)
    assert r.returncode != 0, r.stdout
    assert "case" in r.stderr and "test_x" in r.stderr, r.stderr
    assert not out.exists()


def generator(*args: str) -> subprocess.CompletedProcess:
    cmd = [sys.executable, str(GENERATOR), *args]
    return subprocess.run(cmd, capture_output=True, text=True, check=False)


needs_patch = pytest.mark.skipif(shutil.which("patch") is None, reason="no patch(1)")


@needs_patch
def test_the_committed_digest_patch_hooks_this_tree_as_the_generator_does() -> None:
    # kernel_digest.patch is make_patch.py's: applied to this tree with no fuzz, as run.sh applies
    # it, it gives the files the generator gives (each hook at its call site, the same
    # kernel_digest.hpp). A change to a hooked call site fails here until the patch is
    # regenerated (`scripts/level0/make_patch.py`), rather than hooking another line in a run.
    r = generator("--check")
    assert r.returncode == 0, r.stdout + r.stderr


def test_the_generator_hooks_a_tree_from_before_the_second_mark(tmp_path: Path) -> None:
    # A base from before the live set writes one flag where this tree writes two marks: run.sh has
    # the generator make that tree's own patch, with the same hooks.
    tree = tmp_path / "tree"
    for rel in HOOKED:
        (tree / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(REPO / rel, tree / rel)
    layout = next(tree / rel for rel in HOOKED if rel.endswith("string_layout.hpp"))
    text = layout.read_text()
    now, before = "        fresh_[g] = kNextFree | kUntouched;\n      }\n    }\n", "fresh_[g] = 1;"
    assert text.count(now) == 1
    layout.write_text(text.replace(now, now.replace("fresh_[g] = kNextFree | kUntouched;", before)))
    out = tmp_path / "old.patch"
    r = generator("--tree", str(tree), "--out", str(out))
    assert r.returncode == 0, r.stderr
    committed = (REPO / "scripts" / "level0" / "kernel_digest.patch").read_text()
    added = [line for line in committed.splitlines() if line.startswith("+")]
    assert [line for line in out.read_text().splitlines() if line.startswith("+")] == added


@needs_patch
def test_the_generator_places_each_hook_once_or_stops(tmp_path: Path) -> None:
    tree = tmp_path / "tree"
    for rel in HOOKED:
        (tree / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(REPO / rel, tree / rel)
    one, two = tmp_path / "1.patch", tmp_path / "2.patch"
    assert generator("--tree", str(tree), "--out", str(one)).returncode == 0
    assert generator("--tree", str(tree), "--out", str(two)).returncode == 0
    assert one.read_bytes() == two.read_bytes()  # no timestamps: a regeneration is the same file
    assert generator("--check", "--tree", str(tree), "--patch", str(one)).returncode == 0
    # A patch that applies but writes another hook is not the generator's.
    other = tmp_path / "other.patch"
    other.write_text(
        one.read_text().replace("BDSM_KERNEL_DIGEST_FOLD(6,", "BDSM_KERNEL_DIGEST_FOLD(9,")
    )
    r = generator("--check", "--tree", str(tree), "--patch", str(other))
    assert r.returncode == 1 and HOOKED[0] in r.stdout, r.stdout + r.stderr
    bank = tree / HOOKED[0]
    text = bank.read_text()
    # A patch made before one of its context lines changed does not apply with no fuzz.
    include = '#include "bdsm/resonators/mode_kernels.hpp"\n'
    assert text.count(include) == 1
    bank.write_text(text.replace(include, include[:-1] + "  // moved\n"))
    r = generator("--check", "--tree", str(tree), "--patch", str(one))
    assert r.returncode == 1 and "does not apply" in r.stdout, r.stdout + r.stderr
    # A call site the generator cannot place exactly once stops it, naming the hook.
    site = "    multi_dot(v_.data(), flow_end_.data());\n    return diss;\n"
    assert text.count(site) == 1
    for broken, times in (
        (text.replace(site, site.replace("\n", "\n    (void)0;\n", 1)), 0),
        (text + site, 2),
    ):
        bank.write_text(broken)
        r = generator("--tree", str(tree), "--out", str(tmp_path / "3.patch"))
        assert r.returncode == 1, r.stdout + r.stderr
        assert f"site 6: found {times} times, not once" in r.stderr, r.stderr
        assert not (tmp_path / "3.patch").exists()


@needs_patch
def test_whole_comment_lines_between_a_hooks_anchors_leave_its_site(tmp_path: Path) -> None:
    # A documentation pass puts why-comments before statements (docs/CODE-DOCS.md 5). Whole `//`
    # lines between a hook's two anchors change no code, so the generator still places the hook
    # once, and its patch checks; a code line between them still stops it (the test above).
    tree = tmp_path / "tree"
    for rel in HOOKED:
        (tree / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(REPO / rel, tree / rel)
    bank = tree / HOOKED[0]
    text = bank.read_text()
    site = "    multi_dot(v_.data(), flow_end_.data());\n    return diss;\n"
    assert text.count(site) == 1
    comments = (
        "\n    // Why the flows are summed here: a pass's comment.\n    //   Its second line.\n"
    )
    bank.write_text(text.replace(site, site.replace("\n", comments, 1)))
    out = tmp_path / "c.patch"
    r = generator("--tree", str(tree), "--out", str(out))
    assert r.returncode == 0, r.stdout + r.stderr
    assert "BDSM_KERNEL_DIGEST_FOLD(6," in out.read_text()
    assert generator("--check", "--tree", str(tree), "--patch", str(out)).returncode == 0


# Leg B's scene digest (scripts/level0/scene_digest.cpp; the P3 plan, P3.1): `digests.py scenes`
# runs it per scene, precision and mode and records its lines; `compare` reads a scene run's digest
# as a test digest's (nan1 as the sum, the raw and zero digests beside it); `localize` names the
# first value two traces differ in. A stand-in binary plays the digest here; ctest runs the real
# one's self-test (scene_digest_self_test).


def fake_scene_digest(path: Path, lines: dict[str, str], trace: list[str] | None = None) -> Path:
    """A stand-in for scene_digest: `--list` prints the scenes of `lines`; a run of one scene,
    precision and mode prints that scene's line with the configuration filled in ({cfg}), or exits
    3 with nothing for a line "crash"; with --trace it prints `trace` first."""
    script = path.with_suffix(".py")
    script.write_text(
        "import sys\n"
        f"lines = {lines!r}\n"
        f"trace = {trace!r}\n"
        "args = sys.argv[1:]\n"
        "if args == ['--list']:\n"
        "    print('\\n'.join(lines))\n"
        "    sys.exit(0)\n"
        "opt = dict(zip(args[::2], args[1::2]))\n"
        "line = lines[opt['--scene']]\n"
        "if line == 'crash':\n"
        "    sys.exit(3)\n"
        "if '--trace' in opt:\n"
        "    print('\\n'.join(trace or []))\n"
        "cfg = ' '.join(opt[k] for k in ('--scene', '--length', '--precision', '--fp'))\n"
        "print('SCENE ' + cfg + ' ' + line.format(p=opt['--precision'], m=opt['--fp']))\n"
    )
    path.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{script}" "$@"\n')
    path.chmod(0o755)
    return path


def run_scenes(tmp_path: Path, binary: Path, name: str = "scenes.json") -> tuple:
    out = tmp_path / name
    cmd = [sys.executable, str(SCRIPT), "scenes", "--binary", str(binary), "--out", str(out)]
    return subprocess.run([*cmd, "-j", "2"], capture_output=True, text=True, check=False), out


LINE = "samples=480 events=11/11 digest=2202340:{n}:{r}:{z} nans=0 negz=288 subn=0"


def test_scene_digest_lines_become_one_record_per_scene_precision_and_mode(tmp_path: Path) -> None:
    line = LINE.format(n="aa", r="bb", z="cc")
    binary = fake_scene_digest(tmp_path / "sd", {"wired_key": line, "damped_key": line})
    r, out = run_scenes(tmp_path, binary)
    assert r.returncode == 0, r.stdout + r.stderr
    records = json.loads(out.read_text())
    assert sorted(records) == sorted(
        f"{s} quick {p} {m}"
        for s in ("wired_key", "damped_key")
        for p in ("double", "float")
        for m in ("ieee", "ftz")
    )
    rec = records["wired_key quick float ftz"]
    assert rec["rc"] == 0
    assert rec["digest"] == "2202340 aa bb cc"  # a test digest's four fields: compare reads them
    assert (rec["samples"], rec["events"]) == ("480", "11/11")
    assert rec["stats"] == "nans=0 negz=288 subn=0"
    assert "8 scene runs, 0 failed" in r.stdout


def test_a_scene_run_that_fails_fails_the_scene_digests(tmp_path: Path) -> None:
    # An error line (a scene that did not build), a crash with no line, and a line of another
    # configuration are recorded as errors, and the run fails: a scene that fails in both trees
    # would compare equal, yet nothing of it was compared.
    good = LINE.format(n="aa", r="bb", z="cc")
    binary = fake_scene_digest(
        tmp_path / "sd", {"ok": good, "unbuilt": "error=build", "crash": "crash"}
    )
    r, out = run_scenes(tmp_path, binary)
    assert r.returncode == 1, r.stdout
    records = json.loads(out.read_text())
    assert records["unbuilt quick double ieee"] == {
        "rc": 0,
        "error": "build",
        "seconds": records["unbuilt quick double ieee"]["seconds"],
    }
    assert records["crash quick float ftz"]["rc"] == 3
    assert "no digest line" in records["crash quick float ftz"]["error"]
    assert "FAILED unbuilt quick double ieee: build" in r.stdout
    assert "12 scene runs, 8 failed" in r.stdout


def test_scene_records_compare_as_test_digests(tmp_path: Path) -> None:
    def records(n: str, r: str, z: str, events: str = "11/11", negz: str = "288") -> dict:
        return {
            "k quick double ieee": {
                "rc": 0,
                "digest": f"2202340 {n} {r} {z}",
                "samples": "480",
                "events": events,
                "stats": f"nans=0 negz={negz} subn=0",
                "seconds": 0.1,
            }
        }

    base = records("aa", "bb", "cc")
    # The same digests pass every bit; the counts and the timing do not count.
    same = records("aa", "bb", "cc", negz="290")
    assert compare(tmp_path, base, same, "--nan-bits").returncode == 0
    # The raw digest alone: NaN bits only, listed apart, failing only with --nan-bits.
    nan = compare(tmp_path, base, records("aa", "b2", "cc"))
    assert nan.returncode == 0 and "NaN BITS ONLY k quick double ieee" in nan.stdout, nan.stdout
    assert compare(tmp_path, base, records("aa", "b2", "cc"), "--nan-bits").returncode == 1
    # nan1 and raw with the zero digest equal: zero signs only, failing unless --zero-signs.
    signs = compare(tmp_path, base, records("a2", "b2", "cc"))
    assert signs.returncode == 1 and "ZERO SIGNS ONLY k quick double ieee" in signs.stdout
    assert compare(tmp_path, base, records("a2", "b2", "cc"), "--zero-signs").returncode == 0
    # A value: every digest.
    value = compare(tmp_path, base, records("a2", "b2", "c2"), "--zero-signs")
    assert value.returncode == 1 and "DIFFERS k quick double ieee" in value.stdout
    # The events a run applied are compared too.
    events = compare(tmp_path, base, records("aa", "bb", "cc", events="10/11"))
    assert events.returncode == 1 and "DIFFERS" in events.stdout


def test_localize_names_the_first_value_two_traces_differ_in(tmp_path: Path) -> None:
    a_line, b_line = LINE.format(n="aa", r="bb", z="cc"), LINE.format(n="a2", r="b2", z="c2")
    common = ["V -1 key.hammer.modes 0 0000000000000000", "V 0 key.hammer.modes 0 3ff0000000000000"]
    a_trace = [*common, "V 7 key.cluster.contacts 3 4000000000000000", "V 7 x 0 0"]
    b_trace = [*common, "V 7 key.cluster.contacts 3 4000000000000001", "V 7 x 0 0"]
    a_bin = fake_scene_digest(tmp_path / "a", {"k": a_line}, a_trace)
    b_bin = fake_scene_digest(tmp_path / "b", {"k": b_line}, b_trace)
    _, a_json = run_scenes(tmp_path, a_bin, "a.json")
    _, b_json = run_scenes(tmp_path, b_bin, "b.json")
    cmd = [sys.executable, str(SCRIPT), "localize", str(a_json), str(b_json)]
    cmd += ["--a-binary", str(a_bin), "--b-binary", str(b_bin), "--limit", "1"]
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    assert r.returncode == 0, r.stdout + r.stderr
    assert "LOCALIZE k quick double ftz: first difference at trace line 3:" in r.stdout, r.stdout
    assert "a.json: sample 7, key.cluster.contacts[3] = 4000000000000000" in r.stdout
    assert "b.json: sample 7, key.cluster.contacts[3] = 4000000000000001" in r.stdout
    assert "3 more differing records not traced (--limit)" in r.stdout


# The doubles an assembly hands process()'s observer (its outputs before their cast to float, P3.3
# on: T21's Parts::observed) are a digest of their own, "observed=<values>:<nan1>:<raw>:<zero>",
# printed only on a tree whose process() takes an observer: a base from before P3.3 has none to
# show. compare holds the field when both records carry it (classified as the digest is), lists a
# record that alone carries it, and fails one whose working tree lost it. Round 1 of P3.3 found
# that without it Leg B saw those doubles only through their float casts: its mutant D5 (BridgeKey's
# mic channels as g p + g y, not g (p + y)) changed 3,729 doubles and 0 floats, and passed.

OBSERVED = " observed=14:{n}:{r}:{z}"


def test_a_scene_line_s_observed_doubles_become_a_field_of_their_own(tmp_path: Path) -> None:
    plain = LINE.format(n="aa", r="bb", z="cc")
    binary = fake_scene_digest(
        tmp_path / "sd", {"key": plain + OBSERVED.format(n="a1", r="b1", z="c1"), "cluster": plain}
    )
    r, out = run_scenes(tmp_path, binary)
    assert r.returncode == 0, r.stdout + r.stderr
    records = json.loads(out.read_text())
    assert records["key quick double ieee"]["observed"] == "14 a1 b1 c1"
    assert records["key quick double ieee"]["digest"] == "2202340 aa bb cc"
    assert "observed" not in records["cluster quick double ieee"]
    broken = fake_scene_digest(tmp_path / "sd2", {"key": plain + " observed=14:a1"})
    r2, out2 = run_scenes(tmp_path, broken, "broken.json")
    assert r2.returncode == 1, r2.stdout
    assert "unreadable" in json.loads(out2.read_text())["key quick double ieee"]["error"]


def test_observed_doubles_compare_when_both_records_carry_them(tmp_path: Path) -> None:
    def rec(obs: str | None) -> dict:
        r = {"rc": 0, "digest": "2202340 aa bb cc", "samples": "480", "events": "11/11"}
        return {"k quick double ieee": r if obs is None else {**r, "observed": obs}}

    base = rec("14 a1 b1 c1")
    assert compare(tmp_path, base, rec("14 a1 b1 c1"), "--nan-bits").returncode == 0
    value = compare(tmp_path, base, rec("14 a2 b2 c2"))
    assert value.returncode == 1 and "DIFFERS k quick double ieee" in value.stdout, value.stdout
    nan = compare(tmp_path, base, rec("14 a1 b2 c1"))
    assert nan.returncode == 0 and "NaN BITS ONLY k quick double ieee" in nan.stdout, nan.stdout
    assert compare(tmp_path, base, rec("14 a1 b2 c1"), "--nan-bits").returncode == 1
    signs = compare(tmp_path, base, rec("14 a2 b2 c1"))
    assert signs.returncode == 1 and "ZERO SIGNS ONLY k quick double ieee" in signs.stdout
    assert compare(tmp_path, base, rec("14 a2 b2 c1"), "--zero-signs").returncode == 0
    # A base from before the observer: the field in B alone is listed, not compared, and passes.
    older = compare(tmp_path, rec(None), base)
    assert older.returncode == 0, older.stdout
    assert "OBSERVED NOT COMPARED k quick double ieee: in b.json only" in older.stdout
    assert "observed doubles: 0 compared, 1 in b.json only, 0 in a.json only" in older.stdout
    # A working tree that lost it fails: its doubles would go unseen.
    lost = compare(tmp_path, base, rec(None))
    assert lost.returncode == 1, lost.stdout
    assert "OBSERVED LOST k quick double ieee: in a.json only" in lost.stdout
    both = compare(tmp_path, base, rec("14 a1 b1 c1"))
    assert "observed doubles: 1 compared, 0 in b.json only, 0 in a.json only" in both.stdout


def test_localize_leaves_out_the_observed_values_one_trace_has_alone(tmp_path: Path) -> None:
    # A base's trace has no observed values; the working tree's has them after each sample. The
    # first difference localize names is the first in a value both trees show.
    a_line = LINE.format(n="aa", r="bb", z="cc")
    b_line = LINE.format(n="a2", r="b2", z="c2") + OBSERVED.format(n="a1", r="b1", z="c1")
    obs = ["V 0 observed 0 3ff0000000000000", "V 0 observed 1 0000000000000000"]
    common = ["V 0 key.hammer.modes 0 3ff0000000000000"]
    a_trace = [*common, "V 1 key.hammer.modes 0 4000000000000000"]
    b_trace = [*common, *obs, "V 1 key.hammer.modes 0 4000000000000001", "V 1 observed 0 0"]
    a_bin = fake_scene_digest(tmp_path / "a", {"k": a_line}, a_trace)
    b_bin = fake_scene_digest(tmp_path / "b", {"k": b_line}, b_trace)
    _, a_json = run_scenes(tmp_path, a_bin, "a.json")
    _, b_json = run_scenes(tmp_path, b_bin, "b.json")
    cmd = [sys.executable, str(SCRIPT), "localize", str(a_json), str(b_json)]
    cmd += ["--a-binary", str(a_bin), "--b-binary", str(b_bin), "--limit", "1"]
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    assert r.returncode == 0, r.stdout + r.stderr
    assert "a.json: sample 1, key.hammer.modes[0] = 4000000000000000" in r.stdout, r.stdout
    assert "b.json: sample 1, key.hammer.modes[0] = 4000000000000001" in r.stdout, r.stdout
    # Both carrying them, an observed value is a value like any other.
    c_line = LINE.format(n="aa", r="bb", z="cc") + OBSERVED.format(n="a3", r="b3", z="c3")
    c_trace = [*common, "V 0 observed 0 3ff0000000000001", "V 0 observed 1 0000000000000000"]
    c_bin = fake_scene_digest(tmp_path / "c", {"k": c_line}, [*c_trace, *b_trace[3:]])
    _, c_json = run_scenes(tmp_path, c_bin, "c.json")
    cmd = [sys.executable, str(SCRIPT), "localize", str(b_json), str(c_json)]
    cmd += ["--a-binary", str(b_bin), "--b-binary", str(c_bin), "--limit", "1"]
    r2 = subprocess.run(cmd, capture_output=True, text=True, check=False)
    assert "b.json: sample 0, observed[0] = 3ff0000000000000" in r2.stdout, r2.stdout
    assert "c.json: sample 0, observed[0] = 3ff0000000000001" in r2.stdout, r2.stdout


needs_cmake = pytest.mark.skipif(shutil.which("cmake") is None, reason="no cmake")


@needs_cmake
def test_the_scene_digest_project_configures_against_a_tree_or_names_what_is_missing(
    tmp_path: Path,
) -> None:
    # run.sh builds the scene digest against each tree with scripts/level0/CMakeLists.txt: the
    # tree's own core (its CMakeLists.txt, no tests or benchmarks), the working tree's library.
    project = REPO / "scripts" / "level0"
    library = REPO / "tests" / "cpp"

    def configure(build: str, tree: Path, lib: Path) -> subprocess.CompletedProcess:
        cmd = ["cmake", "-S", str(project), "-B", str(tmp_path / build)]
        cmd += [f"-DLEVEL0_TREE={tree}", f"-DLEVEL0_LIBRARY={lib}"]
        return subprocess.run(cmd, capture_output=True, text=True, check=False)

    ok = configure("ok", REPO, library)
    assert ok.returncode == 0, ok.stdout[-2000:] + ok.stderr[-2000:]
    cache = (tmp_path / "ok" / "CMakeCache.txt").read_text()
    assert "BDSM_BUILD_TESTS" not in cache or "BDSM_BUILD_TESTS:BOOL=ON" not in cache
    no_library = configure("no-library", REPO, tmp_path)
    assert no_library.returncode != 0
    assert "LEVEL0_LIBRARY must name a directory holding t21/scenes.hpp" in no_library.stderr
    no_tree = configure("no-tree", tmp_path, library)
    assert no_tree.returncode != 0
    assert "LEVEL0_TREE must name a tree with core/CMakeLists.txt" in no_tree.stderr
