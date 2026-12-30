"""The mutants' patches (scripts/mutants): the protocol's and the cluster's job path's (the P3 plan,
P3.2 to P3.5), the live set's (P2), the block pools' (the P6 plan, P6.1 to P6.3) and the engine
facade's (P6.4).

Each mutant is a patch the build applies to a copy of the file it changes
(scripts/mutants/apply_patch.py, from tests/cpp/CMakeLists.txt's bdsm_add_mutant): every hunk
exactly at the lines it names, no offset and no fuzz. The protocol's mutants (M) change the core:
P3.2's the job protocol's headers (core/include/bdsm/rt/), P3.3's the cluster's job path and the
code both paths call (core/include/bdsm/junctions/) and the protocol's join and floating-point copy,
P3.4's also the banks' range form (core/include/bdsm/resonators/) and an assembly's trailing output
unit (core/include/bdsm/assemblies/), P3.5's the strings' range form
(core/include/bdsm/resonators/), P2's the live set (core/include/bdsm/junctions/cluster_live.hpp).
Five of P3.2's are built a second time, against several real clusters in one job (P3.5). The block
pools' (W, the P6 plan's P6.1 to P6.3) change pools/include/bdsm/pools/block_pool.hpp, from P6.2 on
thread_class.hpp and timed_spin.hpp, and from P6.3 on the workgroups' headers (pools/workgroups,
macOS only); the
facade's and the stub piano's job's (W13 and W14, P6.4) the core's two sources of those names. Only
M6a's binary is in the default build (its expected failure is in the tsan label), W8's in a Linux
rtsan build and W15's in a macOS one (ctest runs them there, where the sanitizer sees them);
scripts/mutants/run.sh builds and runs the others, its table. So these checks keep every patch
fitted to the tree: a change to a line a patch touches fails here, before any mutant is built
against other code, until the patch is regenerated.
"""

from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
MUTANTS = REPO / "scripts" / "mutants"
APPLY = MUTANTS / "apply_patch.py"
PATCHES = sorted(MUTANTS.glob("*.patch"))
# The table (scripts/mutants/run.sh) and the build (tests/cpp/CMakeLists.txt) name these.
NAMES = (
    *("M5", "M6a", "M6b", "M7", "M8", "M9", "M14", "M22a", "M22b"),  # P3.2's: the job protocol
    *("M1", "M2", "M3", "M4", "M11", "M12a", "M12b", "M13", "M15", "M16", "M18", "M19"),  # P3.3's
    *("M10", "M17", "M20", "M21"),  # P3.4's: the groups' runs, the ranges, the trailing unit
    *("M23", "M24"),  # P3.5's: a split string's units
    *("M25a", "M25b", "M25c", "M26"),  # P2's: the live set
    *("M27a", "M27b", "M28"),  # the quiet keys'
    *("W1", "W2", "W3a", "W3b", "W4", "W5", "W6a", "W6b"),  # P6.1's: the block pool
    *("W20", "W21"),  # the block pool's rests, one after the other
    *("W8", "W9", "W10", "W10b", "W18", "W19"),  # P6.2's: the real-time pool, its class and waits
    *("W11", "W12", "W15", "W16"),  # P6.3's: the macOS workgroups
    *("W13", "W14"),  # P6.4's: the stub piano's job and the engine facade
    *("W17",),  # P6.5's: the plug-ins' pool
)
# P3.2's that the table and the build name a second time, NAME_joint: the same patch, checked on
# several real clusters in one job (P3.5; tests/cpp/t21/test_t21_joint_mutants.cpp).
JOINT = ("M7", "M8", "M9", "M22a", "M22b")
# Named a second time as NAME_frozen: against the frozen reference, whose side has no mutant (P1.2;
# tests/cpp/t21/test_t21_frozen.cpp).
FROZEN = ("M18", "M19")
# And as NAME_turns: in chosen orders, a participant at a time (P1.4), the protocol's on the
# synthetic job (tests/cpp/test_turns.cpp) and the cluster's on T21's scenes
# (tests/cpp/t21/test_t21_turns.cpp).
TURNS = ("M6a", "M7", "M8", "M9", "M14", "M22b")
TURNS_T21 = ("M1", "M2", "M3", "M4", "M10", "M20")
# Not in the table: the builds it uses (dev, tsan) have no target for these; ctest runs them, under
# this test's name, in the one build that can see the mutation.
CTEST_ONLY = {"W8": "mutant_W8_wake"}
# In the table and in ctest: the table's run sees the audio thread release a workgroup, ctest's (a
# macOS rtsan build) the free that follows.
CTEST_TOO = {"W15": "mutant_W15_free"}
# The files each family may change: the protocol's mutants (M) the core's rt/ headers and, from
# P3.3 on, its junctions/ headers (the cluster's job path and the code both paths call), from P3.4
# on its resonators/ and assemblies/ headers (the banks' range form, the trailing output unit); the
# pools' (W) the block pool's header, from P6.2 on the workers' class header (the clamp), from P6.3
# on the private interval's and the workgroup ring's, in P6.4 the facade's and the stub piano's
# sources, and since the bound of 26 December 2026 the header of the real-time workers' wait.
ALLOWED = {
    "M": (
        "core/include/bdsm/rt/",
        "core/include/bdsm/junctions/",
        "core/include/bdsm/resonators/",
        "core/include/bdsm/assemblies/",
    ),
    "W": (
        "pools/include/bdsm/pools/block_pool.hpp",
        "pools/include/bdsm/pools/thread_class.hpp",
        "pools/include/bdsm/pools/timed_spin.hpp",
        "pools/workgroups/include/bdsm/pools/work_interval.hpp",
        "pools/workgroups/include/bdsm/pools/workgroup_ring.hpp",
        "core/src/engine/engine.cpp",
        "core/src/engine/stub_piano.cpp",
        "plugin/common/worker_pool.hpp",
    ),
}


