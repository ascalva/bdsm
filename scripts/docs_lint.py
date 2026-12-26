#!/usr/bin/env python3
# -- Scripts / docs_lint: every file has its header block, every type and function its doc ---------
# OBJECT:    the check of what docs/CODE-DOCS.md asks to be there: the header block on every source
#            file (section 1; section 7 for Python), and a doc on every type and function of the
#            core, the pools, the plug-in and the tools (sections 4, 5 and 7).
# INVARIANT: a file that lacks one of them is named with the line, and fails, unless
#            docs/undocumented_files.txt has it; against a base commit that list gains no entry and
#            no file on it gets worse; a file that cannot be read fails; it only reads (git and the
#            files), but for --prune, which writes the list.
# ENFORCED:  test: tests/python/test_docs_lint.py (each kind of declaration with and without its
#            doc, each fault of a header, the list's two rules, and the repository itself).
# SEE:       docs/CODE-DOCS.md 1, 4, 5, 7 and 10; docs_check.py, whose lexer this reads C++ with (it
#            proves the other half: that a change of documentation changes no code).
"""Every source file has its header block, and every type and function its doc.

docs/CODE-DOCS.md says how the code is documented. Whether a comment is true and helps a reader is
for a person to judge. Whether it is there at all is not, and this script checks that:

    docs_lint.py [--base REF] [--all] [--prune] [PATH ...]

    core/src/assemblies/case_bank.cpp:1: no header block (OBJECT, INVARIANT, ENFORCED, SEE)
    core/src/assemblies/case_bank.cpp:17: finite_positive has no doc
    docs_lint: 412 files read: 2 faults in 1 file; 138 on the list of old files

One line per fault, then a count. Without PATH it reads every C++ and Python file that git knows.
The exit status is 0 when there is no fault, 1 when there is one, 2 when the command line or git
fails.

What is asked of a file
-----------------------
**The header block** (every file but those of tests/reference, which are copies of files as they
were): the title line `// -- Area / Name: summary ---`, then OBJECT, INVARIANT, ENFORCED and SEE in
this order, as the first thing in the file; only #pragma once, a #! line, a coding line and blank
lines may stand above it. In Python the lines begin with # and the module's docstring follows.

**The docs** (the folders in CHECKED_FOLDERS): in C++ a /// comment right above every class, struct,
union, enum and concept, and above every function, declared or defined; so a function has one where
the header declares it, for the caller, and one where the source file defines it, for the reader of
that file. A ///< after the declaration, on its last line, does as well. In Python a docstring in
every class and function whose name does not begin with an underscore.

Nothing is asked of a declaration that says nothing new: a forward declaration, an alias, a function
that is = default or = delete, an explicit instantiation, a type without a name, and an overload
that stands right below a documented one of its name.

The list of old files
---------------------
Most files are older than these rules. docs/undocumented_files.txt names those that do not meet them
yet, and a file on it passes. The list may only get shorter: with --base REF, as CI runs it,

1. it has no entry that it did not have at REF;
2. no file on it has more faults than it had at REF, so what is added to an old file is documented,
   and a complete file that is still on the list stays complete.

--prune takes out the lines of files that are complete or gone; the last line of the output counts
them. Such a line is no fault, because nobody could be blamed for it: when one pull request
completes a file and another one brings the list, each is right by itself, and main would fail as
soon as both are merged. --prune also settles a merge conflict in the list: take either side whole,
then prune it.

--all reads the files on the list like any other, and so shows what is still to do in them.

How C++ is read
---------------
docs_check.py's lexer gives the tokens and the comments. From them this script reads declarations,
as far as it takes to tell a type from a function from anything else, scope by scope: a file, a
namespace, a class; never a function's body. No macro is expanded. Of an #if with several branches
one is read at a time, in as many passes over the file as the longest has branches, so that the
braces always match. Where the reading goes wrong all the same, the file fails with the line; it is
never passed over in silence.
"""

from __future__ import annotations

import argparse
import ast
import re
import subprocess
import sys
from collections.abc import Iterable, Iterator, Sequence
from dataclasses import dataclass
from pathlib import Path

import docs_check

