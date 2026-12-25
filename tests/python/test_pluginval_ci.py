"""T18 (spec map B34): pluginval runs on every OS of CI's plugins job, and only when pinned.

scripts/pluginval.sh must check a pinned SHA-256 for the pluginval archive of each OS the
plugins job runs on (macOS, Linux, Windows), and CI's pluginval step must fail whenever the
script does not validate the plugin. Nothing here downloads or runs pluginval: a stand-in
archive in the script's download folder must be refused for its SHA-256 (exit 4).
"""

from __future__ import annotations

import os
import re
import stat
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "pluginval.sh"
WORKFLOW = REPO / ".github" / "workflows" / "ci.yml"

# `uname -s` on CI's runners, and the archive name the script gives that OS.
SYSTEMS = {
    "Darwin": "macOS",
    "Linux": "Linux",
    "MINGW64_NT-10.0-26100": "Windows",
}


def write_executable(path: Path, text: str) -> None:
    path.write_text(text)
    path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


@pytest.mark.parametrize("uname", sorted(SYSTEMS))
def test_pluginval_sh_checks_a_pinned_sha256_on_every_ci_os(tmp_path: Path, uname: str) -> None:
    fakebin = tmp_path / "bin"
    fakebin.mkdir()
    write_executable(fakebin / "uname", f"#!/bin/sh\necho '{uname}'\n")
    download = tmp_path / "pluginval" / "download"
    download.mkdir(parents=True)
    archive = download / f"pluginval_{SYSTEMS[uname]}.zip"
    archive.write_bytes(b"not the pinned archive")
    plugin = tmp_path / "BDSM Piano.vst3"
    plugin.mkdir()

    env = dict(os.environ)
    env["PATH"] = f"{fakebin}{os.pathsep}{env['PATH']}"
    env["PLUGINVAL_DIR"] = str(tmp_path / "pluginval")
    result = subprocess.run(
        ["bash", str(SCRIPT), str(plugin)],
        env=env,
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    # 4: the archive's SHA-256 is not the pinned one, so it is deleted and nothing runs.
    assert result.returncode == 4, result.stderr
    assert "SHA-256 mismatch" in result.stderr
    assert not archive.exists()
    assert not (tmp_path / "pluginval" / "bin").exists()


def test_one_sha256_per_archive() -> None:
    pins = re.findall(r"\b[0-9a-f]{64}\b", SCRIPT.read_text())
    assert len(set(pins)) == len(pins) == len(SYSTEMS), pins


def step_script(name: str) -> str:
    """The `run: |` block of the workflow step called `name`, dedented."""
    lines = WORKFLOW.read_text().splitlines()
    start = next(i for i, line in enumerate(lines) if line.strip() == f"- name: {name}")
    run = next(i for i in range(start + 1, len(lines)) if lines[i].strip() == "run: |")
    indent = len(lines[run + 1]) - len(lines[run + 1].lstrip())
    block = []
    for line in lines[run + 1 :]:
        if line.strip() and len(line) - len(line.lstrip()) < indent:
            break
        block.append(line[indent:])
    return "\n".join(block) + "\n"


@pytest.mark.parametrize("runner_os", ["macOS", "Linux", "Windows"])
@pytest.mark.parametrize("status", [0, 1, 2, 3, 4])
def test_ci_pluginval_step_passes_only_when_pluginval_passes(
    tmp_path: Path, runner_os: str, status: int
) -> None:
    script = step_script("pluginval, strictness 8 (VST3)").replace("${{ runner.os }}", runner_os)
    assert "${{" not in script
    (tmp_path / "scripts").mkdir()
    write_executable(tmp_path / "scripts" / "pluginval.sh", f"#!/bin/sh\nexit {status}\n")
    fakebin = tmp_path / "bin"
    fakebin.mkdir()
    write_executable(fakebin / "xvfb-run", '#!/bin/sh\n[ "$1" = -a ] && shift\nexec "$@"\n')
    env = dict(os.environ)
    env["PATH"] = f"{fakebin}{os.pathsep}{env['PATH']}"
    env["ARTEFACTS"] = "build/artefacts"
    # GitHub runs a step's script as `bash --noprofile --norc -eo pipefail {0}`.
    step = tmp_path / "step.sh"
    step.write_text(script)
    result = subprocess.run(
        ["bash", "--noprofile", "--norc", "-eo", "pipefail", str(step)],
        cwd=tmp_path,
        env=env,
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert (result.returncode == 0) == (status == 0), (result.returncode, result.stdout)
