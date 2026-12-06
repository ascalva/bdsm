"""The tracked C++ sources are clang-format clean, whole files, as CI's lint job checks them.

CI's lint step runs the pinned clang-format wheel (pyproject's dev group) with --dry-run --Werror
on every file that `git ls-files '*.cpp' '*.hpp'` lists. A check of only the lines a change
touched misses what the change does to the lines next to them: A3's new `RunSlot::engaged` moved
the trailing-comment alignment of the unchanged line above it (`RunSlot::ports` in cluster.hpp),
and CI's step failed there. This test runs the same check with the same wheel, so a plain
`uv run pytest` catches it before CI does.
"""

from __future__ import annotations

import re
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]

# Files that A2 (the host update service, merged as c133816) left unformatted, with their
# violation counts at c8cc3ba; CI's lint step has failed on them since that merge (PROGRESS keeps
# it open). A count may only fall, and a file leaves this table once it is clean.
UNFORMATTED = {
    "bench/bench_host_updates.cpp": 12,
    "core/include/pm/junctions/host_update.hpp": 11,
    "tests/cpp/test_host_updates.cpp": 34,
    "tests/cpp/test_realtime.cpp": 6,
}

VIOLATION = re.compile(r"^(.+?):(\d+):\d+: error: code should be clang-formatted", re.MULTILINE)


def pinned_clang_format() -> str:
    """The clang-format binary of the wheel that uv installs from the lock (dev group)."""
    wheel = pytest.importorskip("clang_format", reason="no clang-format wheel (dev group)")
    return wheel.get_executable("clang-format")


def tracked_cpp_sources() -> list[str]:
    """CI's file list (`git ls-files '*.cpp' '*.hpp'`), less files deleted from the work tree."""
    try:
        proc = subprocess.run(
            ["git", "ls-files", "-z", "*.cpp", "*.hpp"],
            cwd=REPO,
            capture_output=True,
            text=True,
            check=True,
            timeout=60,
        )
    except (OSError, subprocess.SubprocessError):
        pytest.skip("not a git checkout")
    return [f for f in proc.stdout.split("\0") if f and (REPO / f).is_file()]


def clang_format_violations(exe: str, files: list[str]) -> dict[str, list[int]]:
    """The lines `clang-format --dry-run --Werror` reports, by file."""
    proc = subprocess.run(
        [exe, "--dry-run", "--Werror", *files],
        cwd=REPO,
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    found: dict[str, list[int]] = {}
    for path, line in VIOLATION.findall(proc.stderr):
        found.setdefault(path, []).append(int(line))
    # A failure that reports no violation is something else (a bad .clang-format, say).
    assert proc.returncode == 0 or found, proc.stderr[-2000:]
    return found


def test_tracked_cpp_sources_are_clang_format_clean() -> None:
    files = tracked_cpp_sources()
    assert "core/include/pm/junctions/cluster.hpp" in files
    found = clang_format_violations(pinned_clang_format(), files)

    unlisted = {path: lines for path, lines in found.items() if path not in UNFORMATTED}
    assert not unlisted, (
        "not clang-format clean (fix: uv run --only-group dev clang-format -i <file>): "
        + "; ".join(f"{path} lines {lines}" for path, lines in sorted(unlisted.items()))
    )
    grown = {
        path: len(found[path])
        for path, allowed in UNFORMATTED.items()
        if len(found.get(path, [])) > allowed
    }
    assert not grown, f"more violations than UNFORMATTED allows: {grown}"
    clean = sorted(path for path in UNFORMATTED if path not in found)
    assert not clean, f"clean now, so remove them from UNFORMATTED: {clean}"