def apply(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(APPLY), *args], capture_output=True, text=True, check=False
    )


def test_every_mutant_named_by_the_table_has_its_patch() -> None:
    assert sorted(p.stem for p in PATCHES) == sorted(NAMES)
    table = (MUTANTS / "run.sh").read_text()
    build = (REPO / "tests" / "cpp" / "CMakeLists.txt").read_text()
    for name in NAMES:
        assert (f'"{name}|' in table) == (name not in CTEST_ONLY), name
        assert name in build, name
    for name in JOINT:
        assert f'"{name}_joint|' in table, name
    assert f"foreach(m {' '.join(JOINT)})" in build and "SUFFIX _joint" in build
    for name in FROZEN:
        assert f'"{name}_frozen|' in table, name
    assert f"foreach(m {' '.join(FROZEN)})" in build and "SUFFIX _frozen" in build
    for name in (*TURNS, *TURNS_T21):
        assert f'"{name}_turns|' in table, name
    assert f"foreach(m {' '.join(TURNS)})" in build and "test_turns.cpp SUFFIX _turns" in build
    assert f"foreach(m {' '.join(TURNS_T21)})" in build
    assert "t21/test_t21_turns.cpp SUFFIX _turns" in build
    for test in (*CTEST_ONLY.values(), *CTEST_TOO.values()):
        assert f"add_test(NAME {test} " in build, test


def test_every_mutant_patch_applies_to_this_tree_with_no_fuzz() -> None:
    r = apply("--check", "--tree", str(REPO), *map(str, PATCHES))
    assert r.returncode == 0, r.stdout + r.stderr
    assert len(r.stdout.splitlines()) == len(PATCHES)


@pytest.mark.parametrize("patch", PATCHES, ids=lambda p: p.stem)
def test_each_patch_changes_only_its_familys_files_and_marks_its_mutation(patch: Path) -> None:
    text = patch.read_text()
    files = [line[6:].strip() for line in text.splitlines() if line.startswith("+++ b/")]
    assert files and all(f.startswith(ALLOWED[patch.stem[0]]) for f in files), files
    added = [
        line for line in text.splitlines() if line.startswith("+") and not line.startswith("+++")
    ]
    assert any(patch.stem in line for line in added), "an added line names the mutant"


@pytest.mark.skipif(shutil.which("patch") is None, reason="no patch(1)")
@pytest.mark.parametrize("patch", PATCHES, ids=lambda p: p.stem)
def test_patch1_applies_each_with_no_fuzz_as_apply_patch_does(patch: Path, tmp_path: Path) -> None:
    # The same files from patch(1) -F0 as from apply_patch.py: ordinary unified diffs.
    ours = tmp_path / "ours"
    theirs = tmp_path / "theirs"
    r = apply("--tree", str(REPO), "--out", str(ours), str(patch))
    assert r.returncode == 0, r.stderr
    changed = [p.relative_to(ours) for p in ours.rglob("*") if p.is_file()]
    for rel in changed:
        (theirs / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(REPO / rel, theirs / rel)
    with patch.open("rb") as f:
        r = subprocess.run(
            ["patch", "-s", "-f", "-p1", "-F0", "-d", str(theirs)],
            stdin=f,
            capture_output=True,
            text=True,
            check=False,
        )
    assert r.returncode == 0, r.stdout + r.stderr
    for rel in changed:
        assert (ours / rel).read_text() == (theirs / rel).read_text(), rel


def test_a_patch_whose_lines_moved_or_changed_is_refused(tmp_path: Path) -> None:
    patch = MUTANTS / "M5.patch"
    rel = "core/include/bdsm/rt/sync.hpp"
    tree = tmp_path / "tree"
    (tree / rel).parent.mkdir(parents=True)
    text = (REPO / rel).read_text()
    # A line inserted above the hunk: the lines it names have moved (no offset is taken).
    (tree / rel).write_text("// moved\n" + text)
    r = apply("--tree", str(tree), "--out", str(tmp_path / "out"), str(patch))
    assert r.returncode == 1 and "does not match" in r.stderr, r.stderr
    assert not (tmp_path / "out").exists()  # nothing written
    # The mutated line itself changed: no fuzz either.
    line = (
        "  w.count.store(w.count.load(std::memory_order_relaxed) + 1, std::memory_order_release);\n"
    )
    assert text.count(line) == 1
    (tree / rel).write_text(text.replace(line, line.replace("+ 1", "+ 1U")))
    r = apply("--check", "--tree", str(tree), str(patch))
    assert r.returncode == 1 and "does not match" in r.stderr, r.stderr
    # A patch that changes nothing is no mutant.
    same = tmp_path / "same.patch"
    same.write_text(
        "--- a/core/include/bdsm/rt/sync.hpp\n+++ b/core/include/bdsm/rt/sync.hpp\n"
        "@@ -1,1 +1,1 @@\n"
        f" {text.splitlines()[0]}\n"
    )
    (tree / rel).write_text(text)
    r = apply("--check", "--tree", str(tree), str(same))
    assert r.returncode == 1 and "changes nothing" in r.stderr, r.stderr
