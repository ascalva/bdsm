#!/usr/bin/env python3
"""The block layout's digest patch, kernel_digest.patch, made for a tree's call sites (Level 0,
ADR-0003 2.1; docs/PROGRESS.md, P5b's question 7).

    make_patch.py [--tree DIR] [--out FILE]
        Insert the digest hooks at the string kernels' call sites in DIR's ModalBank and
        StringLayout (DIR: this repository's working tree by default), add this directory's
        kernel_digest.hpp as core/include/bdsm/rt/kernel_digest.hpp, and write the unified diff, two
        lines of context and no timestamps, to FILE (default: this directory's
        kernel_digest.patch). Each hook goes between the code that must precede it and the code
        that must follow it (HOOKS below, with the forms older trees have of the first), which must
        meet exactly once in the file, at the start of a line: a call site that moved, changed or
        was copied stops the script with the hook's name and writes nothing, rather than hooking
        another line. The same tree gives the same file, byte for byte.

    make_patch.py --check [--tree DIR] [--patch FILE]
        Apply FILE (default: this directory's kernel_digest.patch) to a copy of DIR's two files
        with `patch -p1 -F0`, as run.sh applies it, and check that it gives the three files this
        script gives. Exit 0 if so; 1 if FILE does not apply with no fuzz or gives other files or
        other lines: regenerate it then (make_patch.py), and check that the hooks still hash what
        they hashed (sites below).

The sites (kernel_digest.hpp's fold numbers): StringLayout's run passes, a segment's free pass (1)
and its fused step (2), each followed by one fold (7) of whether the segment's padding is inert;
ModalBank's fused passes, its free pass (3) and its apply (4); and its generic passes, a board's
(5, 6). Each hashes q, v and dv mode by mode, then the flows, so trees whose columns are laid out
differently give the same digests for the same values. Two lines of context keep each hunk off the
lines the negated columns renamed, so the patch applies to the trees before them too (9eff653).

kernel_digest.contiguous.patch, for trees whose StringLayout keeps contiguous columns (e1d1bd1 and
before), is not made here: those trees do not change. Its kernel_digest.hpp is this one's
pointer-only form, hashing the same values in the same order; a change to the hash goes in both.
Its accumulators stay plain integers: those trees run no kernel on more than one thread, and the
sums are the same either way (this one's are relaxed atomics, for P3's threads).

This script replaces the three that made the patch in layers in P5b's artifacts
(b2/digest/make_patch.py, b3/digest/add_generic_hooks.py, b3/digest/layout_real_modes.py) and the
negated-columns step's edits (the zero sum, two lines of context).
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
MODAL_BANK = "core/include/bdsm/resonators/modal_bank.hpp"
STRING_LAYOUT = "core/include/bdsm/resonators/string_layout.hpp"
HEADER = "core/include/bdsm/rt/kernel_digest.hpp"
CONTEXT = 2


@dataclass(frozen=True)
class Hook:
    name: str  # kernel_digest.hpp's site, or "include"
    file: str  # the file in the tree
    before: str  # the code the hook follows: whole lines
    after: str  # the code that follows the hook, from the start of its line, after any whole
    #             `//` comment lines (COMMENT_LINES); "" for any
    text: str  # the hook: whole lines
    older: tuple[str, ...] = ()  # `before` as older trees write it, for a patch of a base's own


# Whole `//` comment lines that may stand between a hook's two anchors. A documentation pass puts
# a why-comment before a statement (docs/CODE-DOCS.md 5), which changes no code, so a hook's call
# site is still the same code; the hook goes right after `before`, ahead of those comments. Any
# other line between the anchors still stops the generator.
COMMENT_LINES = r"(?:[ \t]*//[^\n]*\n)*"

INCLUDE = '#include "bdsm/rt/kernel_digest.hpp"\n'
# A StringLayout segment's q and v columns, from its first block.
Q = "ModeColumn<T>(block(g) + column_at(P, kQ), block_stride(P), block_modes(P))"
V = "ModeColumn<T>(block(g) + column_at(P, kV), block_stride(P), block_modes(P))"
INERT = (
    "      BDSM_KERNEL_DIGEST_INERT(static_cast<std::size_t>(modes_[g]),\n"
    "                             static_cast<std::size_t>(offset_[g + 1] - offset_[g]),\n"
    f"                             {Q},\n"
    f"                             {V});\n"
)

HOOKS = (
    Hook("include", MODAL_BANK, '#include "bdsm/rt/arena.hpp"\n', "", INCLUDE),
    # ModalBank's fused free pass: q, v, dv, the free flows and the pass's own sums (out).
    Hook(
        "site 3",
        MODAL_BANK,
        "      flow_free_[static_cast<std::size_t>(a)] = flow_now_[static_cast<std::size_t>(a)]"
        " + out[a];\n",
        "  }\n",
        "    BDSM_KERNEL_DIGEST_FOLD(3, std::size_t{0}, static_cast<std::size_t>(n_), q_, v_, dv_,"
        " flow_free_.data(), P, out,\n"
        "                          P, nullptr, 0);\n",
    ),
    # Its fused apply: q, v, dv, the end flows and the dissipation.
    Hook(
        "site 4",
        MODAL_BANK,
        "    for (int a = 0; a < P; ++a) flow_end_[static_cast<std::size_t>(a)] = out[a];\n",
        "    return diss;\n",
        "    BDSM_KERNEL_DIGEST_FOLD(4, std::size_t{0}, static_cast<std::size_t>(n_), q_, v_, dv_,"
        " flow_end_.data(), P, &diss,\n"
        "                          1, nullptr, 0);\n",
    ),
    # Its generic free pass (more than four ports: a board): the free flows and flow_now.
    Hook(
        "site 5",
        MODAL_BANK,
        "    multi_dot(dv_.data(), flow_free_.data());\n"
        "    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a)"
        " flow_free_[a] += flow_now_[a];\n",
        "  }\n",
        "    BDSM_KERNEL_DIGEST_FOLD(5, std::size_t{0}, static_cast<std::size_t>(n_), q_.data(),"
        " v_.data(), dv_.data(),\n"
        "                          flow_free_.data(), p_, flow_now_.data(), p_, nullptr, 0);\n",
    ),
    # Its generic apply: the end flows and the dissipation.
    Hook(
        "site 6",
        MODAL_BANK,
        "    multi_dot(v_.data(), flow_end_.data());\n",
        "    return diss;\n",
        "    BDSM_KERNEL_DIGEST_FOLD(6, std::size_t{0}, static_cast<std::size_t>(n_), q_.data(),"
        " v_.data(), dv_.data(),\n"
        "                          flow_end_.data(), p_, &diss, 1, nullptr, 0);\n",
    ),
    Hook("include", STRING_LAYOUT, '#include "bdsm/rt/arena.hpp"\n', "", INCLUDE),
    # StringLayout's free pass of segment g: its modes, dv, the free flows and fn, before the
    # hybrid terms read them; then whether its padding is inert.
    Hook(
        "site 1",
        STRING_LAYOUT,
        "        for (int a = 0; a < P; ++a) ff[a] = fn[a] + out[a];\n      }\n",
        "      CBString<T>::hybrid_terms(",
        "      BDSM_KERNEL_DIGEST_FOLD(1, std::size_t{0}, static_cast<std::size_t>(modes_[g]),\n"
        f"                            {Q},\n"
        f"                            {V},\n"
        "                            dv_.data() + offset_[g], ff, P, fn, P, nullptr, 0);\n" + INERT,
    ),
    # Its fused step of segment g, the last statement of the segment's loop: the end flows, the
    # next free flows and the energies; then whether its padding is inert.
    Hook(
        "site 2",
        STRING_LAYOUT,
        "        fresh_[g] = kNextFree | kUntouched;\n      }\n",
        "    }\n",
        "      BDSM_KERNEL_DIGEST_FOLD(2, std::size_t{0}, static_cast<std::size_t>(modes_[g]),\n"
        f"                            {Q},\n"
        f"                            {V},\n"
        "                            dv_.data() + offset_[g], fe, P, next_free_.data() + g * pw, P,"
        " ef, P);\n" + INERT,
        older=("        fresh_[g] = 1;\n      }\n",),  # one flag, before the live set's second mark
    ),
)
FILES = (MODAL_BANK, STRING_LAYOUT)


def _read(path: Path) -> str:
    """A file's text as its bytes give it: UTF-8, every line break kept as it is."""
    with path.open(encoding="utf-8", newline="") as f:
        return f.read()


