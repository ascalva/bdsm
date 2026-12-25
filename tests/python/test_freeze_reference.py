# -- Tests / The frozen reference: scripts/freeze_reference.py ------------------------------------
# OBJECT:    the script that copies one commit's step into tests/reference and checks the copy: on
#            this tree's folder, and in a small repository of its own.
# INVARIANT: the folder of this tree is what its manifest says; a changed, missing or added file
#            fails the check and is named; freezing the same commit twice writes the same bytes;
#            what stands uncommitted in the working tree is never frozen; after a freeze the
#            comparison's three lists of what is not compared are empty.
# ENFORCED:  test (these), in `uv run pytest`.
# SEE:       scripts/freeze_reference.py (its overview); tests/cpp/t21/test_t21_frozen.cpp (what the
#            copies are for).
"""T21's frozen reference is a copy that nobody has edited, and the script would notice an edit."""

from __future__ import annotations

import importlib.util
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "freeze_reference.py"

spec = importlib.util.spec_from_file_location("freeze_reference", SCRIPT)
assert spec is not None and spec.loader is not None
fr = importlib.util.module_from_spec(spec)
sys.modules["freeze_reference"] = fr
spec.loader.exec_module(fr)

# A step in small: the two roots, a header of the core with two sources, one that nothing needs.
FILES = {
    "tests/cpp/t21/driver.hpp": (
        '#include <vector>\n#include "bdsm/step.hpp"\n#include "scene.hpp"\n'
    ),
    "tests/cpp/t21/scenes.hpp": '  #  include "t21/scene.hpp"\n// #include "t21/nowhere.hpp"\n',
    "tests/cpp/t21/scene.hpp": '#include "bdsm/step.hpp"\n',
    "tests/cpp/t21/candidates.hpp": '#include "t21/driver.hpp"\n',
    "core/include/bdsm/step.hpp": '#include "table.hpp"\n',
    "core/include/bdsm/table.hpp": "inline constexpr int kRows = 3;\n",
    "core/include/bdsm/other.hpp": "",
    "core/src/step.cpp": '#include "bdsm/step.hpp"\n',
    "core/src/table_data.cpp": '#include "bdsm/table.hpp"\n',
    "core/src/tables.cpp": "",
    "core/src/other.cpp": '#include "bdsm/other.hpp"\n',
    # The comparison, whose lists have an entry each, on one line, on several, and with a reason.
    fr.COMPARISON: """// ...
const std::vector<std::string_view> kNotFrozenYet = {"a_new_scene"};
const std::vector<std::string_view> kNotRecordedYet = {
    ".gained",
    ".gained_too"};
const std::vector<std::string_view> kRecordedOtherwise = {
    ".rate",  // no longer formed at rest
};
const std::vector<int> kNotOurs = {1};
""",
}
FROZEN = {
    "tests/cpp/t21/driver.hpp",
    "tests/cpp/t21/scenes.hpp",
    "tests/cpp/t21/scene.hpp",
    "core/include/bdsm/step.hpp",
    "core/include/bdsm/table.hpp",
    "core/src/step.cpp",
    "core/src/table_data.cpp",
}


def git(repo: Path, *args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@t", *args],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.strip()


def commit(repo: Path, files: dict[str, str]) -> str:
    for name, text in files.items():
        (repo / name).parent.mkdir(parents=True, exist_ok=True)
        (repo / name).write_text(text)
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "x")
    return git(repo, "rev-parse", "HEAD")


@pytest.fixture
def repo(tmp_path: Path) -> Path:
    git(tmp_path, "init", "-q")
    commit(tmp_path, FILES)
    return tmp_path


def copies(repo: Path) -> dict[str, str]:
    folder = repo / fr.FOLDER
    return {
        p.relative_to(folder).as_posix(): p.read_text() for p in folder.rglob("*") if p.is_file()
    }


def test_this_trees_reference_is_what_its_manifest_says() -> None:
    wrong, _against = fr.check(REPO)
    assert wrong == []


def test_what_the_step_needs_is_frozen_and_nothing_else(repo: Path) -> None:
    fr.freeze(repo, "HEAD")
    frozen = copies(repo)
    assert set(frozen) == FROZEN | {fr.MANIFEST}
    assert all(frozen[name] == FILES[name] for name in FROZEN)
    assert fr.check(repo)[0] == []


def test_a_freeze_empties_the_comparisons_lists(repo: Path) -> None:
    fr.freeze(repo, "HEAD")
    assert (
        (repo / fr.COMPARISON).read_text()
        == """// ...
const std::vector<std::string_view> kNotFrozenYet = {};
const std::vector<std::string_view> kNotRecordedYet = {};
const std::vector<std::string_view> kRecordedOtherwise = {};
const std::vector<int> kNotOurs = {1};
"""
    )
    # And this tree's comparison has the three, as the script looks for them.
    assert "kNotFrozenYet = {};" in fr.without_lists(REPO)
    # Without them nothing is copied either.
    before = copies(repo)
    commit(repo, {fr.COMPARISON: "", "core/include/bdsm/step.hpp": "// changed\n"})
    with pytest.raises(fr.Refused, match="0 of its three lists"):
        fr.freeze(repo, "HEAD")
    assert copies(repo) == before


