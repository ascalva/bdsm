# -- Tests / docs_check: a documentation-only change passes, every other change fails ------------
# OBJECT:    scripts/docs_check.py, the proof (docs/CODE-DOCS.md 9) that a documentation change
#            changes no code: its C and C++ tokenizer, its Python comparison, its command line.
# INVARIANT: comments, docstrings and whitespace may change; code tokens, syntax trees, the
#            comments tools read (with their places), file modes and the set of code files may not;
#            a docstring may not be removed or lose its summary line, a comment may not gain a
#            non-ASCII character; the check reads what git commit takes, and fails what it cannot
#            read (a lone carriage return, a changed file that is not code or Markdown).
# ENFORCED:  this file, in `uv run pytest` (testpaths: tests/python) and so in CI's python jobs.
# SEE:       scripts/docs_check.py (its overview states the model these tests hold it to).
"""docs_check says "the same code" exactly when a change touches only comments and docstrings.

Property under test: for two versions of a C, C++ or Python file, scripts/docs_check.py finds no
difference when they differ only in comments, docstrings and whitespace, and finds the first
difference, with its line on each side, when they differ in anything the compiler, the
interpreter, a lint tool or a program reading __doc__ reads. On the command line it lists every
changed file, and passes only code that is the same, Markdown, and what --exclude names.

Why it matters: the documentation pass of docs/CODE-DOCS.md edits nearly every file, and promises
to change no code. This check is that promise; a check that passed a code edit would let a
"comment-only" commit change the engine unseen, and one that failed a comment edit would be
switched off.

How: each claim is a pair of strings, a base and a working tree, put through compare_cpp or
compare_python, with a negative control beside it (the nearest edit that must fail, or must pass)
so that a test cannot pass by finding everything different or everything the same. The command
line runs in a temporary git repository with the files of each case. The script is loaded by its
path, so these tests need nothing installed but pytest.
"""

from __future__ import annotations

import importlib.util
import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "docs_check.py"


