#!/usr/bin/env python3
# -- Scripts / The frozen reference: a copy of the step's code that the live code is held against --
# OBJECT:    makes and checks tests/reference: copies, byte for byte and as of one commit, of the
#            core's files that T21's scenes step and of T21's own headers, and MANIFEST.sha256,
#            which names the commit and every file's SHA-256.
# INVARIANT: `freeze` copies committed text only, never what stands in the working tree, and copies
#            everything the roots include and the sources named after it, or nothing: an include it
#            cannot find stops it. It empties the comparison's three lists of what is not compared.
#            `check` passes only if the folder's core/ and tests/ hold the manifest's files, each
#            with its sum, and no other; where the commit is at hand, they are its files. It changes
#            nothing.
# ENFORCED:  test: tests/python/test_freeze_reference.py (this tree's folder; in a small repository
#            of its own, each rule by the smallest change that breaks it).
# SEE:       tests/reference/CMakeLists.txt (how the copies are built, in a namespace of their own);
#            tests/cpp/t21/test_t21_frozen.cpp (the comparison); ADR-0003 7.3 (ReferenceCluster).
"""Freeze the step's code as T21's reference, or check that the frozen copy is what it says.

    freeze_reference.py freeze [REVISION]    copy the files as of REVISION (HEAD), with a manifest
    freeze_reference.py check                the folder against its manifest, and against its commit
                                             if this clone has it
    freeze_reference.py check --with-commit  the same, and failed if the clone has not (CI's lint
                                             job, which fetches it: an edited copy could bring its
                                             own sum)
    freeze_reference.py commit               print the commit

Why. Two paths of today's code can agree with each other and both be wrong: the serial step and the
job path share their kernels, their plan and their contact solve, and a change of one of those
changes both. So T21 also holds today's step against a step that does not change: the code of one
commit, built into the same test program under another name, on whatever machine and compiler the
test runs. A change that promises the same bits (ADR-0003's Level 0) must then give them.

What is copied. The two headers in ROOTS, everything they include, and the core's sources that
define what those headers declare. A header's source has its name, or begins with it
(substep_table.hpp: substep_table.cpp and substep_table_data.cpp); one that is called otherwise is
missed, and the test program then does not link. T21's scene library is copied with the core, so
that the reference builds its scenes with the code of its own time.

When to freeze again. When T21 has a scene that the frozen code does not know, or one that has
changed, or its records a quantity that is new or has another meaning: test_t21_frozen.cpp then
names it in one of its three lists, which `freeze` empties. Freeze in a pull request of its own,
from a merge into main. Each of those has passed the comparison with the old copy, so the old
reference and the new one agree on all that was compared, and there the new freeze hides
nothing. What stood in the lists was held against nothing meanwhile: hold it now, by two builds,
of the commit that listed it and of the one you freeze (scripts/level0). In the pull request
that changes the step a freeze would hide just what that one must show.

A change that is meant to alter the bits is the one exception: an approved Level-1 change, one of
the discretization, or new default data (the copy has its own tables, and a scene built from the
defaults changes with them). Such a change stands in a commit by itself, with its evidence, and the
next commit of the same pull request freezes from that one. What else the pull request changes comes
after the freeze, where the comparison sees it. Never freeze to make a failing comparison pass.

Exit status: 0, or 1 if the folder is not what the manifest says (or, asked for, its commit is not
here), or 2 for a bad argument, a file that is missing from the revision, or no git.
"""

from __future__ import annotations

import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path, PurePosixPath

REPO = Path(__file__).resolve().parents[1]
FOLDER = "tests/reference"
MANIFEST = "MANIFEST.sha256"
COPIES = (
    "core",
    "tests",
)  # the folders of FOLDER that hold copies; what lies beside them is not frozen

# T21's frame: the scene library, and the driver with the records and the serial step's stepper.
ROOTS = ("tests/cpp/t21/driver.hpp", "tests/cpp/t21/scenes.hpp")
# Where an include in quotes is looked up, as the test targets' include paths have it.
INCLUDE_PATHS = ("core/include", "tests/cpp")
SOURCES = "core/src"