# The folders whose types and functions have docs. The header block is asked of every source file.
CHECKED_FOLDERS = ("core/", "pools/", "plugin/", "tools/")
# Copies of files as they were (scripts/freeze_reference.py): not ours to edit.
COPIES = "tests/reference/"
# Under docs/, since only CI's lint and python jobs read it, and those run for a change of documents
# too: a change of this list alone starts no other job (ci.yml, `changes`).
OLD_FILES = "docs/undocumented_files.txt"
UNREADABLE = "cannot be read"  # how the one fault of such a file begins


@dataclass(frozen=True)
class Fault:
    """One thing that docs/CODE-DOCS.md asks for and a file has not."""

    line: int  # where: 1 for the header block, else the first line of the declaration
    what: str  # "no header block (...)", "Engine::prepare has no doc"


# ==================================================================================================
# The header block
# ==================================================================================================

FIELDS = ("OBJECT", "INVARIANT", "ENFORCED", "SEE")

# What may stand above the header block: nothing that needs explaining.
_ABOVE_HEADER = re.compile(r"\s*$|#pragma once\s*$|#!|#.*coding[:=]")
_TITLE = re.compile(r"(//|#) -- \S.* / \S.*: \S")


def header_fault(text: str, comment: str) -> Fault | None:
    """What is wrong with a file's header block, or None. comment is "//" or "#", what a line of the
    block begins with."""
    lines = text.splitlines()
    first = next((i for i, line in enumerate(lines) if not _ABOVE_HEADER.match(line)), len(lines))
    block = []
    for line in lines[first:]:
        if not line.startswith(comment):
            break
        block.append(line)
    if not block or not _TITLE.match(block[0]):
        return Fault(1, f"no header block ({', '.join(FIELDS)})")
    found = [f for line in block for f in FIELDS if line.startswith(f"{comment} {f}:")]
    if found != list(FIELDS):
        missing = [f for f in FIELDS if f not in found]
        if missing:
            return Fault(first + 1, f"the header block has no {' and no '.join(missing)}")
        return Fault(first + 1, f"the header block's fields are not in order ({', '.join(FIELDS)})")
    return None


# ==================================================================================================
# C++: the declarations of a file
# ==================================================================================================


@dataclass(frozen=True)
class Declaration:
    """One type or function of a C++ file."""

    name: str  # as one would write it: "Engine::prepare", "CaseBankSpec"
    line: int  # where it begins, its template header included
    documented: bool


_WORD = re.compile(r"[A-Za-z_]\w*$")
_CLOSER = {"(": ")", "[": "]", "{": "}"}
_TYPE_WORDS = frozenset({"class", "struct", "union", "enum"})
_NO_DECLARATION = frozenset({"using", "typedef", "static_assert", "asm"})
# What may stand before a declaration's type or name, and says nothing about what it declares.
_SPECIFIERS = frozenset(
    "inline static constexpr consteval constinit virtual friend extern mutable thread_local "
    "explicit const volatile typename".split()
)
# Words that a parenthesis may follow without being the name of a function.
_NOT_A_NAME = frozenset(
    "decltype alignas noexcept explicit sizeof throw __attribute__ __declspec void bool char int "
    "short long float double unsigned signed auto const return".split()
)