def _lines(text: str) -> list[str]:
    """text's lines, each with its "\\n", split at "\\n" alone, as diff and patch split them."""
    return [line + "\n" for line in text.split("\n")[:-1]] if text else []


def _span(start: int, count: int) -> str:
    """A unified diff's line range, as diff writes it: "first,count", the count left out when it
    is 1, and an empty range named by the line before it."""
    if count == 1:
        return f"{start + 1}"
    return f"{start},0" if count == 0 else f"{start + 1},{count}"


def _hunks(old: list[str], inserts: list[tuple[int, list[str]]]) -> list[str]:
    """The unified hunks of lines inserted into old, CONTEXT lines around each, insertions whose
    contexts meet in one hunk (as diff groups them). inserts: (index in old, lines), sorted."""
    groups: list[list[tuple[int, list[str]]]] = []
    for at, lines in inserts:
        if groups and at - groups[-1][-1][0] <= 2 * CONTEXT:
            groups[-1].append((at, lines))
        else:
            groups.append([(at, lines)])
    out: list[str] = []
    shift = 0
    for group in groups:
        start = max(0, group[0][0] - CONTEXT)
        end = min(len(old), group[-1][0] + CONTEXT)
        body: list[str] = []
        pos = start
        added = 0
        for at, lines in group:
            body += [" " + line for line in old[pos:at]]
            body += ["+" + line for line in lines]
            added += len(lines)
            pos = at
        body += [" " + line for line in old[pos:end]]
        n_old = end - start
        out.append(f"@@ -{_span(start, n_old)} +{_span(start + shift, n_old + added)} @@\n")
        out += body
        shift += added
    return out


