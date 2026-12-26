# -- Tests / pluginval on Linux: its own fault told from a crash of the plug-in --------------------
# OBJECT:    scripts/pluginval_linux.py on a stand-in for gdb that ends each run as the test says:
#            passed, with a failed test, or with a crash whose list of calls is given.
# INVARIANT: nothing here runs pluginval, gdb or a plug-in, so these tests run on every system. The
#            list of calls of pluginval's own fault is the one that gdb printed on 26 December 2026
#            (GitHub's Ubuntu 24.04, pluginval 1.0.4), shortened inside the templates' brackets.
# ENFORCED:  test (these).
# SEE:       scripts/pluginval_linux.py (the fault, and the rule); test_pluginval_ci.py (the script
#            that calls it).
"""A crash of pluginval's own is run again; any other crash, and any failed test, fails."""

from __future__ import annotations

import json
import os
import stat
import subprocess
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "pluginval_linux.py"

TABLE = (
    "0x55 in std::__detail::_Map_base<int, std::vector<Steinberg::Linux::IEventHandler*> >"
    "::operator[] ()"
)
CALLBACK = (
    "0x55 in std::_Function_handler<void (int), juce::RunLoop::Impl::registerEventHandler("
    "Steinberg::Linux::IEventHandler*, int)::{lambda(int)#1}>::_M_invoke(std::_Any_data const&) ()"
)
LOOP = [
    "0x55 in std::_Function_handler<void (), juce::LinuxEventLoop::registerFdCallback(int, short)"
    "::{lambda()#1}>::_M_invoke(std::_Any_data const&) ()",
    "0x55 in juce::MessageManager::runDispatchLoop() ()",
    "0x55 in juce::JUCEApplicationBase::main() ()",
    "0x7f in __libc_start_call_main (main=0x55 <main>) at libc_start_call_main.h:58",
]
HANDLER = (
    "0x7f in EventHandler::onFDIsSet (this=0x55, fd=19) at juce_audio_plugin_client_VST3.cpp:182"
)
OURS = "0x7f in bdsm::plugin::EngineProcessor::watch (this=0x55) at engine_processor.cpp:361"

OWN_FAULT = [TABLE, CALLBACK, *LOOP]


def crash(frames: list[str], signal: str = "SIGSEGV") -> dict[str, object]:
    """A run that ends in a crash, as gdb shows it: the innermost call twice."""
    lines = ["Completed tests in pluginval / Fuzz parameters", ""]
    lines += [f'Thread 1 "pluginval" received signal {signal}, Segmentation fault.']
    lines += [f"#0  {frames[0]}", *(f"#{i}  {frame}" for i, frame in enumerate(frames))]
    return {"lines": lines, "status": 255}


def ended(tests: list[str], how: str, status: int = 1) -> dict[str, object]:
    """A run that pluginval ends itself: what its tests say, and then gdb. gdb's own status is 1
    then, whatever pluginval's was, as on GitHub's Ubuntu 24.04 on 26 December 2026."""
    return {
        "lines": [*tests, f"[Inferior 1 (process 10544) exited {how}]", "No stack."],
        "status": status,
    }


PASSED = ended(["Starting tests", "SUCCESS"], "normally")
FAILED = ended(["!!! Test 3 failed", "FAILURE"], "with code 01")

GDB = """#!{python}
import json, os, pathlib, sys
runs = json.loads(pathlib.Path(os.environ["RUNS"]).read_text())
calls = pathlib.Path(os.environ["CALLS"])
number = len(calls.read_text().splitlines()) if calls.exists() else 0
with calls.open("a") as out:
    print(json.dumps(sys.argv[1:]), file=out)
print("\\n".join(runs[number]["lines"]))
sys.exit(runs[number]["status"])
"""