class _Declarations:
    """Reads one pass over a C++ file (overview, "How C++ is read"): the types and functions of its
    scopes, in order, into `found`."""

    def __init__(self, tokens: list[docs_check.Token], docs: dict[int, list[docs_check.Comment]]):
        self.tokens = tokens  # without directives, and of each #if one branch
        self.docs = docs  # the comments that stand before token i, for every i that has any
        self.found: list[tuple[int, Declaration]] = []  # each with its first token's index

    # -- Small steps over the tokens ---------------------------------------------------------------

    def _at(self, i: int) -> str:
        """Token i's text, or "" past the end."""
        return self.tokens[i].text if i < len(self.tokens) else ""

    def _line(self, i: int) -> int:
        """The line on which token i begins (the last line past the end)."""
        return self.tokens[min(i, len(self.tokens) - 1)].line if self.tokens else 1

    def _past(self, i: int) -> int:
        """The index after the bracket that closes the one at i, whatever stands between them."""
        open_brackets = 0
        for j in range(i, len(self.tokens)):
            if self.tokens[j].text in _CLOSER:
                open_brackets += 1
            elif self.tokens[j].text in _CLOSER.values():
                open_brackets -= 1
                if open_brackets == 0:
                    return j + 1
        raise docs_check.ReadError(f"line {self._line(i)}: {self._at(i)} is never closed")

    def _past_angles(self, i: int) -> int:
        """The index after the > that closes the < at i. Between them a < opens another list: a
        comparison there stands in parentheses, which are stepped over whole."""
        open_brackets, j = 0, i
        while j < len(self.tokens):
            if self._at(j) in _CLOSER:
                j = self._past(j)
                continue
            open_brackets += {"<": 1, ">": -1, ">>": -2}.get(self._at(j), 0)
            j += 1
            if open_brackets <= 0:
                return j
        raise docs_check.ReadError(f"line {self._line(i)}: < is never closed")

    def _past_semicolon(self, i: int) -> int:
        """The index after the next ; that stands in no bracket, or that of the } that ends the
        scope before one comes (a macro written without its semicolon)."""
        while self._at(i) not in (";", "}", ""):
            i = self._past(i) if self._at(i) in _CLOSER else i + 1
        return i + 1 if self._at(i) == ";" else i

    def _past_requires(self, i: int) -> int:
        """The index after the constraint that begins with the `requires` at i: parentheses, names
        with their template arguments and requires-expressions, joined by && and ||."""
        i += 1
        while True:
            while self._at(i) == "!":
                i += 1
            if self._at(i) == "requires":
                i += 1
                i = self._past(i) if self._at(i) == "(" else i
                i = self._past(i)  # its { requirements }
            elif self._at(i) == "(":
                i = self._past(i)
            else:
                while _WORD.match(self._at(i)):
                    i += 1
                    i = self._past_angles(i) if self._at(i) == "<" else i
                    if self._at(i) != "::":
                        break
                    i += 1
            if self._at(i) not in ("&&", "||"):
                return i
            i += 1

    # -- Scopes and declarations -------------------------------------------------------------------

    def scope(self, i: int, owner: str = "", class_name: str = "") -> int:
        """Reads the declarations from token i to the } that ends their scope, or to the end of the
        file, and returns its index. owner goes before their names ("Engine::"); class_name is the
        class whose body this is, or ""."""
        while self._at(i) not in ("}", ""):
            if self._at(i) == ";":
                i += 1
            elif self._at(i) in ("public", "protected", "private") and self._at(i + 1) == ":":
                i += 2
            elif self._is_lone_macro(i):
                i += 1
            else:
                i = self._declaration(i, owner, class_name)
        return i

    def _is_lone_macro(self, i: int) -> bool:
        """Whether token i is a macro that stands on a line by itself, without arguments or a
        semicolon, between two declarations: BDSM_POOLS_ESCAPE_BEGIN."""
        alone = self._line(i + 1) > self._line(i) and (i == 0 or self._line(i - 1) < self._line(i))
        return alone and re.fullmatch(r"[A-Z][A-Z0-9]*(_[A-Z0-9]+)+", self._at(i)) is not None

    def _declaration(self, start: int, owner: str, class_name: str) -> int:
        """Reads the declaration that begins at token `start`, and returns the index after it."""
        i = start
        # 1. What comes before the thing declared: template headers, attributes, specifiers.
        while True:
            word = self._at(i)
            if word == "template" and self._at(i + 1) == "<":
                i = self._past_angles(i + 1)
                i = self._past_requires(i) if self._at(i) == "requires" else i
            elif word == "template":
                return self._past_semicolon(i)  # an explicit instantiation
            elif word == "[" and self._at(i + 1) == "[":
                i = self._past(i)
            elif word == "extern" and self._at(i + 1).startswith('"'):
                i += 2
                if self._at(i) == "{":
                    return self.scope(i + 1, owner) + 1
            elif word in ("alignas", "explicit") and self._at(i + 1) == "(":
                i = self._past(i + 1)
            elif word in _SPECIFIERS:
                i += 1
            else:
                break
        # 2. What needs no doc, and what holds other declarations.
        if word in _NO_DECLARATION:
            return self._past_semicolon(i)
        if word == "namespace":
            while self._at(i) not in ("{", ";", ""):
                i += 1
            return self.scope(i + 1, owner) + 1 if self._at(i) == "{" else i + 1
        if word == "concept":
            end = self._past_semicolon(i)
            self._found(owner + self._at(i + 1), start, end)
            return end
        if word in _TYPE_WORDS:
            end = self._type(start, i, owner)
            if end is not None:
                return end
        # 3. A variable or a function: whichever its first bracket shows it to be.
        return self._variable_or_function(start, i, owner, class_name)

    def _type(self, start: int, i: int, owner: str) -> int | None:
        """Reads the definition of the type whose class, struct, union or enum is token i, and
        returns the index after it; None when it is no definition (`struct X;`, `struct X x;`)."""
        word, j, name = self._at(i), i + 1, ""
        while True:
            token = self._at(j)
            if token == "[" or token == "(":  # an attribute, a macro's arguments
                j = self._past(j)
            elif token == "<":  # a specialization's arguments
                j = self._past_angles(j)
            elif _WORD.match(token) or token == "::":
                if token not in ("final", "class", "struct", "alignas"):
                    name = name + token if token == "::" or name.endswith("::") else token
                j += 1
            else:
                break
        while self._at(j) not in ("{", ";", "=", "(", ""):  # the bases, or an enum's own type
            if self._at(j) not in (":", ",", "::", "<") and not _WORD.match(self._at(j)):
                return None
            j = self._past_angles(j) if self._at(j) == "<" else j + 1
        if self._at(j) != "{":
            return None
        end = self._past(j)
        if name:
            self._found(owner + name, start, end)
        if word != "enum":
            self.scope(j + 1, f"{owner}{name}::" if name else owner, name)
        return self._past_semicolon(end)

    def _variable_or_function(self, start: int, i: int, owner: str, class_name: str) -> int:
        """Reads from token i, past the specifiers, to the end of a variable or a function."""
        j = i
        while True:
            token = self._at(j)
            if token in (";", ""):
                return j + 1
            if token == "}":
                return j  # a macro without its semicolon ends the scope
            if token in ("=", ":"):
                return self._past_semicolon(j)  # an initializer, a bit field's width
            if token == "operator":
                name_end = j + 3 if self._at(j + 1) == "(" else j + 1
                while self._at(name_end) != "(":
                    name_end += 1
                return self._function(start, j, name_end, owner)
            if token == "<" and j > i:
                j = self._past_angles(j)
            elif token == "(" and self._is_parameter_list(j):
                if j == i + 1 and self._at(i) != class_name:
                    return self._macro(j)
                return self._function(start, self._name_begin(j), j, owner)
            elif token in _CLOSER:
                j = self._past(j)
            else:
                j += 1

    def _is_parameter_list(self, i: int) -> bool:
        """Whether the ( at i opens a function's parameters: it follows a name, and what is in it
        does not begin like a pointer to a function, `void (*f)(int)`."""
        before = self._at(i - 1)
        named = before == ">" or (_WORD.match(before) and before not in _NOT_A_NAME)
        return bool(named) and self._at(i + 1) not in ("*", "&", "^")

    def _name_begin(self, i: int) -> int:
        """The index where the name before the ( at i begins, with what qualifies it:
        `Engine::~Engine`, `ModalBank<T>::init`."""
        j = i - 1
        while True:
            if self._at(j) == ">":  # template arguments, backwards
                open_brackets = 0
                while True:
                    open_brackets += {">": 1, ">>": 2, "<": -1}.get(self._at(j), 0)
                    j -= 1
                    if open_brackets <= 0:
                        break
            if self._at(j - 1) == "~":
                j -= 1
            if self._at(j - 1) != "::":
                return j
            j -= 2

    def _macro(self, i: int) -> int:
        """Steps over a macro's call that stands where a declaration may, from the ( at i, with the
        body or the semicolon that may follow: TEST_CASE("...") { ... }, JUCE_LEAK_DETECTOR (X)."""
        i = self._past(i)
        if self._at(i) == "{":
            return self._past(i)
        return i + 1 if self._at(i) == ";" else i

    def _function(self, start: int, name: int, parameters: int, owner: str) -> int:
        """Reads a function from the ( of its parameters to its end, and returns the index after it.
        Its name begins at token `name`."""
        i, says_nothing_new = self._past(parameters), False
        while True:
            token = self._at(i)
            if token == ";":
                i += 1
                break
            if token == "{":
                i = self._past(i)
                break
            if token in ("}", ""):
                break
            if token == "=":  # = default, = delete, = 0
                says_nothing_new = self._at(i + 1) in ("default", "delete")
                i = self._past_semicolon(i)
                break
            if token == ":":
                i = self._past_initializers(i)
            elif token == "requires":
                i = self._past_requires(i)
            elif token == "<":  # in the type after ->
                i = self._past_angles(i)
            elif token in _CLOSER:  # noexcept(...), [[...]]
                i = self._past(i)
            else:
                i += 1
        if not says_nothing_new:
            text = "".join(t.text for t in self.tokens[name:parameters])
            self._found(owner + text.replace("operator", "operator ").strip(), start, i)
        return i

    def _past_initializers(self, i: int) -> int:
        """The index of the { that opens a constructor's body, from the : at i: past the members'
        initializers, each a name and its ( ) or { }."""
        while True:
            i += 1
            while self._at(i) not in ("(", "{", ""):
                i = self._past_angles(i) if self._at(i) == "<" else i + 1
            i = self._past(i)
            i = i + 1 if self._at(i) == "..." else i
            if self._at(i) != ",":
                return i

    # -- Docs --------------------------------------------------------------------------------------

    def _found(self, name: str, start: int, end: int) -> None:
        """Notes the declaration of tokens [start, end)."""
        line = self._line(start)
        documented = self._has_doc_above(start) or self._has_doc_after(end)
        if not documented and self.found:
            # An overload right below a documented one of its name: one doc for both.
            _, last = self.found[-1]
            documented = last.documented and last.name == name and self._line(start - 1) >= line - 1
        self.found.append((start, Declaration(name, line, documented)))

    def _has_doc_above(self, i: int) -> bool:
        """Whether the comments that end right above token i, line below line, hold a /// (or a
        /** ... */) of their own: a ///< belongs to what stands before it."""
        next_line = self._line(i)
        for comment in reversed(self.docs.get(i, [])):
            last_line = comment.line + comment.text.count("\n")
            if last_line < next_line - 1:
                return False
            if re.match(r"///(?!<)|/\*\*(?!<)", comment.text):
                return True
            next_line = comment.line
        return False

    def _has_doc_after(self, end: int) -> bool:
        """Whether a ///< stands on the line where the declaration before token `end` ends."""
        line = self.tokens[end - 1].end_line
        return any(c.line == line and c.text.startswith("///<") for c in self.docs.get(end, []))