def make(tree: Path) -> tuple[dict[str, str], str] | None:
    """Each file of the patch with the hooks in it (the two files and the header), and the patch;
    None, with each hook that could not be placed on stderr."""
    files: dict[str, str] = {}
    patch: list[str] = []
    errors: list[str] = []
    for rel in FILES:
        text = _read(tree / rel)
        if not text.endswith("\n"):
            errors.append(f"{rel}: no line break at the end")
            continue
        inserts: list[tuple[int, list[str]]] = []
        for hook in (h for h in HOOKS if h.file == rel):
            before = "|".join(re.escape(b) for b in (hook.before, *hook.older))
            found = [
                m.end(1)
                for m in re.finditer(
                    f"^({before})" + COMMENT_LINES + re.escape(hook.after), text, re.M
                )
            ]
            if len(found) != 1:
                errors.append(f"{rel}: {hook.name}: found {len(found)} times, not once")
                continue
            at = text.count("\n", 0, found[0])
            inserts.append((at, _lines(hook.text)))
        inserts.sort(key=lambda i: i[0])
        old = _lines(text)
        new = list(old)
        for at, lines in reversed(inserts):
            new[at:at] = lines
        files[rel] = "".join(new)
        patch += [f"--- a/{rel}\n", f"+++ b/{rel}\n", *_hunks(old, inserts)]
    header = _read(HERE / "kernel_digest.hpp")
    if not header.endswith("\n"):
        errors.append("kernel_digest.hpp: no line break at the end")
    if errors:
        for e in errors:
            print(f"make_patch.py: {e}", file=sys.stderr)
        return None
    files[HEADER] = header
    lines = _lines(header)
    patch += ["--- /dev/null\n", f"+++ b/{HEADER}\n", f"@@ -0,0 +{_span(0, len(lines))} @@\n"]
    patch += ["+" + line for line in lines]
    return files, "".join(patch)


def check(tree: Path, patch: Path) -> int:
    made = make(tree)
    if made is None:
        return 1
    files, _ = made
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for rel in FILES:
            (work / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(tree / rel, work / rel)
        (work / HEADER).parent.mkdir(parents=True, exist_ok=True)  # as in a tree, for any patch(1)
        with patch.open("rb") as f:
            r = subprocess.run(
                ["patch", "-s", "-f", "-p1", "-F0", "-d", str(work)],
                stdin=f,
                capture_output=True,
                text=True,
                check=False,
            )
        if r.returncode != 0:
            print(f"{patch} does not apply to {tree} with no fuzz: regenerate it (make_patch.py)")
            print(r.stdout + r.stderr, end="")
            return 1
        given = {
            str(p.relative_to(work))
            for p in work.rglob("*")
            if p.is_file() and not p.name.endswith(".orig")
        }
        bad = sorted(rel for rel in given | set(files) if rel not in given or rel not in files)
        bad += sorted(rel for rel in files if rel in given and _read(work / rel) != files[rel])
    if bad:
        for rel in bad:
            print(f"{patch} gives another {rel} than make_patch.py gives for {tree}: regenerate it")
        return 1
    print(f"{patch}: the hooks make_patch.py gives for {tree}")
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--tree", type=Path, default=REPO)
    p.add_argument("--out", type=Path, default=HERE / "kernel_digest.patch")
    p.add_argument("--check", action="store_true")
    p.add_argument("--patch", type=Path, default=HERE / "kernel_digest.patch")
    args = p.parse_args(argv)
    if args.check:
        return check(args.tree, args.patch)
    made = make(args.tree)
    if made is None:
        return 1
    with args.out.open("w", encoding="utf-8", newline="") as f:
        f.write(made[1])
    print(f"{args.out}: {len(HOOKS)} hooks in {args.tree}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
