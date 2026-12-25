#!/usr/bin/env python3
# -- Scripts / docs_check: proof that a documentation-only change changes no code ------------------
# OBJECT:    the check docs/CODE-DOCS.md 9 names: each file that differs between a base commit and
#            what the commit will take (the working tree, or with --staged the index). A C, C++ or
#            Python file is read as the compiler or the interpreter reads it, on both sides;
#            comments, docstrings and whitespace may differ, nothing else may.
# INVARIANT: it errs toward DIFF, never toward OK: where a reading is in doubt, more text is taken
#            as code, or the file fails; the comments tools read count as code, with their places
#            in it; a code file added or deleted, a partly staged one, and a changed file that is
#            neither code nor Markdown fail unless --exclude names them; it only reads (git and the
#            files).
# ENFORCED:  test: tests/python/test_docs_check.py. Comment-only and docstring-only edits pass; a
#            code edit, a line swallowed by a backslash, a/**/b against ab, an edited or moved tool
#            comment (NOLINT, noqa, a GCC fall-through comment), a header above #!, a lone carriage
#            return, a non-ASCII character added to a comment, a docstring removed, a partly
#            staged file, a changed file that is not code, an added or deleted file fail; literals
#            hide comment markers; --exclude takes one path.
# SEE:       docs/CODE-DOCS.md 9; the C++ standard's [lex.phases] (phases 2 and 3) and
#            [lex.pptoken]; Python's ast and tokenize modules; GCC's -Wimplicit-fallthrough.
"""Proof that a documentation-only change changes no code (docs/CODE-DOCS.md 9).

A documentation change adds and edits comments and docstrings, and nothing else: the compiler, the
interpreter and the lint tools must read every file as they did before. This script checks that.
For each C, C++ and Python file that differs between a base commit REF and what the commit will
take, it builds what the compiler or the interpreter reads, once from each side, and compares the
two:

    docs_check.py [--base REF] [--staged] [--exclude PATH] ... [PATH ...]

    OK       core/include/bdsm/fp.hpp
    DIFF     core/src/engine/engine.cpp: code token 812: main:40 '= a + b ;' | tree:41 '= a - b ;'
    ADDED    scripts/new_tool.py: main has no such file; --exclude it if the change adds it
    PROSE    docs/CODE-DOCS.md: modified
    EXCLUDED scripts/docs_check.py: added
    docs_check: 5 files in the working tree against main: 1 OK, 1 DIFF, 1 ADDED, 1 PROSE, 1 EXCLUDED

One line per file, then a count. A DIFF line names the first place the two sides differ, then
gives the line on each side (REF:line, then tree:line, or index:line with --staged) and what
stands there: a few tokens, or the source line. The exit status is 0 when every file passes (OK,
PROSE or EXCLUDED), 1 when one does not, and 2 when the command line or git fails. REF defaults to
main.

Which files
-----------
The check reads what the commit will take; run it right before the commit. By default that is the
working tree (git add -A, then git commit; or git commit -a): the paths `git diff REF` lists
(tracked files whose content or mode in the working tree differs from REF, staged or not), the
untracked files git does not ignore (a new file is part of the change before it is committed), and
each PATH given. With --staged it is the index (git commit after git add): the paths
`git diff --cached REF` lists, and each PATH, read from the index; an untracked file is not part of
that commit.

git commit takes the index, so a run on the working tree must not miss a staged version it does
not read: a file that is partly staged, its index version differing from both REF and the working
tree (or dropped from the index while the working tree keeps it), fails as ERROR. Stage the whole
file, or run with --staged.

Each path is one of three kinds, by its suffix:

  code   .c .cc .cpp .cxx .h .hh .hpp .hxx .inc .ipp .tpp .m .mm (C and C++), .py .pyi (Python):
         compared as below. A file on both sides must be the same code and keep its mode (a
         script that loses its executable bit no longer runs as ./script). A file on one side
         only, added or deleted, fails: a documentation change adds and deletes no code file.
  prose  .md: documentation; listed as PROSE and never compared.
  other  anything else (CMake, shell, YAML, JSON, a file with no suffix): it cannot be checked,
         and a documentation change does not touch one, so it fails as OTHER.

--exclude names a path the change touches on purpose (the check's own files, a new script); it is
listed as EXCLUDED instead, and passes. It takes one path, and may be repeated: a path after it is
a PATH, so `--exclude a.hpp b.hpp` compares b.hpp. A path not among those listed is ignored; one
both excluded and given as a PATH is a usage error.

C and C++: what the compiler reads
----------------------------------
The C++ standard turns a source file into tokens in numbered translation phases ([lex.phases]).
The two that touch comments are modeled as the compiler runs them, in order:

  phase 2  A backslash at the end of a line is deleted together with the newline, joining the two
           lines (clang also joins them when spaces stand between the two, with a warning). This
           runs before comments are found, so a // comment whose line ends in a backslash runs
           on into the next line, and the code there becomes comment text.
  phase 3  The text is cut into preprocessing tokens, and each comment becomes one space. No
           comment starts inside a literal: "a // b", '"', a raw string such as R"x( /* )x"
           (any prefix: u8R, uR, UR, LR; any delimiter), and the header name in #include <a//b.h>
           keep their slashes. Digit separators are part of a number, so the ' in 1'000 opens no
           character literal. And the space still separates: a/**/b is two tokens, ab is one.

Between the quotes of a raw string, the standard undoes phase 2: a backslash-newline there stays in
the string as written. The tokenizer therefore reads a raw string's body in the file as written.

A carriage return counts only as the first half of a CRLF line end. Alone, clang and GCC end a line
at it, so it ends a // comment and a directive, and after a backslash clang takes LF CR as one line
end where GCC takes two. The tokenizer models none of that: a C or C++ file with a lone carriage
return cannot be read, and fails as ERROR.

The tokens are compared by their spelling, in order; whitespace does not count. A newline counts in
one place: it ends a preprocessor directive (#define X a, a newline, then b: b is not part of X).
So each directive gets two marker tokens, <directive> before its # and <newline> at its end, and a
comment edit that moves the end of a directive is a difference.

Where compilers differ, or the text is ill-formed, the tokenizer takes the reading that puts more
text into one token: a quote never closed on its line takes the rest of the line (as clang does),
a literal takes any identifier after it as its suffix, and ^^ (C++26) is one token. A token
joined in error can only report a difference that is not there; a token split in error could hide
one that is.

Comments that count as code
---------------------------
Some comments are read by tools, and editing or moving one changes what the tool does. In C and
C++: NOLINT, NOLINTNEXTLINE, NOLINTBEGIN and NOLINTEND (clang-tidy), clang-format off and on, IWYU
pragma (include-what-you-use), and GCC's fall-through comments: -Wimplicit-fallthrough, in the
warning set, takes a comment such as // fall through, right before a case label, as the mark of an
intended fallthrough. In Python: noqa, type: ignore, pragma: no cover, fmt: off, on and skip,
yapf: disable and enable (ruff format reads them as fmt: off and on), and ruff: and isort:
directives. A comment that contains one of them must be on both sides, in the same order, with the
same text and at the same place:

  place  the number of code tokens before the comment (directive markers included, docstrings
         not counted); and, for a comment that acts on a line, the number of code tokens on
         that line. In C and C++, NOLINT and IWYU pragma act on their own line and
         NOLINTNEXTLINE on the next one, while clang-format off and on, NOLINTBEGIN and
         NOLINTEND mark a region, and a fall-through comment the label after it (other comments
         may stand between them), and keep the first number only; in Python every such comment
         is tied to its own line. So a doc line inserted between a NOLINTNEXTLINE and the line it
         silences is a difference.

The match is wide on purpose: a comment that only mentions one of these words is compared like
the directive. Tools read wide too: ruff takes a #, any spaces, then noqa, anywhere in a comment,
as its directive, so a wrapped line of prose that starts with the word noqa is one (ruff warns
that it is malformed). The fall-through match is GCC's widest (-Wimplicit-fallthrough=2: fall or
falls, any spaces or hyphens, then through or thru, in any case), which takes in every comment the
default level 3 accepts.

Comments the compiler may warn about count too, since CI builds with clang and with GCC, warnings
as errors (-DBDSM_WERROR=ON). Clang warns about a /* inside a block comment (-Wcomment, in -Wall);
about a // comment continued onto the next line by a backslash, unless that line is a // comment
too (-Wcomment); and about spaces between a backslash and its newline, in code and in // comments
but not in block comments (-Wbackslash-newline-escape, on by default). GCC was not checked, so
each of the three is reported wherever it stands. A documentation change may keep such a comment,
not add or edit one. Clang also rejects a byte that is not UTF-8 in a comment (-Winvalid-utf8):
the next rule covers it.

Comments and docstrings stay ASCII
----------------------------------
docs/CODE-DOCS.md 8 keeps them ASCII. So the comments of a C, C++ or Python file, and its
docstrings, may hold no non-ASCII character more often on the side compared with REF than on REF's
side: one already there may stay, also in a reworded comment, and none may be added. A byte that
is not UTF-8 counts as such a character (clang under -Werror rejects one in a comment).

Python: what the interpreter reads
----------------------------------
Each side is parsed with ast, and its docstrings are removed: the first statement of a module,
class or function body, when it is a string constant (a body left empty gets a pass, since a body
needs a statement). The two trees are compared by ast.dump without positions. A docstring and a
comment may change; a string anywhere else is code (a string statement after a class field, an
"attribute docstring", is such a string). The report names the first difference met walking both
trees in ast's field order, which is source order but for decorators and a few expressions.

The comments that count are read with tokenize. Two more count by their line: #! on line 1 (the
system reads it there only) and a coding declaration on line 1 or 2 (Python reads it there only),
so a header block placed above either is a difference.

Docstrings are read by code too: CLIs build their argparse description from
__doc__.splitlines()[0], and some print __doc__ whole. So, body by body, a docstring may be added
or edited, not removed (__doc__ would become None), and one whose first line holds text keeps text
there (an empty docstring, or one that starts on its second line, gives an IndexError or an empty
description).

Not here
--------
- Line numbers. A comment that adds lines moves the code below it: __LINE__ (assert and Catch2
  print it) and the line tables of debug information change with it, the tokens do not. That is
  the effect a documentation change has on a build, and it is accepted.
- Preprocessing. Tokens are compared file by file, before macros expand. Equal tokens in every
  file give the same translation units but for line numbers.
- Prose. Whether a comment is true and follows docs/CODE-DOCS.md is for review; only its ASCII
  is checked here.
"""

