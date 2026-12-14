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
    "core/include/pm/resonators/modal_bank.hpp",
    "core/include/pm/resonators/string_layout.hpp",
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


def fake_ctest(
    tmp_path: Path, binaries: dict[str, dict[str, tuple[int, str]]]
) -> tuple[Path, dict]:
    """A build directory, and an environment whose `ctest` lists the tests of stand-in binaries:
    `binaries` maps each binary's path in the build to its tests, each test's name to the exit
    status it returns and the digest it writes to PM_KERNEL_DIGEST_FILE."""
    build = tmp_path / "build"
    tools = tmp_path / "tools"
    tools.mkdir()
    tests = []
    for rel, cases in binaries.items():
        exe = build / rel
        exe.parent.mkdir(parents=True, exist_ok=True)
        script = exe.with_suffix(".py")
        script.write_text(
            "import os, sys\n"
            f"rc, digest = {cases!r}[sys.argv[1]]\n"
            "with open(os.environ['PM_KERNEL_DIGEST_FILE'], 'w') as f:\n"
            "    f.write(digest + '\\n')\n"
            "sys.exit(rc)\n"
        )
        exe.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{script}" "$@"\n')
        exe.chmod(0o755)
        for name in cases:
            props = [{"name": "WORKING_DIRECTORY", "value": str(build)}]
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
        one.read_text().replace("PM_KERNEL_DIGEST_FOLD(6,", "PM_KERNEL_DIGEST_FOLD(9,")
    )
    r = generator("--check", "--tree", str(tree), "--patch", str(other))
    assert r.returncode == 1 and HOOKED[0] in r.stdout, r.stdout + r.stderr
    bank = tree / HOOKED[0]
    text = bank.read_text()
    # A patch made before one of its context lines changed does not apply with no fuzz.
    include = '#include "pm/resonators/mode_kernels.hpp"\n'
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
