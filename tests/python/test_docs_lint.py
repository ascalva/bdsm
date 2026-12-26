# -- Tests / docs_lint: a missing header or doc is found, and nothing else is --------------------
# OBJECT:    scripts/docs_lint.py, the check that every source file has its header block and every
#            type and function its doc (docs/CODE-DOCS.md 1, 4, 5 and 7), and its list of old files.
# INVARIANT: each kind of declaration without a doc is named, and with one it is not; what declares
#            nothing new is never named; a file that cannot be read fails; the list of old files
#            only gets shorter; the repository meets its own rules.
# ENFORCED:  this file, in `uv run pytest` (testpaths: tests/python) and so in CI's python jobs.
# SEE:       scripts/docs_lint.py (its overview states the rules these tests hold it to);
#            test_docs_check.py (the lexer both scripts read C++ with).
"""docs_lint names what has no header block or no doc, and leaves everything else alone.

Why it matters: the check runs on every pull request. One that overlooked a kind of function would
let undocumented code in without anybody noticing, and one that asked for docs where there is
nothing to say would be worked around.

How: the reader of C++ is held to small pieces of code, each with the names it has to find, beside
pieces in which it must find nothing. (Once, by hand, it was also held to clang: on 25 December 2026
both found the same 4,221 declarations in core and pools.) The rules on the list of old files run
in a small git repository made for each test.
"""

from __future__ import annotations

import importlib.util
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def _load(name: str):
    """scripts/NAME.py as a module, once for all tests: docs_lint finds docs_check by its name."""
    if name not in sys.modules:
        spec = importlib.util.spec_from_file_location(name, REPO / "scripts" / f"{name}.py")
        assert spec is not None and spec.loader is not None
        sys.modules[name] = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(sys.modules[name])
    return sys.modules[name]


_load("docs_check")
lint = _load("docs_lint")


def names(code: str) -> list[str]:
    """The declarations docs_lint finds in a piece of C++, by name."""
    return [d.name for d in lint.cpp_declarations(code)]


def undocumented(code: str) -> list[str]:
    """Those of them that have no doc."""
    return [d.name for d in lint.cpp_declarations(code) if not d.documented]