# The comparison, and its lists of the scenes and quantities that have no frozen twin.
COMPARISON = "tests/cpp/t21/test_t21_frozen.cpp"
LISTS = ("kNotFrozenYet", "kNotRecordedYet", "kRecordedOtherwise")
LIST = re.compile(
    rf"^(const std::vector<std::string_view> (?:{'|'.join(LISTS)}) =)\s*\{{[^}}]*\}};",
    re.MULTILINE,
)

INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)"', re.MULTILINE)
HEAD = "# T21's frozen reference: copies of these files as of commit "


class Refused(Exception):
    """What cannot be done, in words for the person who asked."""


def git(repo: Path, *args: str) -> bytes:
    """git's output in `repo`; Refused with its own words if it fails."""
    try:
        done = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, check=False)
    except OSError as error:
        raise Refused(f"git does not run: {error}") from error
    if done.returncode != 0:
        raise Refused(done.stderr.decode(errors="replace").strip() or f"git {args[0]} failed")
    return done.stdout


class Revision:
    """The files of one commit."""

    def __init__(self, repo: Path, name: str) -> None:
        self.repo = repo
        self.commit = git(repo, "rev-parse", "--verify", f"{name}^{{commit}}").decode().strip()
        listed = git(repo, "ls-tree", "-r", "-z", "--name-only", self.commit).decode()
        self.files = frozenset(listed.split("\0")) - {""}

    def read(self, path: str) -> bytes:
        """A file's bytes as committed."""
        return git(self.repo, "cat-file", "blob", f"{self.commit}:{path}")


def included(revision: Revision, path: str, text: str) -> list[str]:
    """The files that `path` includes in quotes, as a compiler would find them: beside it first,
    then along INCLUDE_PATHS. Refused if one is nowhere."""
    found = []
    for name in INCLUDE.findall(text):
        places = [
            PurePosixPath(path).parent / name,
            *(PurePosixPath(p) / name for p in INCLUDE_PATHS),
        ]
        place = next((str(p) for p in places if str(p) in revision.files), None)
        if place is None:
            raise Refused(f"{path} includes {name}, which {revision.commit[:12]} does not have")
        found.append(place)
    return found


def sources_of(revision: Revision, header: str) -> list[str]:
    """The core's sources that define what `header` declares: those named after it."""
    if not header.startswith("core/include/"):
        return []
    stem = PurePosixPath(header).stem
    return [
        f
        for f in sorted(revision.files)
        if f.startswith(f"{SOURCES}/")
        and f.endswith(".cpp")
        and (PurePosixPath(f).stem == stem or PurePosixPath(f).stem.startswith(f"{stem}_"))
    ]


def needed(revision: Revision) -> dict[str, bytes]:
    """The files to copy, each with its bytes: ROOTS, and what they lead to."""
    for root in ROOTS:
        if root not in revision.files:
            raise Refused(f"{revision.commit[:12]} has no {root}")
    files: dict[str, bytes] = {}
    waiting = list(ROOTS)
    while waiting:
        path = waiting.pop()
        if path in files:
            continue
        files[path] = revision.read(path)
        waiting += included(revision, path, files[path].decode())
        waiting += sources_of(revision, path)
    return dict(sorted(files.items()))


def manifest(commit: str, files: dict[str, bytes]) -> str:
    """The manifest's text."""
    head = [
        f"{HEAD}{commit}",
        "# Do not edit them. What for, and when to freeze again: scripts/freeze_reference.py.",
    ]
    sums = [f"{hashlib.sha256(data).hexdigest()}  {path}" for path, data in files.items()]
    return "\n".join([*head, *sums, ""])


def without_lists(repo: Path) -> str:
    """The comparison's text as it stands in the working tree, its three lists empty."""
    try:
        text = (repo / COMPARISON).read_text()
    except OSError as error:
        raise Refused(f"no comparison: {error}") from error
    text, lists = LIST.subn(r"\1 {};", text)
    if lists != len(LISTS):
        raise Refused(f"{COMPARISON} has {lists} of its three lists: {', '.join(LISTS)}")
    return text