def _load():
    """scripts/docs_check.py as a module. It is registered in sys.modules before it runs, as its
    dataclasses need their module there to resolve their annotations."""
    spec = importlib.util.spec_from_file_location("docs_check", SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


dc = _load()


# ==================================================================================================
# C and C++: tokens
# ==================================================================================================


def test_cpp_comment_only_edit_is_the_same_code() -> None:
    # Claim: comments may be added, reworded, removed and converted (// to /* */), a header block
    # and banners added, whitespace and line breaks changed, and nothing differs.
    # Method: one file before and after such an edit. Negative control: the next test.
    base = (
        "#pragma once\n"
        "#include <cstddef>  // size_t\n"
        "namespace bdsm {\n"
        "// The gain.\n"
        "inline double gain(double x) { return 2.0 * x; }\n"
        "}  // namespace bdsm\n"
    )
    tree = (
        "#pragma once\n"
        "// -- Stages / gain: twice the input --------------------------------------\n"
        "// OBJECT:    a gain stage.\n"
        "/* a block comment\n   on two lines */\n"
        "#include <cstddef>  /* size_t */\n"
        "namespace bdsm {\n"
        "// ========================================================================\n"
        "/// Twice x: the stage's gain, in the units of x.\n"
        "inline double gain(double x) {\n"
        "  // Why 2: the stage doubles.\n"
        "  return 2.0 * x;  // exact in binary floating point\n"
        "}\n"
        "}  // namespace bdsm\n"
    )
    assert dc.compare_cpp(base, tree) is None


def test_cpp_code_edit_is_found_with_its_line_on_each_side() -> None:
    # Claim: a one-character code change is found, at its token, with the line on each side and
    # the tokens around it; a comment added above it shifts the working tree's line only.
    base = "int f(int a, int b) {\n  return a + b;\n}\n"
    tree = "// A sum.\nint f(int a, int b) {\n  return a - b;\n}\n"
    found = dc.compare_cpp(base, tree)
    assert found == dc.Difference("code token 13", 2, "return a + b ; }", 3, "return a - b ; }")
    assert found.render("main") == (
        "code token 13: main:2 'return a + b ; }' | tree:3 'return a - b ; }'"
    )


def test_a_backslash_ending_a_line_comment_swallows_the_next_line() -> None:
    # Claim: phase 2 joins a line ending in a backslash to the next one before comments are found,
    # so a // comment that ends in a backslash takes the next line's code into the comment. That
    # is a code change (int d = 4 is gone), also with spaces after the backslash, which clang
    # accepts with a warning.
    base = "int c = 3;  // three\nint d = 4;\n"
    for tree in (
        "int c = 3;  // three \\\nint d = 4;\n",
        "int c = 3;  // three \\  \nint d = 4;\n",
    ):
        found = dc.compare_cpp(base, tree)
        assert found is not None
        assert (found.what, found.tree_context) == ("code token 6", "(end of file)")
    # When the swallowed line is itself a comment, no code changes, but -Wcomment (an error
    # under CI's -DBDSM_WERROR=ON) may fire: the continued comment is reported too.
    found = dc.compare_cpp("// one\n// two\nint x;\n", "// one \\\n// two\nint x;\n")
    assert found is not None and "(-Wcomment) added" in found.what


def test_comment_markers_inside_literals_are_code() -> None:
    # Claim: // and /* inside a string, a character or a raw string literal start no comment.
    # Method: an edit after the marker, inside the literal, must be a difference (it is code);
    # and, as the negative control, an edit to a real comment after such a literal must not be
    # (the tokenizer found the literal's true end and went on).
    inside = [
        ('const char* s = "a // b";\n', 'const char* s = "a // c";\n'),
        ('const char* s = "x /* y */ z";\n', 'const char* s = "x /* q */ z";\n'),
        ('const char* s = "q\\" // b";\n', 'const char* s = "q\\" // c";\n'),  # \" does not close
        ('auto r = R"x(a )" // b)x";\n', 'auto r = R"x(a )" // c)x";\n'),  # )" does not close it
        ('auto r = u8R"(// b)";\n', 'auto r = u8R"(// c)";\n'),
        ('auto r = LR"--(/* b */)--";\n', 'auto r = LR"--(/* c */)--";\n'),
        ('auto r = uR"(//)" "/* b */";\n', 'auto r = uR"(//)" "/* c */";\n'),
        ("auto r = UR\"(a)\" L'/' u8'*';\n", "auto r = UR\"(a)\" L'*' u8'/';\n"),
    ]
    for base, tree in inside:
        assert dc.compare_cpp(base, tree) is not None, base
    after = [
        # '"' is a character: it opens no string that would run into the comment.
        ('char q = \'"\'; int x;  // say "hi"\n', 'char q = \'"\'; int x;  // say "hello"\n'),
        ("char a = '\\''; int y;  // it's\n", "char a = '\\''; int y;  // it is\n"),
        ('auto r = R"x(a )" b)x"; int z;  // one\n', 'auto r = R"x(a )" b)x"; int z;  // two\n'),
        ('auto r = R"(a)"sv; int w;  // one\n', 'auto r = R"(a)"sv; int w;  /* two */\n'),
    ]
    for base, tree in after:
        assert dc.compare_cpp(base, tree) is None, base


def test_a_raw_string_keeps_its_backslash_newlines() -> None:
    # Claim: the standard undoes phase 2 between a raw string's quotes, so )x\<newline>" does not
    # close R"x(...)x", and the // c after it is inside the string. Method: reading phase 2 first
    # would end the string at that line and make // c a comment, so editing c would pass; it must
    # not. Control: the string's token keeps the backslash and the newline as written.
    base = 'auto r = R"x(a)x\\\n" // c\n)x";\n'
    assert dc.compare_cpp(base, base.replace("// c", "// d")) is not None
    tokens, comments = dc.lex_cpp(base)
    assert tokens[3].text == 'R"x(a)x\\\n" // c\n)x"'
    assert (tokens[3].line, tokens[3].end_line, comments) == (1, 3, [])


def test_digit_separators_open_no_character_literal() -> None:
    # Claim: the ' in 1'000 is a digit separator inside one pp-number. Method: with one separator
    # on the line, a tokenizer that took ' for a character literal would run it to the apostrophe
    # in "it's" and see the comment edit as a code edit; it must pass. Control: a changed digit
    # must not pass.
    base = "int n = 1'000;  // it's a thousand\nunsigned m = 0x0040'0000U;  // bit 22\n"
    tree = "int n = 1'000;  // a thousand\nunsigned m = 0x0040'0000U;  // the quiet bit\n"
    assert dc.compare_cpp(base, tree) is None
    tokens, _ = dc.lex_cpp(base)
    assert [t.text for t in tokens if t.text[0].isdigit()] == ["1'000", "0x0040'0000U"]
    assert dc.compare_cpp(base, base.replace("1'000", "1'001")) is not None


def test_a_comment_between_two_tokens_still_separates_them() -> None:
    # Claim: phase 3 makes a comment one space. a/**/b is a and b, like a b, and unlike ab.
    # Method: each pair below against its expected verdict; ++ and +/**/+ check the punctuators.
    assert dc.compare_cpp("int ab = 0;\n", "int a/**/b = 0;\n") is not None
    assert dc.compare_cpp("int a b = 0;\n", "int a/**/b = 0;\n") is None
    assert dc.compare_cpp("x = y++;\n", "x = y+/**/+;\n") is not None
    assert dc.compare_cpp("x = y + + z;\n", "x = y+/**/+z;\n") is None


def test_preprocessor_lines_keep_their_meaning() -> None:
    # Claim: the newline that ends a directive is code (#define X a, then a newline, then b: b is
    # outside X), and a header name keeps its slashes (#include <a//b.h> names "a//b.h").
    # Method: a block comment spanning the newline keeps b in X; the // form ends X before b.
    base = "#define X a /* note\n */ b\nint y = X;\n"
    found = dc.compare_cpp(base, "#define X a // note\n b\nint y = X;\n")
    assert found is not None
    assert (found.base_context, found.tree_context) == (
        "X a b <newline> int y",
        "X a <newline> b int y",
    )
    assert dc.compare_cpp(base, "#define X a /* a longer note\n */ b\nint y = X;\n") is None
    assert dc.compare_cpp("#include <a//b.h>\n", "#include <a//c.h>\n") is not None
    has_b, has_c = "#if __has_include(<a//b.h>)\n#endif\n", "#if __has_include(<a//c.h>)\n#endif\n"
    assert dc.compare_cpp(has_b, has_c) is not None
    # A comment after a directive, or before one on its line, is still only a comment.
    plain = "#pragma once\n#include <a.h>\n"
    assert dc.compare_cpp(plain, "#pragma once  // once\n/* x */ #include <a.h>\n") is None


def test_comments_tools_read_are_code_with_their_places() -> None:
    # Claim: NOLINT, NOLINTNEXTLINE, clang-format off/on and IWYU pragma comments must keep their
    # text and their place in the code. Method: documentation around them, a doc line inside a
    # clang-format off region included, passes; each edit that changes what a tool does fails.
    base = (
        "struct S {\n"
        "  // NOLINTNEXTLINE(readability-redundant-member-init): optional field\n"
        "  int unit = {};\n"
        "  int x = 0;  // NOLINT(misc-x)\n"
        "};\n"
        "// clang-format off\n"
        "int t[] = {1,0,\n"
        "           0,1};\n"
        "// clang-format on\n"
        '#include "a.hpp"  // IWYU pragma: keep\n'
    )
    documented = base.replace("struct S {\n", "/// A struct.\nstruct S {\n").replace(
        "int t[] = {", "// The identity, kept square by hand.\nint t[] = {"
    )
    assert dc.compare_cpp(base, documented) is None
    edits = {
        "NOLINT's check changed": base.replace("NOLINT(misc-x)", "NOLINT(misc-y)"),
        "a doc line between NOLINTNEXTLINE and its line": base.replace(
            "  int unit", "  /// The unit.\n  int unit"
        ),
        "NOLINT moved to a line of its own": base.replace(
            "  int x = 0;  // NOLINT(misc-x)\n", "  // NOLINT(misc-x)\n  int x = 0;\n"
        ),
        "clang-format off removed": base.replace("// clang-format off\n", ""),
        "clang-format on moved up a line": base.replace(
            "           0,1};\n// clang-format on\n", "// clang-format on\n           0,1};\n"
        ),
        "the IWYU pragma reworded": base.replace("IWYU pragma: keep", "IWYU pragma: export"),
    }
    for name, tree in edits.items():
        assert dc.compare_cpp(base, tree) is not None, name


def test_comments_the_compiler_warns_about_count_as_code() -> None:
    # Claim: a documentation change may not add a comment that may draw a compiler warning, which
    # CI makes an error, even where no code changes. Method: each edit below swallows no code;
    # clang 21 warns on the first two (checked by hand: -Wcomment with -Wall, and
    # -Wbackslash-newline-escape by default, though the swallowed line is a comment) and not on
    # the third, which is reported anyway since GCC was not checked. Control: the same text
    # without the trigger passes.
    base = "int x;  // x\n// y\n"
    nested = dc.compare_cpp(base, "int x;  /* x /* y */\n")
    spaced = dc.compare_cpp(base, "int x;  // x \\  \n// y\n")
    in_block = dc.compare_cpp(base, "int x;  /* x \\  \n y */\n")
    assert nested is not None and "(-Wcomment) added" in nested.what
    assert spaced is not None and "(-Wbackslash-newline-escape) added" in spaced.what
    assert in_block is not None and "(-Wbackslash-newline-escape) added" in in_block.what
    assert dc.compare_cpp(base, "int x;  /* x  y */\n") is None


def test_a_gcc_fallthrough_comment_counts_as_code() -> None:
    # Claim: GCC's -Wimplicit-fallthrough (in the warning set; an error under CI's -DBDSM_WERROR=ON)
    # takes a comment such as // fall through, right before a case label, as the mark of an
    # intended fallthrough, so rewording or moving one changes the build. Method: the comment
    # reworded, and moved above the statement, fail. Control: a doc comment between it and the
    # label passes, as GCC allows other comments there.
    base = "switch (x) {\n  case 0:\n    f();\n    // fall through\n  case 1:\n    g();\n}\n"
    reworded = base.replace("// fall through", "// falls through to g")
    moved = base.replace("    f();\n    // fall through\n", "    // fall through\n    f();\n")
    documented = base.replace("// fall through\n", "// fall through\n    // Then g, as case 1.\n")
    what = "comment 1 that counts as code (fall through)"
    found = dc.compare_cpp(base, reworded)
    assert found is not None and found.what == f"{what} changed"
    found = dc.compare_cpp(base, moved)
    assert found is not None and found.what.startswith(f"{what} moved")
    assert dc.compare_cpp(base, documented) is None


def test_a_lone_carriage_return_is_an_error() -> None:
    # Claim: a carriage return not followed by a line feed (a lone CR) makes a C or C++ file
    # unreadable, on the side that has it. clang and GCC end a line there, so it ends a // comment
    # and a directive, and after a backslash clang takes LF CR as one line end where GCC takes
    # two; the tokenizer models none of it. Method: each case below hid code from a reading that
    # took the CR for a blank: code after a comment, a code edit after a CR, the rest of a
    # directive, and a line clang joins to a // comment and GCC does not. Control: CRLF line ends
    # are read as written, a comment edit passing and a code edit failing.
    cases = [
        ("int a = 1;\n", "int a = 1;\n// doc\rint y = 2;\n", "tree"),
        ("int y = 1;  // doc\rint z = 2;\n", "int y = 1;  // doc\rint z = 3;\n", "base"),
        ("#define X 1  // c\n", "#define X 1  // c\r+ 2\n", "tree"),
        ("int x = 1;\n", "int x = 1;\n// a \\\n\rint x = 2;\n", "tree"),
    ]
    for base, tree, side in cases:
        with pytest.raises(dc.ReadError) as error:
            dc.compare_cpp(base, tree)
        assert error.value.side == side, tree
        assert error.value.detail.endswith("a carriage return without a line feed"), tree
    crlf = "int a = 1;  // one\r\nint b = 2;\r\n"
    assert dc.compare_cpp(crlf, crlf.replace("// one", "// one, reworded")) is None
    assert dc.compare_cpp(crlf, crlf.replace("b = 2", "b = 3")) is not None


def test_a_non_ascii_character_added_to_a_comment_is_a_difference() -> None:
    # Claim: comments and docstrings stay ASCII (docs/CODE-DOCS.md 8), and clang under -Werror
    # rejects a byte that is not UTF-8 in a comment (-Winvalid-utf8). So a documentation change
    # may not add a non-ASCII character to a comment or a docstring. Method: an e-acute added to a
    # C++ comment, a byte that is not UTF-8 added to one, an e-acute added to a Python comment and
    # to a docstring (written as escapes, as this file is ASCII). Control: one already on the
    # base side may stay, in a reworded comment too.
    found = dc.compare_cpp("int x;  // cafe\n", "int x;  // caf\u00e9\n")
    assert found is not None and found.what == "non-ASCII character U+00E9 added to a comment"
    assert (found.base_line, found.tree_line) == (None, 1)
    found = dc.compare_code("a.hpp", b"int x;  // cafe\n", b"int x;\n// caf\xe9\n")
    assert found is not None and found.what == "byte 0xe9, not UTF-8, added to a comment"
    assert found.tree_line == 2
    assert dc.compare_python(b"x = 1  # cafe\n", "x = 1  # caf\u00e9\n".encode()) is not None
    assert dc.compare_python(b'"""Cafe."""\n', '"""Caf\u00e9."""\n'.encode()) is not None
    kept = dc.compare_cpp("int x;  // caf\u00e9\n", "// About x.\nint x;  // the caf\u00e9's x\n")
    assert kept is None


def test_a_side_that_cannot_be_read_is_an_error_naming_its_side() -> None:
    # Claim: a comment or raw string never closed makes the file unreadable as code, and the
    # error names the side; nothing after it can pass for a comment.
    with pytest.raises(dc.ReadError) as error:
        dc.compare_cpp("int x;\n", "int x;\n/* never closed\n")
    assert (error.value.side, error.value.detail) == ("tree", "line 2: /* comment never closed")
    with pytest.raises(dc.ReadError) as error:
        dc.compare_cpp('auto r = R"(a\n', "int x;\n")
    assert error.value.side == "base"


# ==================================================================================================
# Python: syntax trees
# ==================================================================================================


def test_python_comment_and_docstring_edits_are_the_same_code() -> None:
    # Claim: comments and docstrings may change, docstrings may be added (to a module, a class, a
    # function, an async function), and nothing differs. Negative control: the next tests.
    base = (
        b'"""Module."""\n'
        b"import os\n"
        b"\n"
        b"\n"
        b"class A:\n"
        b'    """A class."""\n'
        b"\n"
        b"    def f(self) -> int:\n"
        b"        return 1  # one\n"
        b"\n"
        b"\n"
        b"async def g() -> None:\n"
        b"    pass\n"
        b"\n"
        b"\n"
        b"def h() -> None:\n"
        b'    """Only a docstring."""\n'
    )
    tree = (
        b"# -- Header block -------------------------------------------------------\n"
        b"# OBJECT:    a module.\n"
        b'"""Module, documented at length.\n'
        b"\n"
        b"With a second paragraph.\n"
        b'"""\n'
        b"import os  # the os module\n"
        b"\n"
        b"\n"
        b"class A:\n"
        b'    """A class, reworded."""\n'
        b"\n"
        b"    def f(self) -> int:\n"
        b'        """One."""\n'
        b"        # Why one: it is the unit.\n"
        b"        return 1  # still one\n"
        b"\n"
        b"\n"
        b"async def g() -> None:\n"
        b'    """Nothing, asynchronously."""\n'
        b"    pass\n"
        b"\n"
        b"\n"
        b"def h() -> None:\n"
        b'    """A docstring, reworded."""\n'
    )
    assert dc.compare_python(base, tree) is None
    # A docstring may fill a body that held only pass: a body left with a docstring alone is
    # compared as a pass.
    assert dc.compare_python(b"def h():\n    pass\n", b'def h():\n    """Doc."""\n') is None


def test_a_docstring_removed_or_left_without_a_summary_line_is_a_difference() -> None:
    # Claim: code reads docstrings: CLIs build their argparse description from
    # __doc__.splitlines()[0]. A docstring removed makes __doc__ None (an AttributeError there);
    # one left empty, or with a blank first line, gives an IndexError or an empty description. So
    # a docstring may be added and edited, not removed, and a first line that held text keeps
    # text. Method: a module docstring turned into a # header block, emptied, and moved below a
    # blank first line; a function's docstring replaced by pass. Control: a reworded summary line
    # passes, and a docstring whose first line was blank before may stay so.
    cli = (
        b'"""Render a scene."""\n'
        b"import argparse\n"
        b"p = argparse.ArgumentParser(description=__doc__.splitlines()[0])\n"
    )
    found = dc.compare_python(cli, cli.replace(b'"""Render a scene."""', b"# Render a scene."))
    assert found is not None and found.what == "the module docstring removed: __doc__ becomes None"
    assert (found.base_line, found.base_context) == (1, "Render a scene.")
    for blank in (b'""""""', b'"""\nRender a scene.\n"""'):
        found = dc.compare_python(cli, cli.replace(b'"""Render a scene."""', blank))
        assert found is not None, blank
        assert found.what == "the module docstring's first line left blank: it held text", blank
    found = dc.compare_python(b'def h():\n    """Doc."""\n', b"def h():\n    pass\n")
    assert found is not None and found.what == "the docstring of h removed: __doc__ becomes None"
    reworded = cli.replace(b"Render a scene.", b"Render one scene to a WAV file.\n\nIn detail.")
    assert dc.compare_python(cli, reworded) is None
    late = b'"""\nRender a scene.\n"""\nx = 1\n'
    assert dc.compare_python(late, late.replace(b"Render a scene.", b"Render it.")) is None


def test_python_code_edit_is_found_with_its_line_on_each_side() -> None:
    # Claim: a changed value is found, with the source line on each side.
    found = dc.compare_python(b"x = 1\ny = 2\n", b'"""Docs."""\n# A comment.\nx = 1\ny = 3\n')
    assert found == dc.Difference("syntax tree", 2, "y = 2", 4, "y = 3")


def test_a_string_that_is_not_a_docstring_is_code() -> None:
    # Claim: only the first statement of a body, a plain string constant, is a docstring. Each
    # base below has a string in another place; changing it must be a difference.
    cases = [
        (b'x = "a"\n', b'x = "b"\n'),
        # An attribute docstring (a string statement after a field) is a statement like any other.
        (
            b'class A:\n    """Doc."""\n    x: int\n    """About x."""\n',
            b'class A:\n    """Doc."""\n    x: int\n    """About x, reworded."""\n',
        ),
        # A string after an import is no module docstring.
        (b'import os\n"""Not a docstring."""\n', b'import os\n"""Changed."""\n'),
        # An f-string is never a docstring.
        (b'def f():\n    f"""Doc {1}."""\n', b'def f():\n    f"""Doc {2}."""\n'),
        # Bytes are not a docstring either.
        (b'def f():\n    b"""Doc."""\n', b'def f():\n    b"""Doc, changed."""\n'),
    ]
    for base, tree in cases:
        assert dc.compare_python(base, tree) is not None, base


def test_python_comments_tools_read_are_code_with_their_places() -> None:
    # Claim: noqa, type: ignore and fmt: comments keep their text and their place. Method: a doc
    # comment inside a fmt: off region and a docstring added before them pass; each edit that
    # changes what ruff, mypy or the formatter does fails.
    base = (
        b"import sys\n"
        b"sys.path.insert(0, 'x')\n"
        b"import os  # noqa: E402\n"
        b"# fmt: off\n"
        b"T = [1,0,\n"
        b"     0,1]\n"
        b"# fmt: on\n"
        b"n: int = os.sep  # type: ignore[assignment]\n"
    )
    documented = b'"""A module."""\n' + base.replace(
        b"# fmt: off\n", b"# fmt: off\n# The identity, kept square by hand.\n"
    )
    assert dc.compare_python(base, documented) is None
    edits = {
        "noqa's code changed": base.replace(b"E402", b"E401"),
        "noqa moved to a line of its own": base.replace(
            b"import os  # noqa: E402\n", b"# noqa: E402\nimport os\n"
        ),
        "fmt: on removed": base.replace(b"# fmt: on\n", b""),
        "type: ignore removed": base.replace(b"  # type: ignore[assignment]", b""),
        "a prose comment that ruff reads as noqa": base.replace(
            b"import sys\n",
            b"import sys\n# The path first;\n#   noqa, isort and the rest follow.\n",
        ),
    }
    for name, tree in edits.items():
        assert dc.compare_python(base, tree) is not None, name


def test_a_header_block_above_the_shebang_or_coding_line_is_a_difference() -> None:
    # Claim: #! counts only on line 1 and a coding declaration only on lines 1 and 2, so a header
    # block placed above them breaks the file. Control: the same header below them passes.
    base = b'#!/usr/bin/env python3\n# -*- coding: utf-8 -*-\n"""Doc."""\n'
    above = b"# -- Header --\n" + base
    below = base.replace(b'"""Doc."""', b'# -- Header --\n"""Doc, longer."""')
    found = dc.compare_python(base, above)
    assert found is not None and found.what == "comment 1 that counts as code (#!) removed"
    assert dc.compare_python(base, below) is None


def test_python_that_does_not_parse_is_an_error_naming_its_side() -> None:
    # Claim: a side that is not valid Python cannot be compared; the error names that side.
    with pytest.raises(dc.ReadError) as error:
        dc.compare_python(b"x = 1\n", b"x = (1\n")
    assert error.value.side == "tree"


# ==================================================================================================
# The command line, in a temporary git repository
# ==================================================================================================

# git with no user or system configuration (no signing, hooks or templates of the machine's), and
# none of the GIT_* variables a git hook may have set, which would point it at another repository.
GIT_ENV = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")} | {
    "GIT_CONFIG_GLOBAL": os.devnull,
    "GIT_CONFIG_NOSYSTEM": "1",
    "GIT_AUTHOR_NAME": "test",
    "GIT_AUTHOR_EMAIL": "test@example.invalid",
    "GIT_COMMITTER_NAME": "test",
    "GIT_COMMITTER_EMAIL": "test@example.invalid",
}


