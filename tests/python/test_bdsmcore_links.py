"""bdsmcore links no macOS framework, AudioToolbox least of all (ADR-0003 5.2's P6 note, item (a)).

The real-time pool's workgroups need AudioToolbox, so they are a target of their own
(pools/workgroups: bdsm::pools_workgroups), which bdsmcore must never link: a Python program that
imports bdsmcore would load CoreAudio's frameworks with it, and a process that has them is not one
to fork. The check reads the module's own load commands (otool -L). What is mapped in a running
interpreter would not show it: uv's Python for macOS loads AudioToolbox before any import, for a
library built into it (3.12.13, 2026-12-21).
"""

from __future__ import annotations

import shutil
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="macOS frameworks")
@pytest.mark.skipif(shutil.which("otool") is None, reason="no otool")
def test_bdsmcore_links_no_framework() -> None:
    bdsmcore = pytest.importorskip("bdsmcore")
    r = subprocess.run(
        ["otool", "-L", bdsmcore.__file__], capture_output=True, text=True, check=True
    )
    libraries = [line.split(" (")[0].strip() for line in r.stdout.splitlines()[1:]]
    # The system library is always there: an empty list would mean the output was misread.
    assert any("libSystem" in library for library in libraries), r.stdout
    assert not [library for library in libraries if ".framework" in library], r.stdout