class Result:
    """How the script ended: its status, what it printed, and what gdb was asked for each time."""

    def __init__(self, folder: Path, runs: list[dict[str, object]]) -> None:
        tools = folder / "bin"
        tools.mkdir()
        gdb = tools / "gdb"
        gdb.write_text(GDB.format(python=sys.executable))
        gdb.chmod(gdb.stat().st_mode | stat.S_IXUSR)
        (folder / "runs.json").write_text(json.dumps(runs))
        env = dict(os.environ) | {
            "PATH": f"{tools}{os.pathsep}{os.environ['PATH']}",
            "RUNS": str(folder / "runs.json"),
            "CALLS": str(folder / "calls.txt"),
        }
        done = subprocess.run(
            [sys.executable, str(SCRIPT), "pluginval", "--validate", "A plug-in.vst3"],
            env=env,
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )
        self.status = done.returncode
        self.output = done.stdout
        self.calls = [json.loads(line) for line in (folder / "calls.txt").read_text().splitlines()]


def test_a_run_that_passes_is_the_only_one(tmp_path: Path) -> None:
    result = Result(tmp_path, [PASSED])
    assert result.status == 0
    assert "SUCCESS" in result.output
    [call] = result.calls
    # gdb has the command as it was given, behind its own options.
    assert call[call.index("--args") + 1 :] == ["pluginval", "--validate", "A plug-in.vst3"]


@pytest.mark.parametrize(
    ("run", "status"),
    [
        (ended(["SUCCESS"], "normally", status=0), 0),  # an older gdb passes the status on
        (FAILED, 1),
        (ended(["FAILURE"], "with code 03", status=0), 3),  # gdb's words count, not its status
        (ended([], "with code 012"), 10),  # octal
        ({"lines": ["No symbol table is loaded.", "No stack."], "status": 0}, 1),  # never started
    ],
)
def test_the_status_is_pluginvals_own(tmp_path: Path, run: dict[str, object], status: int) -> None:
    result = Result(tmp_path, [run, PASSED])
    assert result.status == status
    assert len(result.calls) == 1


@pytest.mark.parametrize(
    "frames",
    [
        OWN_FAULT,
        [CALLBACK, *LOOP],  # the table itself is read in the function
        ["0x0000000000000000 in ?? ()", CALLBACK, *LOOP],  # a call to where the plug-in was
        ["0x7f in malloc () from libc.so.6", "0x7f in operator new ()", TABLE, CALLBACK, *LOOP],
    ],
)
def test_pluginvals_own_fault_is_run_again(tmp_path: Path, frames: list[str]) -> None:
    result = Result(tmp_path, [crash(frames), crash(frames, "SIGABRT"), PASSED])
    assert result.status == 0
    assert len(result.calls) == 3
    assert result.output.count("pluginval's own fault") == 2


def test_what_comes_after_it_counts(tmp_path: Path) -> None:
    result = Result(tmp_path, [crash(OWN_FAULT), FAILED])
    assert result.status == 1
    assert len(result.calls) == 2


@pytest.mark.parametrize(
    "frames",
    [
        [OURS, "0x7f in bdsm::plugin::EngineProcessor::Watch::timerCallback (this=0x55)"],
        # Our own message, by the way that pluginval's loop has for it: the loop was in order.
        [OURS, HANDLER, CALLBACK, *LOOP],
        [HANDLER, CALLBACK, *LOOP],
        ["0x0000000000000000 in ?? ()"],
    ],
)
def test_any_other_crash_fails_at_once(tmp_path: Path, frames: list[str]) -> None:
    result = Result(tmp_path, [crash(frames), PASSED])
    assert result.status == 1
    assert len(result.calls) == 1
    assert "not the one that pluginval brings with it" in result.output


def test_a_fault_that_never_ends_fails(tmp_path: Path) -> None:
    result = Result(tmp_path, [crash(OWN_FAULT)] * 7)
    assert result.status == 1
    assert len(result.calls) == 6
    assert "no run came to its end" in result.output


@pytest.mark.parametrize(
    ("script", "status"), [("exit 0", 0), ("exit 1", 1), ("kill -SEGV $$", 1), ("exit 3", 3)]
)
def test_without_gdb_a_crash_is_a_failure(tmp_path: Path, script: str, status: int) -> None:
    done = subprocess.run(
        [sys.executable, str(SCRIPT), "/bin/sh", "-c", script],
        env={"PATH": str(tmp_path)},  # no gdb there
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert done.returncode == status, done.stdout


def test_no_command(tmp_path: Path) -> None:
    done = subprocess.run(
        [sys.executable, str(SCRIPT)], capture_output=True, text=True, check=False
    )
    assert done.returncode == 2
    assert "usage" in done.stderr