def git(repo: Path, *args: str) -> None:
    """One git command in `repo`, with GIT_ENV; a failure fails the test."""
    subprocess.run(["git", *args], cwd=repo, env=GIT_ENV, check=True, capture_output=True)


def make_repo(tmp_path: Path, files: dict[str, str], executable: tuple[str, ...] = ()) -> Path:
    """A git repository whose branch main holds `files` in one commit."""
    repo = tmp_path / "repo"
    repo.mkdir()
    git(repo, "init", "-q")
    for name, text in files.items():
        (repo / name).write_text(text)
    for name in executable:
        (repo / name).chmod(0o755)
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "base")
    git(repo, "branch", "-M", "main")
    return repo


def run(repo: Path, *args: str) -> subprocess.CompletedProcess[str]:
    """docs_check.py run in `repo` as a user runs it, in its own process; never raises."""
    return subprocess.run(
        [sys.executable, str(SCRIPT), *args],
        cwd=repo,
        env=GIT_ENV,
        capture_output=True,
        text=True,
        check=False,
    )


def test_cli_prints_a_line_per_changed_file_and_fails_on_a_difference(tmp_path: Path) -> None:
    # Claim: each file that differs from main gets one line, then a count; a Markdown file is
    # prose (PROSE) and passes; the exit status is 1 when any file differs as code.
    repo = make_repo(tmp_path, {"a.hpp": "int a;\n", "b.py": "x = 1\n", "c.md": "# Notes\n"})
    (repo / "a.hpp").write_text("// About a.\nint a;  // a\n")  # comments only
    (repo / "b.py").write_text('"""B."""\nx = 2\n')  # a code edit
    (repo / "c.md").write_text("# Notes, reworded\n")  # prose
    r = run(repo)
    assert (r.returncode, r.stderr) == (1, "")
    assert r.stdout.splitlines() == [
        "OK       a.hpp",
        "DIFF     b.py: syntax tree: main:1 'x = 1' | tree:2 'x = 2'",
        "PROSE    c.md: modified",
        "docs_check: 3 files in the working tree against main: 1 OK, 1 DIFF, 1 PROSE",
    ]
    (repo / "b.py").write_text('"""B."""\nx = 1  # one\n')
    assert run(repo).returncode == 0