def test_the_repository_meets_its_own_rules(
    monkeypatch: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: no file of the repository lacks its header block or a doc, but those on the list of old
    # files. If this fails: write what is missing; the output names it.
    monkeypatch.chdir(REPO)
    status = lint.main([])
    assert status == 0, capsys.readouterr().out


# ==================================================================================================
# C++: which declarations there are
# ==================================================================================================


@pytest.mark.parametrize(
    ("code", "expected"),
    [
        ("struct S { int x; };", ["S"]),
        ("class C final : public B<int>, D { public: void f(); };", ["C", "C::f"]),
        ("struct alignas(64) S { int x; } s;", ["S"]),
        ("template <> struct Pick<int> { };", ["Pick"]),
        ("enum class E : int { a, b };", ["E"]),
        ("union U { int i; float f; };", ["U"]),
        ("template <class T> concept Small = sizeof(T) <= 8;", ["Small"]),
        ("struct A { struct B { void g(); }; };", ["A", "A::B", "A::B::g"]),
        ("int f(int x) noexcept;", ["f"]),
        ("inline int f(int x) { return x; }", ["f"]),
        ("[[nodiscard]] static constexpr int f();", ["f"]),
        ("API_EXPORT int f();", ["f"]),
        ("auto f() -> std::array<int, 3>;", ["f"]),
        ("std::vector<std::vector<int>> f(int (&table)[3]);", ["f"]),
        ("struct S { virtual int f() = 0; };", ["S", "S::f"]),
        ("template <class T, int N = (3 > 2)> T f(T x) { return x; }", ["f"]),
        ("template <class T> requires std::integral<T> && (sizeof(T) > 1) T f(T x);", ["f"]),
        ("template <class T> void f(T x) requires requires(T t) { t.go(); } { x.go(); }", ["f"]),
        ("bool operator==(const S& a, const S& b);", ["operator =="]),
        ("struct S { int operator()(int i) const; };", ["S", "S::operator ()"]),
        ("struct S { explicit operator bool() const; };", ["S", "S::operator bool"]),
        ("struct S { explicit S(int n) : n_(n), v_{1, 2} { go(); } };", ["S", "S::S"]),
        ("struct S { ~S(); };", ["S", "S::~S"]),
        ("struct S { friend void swap(S& a, S& b) { } };", ["S", "S::swap"]),
        ("Status Bank<T>::init(int n) { return Status::ok; }", ["Bank<T>::init"]),
        ("Engine::~Engine() { stop(); }", ["Engine::~Engine"]),
        ("namespace a::b { namespace { int f(); } }", ["f"]),
        ('extern "C" { int f(void); }', ["f"]),
        ("int x = 3; int f();", ["f"]),
    ],
)
def test_every_kind_of_type_and_function_is_found(code: str, expected: list[str]) -> None:
    # Claim: each of these is found by its name, and has no doc as it stands here.
    assert names(code) == expected
    assert undocumented(code) == expected


@pytest.mark.parametrize(
    "code",
    [
        "struct S;",
        "enum class E : int;",
        "struct S* head = nullptr;",
        "using A = std::vector<int>;",
        "typedef int (*Fn)(int);",
        "static_assert(sizeof(int) == 4);",
        "namespace short_name = a::b;",
        "template class Bank<double>;",
        "extern template class Bank<double>;",
        "int x = f(3), y{4};",
        "constexpr double kTable[] = {1.0, 2.0};",
        "double (*callback)(int) = nullptr;",
        "std::function<void(int)> callback;",
        "struct { int x; } nameless;",
        "union { int i; float f; };",
        "LEAK_DETECTOR(Engine)",
        'TEST_CASE("a test") { struct Local { }; }',
        "int a : 3;",
    ],
)
def test_what_declares_nothing_new_is_left_alone(code: str) -> None:
    # Claim: forward declarations, aliases, variables, instantiations, types without a name and
    # macros need no doc, whatever brackets they have.
    assert names(code) == []


def test_defaulted_and_deleted_functions_need_no_doc() -> None:
    # Claim: = default and = delete say all there is to say. Beside them = 0, which does not.
    code = "struct S {\n  S() = default;\n  S(const S&) = delete;\n  virtual void f() = 0;\n};"
    assert names(code) == ["S", "S::f"]


def test_a_function_body_is_not_read() -> None:
    # Claim: a local type, a lambda and a comparison inside a body are nobody's business here, and
    # the declaration after the body is found.
    code = """
int f(int a, int b) {
  struct Local { int g(); };
  const auto h = [&](int c) { return a < b && c > a ? 1 : 0; };
  if (a < b) { return h(a); }
  return 0;
}
int after();
"""
    assert names(code) == ["f", "after"]


def test_every_branch_of_an_if_is_read() -> None:
    # Claim: where the branches of an #if open the same body with different heads, so that the
    # braces match in no reading of the whole text, each branch is read, and what follows as well.
    code = """
#if defined(ONE)
int one() {
#elif defined(TWO)
int two() {
#else
int three() {
#endif
  return 1;
}
#ifdef FOUR
int four();
#endif
int after();
"""
    assert names(code) == ["one", "two", "three", "four", "after"]


@pytest.mark.parametrize("code", ["int f() {", "int f(int x;", "int x; }"])
def test_a_file_that_cannot_be_read_fails(code: str) -> None:
    # Claim: brackets that do not match are a fault, not a file without declarations.
    faults = lint.file_faults("core/x.hpp", code)
    assert len(faults) == 1 and faults[0].what.startswith(lint.UNREADABLE)


# ==================================================================================================
# C++: what counts as a doc
# ==================================================================================================


@pytest.mark.parametrize(
    "code",
    [
        "/// Doc.\nint f();",
        "/** Doc. */\nint f();",
        "/// Doc,\n/// and more of it.\ntemplate <class T>\nT f();",
        "/// Doc.\n[[nodiscard]] int f();",
        "/// Doc.\n// NOLINTNEXTLINE(some-check)\nint f();",
        "ESCAPE_BEGIN\n/// Doc.\nint f();\nESCAPE_END",
        "int f();  ///< Doc.",
        "int f() {\n  return 1;\n}  ///< Doc.",
        "/// Doc for both.\nint f(int);\nint f(double);",
    ],
)
def test_a_doc_counts(code: str) -> None:
    # Claim: a /// right above the declaration, a ///< on its last line, or the doc of an overload
    # that stands on the line above.
    assert names(code) and undocumented(code) == []


@pytest.mark.parametrize(
    "code",
    [
        "int f();",
        "// Not a doc: two slashes.\nint f();",
        "/// Cut off by a blank line.\n\nint f();",
        "// ---- A banner ----\nint f();",
        "/// Doc of x.\nint x;\nint f();",
        "int x;  ///< Doc of x.\nint f();",
        "template <class T>\n/// Too late.\nT f();",
        "int f() {\n  /// Inside.\n  return 1;\n}",
        "/// Doc of g.\nint g(int);\nint f(int);",
        "/// Doc of the first.\nint f(int);\n\nint f(double);",
    ],
)
def test_a_comment_that_belongs_elsewhere_does_not_count(code: str) -> None:
    # Claim: the nearest things that are no doc of f leave it without one.
    assert undocumented(code) == ["f"]


# ==================================================================================================
# The header block, and Python
# ==================================================================================================

HEADER = "-- Area / Name: what it is ---\nOBJECT: a\nINVARIANT: b\nENFORCED: c\nSEE: d\n"


def _header(comment: str, text: str = HEADER) -> str:
    """The lines of `text`, each behind the comment's marker."""
    return "".join(f"{comment} {line}\n" for line in text.splitlines())


def test_a_header_block_is_the_first_thing_in_a_file() -> None:
    # Claim: the block passes at the top, also below #pragma once, a #! line, a coding line and
    # blank lines, and nowhere else.
    assert lint.header_fault(_header("//"), "//") is None
    assert lint.header_fault("#pragma once\n\n" + _header("//"), "//") is None
    top = "#!/usr/bin/env python3\n# coding: utf-8\n"
    assert lint.header_fault(top + _header("#"), "#") is None
    assert lint.header_fault("#include <cmath>\n" + _header("//"), "//") is not None
    assert lint.header_fault("", "//") is not None


@pytest.mark.parametrize(
    ("text", "said"),
    [
        ("Some words.\n" + HEADER, "no header block"),
        (HEADER.replace("Area / Name", "Name"), "no header block"),
        (HEADER.replace("SEE: d\n", ""), "has no SEE"),
        (HEADER.replace("INVARIANT: b\n", "").replace("SEE: d\n", ""), "no INVARIANT and no SEE"),
        (HEADER.replace("OBJECT: a\n", "") + "OBJECT: a\n", "not in order"),
    ],
)
def test_what_is_wrong_with_a_header_block_is_said(text: str, said: str) -> None:
    # Claim: a missing block, a missing field and a wrong order are told apart.
    fault = lint.header_fault(_header("//", text), "//")
    assert fault is not None and said in fault.what


def test_python_needs_docstrings_on_what_is_public() -> None:
    # Claim: the module, public classes, their public methods and public functions need one; names
    # with an underscore, a property's setter and what is nested in a function do not.
    code = """
class Public:
    def method(self): ...
    def _private(self): ...
    def __init__(self): ...
    @property
    def value(self):
        "Doc."
    @value.setter
    def value(self, v): ...
def function():
    def nested(): ...
def documented():
    "Doc."
class _Private:
    def method(self): ...
"""
    said = [f.what for f in lint.python_faults(code)]
    assert said == [
        "the module has no docstring",
        "Public has no doc",
        "Public.method has no doc",
        "function has no doc",
    ]


def test_tests_and_benches_need_the_header_block_only() -> None:
    # Claim: the docs of types and functions are asked of core, pools, plugin and tools; of every
    # other folder the header block alone.
    code = _header("//") + "int f();\n"
    assert lint.file_faults("tests/cpp/test_x.cpp", code) == []
    assert [f.what for f in lint.file_faults("core/src/x.cpp", code)] == ["f has no doc"]


# ==================================================================================================
# The list of old files
# ==================================================================================================

GOOD = _header("//") + "/// Doc.\nint f();\n"
OLD = "int f();\n"  # two faults: no header block, and no doc on f


def _commit(message: str) -> None:
    """Commits everything in the current directory, under a name made up for these tests."""
    who = ["-c", "user.name=t", "-c", "user.email=t@example.org", "-c", "commit.gpgsign=false"]
    for command in (["add", "-A"], [*who, "commit", "-q", "-m", message]):
        subprocess.run(["git", *command], check=True, capture_output=True)


@pytest.fixture
def repository(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """A git repository with a complete file, an old one and the list that names it, committed."""
    monkeypatch.chdir(tmp_path)
    (tmp_path / "core").mkdir()
    (tmp_path / "docs").mkdir()
    (tmp_path / "core/good.hpp").write_text(GOOD)
    (tmp_path / "core/old.hpp").write_text(OLD)
    (tmp_path / lint.OLD_FILES).write_text("# old\n\ncore/old.hpp\n")
    subprocess.run(["git", "init", "-q"], check=True, capture_output=True)
    _commit("base")
    return tmp_path


def _run(capsys: pytest.CaptureFixture[str], *args: str) -> tuple[int, str]:
    """docs_lint's exit status and output, against the commit that the repository began with."""
    status = lint.main(["--base", "HEAD", *args])
    return status, capsys.readouterr().out


def test_an_old_file_passes_and_a_new_one_does_not(
    repository: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: the file on the list passes, and --all names its two faults; the same text in a file
    # that is not on the list fails, before git knows the file.
    assert _run(capsys)[0] == 0
    status, out = _run(capsys, "--all")
    assert status == 1 and out.count("core/old.hpp:1:") == 2
    (repository / "core/new.hpp").write_text(OLD)
    status, out = _run(capsys)
    assert status == 1 and "core/new.hpp:1: f has no doc" in out and "core/old.hpp" not in out


def test_nothing_is_added_to_the_list(repository: Path, capsys: pytest.CaptureFixture[str]) -> None:
    # Claim: putting the new file on the list does not help, once there is a commit to compare with.
    (repository / "core/new.hpp").write_text(OLD)
    (repository / lint.OLD_FILES).write_text("core/new.hpp\ncore/old.hpp\n")
    status, out = _run(capsys)
    assert status == 1 and "core/new.hpp is new on the list" in out


def test_an_old_file_does_not_get_worse(
    repository: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: what is added to an old file is documented, whatever the rest of the file is like.
    old = repository / "core/old.hpp"
    old.write_text(OLD + "/// Doc.\nint g();\n")
    assert _run(capsys)[0] == 0
    old.write_text(OLD + "int g();\n")
    status, out = _run(capsys)
    assert status == 1 and "with 3 faults where HEAD has 2" in out


def test_a_finished_file_still_on_the_list_is_counted_and_no_fault(
    repository: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: the line of a file that is complete or gone may stay behind, so that no two pull
    # requests make main fail together, each of them right by itself; the last line counts it.
    old = repository / "core/old.hpp"
    assert "finished" not in _run(capsys)[1]
    old.write_text(GOOD)
    status, out = _run(capsys)
    assert status == 0 and "1 files on the list of old ones, 1 of them finished" in out
    old.unlink()
    status, out = _run(capsys)
    assert status == 0 and "1 of them finished" in out


def test_a_complete_file_stays_complete_while_it_is_on_the_list(
    repository: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: the line that stays behind is no way round the check: what the file lacks later is a
    # fault, though the list still names it.
    old = repository / "core/old.hpp"
    old.write_text(GOOD)
    _commit("complete, and its line stays on the list")
    old.write_text(GOOD + "int g();\n\nint h();\n")
    status, out = _run(capsys)
    assert status == 1 and "core/old.hpp:1: an old file, but with 2 faults where HEAD has 0" in out


def test_prune_takes_finished_files_off_the_list(
    repository: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: --prune takes out the complete file and the one that is gone, with the blank line of a
    # folder that has none left, and leaves the others and the comments; what is left passes.
    (repository / "core/done.hpp").write_text(GOOD)
    (repository / lint.OLD_FILES).write_text(
        "# old\n\ncore/done.hpp\ncore/old.hpp\n\nplugin/gone.cpp\n"
    )
    assert _run(capsys)[0] == 1
    assert _run(capsys, "--prune")[0] == 0
    assert (repository / lint.OLD_FILES).read_text() == "# old\n\ncore/old.hpp\n"


def test_a_wrong_command_is_no_verdict(
    repository: Path, monkeypatch: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]
) -> None:
    # Claim: an unknown commit, a file that does not exist and a run from another folder than the
    # root end with status 2, not with the 0 or 1 of a check that ran.
    assert lint.main(["--base", "nonsense"]) == 2
    assert lint.main(["core/none.hpp"]) == 2
    assert lint.main(["--prune", "core/old.hpp"]) == 2
    monkeypatch.chdir(repository / "core")
    assert lint.main([]) == 2