def freeze(repo: Path, name: str) -> str:
    """Copies the files as of revision `name`, writes the manifest and empties the comparison's
    lists. What was done, in a line, which warns of a commit that is no merge into main."""
    revision = Revision(repo, name)
    files = needed(revision)
    comparison = without_lists(repo)
    folder = repo / FOLDER
    for part in COPIES:
        shutil.rmtree(folder / part, ignore_errors=True)
    for path, data in files.items():
        copy = folder / path
        copy.parent.mkdir(parents=True, exist_ok=True)
        copy.write_bytes(data)
    (folder / MANIFEST).write_text(manifest(revision.commit, files))
    (repo / COMPARISON).write_text(comparison)
    done = f"{len(files)} files as of {revision.commit[:12]}, and {COMPARISON} lists nothing"
    try:
        merges = git(repo, "rev-list", "--first-parent", "origin/main").decode().split()
    except Refused:
        merges = []
    if revision.commit not in merges:
        done += ". It is no merge into origin/main: did it pass the comparison with the old copy?"
    return done


def read_manifest(folder: Path) -> tuple[str, dict[str, str]]:
    """The commit that the manifest names, and the files' sums by path."""
    try:
        lines = (folder / MANIFEST).read_text().splitlines()
    except OSError as error:
        raise Refused(f"no manifest: {error}") from error
    if not lines or not lines[0].startswith(HEAD):
        raise Refused(f"{MANIFEST} does not begin with its commit")
    sums = {}
    for line in lines:
        if line.startswith("#"):
            continue
        digest, _, path = line.partition("  ")
        if not re.fullmatch(r"[0-9a-f]{64}", digest) or not path:
            raise Refused(f"{MANIFEST} has a line that is no sum and path: {line!r}")
        sums[path] = digest
    return lines[0].removeprefix(HEAD).strip(), sums


def check(repo: Path, with_commit: bool = False) -> tuple[list[str], str]:
    """What is wrong with the folder (empty: nothing), and what it was held against. `with_commit`:
    that this clone does not have the commit is wrong too."""
    folder = repo / FOLDER
    commit, sums = read_manifest(folder)
    here = {
        p.relative_to(folder).as_posix(): p
        for part in COPIES
        for p in (folder / part).rglob("*")
        if p.is_file()
    }
    wrong = [f"{path}: missing" for path in sorted(sums.keys() - here.keys())]
    wrong += [f"{path}: not in the manifest" for path in sorted(here.keys() - sums.keys())]
    wrong += [
        f"{path}: edited (its sum is not the manifest's)"
        for path in sorted(sums.keys() & here.keys())
        if hashlib.sha256(here[path].read_bytes()).hexdigest() != sums[path]
    ]
    try:
        revision = Revision(repo, commit)
    except Refused:
        if with_commit:
            wrong.append(f"its commit is not in this clone (git fetch --depth=1 origin {commit})")
        return wrong, f"the manifest alone: {commit[:12]} is not in this clone"
    if (folder / MANIFEST).read_text() != manifest(revision.commit, needed(revision)):
        wrong.append(f"{MANIFEST}: not what freezing {commit[:12]} writes")
    return wrong, f"the manifest and {commit[:12]}"


def main(argv: list[str]) -> int:
    """The command line above."""
    try:
        if argv[:1] == ["freeze"] and len(argv) <= 2:
            print(f"freeze_reference: {freeze(REPO, argv[1] if len(argv) == 2 else 'HEAD')}")
            return 0
        if argv == ["commit"]:
            print(read_manifest(REPO / FOLDER)[0])
            return 0
        if argv in (["check"], ["check", "--with-commit"]):
            wrong, against = check(REPO, with_commit=len(argv) == 2)
            for line in wrong:
                print(f"freeze_reference: {line}")
            print(f"freeze_reference: {'FAILED' if wrong else 'ok'}, against {against}")
            return 1 if wrong else 0
    except Refused as why:
        print(f"freeze_reference: {why}", file=sys.stderr)
        return 2
    print(__doc__.split("\n\n")[1], file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