def test_cli_added_and_deleted_code_files_fail_unless_excluded(tmp_path: Path) -> None:
    # Claim: a code file on one side only fails, whether untracked, staged or deleted, until
    # --exclude names it; then it is listed as EXCLUDED and passes.
    repo = make_repo(tmp_path, {"keep.py": "x = 1\n", "old.hpp": "int old;\n"})
    (repo / "old.hpp").unlink()
    (repo / "new.py").write_text("y = 2\n")  # untracked
    (repo / "staged.cpp").write_text("int s;\n")
    git(repo, "add", "staged.cpp")
    r = run(repo)
    assert r.returncode == 1
    assert r.stdout.splitlines() == [
        "ADDED    new.py: main has no such file; --exclude it if the change adds it",
        "DELETED  old.hpp: the working tree has no such file; --exclude it if intended",
        "ADDED    staged.cpp: main has no such file; --exclude it if the change adds it",
        "docs_check: 3 files in the working tree against main: 2 ADDED, 1 DELETED",
    ]
    r = run(repo, "--exclude", "new.py", "--exclude", "old.hpp", "--exclude", "staged.cpp")
    assert r.returncode == 0
    assert r.stdout.splitlines() == [
        "EXCLUDED new.py: added",
        "EXCLUDED old.hpp: deleted",
        "EXCLUDED staged.cpp: added",
        "docs_check: 3 files in the working tree against main: 3 EXCLUDED",
    ]