def _passes(tokens: list[docs_check.Token]) -> Iterator[list[int]]:
    """The indices of the tokens that are in no directive, once for each branch of the #if that has
    the most: pass k takes branch k of every #if, or its last one where it has fewer."""
    branches: list[int] = []  # how many each #if has, in the file's order
    open_ifs: list[tuple[int, int]] = []  # those around the token now: which #if, which branch
    code: list[
        tuple[int, tuple[tuple[int, int], ...]]
    ] = []  # each token outside directives, its #ifs
    in_directive = False
    for i, token in enumerate(tokens):
        if token.text == docs_check.DIRECTIVE:
            in_directive = True
            word = tokens[i + 2].text  # after the #
            if word in ("if", "ifdef", "ifndef"):
                open_ifs.append((len(branches), 0))
                branches.append(1)
            elif word in ("else", "elif", "elifdef", "elifndef"):
                number, branch = open_ifs.pop()
                open_ifs.append((number, branch + 1))
                branches[number] += 1
            elif word == "endif":
                open_ifs.pop()
        elif token.text == docs_check.END_OF_DIRECTIVE:
            in_directive = False
        elif not in_directive:
            code.append((i, tuple(open_ifs)))
    for k in range(max(branches, default=1)):
        yield [i for i, ifs in code if all(b == min(k, branches[n] - 1) for n, b in ifs)]


