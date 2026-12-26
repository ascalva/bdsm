#!/usr/bin/env python3
# -- Scripts / pluginval on Linux: its own fault told from a crash of the plug-in ------------------
# OBJECT:    one validation by pluginval on Linux, run under gdb, so that a crash says where it was;
#            and the same again, if the crash was the one that pluginval 1.0.4 brings with it.
# INVARIANT: only a run that pluginval ends itself, with status 0 by gdb's words, passes; a crash is
#            forgiven only if its backtrace shows pluginval's own event loop at the fault described
#            below; any other crash, and any failed test, fails at once with all of its output; and
#            after TRIES crashes of pluginval's own the validation has failed, too.
# ENFORCED:  test: tests/python/test_pluginval_linux.py (every way a run can end, on a stand-in for
#            gdb); CI's plugins job on Linux (the real ones).
# SEE:       scripts/pluginval.sh (who gets pluginval, and calls this); JUCE's commit 04e167d64.
"""Run pluginval under gdb, and run it again if it dies of the fault that it brings with it.

    pluginval_linux.py COMMAND...        COMMAND: pluginval and its arguments

The fault. On Linux a plug-in in the VST3 format has no message loop of its own to wait in: the host
lends it one. The plug-in hands the host the files at which its messages arrive, and the host calls
it whenever one of them has something to read. JUCE, with which pluginval is built, goes round this
loop in two steps: it notes which files are ready and whom to call for each, and then it makes the
calls. If two files were ready, and the first call was the one that deletes the plug-in, the second
goes through a table that was deleted with it. That ends in a segmentation fault, or in nothing at
all, depending on what lies there by then.

It takes a message for the plug-in that arrives in the very moment in which pluginval deletes it,
after its last test. A plug-in with a timer has such messages, and cannot see the moment coming. On
26 December 2026, with the whole piano in BDSM Piano, it was so in 3 of 14 runs. JUCE mended it on
4 September 2026 ("VST3 Host: Fix an occasional crash when removing callbacks from the message loop
during shutdown", 04e167d64). pluginval 1.0.4 has JUCE 8.0.3, from 2024, and there is no newer
release of it, only a beta. When there is one, scripts/pluginval.sh should take it, and this file
should go.

How it is told from a crash of ours. gdb prints the calls that led to the crash, the innermost
first. In pluginval's fault the function that JUCE registers for a plug-in's file (named after
RunLoop::Impl::registerEventHandler) is where it crashed, or has called nothing but the table's own
functions. Had it reached the plug-in, the plug-in's onFDIsSet would stand right before it.

    #0  std::__detail::_Map_base<int, ...IEventHandler*...>::operator[]    the table that is gone
    #1  ...juce::RunLoop::Impl::registerEventHandler(...)::{lambda...}     the file's function
    #2  ...juce::LinuxEventLoop::registerFdCallback(...)                   the second call
    #3  juce::MessageManager::runDispatchLoop()                            the loop

How the run ended. gdb says it in a line, "[Inferior 1 (process 4711) exited normally]", or "exited
with code 01", which is octal. Its own exit status is no witness: after a run without a crash there
is no list of calls to print, so gdb's last command fails ("No stack."), and the gdb of Ubuntu 24.04
then ends with 1, whatever pluginval ended with. (Older ones pass pluginval's status on.)

Exit status: pluginval's own, if it ended by itself; 1 if it crashed otherwise or too often, or if
gdb does not say how it ended; 2 for no command. Without gdb there is no telling, and a crash of any
kind is a failure.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
from collections.abc import Sequence

# With the chance above, six crashes in a row come once in ten thousand validations.
TRIES = 6

# gdb without questions, colors or news of threads. The three signals are not crashes; programs use
# them, and gdb would stop at each.
GDB = (
    *("gdb", "-q", "-nx", "-batch"),
    *("-ex", "set pagination off"),
    *("-ex", "set confirm off"),
    *("-ex", "set print thread-events off"),
    *("-ex", "set print inferior-events off"),
    *("-ex", "handle SIGPIPE SIGUSR1 SIGUSR2 nostop noprint pass"),
    *("-ex", "run"),
    *("-ex", "bt 40"),
    "--args",
)

# How gdb begins its report of a crash, and a call in the list behind it.
CRASHED = re.compile(
    r"^(?:Thread .* )?[Pp]rogram received signal (SIG\w+)|^Thread .* received signal (SIG\w+)"
)
FRAME = re.compile(r"^#(\d+)\s+(.*)$")

# How gdb says that the program ended by itself: normally, or with a code, in octal.
ENDED = re.compile(r"^\[Inferior \d+ \(.*\) exited (?:normally|with code (\d+))\]$")

# The function that JUCE registers for a plug-in's file, and the plug-in's own that it should call.
JUCE_CALLBACK = "juce::RunLoop::Impl::registerEventHandler"
PLUGIN_HANDLER = "onFDIsSet"


def frames_of(output: Sequence[str]) -> list[str]:
    """The calls that led to the crash, the innermost first: what gdb's `bt` printed, without the
    numbers. Empty if there was no crash."""
    crash = next((i for i, line in enumerate(output) if CRASHED.search(line)), None)
    if crash is None:
        return []
    frames: list[str] = []
    for line in output[crash:]:
        found = FRAME.match(line)
        # gdb prints the innermost call twice: as it reports the crash, and at the head of the list.
        if found and int(found[1]) == 0:
            frames = [found[2]]
        elif found and int(found[1]) == len(frames):
            frames.append(found[2])
    return frames


def is_pluginvals_own(frames: Sequence[str]) -> bool:
    """Whether these calls are the fault of the overview: JUCE's function for a plug-in's file is
    among them, and what it called, if anything, was not the plug-in."""
    at = next((i for i, frame in enumerate(frames) if JUCE_CALLBACK in frame), None)
    return at is not None and not any(PLUGIN_HANDLER in frame for frame in frames[:at])


def own_status(output: Sequence[str]) -> int:
    """The status with which pluginval ended a run without a crash, by gdb's words (the overview); 1
    if there are none, as when gdb could not start it."""
    said = next((found for line in reversed(output) if (found := ENDED.match(line))), None)
    return 1 if said is None else int(said[1] or "0", 8)


def run(command: Sequence[str]) -> tuple[int, list[str]]:
    """Runs a command and shows its output as it comes. Its status, and the output."""
    lines: list[str] = []
    with subprocess.Popen(
        command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace"
    ) as process:
        assert process.stdout is not None
        for line in process.stdout:
            print(line, end="", flush=True)
            lines.append(line.rstrip("\n"))
    return process.returncode, lines


def validate(pluginval: Sequence[str]) -> int:
    """The validation (the overview); the exit status."""
    if shutil.which("gdb") is None:
        status, _ = run(pluginval)
        if status < 0:
            print(f"pluginval_linux: it died of signal {-status}; with gdb we would know where")
        return status if status >= 0 else 1
    for attempt in range(1, TRIES + 1):
        _, output = run([*GDB, *pluginval])  # gdb's own status says nothing (the overview)
        if not any(CRASHED.search(line) for line in output):
            return own_status(output)
        if not is_pluginvals_own(frames_of(output)):
            print("pluginval_linux: a crash, and not the one that pluginval brings with it")
            return 1
        print(f"pluginval_linux: run {attempt} of at most {TRIES} ended in pluginval's own fault")
    print("pluginval_linux: no run came to its end")
    return 1


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("usage: pluginval_linux.py COMMAND...", file=sys.stderr)
        sys.exit(2)
    sys.exit(validate(sys.argv[1:]))