def test_cli_exclude_takes_one_path_per_flag(tmp_path: Path) -> None:
    # Claim: --exclude takes one path, and a path after it is a PATH, compared as usual, so a
    # mistyped `--exclude a.hpp b.hpp` cannot pass b.hpp's code change. A path both excluded and
    # given as a PATH is a usage error (status 2).
    repo = make_repo(tmp_path, {"a.hpp": "int a = 1;\n", "b.hpp": "int b = 1;\n"})
    (repo / "a.hpp").write_text("int a = 2;\n")
    (repo / "b.hpp").write_text("int b = 2;\n")
    r = run(repo, "--exclude", "a.hpp", "b.hpp")
    assert r.returncode == 1
    assert r.stdout.splitlines() == [
        "EXCLUDED a.hpp: modified",
        "DIFF     b.hpp: code token 4: main:1 'b = 1 ;' | tree:1 'b = 2 ;'",
        "docs_check: 2 files in the working tree against main: 1 DIFF, 1 EXCLUDED",
    ]
    r = run(repo, "--exclude", "b.hpp", "b.hpp")
    assert (r.returncode, r.stdout) == (2, "")
    assert r.stderr == "docs_check.py: b.hpp: both excluded and given as a PATH\n"


def test_cli_checks_what_git_commit_takes(tmp_path: Path) -> None:
    # Claim: git commit takes the index, not the working tree. A code file whose staged version
    # differs from both main and the working tree is partly staged, and fails (ERROR) unless the
    # run reads the index; --staged compares main with the index, so it finds the staged code
    # change, and leaves out what is not staged (an untracked file). A file the index dropped
    # (git rm --cached) while the working tree keeps it is partly staged too. Control: the whole
    # file staged passes both ways.
    repo = make_repo(tmp_path, {"a.hpp": "int a = 1;\n", "b.py": "x = 1\n"})
    (repo / "a.hpp").write_text("int a = 2;  // doc\n")
    git(repo, "add", "a.hpp")
    (repo / "a.hpp").write_text("int a = 1;  // doc\n")
    (repo / "new.py").write_text("y = 2\n")
    r = run(repo, "--exclude", "new.py")
    assert r.returncode == 1
    assert r.stdout.splitlines() == [
        "ERROR    a.hpp: partly staged: git commit takes the index's version, which this run does "
        "not read; git add the file, or run with --staged",
        "EXCLUDED new.py: added",
        "docs_check: 2 files in the working tree against main: 1 ERROR, 1 EXCLUDED",
    ]
    r = run(repo, "--staged")
    assert r.returncode == 1
    assert r.stdout.splitlines() == [
        "DIFF     a.hpp: code token 4: main:1 'a = 1 ;' | index:1 'a = 2 ;'",
        "docs_check: 1 file in the index against main: 1 DIFF",
    ]
    git(repo, "add", "a.hpp")
    assert run(repo, "--exclude", "new.py").returncode == 0
    assert run(repo, "--staged").returncode == 0
    git(repo, "rm", "-q", "--cached", "b.py")
    r = run(repo, "--exclude", "new.py")
    assert r.returncode == 1 and "ERROR    b.py: partly staged" in r.stdout
    r = run(repo, "--staged")
    assert r.returncode == 1
    assert "DELETED  b.py: the index has no such file; --exclude it if intended" in r.stdout