def cpp_declarations(text: str) -> list[Declaration]:
    """The types and functions that a C++ file declares or defines, in the file's order. Raises
    docs_check.ReadError when it cannot be read."""
    tokens, comments = docs_check.lex_cpp(text)
    found: dict[int, Declaration] = {}  # by first token: every pass finds those outside an #if
    for kept in _passes(tokens):
        docs: dict[int, list[docs_check.Comment]] = {}
        place = 0  # among the kept tokens, the first after the comment
        for comment in comments:
            while place < len(kept) and kept[place] < comment.tokens_before:
                place += 1
            docs.setdefault(place, []).append(comment)
        reader = _Declarations([tokens[i] for i in kept], docs)
        end = reader.scope(0)
        if end < len(kept):
            raise docs_check.ReadError(f"line {tokens[kept[end]].line}: a }} that closes nothing")
        for start, declaration in reader.found:
            found.setdefault(kept[start], declaration)
    return [found[start] for start in sorted(found)]


# ==================================================================================================
# Python: the classes and functions of a file
# ==================================================================================================


def python_faults(text: str) -> list[Fault]:
    """The module, the public classes and functions, and the public methods of public classes that
    have no docstring. Raises SyntaxError."""
    module = ast.parse(text)
    faults = [] if ast.get_docstring(module) else [Fault(1, "the module has no docstring")]

    def look(body: Iterable[ast.stmt], owner: str) -> None:
        for node in body:
            if not isinstance(node, ast.ClassDef | ast.FunctionDef | ast.AsyncFunctionDef):
                continue
            if node.name.startswith("_"):
                continue
            decorators = {ast.unparse(d).rpartition(".")[2] for d in node.decorator_list}
            if not ast.get_docstring(node) and not decorators & {"overload", "setter", "deleter"}:
                faults.append(Fault(node.lineno, f"{owner}{node.name} has no doc"))
            if isinstance(node, ast.ClassDef):
                look(node.body, f"{owner}{node.name}.")

    look(module.body, "")
    return faults