from __future__ import annotations

import argparse
import ast
import bisect
import collections
import io
import os
import re
import stat
import subprocess
import sys
import tokenize
from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass
from pathlib import Path

# ==================================================================================================
# What one comparison finds
# ==================================================================================================

# The three kinds of path (overview, "Which files"), by suffix; any other suffix is "other".
CPP_SUFFIXES = frozenset(
    {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inc", ".ipp", ".tpp", ".m", ".mm"}
)  # read as C and C++ tokens
PYTHON_SUFFIXES = frozenset({".py", ".pyi"})  # read as Python syntax trees
PROSE_SUFFIXES = frozenset({".md"})  # documentation: listed, never compared

# The two marker tokens of a preprocessor directive (overview, "C and C++"). Neither can be a real
# token: a real < is always a token of its own.
DIRECTIVE = "<directive>"  # before the # that starts a directive
END_OF_DIRECTIVE = "<newline>"  # at the newline, or the end of the file, that ends it


@dataclass(frozen=True)
class Token:
    """One C or C++ preprocessing token (phase 3), or a directive marker. Lines are those of the
    file as written, so a report can point into it."""

    text: str  # its spelling: splices removed, but kept as written between a raw string's quotes
    line: int  # the line it starts on, 1-based
    end_line: int  # the line it ends on: later than `line` for a raw string or a spliced token


@dataclass(frozen=True)
class Comment:
    """One C or C++ comment as written, and its place among the tokens."""

    text: str  # from its // or /* to its end, any backslash-newline in it kept
    line: int  # the line it starts on, 1-based
    tokens_before: int  # the tokens before it in the file, directive markers included


@dataclass(frozen=True)
class Marked:
    """A comment that counts as code: one a tool reads, or one the compiler warns about. Two are
    the same when kind, text and place are; the line is for the report only, since lines move in
    any documentation change."""

    kind: str  # who reads it, as found in it: "NOLINTNEXTLINE", "noqa", "#!", "-Wcomment", ...
    text: str  # the comment as written
    place: tuple[int, ...]  # where it acts (overview, "place"); see _cpp_marked and _py_marked
    line: int  # the line it starts on


@dataclass(frozen=True)
class Difference:
    """The first place where the two sides of one file differ as code, ready to print."""

    what: str  # what differs there: "code token 812", "syntax tree", "comment ... changed"
    base_line: int | None  # the line on the base side; None where that side has nothing
    base_context: str  # what stands there on the base side: tokens, or the source line
    tree_line: int | None  # the line on the other side (working tree or index); None for nothing
    tree_context: str  # what stands there on that side

    def render(self, ref: str, side: str = "tree") -> str:
        """`what: REF:line 'context' | side:line 'context'`, in ASCII, with side "tree" (the
        working tree) or "index"; a missing line shows as -. The contexts are quoted by ascii(),
        which escapes newlines and non-ASCII characters, so the report stays one line."""
        base = f"{ref}:{'-' if self.base_line is None else self.base_line}"
        tree = f"{side}:{'-' if self.tree_line is None else self.tree_line}"
        return f"{self.what}: {base} {self.base_context!a} | {tree} {self.tree_context!a}"


class ReadError(Exception):
    """One side of a file cannot be read as code: a comment or a raw string never closed, a lone
    carriage return in C or C++, a Python syntax error. The file fails, as the compiler or the
    interpreter would fail on it, or might."""

    def __init__(self, detail: str, side: str = "") -> None:
        super().__init__(detail)
        self.detail = detail  # what is wrong, and where: "line 3: /* comment never closed"
        self.side = side  # "base" or "tree": set by the comparison that read the side


class UsageError(Exception):
    """The command line or git failed; main() prints the message and exits with status 2."""


def _first_mismatch(a: Sequence[object], b: Sequence[object]) -> int | None:
    """The first index where two sequences differ, or None when they are equal. If one is the
    start of the other, the index is the shorter one's length: where the longer one goes on."""
    for i, (x, y) in enumerate(zip(a, b, strict=False)):
        if x != y:
            return i
    return None if len(a) == len(b) else min(len(a), len(b))


def _shorten(text: str, width: int = 60) -> str:
    """`text` on one line, at most `width` characters: runs of whitespace become one space."""
    flat = " ".join(text.split())
    return flat if len(flat) <= width else flat[: width - 3] + "..."


def _both[S, R](read: Callable[[S], R], base: S, tree: S) -> tuple[R, R]:
    """`read` applied to each side; a ReadError from it is labeled with the side it came from."""
    out = []
    for side, data in (("base", base), ("tree", tree)):
        try:
            out.append(read(data))
        except ReadError as e:
            raise ReadError(e.detail, side) from None
    return out[0], out[1]


def _tokens_per_line(spans: Iterable[tuple[int, int]]) -> dict[int, int]:
    """For each line, how many tokens touch it, from each token's (first line, last line)."""
    counts: dict[int, int] = {}
    for first, last in spans:
        for line in range(first, last + 1):
            counts[line] = counts.get(line, 0) + 1
    return counts


def _first_marked_difference(base: list[Marked], tree: list[Marked]) -> Difference | None:
    """The first comment that counts as code and differs between the sides (in kind, text or
    place, or present on one side only), or None when the two lists are the same."""
    i = _first_mismatch(
        [(m.kind, m.text, m.place) for m in base], [(m.kind, m.text, m.place) for m in tree]
    )
    if i is None:
        return None
    b = base[i] if i < len(base) else None
    t = tree[i] if i < len(tree) else None
    if b is None or t is None:
        change = "added" if b is None else "removed"
    elif (b.kind, b.text) != (t.kind, t.text):
        change = "changed"
    else:
        # Same text, another place: the comment now acts on other code (overview, "place").
        change = f"moved, place {b.place} -> {t.place}"
    kind = (t if b is None else b).kind
    return Difference(
        f"comment {i + 1} that counts as code ({kind}) {change}",
        None if b is None else b.line,
        "(none)" if b is None else _shorten(b.text),
        None if t is None else t.line,
        "(none)" if t is None else _shorten(t.text),
    )


def _non_ascii_name(ch: str) -> str:
    """How a report names a non-ASCII character: a byte that is not UTF-8 (which compare_code's
    surrogate escapes keep as U+DC80 to U+DCFF) as that byte, any other by its code point."""
    code = ord(ch)
    if 0xDC80 <= code <= 0xDCFF:
        return f"byte {code - 0xDC00:#04x}, not UTF-8,"
    return f"non-ASCII character U+{code:04X}"


def _first_non_ascii_added(
    base: Iterable[tuple[str, int, str]], tree: Iterable[tuple[str, int, str]]
) -> Difference | None:
    """The first non-ASCII character that the comments and docstrings of the side compared with
    REF (working tree or index) hold more often than the base side's, or None (overview,
    "Comments and docstrings stay ASCII"). Each item is (text as written, its first line,
    "comment" or "docstring"); the base side's characters are allowances, used up in the other
    side's order, so the report names the first character past them."""
    allowance = collections.Counter(ch for text, _, _ in base for ch in text if ch > "\x7f")
    for text, line, where in tree:
        for i, ch in enumerate(text):
            if ch <= "\x7f":
                continue
            if allowance[ch] > 0:
                allowance[ch] -= 1
                continue
            return Difference(
                f"{_non_ascii_name(ch)} added to a {where}",
                None,
                "(none)",
                line + text.count("\n", 0, i),
                _shorten(text),
            )
    return None


# ==================================================================================================
# C and C++: what the compiler reads (translation phases 2 and 3)
# ==================================================================================================

# -- The lexical grammar, as patterns --------------------------------------------------------------

# Phase 2: a backslash, any spaces or tabs, then a newline. Deleting each match joins two lines.
_SPLICE = re.compile(r"\\[ \t\f\v]*\r?\n")
# A splice with spaces before its newline: clang warns about one in code or in a // comment
# (-Wbackslash-newline-escape); see _compiler_warning.
_SPACED_SPLICE = re.compile(r"\\[ \t\f\v]+\r?\n")
# Whitespace within a line; the \r of a CRLF line end is whitespace too (any other \r is refused:
# _LONE_CR).
_BLANKS = re.compile(r"[ \t\f\v\r]+")
# A carriage return that is not the first half of a CRLF line end (overview, "C and C++"): a file
# with one is not read.
_LONE_CR = re.compile(r"\r(?!\n)")

# A universal character name (\u, \U, or C++23's \N{name}): it may spell part of an identifier.
_UCN = r"\\u[0-9A-Fa-f]{4}|\\U[0-9A-Fa-f]{8}|\\N\{[^}\n]*\}"
# What may start an identifier: a letter, _, $ (clang accepts it as an extension), a non-ASCII
# character or a UCN. Digits may follow.
_ID_START = rf"(?:[A-Za-z_$]|[^\x00-\x7f]|{_UCN})"
_IDENTIFIER = re.compile(rf"{_ID_START}(?:{_ID_START}|[0-9])*")
# A pp-number ([lex.ppnumber]): a digit, or . and a digit, then any run of letters, digits, _, .,
# digit separators (' before a letter, digit or _: 1'000'000) and signs after e, E, p or P (1e+5,
# and 0x1e+5 too, which the grammar makes one token). The sign comes first among the alternatives,
# so e+ is taken as a pair.
_PP_NUMBER = re.compile(rf"\.?[0-9](?:[eEpP][+-]|'[A-Za-z0-9_]|[A-Za-z0-9_.]|[^\x00-\x7f]|{_UCN})*")

_ENCODING_PREFIXES = frozenset({"u8", "u", "U", "L"})  # before a ' or a ": a prefixed literal
_RAW_PREFIXES = frozenset({"R", "u8R", "uR", "UR", "LR"})  # before a " only: a raw string
# A raw string's delimiter: up to 16 characters other than space, parentheses, backslash and the
# control characters, then "(". Matched in the file as written (overview: phase 2 is undone there).
_RAW_DELIMITER = re.compile(r"([^ ()\\\t\v\f\r\n]{0,16})\(")

# Punctuators of two or more characters ([lex.operators]), and C++26's ^^, tried longest first,
# so ++ is one token and +/**/+ two. Any other character is a token by itself.
_PUNCTUATORS = (
    "%:%:",
    "<=>", "->*", "...", "<<=", ">>=",
    "::", ".*", "->", "+=", "-=", "*=", "/=", "%=", "^=", "&=", "|=", "==", "!=", "<=", ">=",
    "&&", "||", "<<", ">>", "++", "--", "##", "<:", ":>", "<%", "%>", "%:", "^^",
)  # fmt: skip
_PUNCTUATOR = re.compile(
    "|".join(re.escape(p) for p in sorted(_PUNCTUATORS, key=len, reverse=True))
)

# Directives whose next token may be a header name (<...> or "...", read up to its closing
# character, with no comments and no escapes inside), and the operators that take one in #if.
_INCLUDES = frozenset({"include", "include_next", "import"})
_HAS_INCLUDES = frozenset({"__has_include", "__has_include_next"})

# Comments that tools read in C and C++: clang-tidy's NOLINT forms (the longer ones first, so
# NOLINTNEXTLINE is not taken as NOLINT), clang-format's off and on, include-what-you-use's pragmas,
# and GCC's fall-through comments, matched as -Wimplicit-fallthrough=2 matches them (overview,
# "Comments that count as code").
_CPP_TOOL = re.compile(
    r"NOLINTNEXTLINE|NOLINTBEGIN|NOLINTEND|NOLINT|clang-format\s*(?:off|on)|IWYU pragma"
    r"|(?i:falls?[ \t-]*thr(?:ough|u))"
)


# -- Phase 2: splices ------------------------------------------------------------------------------


def _splice(text: str) -> tuple[str, list[int]]:
    """Phase 2: `text` with every backslash-newline deleted, and, for each character left, its
    index in `text`. The map lets the tokenizer give lines in the file as written and read a raw
    string's body as written."""
    pieces: list[str] = []
    origin: list[int] = []
    start = 0
    for m in _SPLICE.finditer(text):
        pieces.append(text[start : m.start()])
        origin.extend(range(start, m.start()))
        start = m.end()
    pieces.append(text[start:])
    origin.extend(range(start, len(text)))
    return "".join(pieces), origin


class _Lines:
    """Line numbers in a text: `of(i)` is the 1-based line that holds character i."""

    def __init__(self, text: str) -> None:
        # The index where each line starts: 0, then one past each newline.
        self._starts = [0, *(m.end() for m in re.finditer("\n", text))]

    def of(self, index: int) -> int:
        """The 1-based line of character `index`: the number of line starts at or before it."""
        return bisect.bisect_right(self._starts, index)


# -- Phase 3: tokens and comments ------------------------------------------------------------------


class _CppLexer:
    """Phases 2 and 3 over one C or C++ file: its tokens, with the directive markers, and its
    comments. One instance reads one file once; run() returns what it found.

    The tokenizer walks the spliced text from the start. At each place it tries, in order: a
    newline, whitespace, a comment, a header name (where a directive allows one), a pp-number,
    an identifier (which may turn out to be a literal's prefix), a literal, and a punctuator or
    any other single character."""

    def __init__(self, text: str) -> None:
        """Takes the file as written. Raises ReadError for a lone carriage return, which the
        tokenizer does not model (overview, "C and C++")."""
        if (cr := _LONE_CR.search(text)) is not None:
            line = _Lines(text).of(cr.start())
            raise ReadError(f"line {line}: a carriage return without a line feed")
        self.text = text  # the file as written
        self.s, self.origin = _splice(text)  # phase 2: the text read, and the map back to `text`
        self.lines = _Lines(text)  # line numbers in the file as written
        self.tokens: list[Token] = []  # found so far, in order, directive markers included
        self.comments: list[Comment] = []  # found so far, in order
        # True until a token appears on the current line: a # there starts a directive. A comment
        # leaves it as it is, as phase 3 makes a comment one space; the newlines inside a block
        # comment belong to the comment and start no line.
        self.at_line_start = True
        self.directive: int | None = None  # index in `tokens` of the open directive's marker

    def run(self) -> tuple[list[Token], list[Comment]]:
        """Reads the whole file. Raises ReadError for a comment or raw string never closed."""
        s, n, i = self.s, len(self.s), 0
        while i < n:
            if s[i] == "\n":
                # A newline outside comments and literals: it ends a directive, starts a line.
                self._close_directive(i)
                self.at_line_start = True
                i += 1
            elif m := _BLANKS.match(s, i):
                i = m.end()
            elif s.startswith("//", i):
                # Up to the newline, which stays: it still ends a directive this comment is in.
                end = s.find("\n", i)
                i = self._comment(i, n if end == -1 else end)
            elif s.startswith("/*", i):
                # Up to the first */ after the opening: /*/ does not close; comments do not nest.
                end = s.find("*/", i + 2)
                if end == -1:
                    raise ReadError(f"line {self._line(i)}: /* comment never closed")
                i = self._comment(i, end + 2)
            else:
                i = self._token(i)
        self._close_directive(n)
        return self.tokens, self.comments

    def _line(self, i: int) -> int:
        """The line, in the file as written, of character i of the spliced text (the last line
        for the end of the text)."""
        if i < len(self.origin):
            return self.lines.of(self.origin[i])
        return self.lines.of(max(len(self.text) - 1, 0))

    def _comment(self, i: int, j: int) -> int:
        """Records the comment s[i:j], as written, and returns j. It emits no token: phase 3 makes
        it a space, which separates the tokens on either side of it."""
        start, end = self.origin[i], self.origin[j - 1] + 1
        self.comments.append(Comment(self.text[start:end], self.lines.of(start), len(self.tokens)))
        return j

    def _token(self, i: int) -> int:
        """Reads the token at s[i] and returns the index after it."""
        s = self.s
        if s[i] in '<"' and self._header_name_expected():
            # A header name ends at the first > or " on its line: #include <a//b.h> names a//b.h.
            close = s.find(">" if s[i] == "<" else '"', i + 1)
            newline = s.find("\n", i + 1)
            if close != -1 and (newline == -1 or close < newline):
                return self._emit(i, close + 1)
        if m := _PP_NUMBER.match(s, i):
            return self._emit(i, m.end())
        if m := _IDENTIFIER.match(s, i):
            word, j = m.group(), m.end()
            quote = s[j : j + 1]
            if quote == '"' and word in _RAW_PREFIXES:
                end = self._raw_string(i, j)
                if end is not None:
                    return end
            if quote in ("'", '"') and word in _ENCODING_PREFIXES:
                return self._quoted(i, j)
            return self._emit(i, j)
        if s[i] in "'\"":
            return self._quoted(i, i)
        if s.startswith("<::", i) and s[i + 3 : i + 4] not in (":", ">"):
            # [lex.pptoken]: <:: not followed by : or > is < and ::, not the digraph <: and a :,
            # so std::vector<::std::string> reads as written.
            return self._emit(i, i + 1)
        if m := _PUNCTUATOR.match(s, i):
            return self._emit(i, m.end())
        return self._emit(i, i + 1)

    def _emit(self, i: int, j: int, text: str | None = None) -> int:
        """Appends the token s[i:j] (spelled `text` instead, for a raw string read as written) and
        returns j. A # or %: first on its line starts a directive: the marker goes before it."""
        spelling = self.s[i:j] if text is None else text
        line = self._line(i)
        if self.at_line_start and spelling in ("#", "%:"):
            self.directive = len(self.tokens)
            self.tokens.append(Token(DIRECTIVE, line, line))
        self.tokens.append(Token(spelling, line, self._line(j - 1)))
        self.at_line_start = False
        return j

    def _close_directive(self, i: int) -> None:
        """At a newline outside comments, or at the end of the file: ends the open directive."""
        if self.directive is not None:
            line = self._line(i)
            self.tokens.append(Token(END_OF_DIRECTIVE, line, line))
            self.directive = None

    def _header_name_expected(self) -> bool:
        """True where a header name may come next: right after #include, #include_next or
        #import, and right after __has_include( or __has_include_next( within a directive."""
        if self.directive is None:
            return False
        after = self.tokens[self.directive + 2 :]  # the tokens past the marker and the #
        if len(after) == 1:
            return after[0].text in _INCLUDES
        return len(after) >= 2 and after[-1].text == "(" and after[-2].text in _HAS_INCLUDES

    def _quoted(self, start: int, q: int) -> int:
        """A character or string literal that starts at s[start] (its prefix, if any) and opens
        with the quote at s[q]: it runs to the same quote unescaped, then takes any suffix (s,
        sv, _km). Returns the index after it."""
        s, quote, j = self.s, self.s[q], q + 1
        while j < len(s) and s[j] not in (quote, "\n"):
            # A backslash takes the next character with it, so \' and \" do not close. (After
            # phase 2 no backslash stands right before a newline.)
            j += 2 if s[j] == "\\" else 1
        if j >= len(s) or s[j] != quote:
            # Never closed on its line (an apostrophe in #error don't, or in #if 0 text): clang
            # makes the rest of the line one token, and so does this, so the rest of the line
            # cannot pass for a comment.
            end = s.find("\n", q)
            return self._emit(start, len(s) if end == -1 else end)
        return self._emit(start, self._suffix(j + 1))

    def _raw_string(self, start: int, q: int) -> int | None:
        """A raw string that starts at s[start] (its prefix) and opens with the quote at s[q];
        returns the index after it, or None when no valid delimiter follows the quote (then the
        prefix is an ordinary identifier, and the compiler rejects what follows).

        The body is read in the file as written: the standard undoes phase 2 between a raw
        string's quotes, so a backslash-newline there is part of the string, and )x\\<newline>"
        does not close R"x(...)x"."""
        text = self.text
        opening = self.origin[q]  # the opening quote, in the file as written
        m = _RAW_DELIMITER.match(text, opening + 1)
        if m is None:
            return None
        close = text.find(")" + m.group(1) + '"', m.end())
        if close == -1:
            raise ReadError(f"line {self._line(start)}: raw string never closed")
        after = close + len(m.group(1)) + 2  # just past the closing quote, as written
        j = bisect.bisect_left(self.origin, after)  # the same place in the spliced text
        end = self._suffix(j)
        return self._emit(start, end, self.s[start:q] + text[opening:after] + self.s[j:end])

    def _suffix(self, j: int) -> int:
        """The end of a literal's suffix, an identifier that starts at s[j]; j when none does."""
        m = _IDENTIFIER.match(self.s, j)
        return m.end() if m else j


def lex_cpp(text: str) -> tuple[list[Token], list[Comment]]:
    """The tokens (directive markers included) and the comments of one C or C++ file, as phases 2
    and 3 make them. Raises ReadError for a lone carriage return, and for a comment or raw string
    never closed."""
    return _CppLexer(text).run()


# -- Comments that count as code -------------------------------------------------------------------


def _compiler_warning(comment: str) -> str | None:
    """The warning a comment may draw from the compiler, named by clang's flag, or None. CI makes
    warnings errors, so a documentation change must not add such a comment. Each case is reported
    wherever it stands, also where clang stays silent (overview: GCC was not checked)."""
    if _SPACED_SPLICE.search(comment):
        # Spaces between a backslash and its newline: clang warns in a // comment, even when the
        # next line is a comment too, and not in a block comment.
        return "-Wbackslash-newline-escape"
    if comment.startswith("//") and "\n" in comment:
        # A // comment continued onto the next line: clang warns unless that line is a // comment.
        return "-Wcomment"
    if comment.startswith("/*") and "/*" in comment[2:-2]:
        return "-Wcomment"  # '/*' within block comment
    return None


def _cpp_marked(tokens: list[Token], comments: list[Comment]) -> list[Marked]:
    """The comments of one C or C++ file that count as code, in order, each with its place: the
    tokens before it, then, for each NOLINT or IWYU pragma in it, the tokens on its own line, and
    for each NOLINTNEXTLINE, the tokens on the next line (overview, "place"). A fall-through
    comment, like clang-format off and on, keeps the tokens before it only."""
    on_line = _tokens_per_line((t.line, t.end_line) for t in tokens)
    marked = []
    for c in comments:
        kinds, place = [], [c.tokens_before]
        for m in _CPP_TOOL.finditer(c.text):
            word = m.group()
            # clang-tidy looks for the word on the line itself, so a block comment's later line
            # counts from where the word is.
            line = c.line + c.text.count("\n", 0, m.start())
            if word == "NOLINTNEXTLINE":
                place.append(on_line.get(line + 1, 0))
            elif word in ("NOLINT", "IWYU pragma"):
                place.append(on_line.get(line, 0))
            kinds.append(word)
        warning = _compiler_warning(c.text)
        if warning is not None:
            kinds.append(warning)
        if kinds:
            kind = " ".join(dict.fromkeys(kinds))  # each kind once, in the order found
            marked.append(Marked(kind, c.text, tuple(place), c.line))
    return marked


def _token_side(tokens: list[Token], i: int) -> tuple[int | None, str]:
    """For a report: the line of token i, and the tokens around it (two before, three after); at
    the end of the tokens, the last line and "(end of file)"."""
    if i >= len(tokens):
        return (tokens[-1].end_line if tokens else None), "(end of file)"
    return tokens[i].line, _shorten(" ".join(t.text for t in tokens[max(0, i - 2) : i + 4]))


def compare_cpp(base: str, tree: str) -> Difference | None:
    """None when two versions of a C or C++ file are the same code; otherwise the first
    difference, looked for in the tokens first, then in the comments that count as code, then in
    the comments' non-ASCII characters. Raises ReadError, labeled with its side, when a side
    cannot be read."""
    (base_tokens, base_comments), (tree_tokens, tree_comments) = _both(lex_cpp, base, tree)
    i = _first_mismatch([t.text for t in base_tokens], [t.text for t in tree_tokens])
    if i is not None:
        return Difference(
            f"code token {i + 1}", *_token_side(base_tokens, i), *_token_side(tree_tokens, i)
        )
    found = _first_marked_difference(
        _cpp_marked(base_tokens, base_comments), _cpp_marked(tree_tokens, tree_comments)
    )
    if found is None:
        found = _first_non_ascii_added(
            [(c.text, c.line, "comment") for c in base_comments],
            [(c.text, c.line, "comment") for c in tree_comments],
        )
    return found


# ==================================================================================================
# Python: what the interpreter reads
# ==================================================================================================

# Comments that tools read in Python: flake8 and ruff (noqa, ruff:), mypy (type: ignore), coverage
# (pragma: no cover), black and ruff format (fmt:, and yapf:, which ruff format honors), isort.
_PY_TOOL = re.compile(
    r"(?i:\bnoqa\b)|type:\s*ignore|(?i:pragma[:\s]?\s*no\s*cover)|fmt:\s*(?:off|on|skip)"
    r"|yapf:\s*(?:disable|enable)|\bruff\s*:|\bisort\s*:"
)
# A coding declaration (PEP 263). Python reads one on line 1 or 2 only.
_CODING = re.compile(r"^[ \t\f]*#.*?coding[:=][ \t]*[-\w.]+")
# The tokenize types that are not code: comments, line structure, the encoding pseudo-token.
_NOT_CODE = frozenset(
    {
        tokenize.COMMENT,
        tokenize.NL,
        tokenize.NEWLINE,
        tokenize.INDENT,
        tokenize.DEDENT,
        tokenize.ENDMARKER,
        tokenize.ENCODING,
    }
)
_BODIES = (ast.Module, ast.ClassDef, ast.FunctionDef, ast.AsyncFunctionDef)  # may hold a docstring


@dataclass(frozen=True)
class _Body:
    """One body that may hold a docstring (a module, class or function), as _strip_docstrings
    found it. Two equal trees without docstrings have their bodies in the same order, so the
    sides' lists match body for body."""

    title: str  # its docstring's name in a report: "the module docstring", "the docstring of f"
    line: int  # the line its owner starts on (1 for a module)
    doc: ast.Constant | None  # its docstring, now removed from the tree; None if it had none


@dataclass(frozen=True)
class _PyView:
    """What the interpreter reads from one version of a Python file."""

    tree: ast.Module  # the syntax tree, docstrings removed
    dump: str  # ast.dump of `tree` without positions: equal dumps, same code
    bodies: list[_Body]  # every module, class and function body, in ast.walk order
    marked: list[Marked]  # the comments that count as code, in order
    prose: list[tuple[str, int, str]]  # comments and docstrings as written: (text, line, which)
    lines: list[str]  # the source lines, for the report

    def line_text(self, line: int | None) -> str:
        """Source line `line` (1-based), stripped and shortened; "(not located)" for None."""
        if line is None or not 1 <= line <= len(self.lines):
            return "(not located)"
        return _shorten(self.lines[line - 1].strip())


def _strip_docstrings(tree: ast.Module) -> list[_Body]:
    """Removes every docstring from `tree`, in place, and returns every body that may hold one,
    in ast.walk order, with the docstring it held. A docstring is the first statement of a
    module, class or function body when it is a string constant; a body it leaves empty gets a
    pass at its place, since a body needs a statement."""
    bodies = []
    for node in list(ast.walk(tree)):  # the list first: the loop changes bodies
        if not isinstance(node, _BODIES):
            continue
        if isinstance(node, ast.Module):
            title, line = "the module docstring", 1
        else:
            title, line = f"the docstring of {node.name}", node.lineno
        doc = None
        first = node.body[0] if node.body else None
        if (
            isinstance(first, ast.Expr)
            and isinstance(first.value, ast.Constant)
            and isinstance(first.value.value, str)
        ):
            node.body.pop(0)
            doc = first.value
            if not node.body:
                node.body.append(ast.copy_location(ast.Pass(), first))
        bodies.append(_Body(title, line, doc))
    return bodies


def _summary_line(doc: str) -> str:
    """A docstring's first line as __doc__.splitlines()[0] reads it, stripped; "" when it has no
    line at all (an empty docstring, on which that call raises IndexError)."""
    lines = doc.splitlines()
    return lines[0].strip() if lines else ""


def _first_docstring_difference(base: list[_Body], tree: list[_Body]) -> Difference | None:
    """The first body whose docstring was removed, or whose docstring's first line held text on
    the base side and is blank on the other, or None (overview, "Python"). A docstring added
    where there was none is no difference. The lists match body for body: compare_python calls
    this only once the trees without docstrings are equal."""
    for b, t in zip(base, tree, strict=True):
        if b.doc is None:
            continue
        summary = _summary_line(b.doc.value) or "(blank first line)"
        if t.doc is None:
            return Difference(
                f"{b.title} removed: __doc__ becomes None", b.doc.lineno, summary, t.line, "(none)"
            )
        if _summary_line(b.doc.value) and not _summary_line(t.doc.value):
            return Difference(
                f"{b.title}'s first line left blank: it held text",
                b.doc.lineno,
                summary,
                t.doc.lineno,
                "(blank first line)",
            )
    return None


def _char_span(node: ast.expr, lines: list[str]) -> tuple[tuple[int, int], tuple[int, int]]:
    """The (row, column) start and end of a node as tokenize counts them: ast counts columns in
    UTF-8 bytes, tokenize in characters."""

    def column(row: int, byte_col: int) -> int:
        return len(lines[row - 1].encode("utf-8")[:byte_col].decode("utf-8", errors="ignore"))

    end_row = node.end_lineno if node.end_lineno is not None else node.lineno
    end_col = node.end_col_offset if node.end_col_offset is not None else node.col_offset
    return (node.lineno, column(node.lineno, node.col_offset)), (end_row, column(end_row, end_col))


def _py_comments(
    data: bytes, docstrings: list[ast.Constant], lines: list[str]
) -> tuple[list[Marked], list[tuple[str, int, str]]]:
    """Two readings of one Python file's comments and docstrings, each in order. First, the
    comments that count as code, each with its place: #! on line 1 and a coding declaration on
    line 1 or 2 by their line; a comment tools read by the code tokens before it (docstrings not
    counted) and the code tokens on its line. Second, every comment and docstring as written,
    (text, line, "comment" or "docstring"), for the ASCII rule."""
    try:
        tokens = list(tokenize.tokenize(io.BytesIO(data).readline))
    except (tokenize.TokenError, SyntaxError) as e:
        raise ReadError(f"tokenize: {e}") from None
    # A docstring's string tokens are not code: they may change, and one may be added, without
    # moving any comment's place.
    spans = [_char_span(d, lines) for d in docstrings]

    def in_docstring(t: tokenize.TokenInfo) -> bool:
        return t.type == tokenize.STRING and any(a <= t.start and t.end <= b for a, b in spans)

    code = [t for t in tokens if t.type not in _NOT_CODE and not in_docstring(t)]
    starts = [t.start for t in code]  # in order, so bisect counts the tokens before a comment
    on_line = _tokens_per_line((t.start[0], t.end[0]) for t in code)
    marked, prose = [], []
    for t in tokens:
        if in_docstring(t):
            prose.append((t.string, t.start[0], "docstring"))
        if t.type != tokenize.COMMENT:
            continue
        row = t.start[0]
        prose.append((t.string, row, "comment"))
        if row == 1 and t.start[1] == 0 and t.string.startswith("#!"):
            marked.append(Marked("#!", t.string, (row,), row))
        elif row <= 2 and _CODING.match(lines[row - 1]):
            marked.append(Marked("coding", t.string, (row,), row))
        elif m := _PY_TOOL.search(t.string):
            place = (bisect.bisect_left(starts, t.start), on_line.get(row, 0))
            marked.append(Marked(m.group(), t.string, place, row))
    return marked, prose


def _python_view(data: bytes) -> _PyView:
    """Parses one version of a Python file (bytes, so a coding declaration is honored) into what
    the interpreter reads. Raises ReadError for a syntax error."""
    try:
        tree = ast.parse(data)
    except SyntaxError as e:
        raise ReadError(f"line {e.lineno}: {e.msg}") from None
    except ValueError as e:  # a null byte, or text the declared coding cannot decode
        raise ReadError(str(e)) from None
    encoding, _ = tokenize.detect_encoding(io.BytesIO(data).readline)
    # Python ends lines at \n, \r\n and \r only; str.splitlines would also split at \f and others,
    # and shift the line numbers.
    lines = re.split(r"\r\n|\r|\n", data.decode(encoding))
    bodies = _strip_docstrings(tree)
    dump = ast.dump(tree, include_attributes=False)
    docstrings = [b.doc for b in bodies if b.doc is not None]
    marked, prose = _py_comments(data, docstrings, lines)
    return _PyView(tree, dump, bodies, marked, prose, lines)


def _first_ast_difference(a: object, b: object) -> tuple[int | None, int | None]:
    """The lines, on each side, of the first place two syntax trees differ, walking both in
    ast's field order; (None, None) if the walk finds none."""

    def walk(x: object, y: object, line_x: int | None, line_y: int | None) -> tuple | None:
        # Each node passes its own line down, so a difference deep in an expression reports the
        # line of the nearest node that has one.
        if isinstance(x, ast.AST) and isinstance(y, ast.AST):
            line_x, line_y = getattr(x, "lineno", line_x), getattr(y, "lineno", line_y)
            if type(x) is not type(y):
                return line_x, line_y
            for name in x._fields:
                found = walk(getattr(x, name, None), getattr(y, name, None), line_x, line_y)
                if found is not None:
                    return found
            return None
        if isinstance(x, list) and isinstance(y, list):
            for u, v in zip(x, y, strict=False):
                found = walk(u, v, line_x, line_y)
                if found is not None:
                    return found
            if len(x) == len(y):
                return None
            # One list goes on: point at its next item, and at the other list's last item.
            k = min(len(x), len(y))
            return _item_line(x, k, line_x), _item_line(y, k, line_y)
        # Plain values: the type counts too, since 1 == True and 1 == 1.0 in Python.
        if type(x) is not type(y) or x != y:
            return line_x, line_y
        return None

    found = walk(a, b, None, None)
    return found if found is not None else (None, None)


def _item_line(items: list, k: int, default: int | None) -> int | None:
    """The line of items[k] if there is one, else the last line of the last item, else default."""
    if k < len(items):
        return getattr(items[k], "lineno", default)
    return getattr(items[-1], "end_lineno", default) if items else default


def compare_python(base: bytes, tree: bytes) -> Difference | None:
    """None when two versions of a Python file are the same code; otherwise the first difference,
    looked for in the syntax trees without docstrings first, then in the comments that count as
    code, then in the docstrings (one removed, or a summary line left blank), then in the
    comments' and docstrings' non-ASCII characters. Raises ReadError, labeled with its side, when
    a side does not parse."""
    b, t = _both(_python_view, base, tree)
    if b.dump != t.dump:
        base_line, tree_line = _first_ast_difference(b.tree, t.tree)
        return Difference(
            "syntax tree", base_line, b.line_text(base_line), tree_line, t.line_text(tree_line)
        )
    found = _first_marked_difference(b.marked, t.marked)
    if found is None:
        found = _first_docstring_difference(b.bodies, t.bodies)
    if found is None:
        found = _first_non_ascii_added(b.prose, t.prose)
    return found


def compare_code(path: str, base: bytes, tree: bytes) -> Difference | None:
    """compare_cpp or compare_python, as the path's suffix says. C and C++ bytes are decoded as
    UTF-8 with surrogate escapes, which keeps any byte as a character of its own."""
    if Path(path).suffix in PYTHON_SUFFIXES:
        return compare_python(base, tree)
    return compare_cpp(
        base.decode("utf-8", errors="surrogateescape"),
        tree.decode("utf-8", errors="surrogateescape"),
    )


# ==================================================================================================
# The files: git, the command line and the report
# ==================================================================================================


@dataclass(frozen=True)
class Result:
    """What the check found for one path, as main() prints it."""

    status: str  # one of _STATUSES; all but OK, PROSE and EXCLUDED fail
    path: str  # relative to the repository root, / separated, as git names it
    detail: str = ""  # after the path: the difference, or why the file fails or is left out

    @property
    def failed(self) -> bool:
        """True when this path makes the check fail: any status but OK, PROSE and EXCLUDED."""
        return self.status not in _PASSING

    def line(self) -> str:
        """The printed line, "STATUS   path: detail", in ASCII: any other character (in a path,
        or in a parser's message) is written as a backslash escape."""
        text = f"{self.status:<8} {self.path}" + (f": {self.detail}" if self.detail else "")
        return text.encode("ascii", errors="backslashreplace").decode("ascii")


_STATUSES = ("OK", "DIFF", "ADDED", "DELETED", "ERROR", "OTHER", "PROSE", "EXCLUDED")  # count order
_PASSING = frozenset({"OK", "PROSE", "EXCLUDED"})  # the statuses that let the check pass


@dataclass(frozen=True)
class _Side:
    """The side compared with REF: the working tree, or the index (--staged), each read where
    git commit would take it from (overview, "Which files")."""

    name: str  # "working tree" or "index", for the report
    label: str  # "tree" or "index": the side's name in a DIFF line, beside REF
    staged: bool  # True for the index
    # Each path git diff lists against REF: its mode on this side as git sees it (git honors
    # core.fileMode in the working tree), "000000" where this side has no such file, and its blob
    # id there (the index's blob for --staged; for the working tree it is not used).
    changed: dict[str, tuple[str, str]]


def _kind(path: str) -> str:
    """The path's kind by its suffix: code, prose or other (overview, "Which files")."""
    suffix = Path(path).suffix
    if suffix in CPP_SUFFIXES or suffix in PYTHON_SUFFIXES:
        return "code"
    return "prose" if suffix in PROSE_SUFFIXES else "other"


def _git(root: Path, *args: str) -> bytes:
    """The output of one git command run in `root`. Raises UsageError with git's message when git
    fails."""
    try:
        proc = subprocess.run(["git", *args], cwd=root, capture_output=True, check=False)
    except OSError as e:
        raise UsageError(f"cannot run git: {e}") from None
    if proc.returncode != 0:
        message = proc.stderr.decode(errors="replace").strip()
        raise UsageError(f"git {' '.join(args)}: {message or f'exit status {proc.returncode}'}")
    return proc.stdout


def _paths(raw: bytes) -> list[str]:
    """The paths of a NUL-separated git listing (-z), any non-UTF-8 byte kept as an escape."""
    return [p.decode("utf-8", errors="surrogateescape") for p in raw.split(b"\0") if p]


def _diff_entries(root: Path, *args: str) -> dict[str, tuple[str, str]]:
    """Each path `git diff --raw` lists with `args`, with its mode and blob id on the new side:
    REF compares REF with the working tree, --cached REF with the index, and no argument the
    index with the working tree. The mode is "000000" where the new side has no such file.
    Renames are listed as a deletion and an addition (--no-renames), so both paths are checked."""
    raw = _git(root, "diff", "--raw", "-z", "--no-renames", "--no-relative", *args, "--")
    fields = raw.split(b"\0")
    entries = {}
    # Each entry is ":<old mode> <new mode> <old id> <new id> <status>", then its path.
    for meta, path in zip(fields[0::2], fields[1::2], strict=False):
        if meta.startswith(b":"):
            _old_mode, new_mode, _old_id, new_id = meta[1:].decode().split(" ")[:4]
            entries[path.decode("utf-8", errors="surrogateescape")] = (new_mode, new_id)
    return entries


def _partly_staged(root: Path, ref: str) -> set[str]:
    """The paths whose index version differs from both REF and the working tree: changed in the
    index (git diff --cached REF) and changed again in the working tree (git diff), or dropped
    from the index while the working tree keeps them (git rm --cached). git commit takes the
    index's version of such a path, which a run on the working tree does not read."""
    staged = _diff_entries(root, "--cached", ref)
    unstaged = _diff_entries(root)
    return {
        path
        for path, (mode, _oid) in staged.items()
        if path in unstaged or (mode == "000000" and os.path.lexists(root / path))
    }


def _base_files(root: Path, ref: str) -> dict[str, tuple[str, str]]:
    """Every file REF holds: path -> (mode, blob id)."""
    files = {}
    for entry in _git(root, "ls-tree", "-r", "-z", "--full-tree", ref).split(b"\0"):
        if entry:
            meta, path = entry.split(b"\t", 1)
            mode, _type, oid = meta.decode().split(" ")  # _type: blob, or commit for a submodule
            files[path.decode("utf-8", errors="surrogateescape")] = (mode, oid)
    return files


def _tree_mode(root: Path, path: str, side: _Side, base: dict[str, tuple[str, str]]) -> str | None:
    """The side's git mode for `path` (100644, 100755, or 120000 for a symbolic link), or None
    when the side has no such file."""
    if path in side.changed:
        mode = side.changed[path][0]
        return None if mode == "000000" else mode
    if side.staged:
        # git diff --cached did not list it: the index holds REF's file, or none if REF has none.
        return base[path][0] if path in base else None
    full = root / path
    if not os.path.lexists(full):
        return None
    if path in base:
        # git diff did not list it, so git sees the content and the mode of REF.
        return base[path][0]
    # An untracked file: its mode as git would record it (the owner's executable bit).
    st = os.lstat(full)
    if stat.S_ISLNK(st.st_mode):
        return "120000"
    return "100755" if st.st_mode & stat.S_IXUSR else "100644"


def _tree_data(
    root: Path, path: str, side: _Side, base: dict[str, tuple[str, str]], mode: str
) -> bytes:
    """The side's bytes for `path` as git stores them: its content, or a symbolic link's target.
    From the index, the blob git diff named (or REF's, where it named none)."""
    if side.staged:
        oid = side.changed[path][1] if path in side.changed else base[path][1]
        return _git(root, "cat-file", "blob", oid)
    full = root / path
    if mode == "120000":
        return os.fsencode(os.readlink(full))
    return full.read_bytes()


def check_path(
    root: Path,
    ref: str,
    path: str,
    base: dict[str, tuple[str, str]],
    side: _Side,
    excluded: set[str],
    partly: set[str],
) -> Result:
    """The check of one path, in this order: on neither side (an error, unless partly staged),
    excluded, prose, other, partly staged (an error), added, deleted, its mode changed, or both
    sides compared as code (identical bytes need no comparison). `base` is _base_files, `partly`
    is _partly_staged (empty for the index)."""
    entry = base.get(path)
    tree_mode = _tree_mode(root, path, side, base)
    if entry is None and tree_mode is None and path not in partly:
        return Result("ERROR", path, f"no such file in {ref} or in the {side.name}")
    state = "added" if entry is None else "deleted" if tree_mode is None else "modified"
    if path in excluded:
        return Result("EXCLUDED", path, state)
    kind = _kind(path)
    if kind == "prose":
        return Result("PROSE", path, state)
    if kind == "other":
        detail = "not a code or Markdown file, so not checked; --exclude it if intended"
        return Result("OTHER", path, f"{state}; {detail}")
    if path in partly:
        return Result(
            "ERROR",
            path,
            "partly staged: git commit takes the index's version, which this run does not read; "
            "git add the file, or run with --staged",
        )
    if entry is None:
        return Result("ADDED", path, f"{ref} has no such file; --exclude it if the change adds it")
    if tree_mode is None:
        return Result(
            "DELETED", path, f"the {side.name} has no such file; --exclude it if intended"
        )
    base_mode, oid = entry
    if base_mode != tree_mode:
        return Result("DIFF", path, f"file mode {base_mode} -> {tree_mode}")
    base_data = _git(root, "cat-file", "blob", oid)
    try:
        tree_data = _tree_data(root, path, side, base, tree_mode)
    except OSError as e:  # a directory given as a PATH, or a file that cannot be read
        return Result("ERROR", path, f"{side.label}: {e.strerror or e}")
    if base_data == tree_data:
        return Result("OK", path)
    if base_mode == "120000":
        return Result("DIFF", path, "symbolic link target changed")
    try:
        found = compare_code(path, base_data, tree_data)
    except ReadError as e:
        return Result("ERROR", path, f"{ref if e.side == 'base' else side.label}: {e.detail}")
    if found is None:
        return Result("OK", path)
    return Result("DIFF", path, found.render(ref, side.label))


def _repo_path(root: Path, given: str) -> str:
    """A path from the command line as git names it: relative to the repository root, with /.
    `given` is relative to the current directory, which is usually the root. Only its directory
    is resolved, so a symbolic link keeps its own name."""
    absolute = Path(os.path.abspath(given))
    resolved = Path(os.path.realpath(absolute.parent)) / absolute.name
    try:
        return resolved.relative_to(root).as_posix()
    except ValueError:
        raise UsageError(f"{given}: not in the repository {root}") from None


def _parser() -> argparse.ArgumentParser:
    """The command line: [--base REF] [--staged] [--exclude PATH] ... [PATH ...]."""
    parser = argparse.ArgumentParser(
        prog="docs_check.py",
        description="Check that a documentation-only change changes no code: each C, C++ and "
        "Python file that differs from REF must be the same code (see the module docstring).",
    )
    parser.add_argument(
        "--base", default="main", metavar="REF", help="the commit to compare with (default: main)"
    )
    parser.add_argument(
        "--staged",
        action="store_true",
        help="read the index, what git commit takes, instead of the working tree",
    )
    parser.add_argument(
        "--exclude",
        action="append",
        default=[],
        metavar="PATH",
        help="leave PATH out, listed as EXCLUDED: a file the change touches on purpose; one path "
        "per --exclude",
    )
    parser.add_argument(
        "paths",
        nargs="*",
        metavar="PATH",
        help="also compare PATH, a code file, even if git lists no change in it",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    """Runs the check (see the module docstring) and returns the exit status: 0 when every file
    passes (OK, PROSE or EXCLUDED), 1 when one does not, 2 when the command line or git fails."""
    args = _parser().parse_args(argv)
    ref = args.base
    try:
        top = _git(Path.cwd(), "rev-parse", "--show-toplevel").decode().strip()
        root = Path(os.path.realpath(top))
        # A commit, not a range or a tree: git diff REF must compare REF with the other side.
        try:
            _git(root, "rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}")
        except UsageError:
            raise UsageError(f"{ref}: not a commit") from None
        given = [_repo_path(root, p) for p in args.paths]
        excluded = {_repo_path(root, p) for p in args.exclude}
        for path in given:
            if _kind(path) != "code":
                suffixes = " ".join(sorted(CPP_SUFFIXES | PYTHON_SUFFIXES))
                raise UsageError(f"{path}: not a C, C++ or Python file ({suffixes})")
            if path in excluded:
                raise UsageError(f"{path}: both excluded and given as a PATH")
        base = _base_files(root, ref)
        if args.staged:
            side = _Side("index", "index", True, _diff_entries(root, "--cached", ref))
            untracked: list[str] = []  # not in the index, so not in the commit
            partly: set[str] = set()
        else:
            side = _Side("working tree", "tree", False, _diff_entries(root, ref))
            untracked = _paths(_git(root, "ls-files", "--others", "--exclude-standard", "-z"))
            partly = _partly_staged(root, ref)
        paths = sorted({*side.changed, *untracked, *given, *partly})
        if not paths:
            print(f"docs_check: no file in the {side.name} differs from {ref}: nothing to compare")
            return 0
        results = [check_path(root, ref, p, base, side, excluded, partly) for p in paths]
    except UsageError as e:
        print(f"docs_check.py: {e}", file=sys.stderr)
        return 2
    for r in results:
        print(r.line())
    counts = collections.Counter(r.status for r in results)
    tally = ", ".join(f"{counts[s]} {s}" for s in _STATUSES if counts[s])
    files = "file" if len(results) == 1 else "files"
    print(f"docs_check: {len(results)} {files} in the {side.name} against {ref}: {tally}")
    return 1 if any(r.failed for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
