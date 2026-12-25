#!/usr/bin/env python3
"""A protocol mutant's patch applied to a copy of the core headers it changes (the P3 plan, P3.2:
each mutant a checked patch, applied at build time to a generated copy of the real header, as
scripts/level0 applies its digest patch; the core carries no mutant switch).

    apply_patch.py --tree DIR --out OUT PATCH
        Write each file PATCH changes, taken from DIR, with PATCH applied, to OUT/<its path>. Every
        hunk must match its file exactly at the lines it names: no offset and no fuzz, as
        `patch -p1 -F0` would apply it. A hunk that does not match, or a patch that changes
        nothing, writes nothing and exits 1, naming the hunk: regenerate the patch after a change
        to the lines it touches, rather than let it mutate other code or none.

    apply_patch.py --check --tree DIR PATCH...
        The same for every PATCH, writing nothing: exit 0 if each applies to DIR.

The build runs the first form for each mutant (tests/cpp/CMakeLists.txt, bdsm_add_mutant), and
tests/python/test_mutants.py the second on every patch, so a header change that a patch no longer
fits fails before any mutant is built against it.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

HUNK = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")


@dataclass
class Hunk:
    old_start: int  # 1-based, as the header writes it
    old_count: int
    new_start: int
    new_count: int
    lines: list[str] = field(default_factory=list)  # each with its ' ', '-' or '+' and its "\n"


@dataclass
class FilePatch:
    path: str  # relative to the tree (the "+++ b/" path)
    hunks: list[Hunk] = field(default_factory=list)


class PatchError(Exception):
    pass


def _lines(text: str) -> list[str]:
    """text's lines, each with its "\\n", split at "\\n" alone, as diff and patch split them."""
    return [line + "\n" for line in text.split("\n")[:-1]] if text else []


def parse(text: str) -> list[FilePatch]:
    """The files and hunks of a unified diff, with a/ and b/ prefixes (as git writes them)."""
    files: list[FilePatch] = []
    lines = _lines(text)
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("--- "):
            if i + 1 >= len(lines) or not lines[i + 1].startswith("+++ "):
                raise PatchError(f"line {i + 1}: '---' without its '+++'")
            new = lines[i + 1][4:].split("\t")[0].strip()
            if not new.startswith("b/"):
                raise PatchError(f"line {i + 2}: the new file's path must start with b/ (-p1)")
            files.append(FilePatch(new[2:]))
            i += 2
            continue
        m = HUNK.match(line)
        if m:
            if not files:
                raise PatchError(f"line {i + 1}: a hunk before any file")
            h = Hunk(
                int(m.group(1)),
                int(m.group(2) or 1),
                int(m.group(3)),
                int(m.group(4) or 1),
            )
            i += 1
            old = new = 0
            while (old < h.old_count or new < h.new_count) and i < len(lines):
                body = lines[i]
                if body.startswith("\\"):
                    raise PatchError(
                        f"line {i + 1}: a file without a final line break is not supported"
                    )
                tag = body[:1]
                if tag == " ":
                    old += 1
                    new += 1
                elif tag == "-":
                    old += 1
                elif tag == "+":
                    new += 1
                else:
                    raise PatchError(f"line {i + 1}: not a hunk line: {body!r}")
                h.lines.append(body)
                i += 1
            if old != h.old_count or new != h.new_count:
                raise PatchError(f"hunk {line.strip()}: its lines do not add up to its header")
            files[-1].hunks.append(h)
            continue
        i += 1  # diff, index and other lines between files
    if not files or any(not f.hunks for f in files):
        raise PatchError("no file with hunks")
    return files


def apply(tree: Path, patch: Path) -> dict[str, str]:
    """Each file the patch changes, as the patch leaves it. Raises PatchError on any mismatch."""
    out: dict[str, str] = {}
    for fp in parse(patch.read_text(encoding="utf-8")):
        src = tree / fp.path
        if not src.is_file():
            raise PatchError(f"{fp.path}: no such file in {tree}")
        with src.open(encoding="utf-8", newline="") as f:
            text = f.read()
        old = _lines(text)
        new: list[str] = []
        pos = 0  # 0-based index into old
        for h in fp.hunks:
            start = h.old_start - 1 if h.old_count > 0 else h.old_start
            if start < pos or start + h.old_count > len(old):
                raise PatchError(
                    f"{fp.path}: hunk at line {h.old_start} lies outside the file or overlaps"
                )
            if h.new_start - 1 != (start + len(new) - pos) and h.old_count > 0:
                raise PatchError(
                    f"{fp.path}: hunk at line {h.old_start} names new line {h.new_start}"
                )
            new += old[pos:start]
            expected = [line[1:] for line in h.lines if line[0] in " -"]
            if old[start : start + h.old_count] != expected:
                raise PatchError(
                    f"{fp.path}: hunk at line {h.old_start} does not match the file there "
                    "(no offset, no fuzz): regenerate the patch"
                )
            new += [line[1:] for line in h.lines if line[0] in " +"]
            pos = start + h.old_count
        new += old[pos:]
        result = "".join(new)
        if result == text:
            raise PatchError(f"{fp.path}: the patch changes nothing")
        out[fp.path] = result
    return out


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--tree", type=Path, required=True)
    p.add_argument("--out", type=Path)
    p.add_argument("--check", action="store_true")
    p.add_argument("patches", type=Path, nargs="+")
    args = p.parse_args(argv)
    if not args.check and (args.out is None or len(args.patches) != 1):
        p.error("give --out and one patch, or --check")
    status = 0
    for patch in args.patches:
        try:
            files = apply(args.tree, patch)
        except (OSError, PatchError) as e:
            print(f"apply_patch.py: {patch.name}: {e}", file=sys.stderr)
            status = 1
            continue
        if args.check:
            print(f"{patch.name}: applies to {args.tree} ({', '.join(sorted(files))})")
            continue
        for rel, text in files.items():
            dest = args.out / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            with dest.open("w", encoding="utf-8", newline="") as f:
                f.write(text)
    return status


if __name__ == "__main__":
    sys.exit(main())