# ==================================================================================================
# A file, the list of old files, and the command
# ==================================================================================================


def file_faults(path: str, text: str) -> list[Fault]:
    """What docs/CODE-DOCS.md asks of the file at path (from the repository's root) and its text
    has not. A file that cannot be read has that as its one fault."""
    python = Path(path).suffix in docs_check.PYTHON_SUFFIXES
    header = header_fault(text, "#" if python else "//")
    faults = [header] if header else []
    if not path.startswith(CHECKED_FOLDERS):
        return faults
    try:
        if python:
            return faults + python_faults(text)
        undocumented = [d for d in cpp_declarations(text) if not d.documented]
        return faults + [Fault(d.line, f"{d.name} has no doc") for d in undocumented]
    except (docs_check.ReadError, SyntaxError) as error:
        return [Fault(1, f"{UNREADABLE}: {error}")]


def old_files(text: str) -> dict[str, int]:
    """The entries of the list of old files, each with its line: one path a line, # a comment."""
    lines = enumerate(text.splitlines(), 1)
    return {line.strip(): n for n, line in lines if line.strip() and not line.startswith("#")}


def prune(text: str, faults: dict[str, list[Fault]]) -> str:
    """The list of old files without the files that are complete or gone, and without the blank line
    that a folder leaves behind when its last file goes. faults is what every file read has."""
    kept: list[str] = []
    for line in text.splitlines():
        path = line.strip()
        entry = bool(path) and not line.startswith("#")
        if entry and not faults.get(path):
            continue
        if path or (kept and kept[-1]):
            kept.append(line)
    return "\n".join(kept).rstrip("\n") + "\n"


class UsageError(Exception):
    """The command line or git failed; main() prints the message and exits with status 2."""


def _git(*args: str) -> str:
    """What git prints for args, run in the current directory. Raises UsageError when it fails."""
    done = subprocess.run(["git", *args], capture_output=True, check=False)
    if done.returncode != 0:
        raise UsageError(f"git {' '.join(args)}: {done.stderr.decode(errors='replace').strip()}")
    return done.stdout.decode(errors="surrogateescape")


def _at_commit(ref: str, path: str) -> str | None:
    """The file at path as commit ref has it, or None where ref has no such file."""
    if not _git("ls-tree", "--name-only", ref, "--", path):
        return None
    return _git("show", f"{ref}:{path}")