def test_cli_files_that_are_not_code_fail_unless_markdown_or_excluded(tmp_path: Path) -> None:
    # Claim: a changed file that is neither code nor Markdown (CMake, a shell script, YAML, JSON)
    # is not checked, so it fails as OTHER until --exclude names it; the code suffixes include
    # .c .cxx .hh .ipp .tpp .mm and .pyi, so a code change there is found. Method: one change of
    # each kind against main.
    files = {
        "CMakeLists.txt": "add_compile_options(-O2)\n",
        "run.sh": "echo 1\n",
        "k.ipp": "int k = 1;\n",
        "s.pyi": "x: int\n",
        "n.md": "n\n",
    }
    repo = make_repo(tmp_path, files)
    (repo / "CMakeLists.txt").write_text("add_compile_options(-O0)\n")
    (repo / "run.sh").write_text("echo 2\n")
    (repo / "k.ipp").write_text("int k = 2;\n")
    (repo / "s.pyi").write_text("x: str\n")
    (repo / "n.md").write_text("n, reworded\n")
    other = "not a code or Markdown file, so not checked; --exclude it if intended"
    r = run(repo)
    assert r.returncode == 1
    assert r.stdout.splitlines() == [
        f"OTHER    CMakeLists.txt: modified; {other}",
        "DIFF     k.ipp: code token 4: main:1 'k = 1 ;' | tree:1 'k = 2 ;'",
        "PROSE    n.md: modified",
        f"OTHER    run.sh: modified; {other}",
        "DIFF     s.pyi: syntax tree: main:1 'x: int' | tree:1 'x: str'",
        "docs_check: 5 files in the working tree against main: 2 DIFF, 2 OTHER, 1 PROSE",
    ]
    (repo / "k.ipp").write_text("int k = 1;  // one\n")
    (repo / "s.pyi").write_text("x: int  # an int\n")
    r = run(repo, "--exclude", "CMakeLists.txt", "--exclude", "run.sh")
    assert r.returncode == 0
    assert r.stdout.splitlines()[-1] == (
        "docs_check: 5 files in the working tree against main: 2 OK, 1 PROSE, 2 EXCLUDED"
    )