def test_a_commit_that_is_no_merge_into_main_is_pointed_out(repo: Path) -> None:
    # main: the first commit, then a merge of a branch with one commit of its own.
    git(repo, "branch", "-M", "main")
    git(repo, "switch", "-q", "-c", "step")
    inside = commit(repo, {"core/src/table_data.cpp": "// better\n"})
    git(repo, "switch", "-q", "main")
    git(repo, "merge", "-q", "--no-ff", "-m", "m", "step")
    merge = git(repo, "rev-parse", "HEAD")
    warning = "no merge into origin/main"
    assert warning in fr.freeze(repo, merge)  # no origin/main at all
    git(repo, "update-ref", "refs/remotes/origin/main", merge)
    assert warning not in fr.freeze(repo, merge)
    assert warning in fr.freeze(repo, inside)


def test_freezing_the_same_commit_again_changes_nothing(repo: Path) -> None:
    first = git(repo, "rev-parse", "HEAD")
    fr.freeze(repo, "HEAD")
    before = copies(repo)
    # What is edited and not committed, and what a later commit changed, are not in it.
    (repo / "core/include/bdsm/step.hpp").write_text("an experiment\n")
    fr.freeze(repo, "HEAD")
    assert copies(repo) == before
    commit(repo, {"core/include/bdsm/step.hpp": '#include "table.hpp"\n// better\n'})
    assert fr.check(repo)[0] == []  # still what it says: the step of the first commit
    fr.freeze(repo, first)
    assert copies(repo) == before
    fr.freeze(repo, "HEAD")
    assert "better" in copies(repo)["core/include/bdsm/step.hpp"]


@pytest.mark.parametrize(
    ("change", "named"),
    [
        (lambda f: (f / "core/src/step.cpp").write_text("x"), "core/src/step.cpp: edited"),
        (lambda f: (f / "core/src/step.cpp").unlink(), "core/src/step.cpp: missing"),
        (
            lambda f: (f / "core/src/more.cpp").write_text(""),
            "core/src/more.cpp: not in the manifest",
        ),
    ],
)
def test_a_folder_that_was_touched_fails_and_names_the_file(repo: Path, change, named: str) -> None:
    fr.freeze(repo, "HEAD")
    change(repo / fr.FOLDER)
    wrong, _against = fr.check(repo)
    assert len(wrong) == 1 and wrong[0].startswith(named), wrong


def test_an_edit_that_brings_its_own_sum_fails_where_the_commit_is_known(repo: Path) -> None:
    fr.freeze(repo, "HEAD")
    folder = repo / fr.FOLDER
    was = fr.hashlib.sha256((folder / "core/src/step.cpp").read_bytes()).hexdigest()
    (folder / "core/src/step.cpp").write_text("x")
    now = fr.hashlib.sha256(b"x").hexdigest()
    manifest = folder / fr.MANIFEST
    line = "  core/src/step.cpp"
    manifest.write_text(manifest.read_text().replace(was + line, now + line))
    assert fr.check(repo)[0] == [
        f"{fr.MANIFEST}: not what freezing {git(repo, 'rev-parse', 'HEAD')[:12]} writes"
    ]
    # A clone without that commit, as CI's is, has the sums alone to go by.
    manifest.write_text(manifest.read_text().replace(git(repo, "rev-parse", "HEAD"), "0" * 40))
    wrong, against = fr.check(repo)
    assert wrong == [] and "not in this clone" in against
    wrong, _against = fr.check(repo, with_commit=True)
    assert len(wrong) == 1 and "its commit is not in this clone" in wrong[0]


def test_what_cannot_be_frozen_is_refused_and_leaves_the_folder(repo: Path) -> None:
    fr.freeze(repo, "HEAD")
    before = copies(repo)
    commit(repo, {"core/include/bdsm/step.hpp": '#include "bdsm/gone.hpp"\n'})
    with pytest.raises(fr.Refused, match=r"step\.hpp includes bdsm/gone\.hpp"):
        fr.freeze(repo, "HEAD")
    with pytest.raises(fr.Refused):
        fr.freeze(repo, "no-such-revision")
    assert copies(repo) == before


def test_the_command_line(tmp_path: Path) -> None:
    def run(*args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(SCRIPT), *args], capture_output=True, text=True, check=False
        )

    done = run("check")
    assert done.returncode == 0 and "ok, against" in done.stdout, done.stdout + done.stderr
    assert run("commit").stdout.strip() == fr.read_manifest(REPO / fr.FOLDER)[0]
    for args in ((), ("thaw",), ("check", "twice"), ("freeze", "HEAD", "again")):
        assert run(*args).returncode == 2
    assert "freeze_reference.py freeze [REVISION]" in run().stderr
    # Outside a repository, with no manifest: refused, not a traceback.
    alone = tmp_path / "scripts" / SCRIPT.name
    alone.parent.mkdir()
    alone.write_bytes(SCRIPT.read_bytes())
    done = subprocess.run(
        [sys.executable, str(alone), "check"], capture_output=True, text=True, check=False
    )
    assert done.returncode == 2 and "no manifest" in done.stderr