def _sources() -> list[str]:
    """Every C++ and Python file of the working tree that git tracks or would add, without the
    copies."""
    listed = _git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split("\0")
    suffixes = docs_check.CPP_SUFFIXES | docs_check.PYTHON_SUFFIXES
    ours = {p for p in listed if Path(p).suffix in suffixes and not p.startswith(COPIES)}
    return sorted(p for p in ours if Path(p).exists())  # one deleted, not yet committed, is listed


@dataclass(frozen=True)
class Report:
    """One line of the output: a fault, and the file it is in."""

    path: str
    fault: Fault

    def __str__(self) -> str:
        return f"{self.path}:{self.fault.line}: {self.fault.what}"


def _faults_of_the_list(
    listed: dict[str, int], faults: dict[str, list[Fault]], ref: str | None
) -> list[Report]:
    """What is wrong with the list of old files (overview, "The list of old files"). listed is the
    list as it is now, faults what every file read has, ref the commit to compare with, if any."""
    before = _at_commit(ref, OLD_FILES) if ref else None
    if ref is None or before is None:  # no commit to compare with, or the list is new
        return []
    listed_before = old_files(before)
    out = []
    for path, line in listed.items():
        if path not in listed_before:
            what = f"{path} is new on the list: write its docs instead"
            out.append(Report(OLD_FILES, Fault(line, what)))
            continue
        text = _at_commit(ref, path)
        if text is None or path not in faults:
            continue
        was, now = len(file_faults(path, text)), len(faults[path])
        if now > was:
            what = f"an old file, but with {now} faults where {ref} has {was}: --all names them"
            out.append(Report(path, Fault(1, what)))
    return out


def _parser() -> argparse.ArgumentParser:
    """The command line: [--base REF] [--all] [--prune] [PATH ...]."""
    parser = argparse.ArgumentParser(
        prog="docs_lint.py",
        description="Check that every source file has its header block, and every type and "
        "function its doc (docs/CODE-DOCS.md 1, 4, 5 and 7; see the module docstring).",
    )
    parser.add_argument(
        "--base",
        metavar="REF",
        help="also hold the list of old files against commit REF: it may only get shorter",
    )
    parser.add_argument(
        "--all", action="store_true", help="also name the faults of the files on the list"
    )
    parser.add_argument(
        "--prune", action="store_true", help="first take finished files off the list of old ones"
    )
    parser.add_argument("paths", nargs="*", metavar="PATH", help="read these files only")
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    """Runs the check from the repository's root (overview) and returns the exit status."""
    args = _parser().parse_args(argv)
    try:
        top = Path(_git("rev-parse", "--show-toplevel").strip())
        if top.resolve() != Path.cwd().resolve():
            raise UsageError(f"run it from the repository's root, {top}")
        if args.prune and args.paths:
            raise UsageError("--prune reads every file: give no PATH with it")
        paths = args.paths or _sources()
        if missing := [p for p in paths if not Path(p).is_file()]:
            raise UsageError(f"no such file: {' '.join(missing)}")
        faults = {p: file_faults(p, Path(p).read_text(errors="surrogateescape")) for p in paths}
        old = Path(OLD_FILES)
        if args.prune and old.exists():
            old.write_text(prune(old.read_text(), faults))
        listed = old_files(old.read_text()) if old.exists() else {}
        # What --prune would take out. Unknown with a PATH: the other files are not read then.
        finished = 0 if args.paths else sum(not faults.get(path) for path in listed)
        reports = _faults_of_the_list(listed, faults, args.base)
    except UsageError as error:
        print(f"docs_lint.py: {error}", file=sys.stderr)
        return 2
    for path, found in faults.items():
        unreadable = any(fault.what.startswith(UNREADABLE) for fault in found)
        if args.all or path not in listed or unreadable:
            reports += [Report(path, fault) for fault in found]
    print(*reports, sep="\n", end="\n" if reports else "")
    in_files = len({r.path for r in reports})
    to_prune = f", {finished} of them finished (--prune takes them out)" if finished else ""
    print(
        f"docs_lint: {len(faults)} files read: {len(reports)} faults in {in_files} files; "
        f"{len(listed)} files on the list of old ones{to_prune}"
    )
    return 1 if reports else 0


if __name__ == "__main__":
    sys.exit(main())