def test_cli_nothing_to_compare_a_given_path_and_a_bad_ref(tmp_path: Path) -> None:
    # Claim: with no file changed it says so and passes; a PATH is compared even when git lists
    # no change in it; a REF that is not a commit is a usage error (status 2).
    repo = make_repo(tmp_path, {"a.py": "x = 1\n", "notes.md": "n\n"})
    r = run(repo)
    assert (r.returncode, r.stdout) == (
        0,
        "docs_check: no file in the working tree differs from main: nothing to compare\n",
    )
    r = run(repo, "a.py")
    assert r.returncode == 0
    assert r.stdout.splitlines() == [
        "OK       a.py",
        "docs_check: 1 file in the working tree against main: 1 OK",
    ]
    r = run(repo, "--base", "no-such-ref")
    assert (r.returncode, r.stderr) == (2, "docs_check.py: no-such-ref: not a commit\n")


def test_the_report_is_ascii() -> None:
    # Claim: every printed line is ASCII, whatever a path, a parser's message or a context holds;
    # another character is written as a backslash escape, so a report never fails to print and
    # never hides a character that looks like another. Method: a context, a path and a message
    # with non-ASCII characters (written here as escapes, as this file is ASCII).
    found = dc.Difference("syntax tree", 1, "s = '\u00e9'", 1, "s = '\u00e8'")
    assert found.render("main") == "syntax tree: main:1 \"s = '\\xe9'\" | tree:1 \"s = '\\xe8'\""
    line = dc.Result("ERROR", "caf\u00e9.py", "tree: line 1: invalid character '\u00b7'").line()
    assert line == "ERROR    caf\\xe9.py: tree: line 1: invalid character '\\xb7'"


def test_cli_a_lost_executable_bit_is_a_difference(tmp_path: Path) -> None:
    # Claim: a file's mode is part of it: a script that loses its executable bit no longer runs
    # as ./script, though its code is the same.
    repo = make_repo(
        tmp_path, {"tool.py": "#!/usr/bin/env python3\nx = 1\n"}, executable=("tool.py",)
    )
    (repo / "tool.py").chmod(0o644)
    r = run(repo)
    assert (r.returncode, r.stdout.splitlines()[0]) == (
        1,
        "DIFF     tool.py: file mode 100755 -> 100644",
    )
