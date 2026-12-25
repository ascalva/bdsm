# -- Tests / The validators with threads on: scripts/validate_threads.sh on a stand-in ------------
# OBJECT:    scripts/validate_threads.sh in a folder of its own, with a stand-in for pluginval and
#            auval that writes the report a plug-in with its threads at work would write, or fails,
#            or writes none; and stand-ins for uname, plutil and xvfb-run, so that both systems'
#            runs are made on either.
# INVARIANT: nothing here starts a plug-in or downloads a validator; scripts/check_pool_report.py
#            is the real one.
# ENFORCED:  test (these).
# SEE:       scripts/validate_threads.sh; test_check_pool_report.py (the report's rules, one by
#            one); test_pluginval_ci.py (the validators without threads).
"""CI's validator runs with the plug-in's threads on: all are made, and one without them fails."""

from __future__ import annotations

import json
import os
import shutil
import stat
import subprocess
import sys
from pathlib import Path

import pytest
from test_check_pool_report import GOOD, LIVE

SCRIPTS = Path(__file__).resolve().parents[2] / "scripts"

# The validator: it notes its call, does as $BEHAVIOUR says, and reports as the plug-in would.
VALIDATOR = """#!{python}
import json, os, pathlib, sys
name = pathlib.Path(sys.argv[0]).name
mode, n = os.environ["BDSM_PIANO_TEST_POOL"].split(":")
n = int(n)
with open(os.environ["CALLS"], "a") as calls:
    print(name, mode, n, *sys.argv[1:], file=calls)
behaviour = os.environ.get("BEHAVIOUR", "")
if behaviour == "fails" and mode == "offline" and n == 2:
    print("the validator's own words")
    sys.exit(7)
if behaviour != "is quiet":
    au = name == "auval" or sys.argv[1].endswith(".component")
    line = json.loads({good!r} if mode == "offline" else {live!r})
    line |= {{"format": "AU" if au else "VST3", "asked": n, "participants": n}}
    line |= {{"workers": n - 1, "ready": n - 1}}
    line |= {{"joins": [0] + [90] * (n - 1), "units": [1500] + [400] * (n - 1)}}
    blocks = 25 if name == "auval" else 1200  # auval renders a few short ones, pluginval thousands
    line |= {{"host_blocks": blocks, "blocks": blocks, "full": blocks, "together": blocks // 2}}
    if behaviour == "has no worker" or (behaviour == "has none in auval" and name == "auval"):
        line |= {{"together": 0, "joins": [0] * n, "units": [1500] + [0] * (n - 1)}}
    if mode == "realtime":
        line["realtime_workers"] = n - 1
    if behaviour == "plays alone":
        line |= {{"full": 0}}
    folder = pathlib.Path(os.environ["BDSM_PIANO_POOL_REPORT"])
    (folder / f"bdsm-pool-{{os.getpid()}}.jsonl").write_text(json.dumps(line) + "\\n")
"""


def executable(path: Path, text: str) -> None:
    path.write_text(text)
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


class Runner:
    """The script in a folder of its own, on a pretended system."""

    def __init__(self, folder: Path, system: str) -> None:
        self.folder = folder
        self.calls = folder / "calls.txt"
        scripts, tools = folder / "scripts", folder / "bin"
        scripts.mkdir()
        tools.mkdir()
        for name in ("validate_threads.sh", "check_pool_report.py"):
            shutil.copy2(SCRIPTS / name, scripts / name)
        validator = VALIDATOR.format(
            python=sys.executable, good=json.dumps(GOOD), live=json.dumps(LIVE)
        )
        executable(scripts / "pluginval.sh", validator)
        executable(tools / "auval", validator)
        executable(tools / "uname", f"#!/bin/sh\necho {system}\n")
        executable(tools / "plutil", "#!/bin/sh\necho code\n")
        executable(tools / "xvfb-run", '#!/bin/sh\necho xvfb-run >> "$CALLS"\nshift\nexec "$@"\n')
        self.vst3, self.au = folder / "BDSM Piano.vst3", folder / "BDSM Piano.component"
        self.vst3.mkdir()
        self.au.mkdir()

    def run(self, *args: object, behaviour: str = "") -> subprocess.CompletedProcess:
        self.calls.write_text("")
        env = os.environ | {
            "PATH": f"{self.folder / 'bin'}{os.pathsep}{os.environ['PATH']}",
            "CALLS": str(self.calls),
            "BEHAVIOUR": behaviour,
        }
        return subprocess.run(
            ["bash", str(self.folder / "scripts" / "validate_threads.sh"), *map(str, args)],
            env=env,
            capture_output=True,
            text=True,
            timeout=120,
            check=False,
        )

    def made(self) -> list[str]:
        """The runs made, in order: the validator, the mode and the count."""
        return [" ".join(line.split()[:3]) for line in self.calls.read_text().splitlines()]


def test_a_mac_runs_both_formats_and_the_real_time_pool(tmp_path: Path) -> None:
    mac = Runner(tmp_path, "Darwin")
    r = mac.run(tmp_path / "reports", "vst3", mac.vst3, "au", mac.au)
    assert r.returncode == 0, r.stdout + r.stderr
    assert mac.made() == [
        "pluginval.sh offline 2",
        "pluginval.sh offline 3",
        "pluginval.sh realtime 2",
        "pluginval.sh offline 2",
        "auval offline 2",
        "pluginval.sh offline 3",
        "auval offline 3",
        "pluginval.sh realtime 2",
    ]
    assert r.stdout.count("ok   VST3") == 3 and r.stdout.count("ok   AU") == 5
    assert (tmp_path / "reports" / "auval-offline-3" / "validator.log").exists()


def test_linux_runs_the_vst3_on_a_display_of_its_own(tmp_path: Path) -> None:
    linux = Runner(tmp_path, "Linux")
    r = linux.run(tmp_path / "reports", "vst3", linux.vst3)
    assert r.returncode == 0, r.stdout + r.stderr
    assert linux.made() == [
        "xvfb-run",
        "pluginval.sh offline 2",
        "xvfb-run",
        "pluginval.sh offline 3",
    ]


@pytest.mark.parametrize(
    ("behaviour", "failed"),
    [
        # A failed validator leaves no report either; the other counts still run, and pass.
        ("fails", "pluginval-vst3-offline:2 pluginval-vst3-offline:2-threads"),
        ("is quiet", "pluginval-vst3-offline:2-threads pluginval-vst3-offline:3-threads"),
        ("plays alone", "pluginval-vst3-offline:2-threads pluginval-vst3-offline:3-threads"),
    ],
)
def test_a_run_without_its_threads_fails_and_the_others_are_made(
    tmp_path: Path, behaviour: str, failed: str
) -> None:
    linux = Runner(tmp_path, "Linux")
    reports = tmp_path / "reports"
    assert linux.run(reports, "vst3", linux.vst3).returncode == 0  # its lines must not count again
    r = linux.run(reports, "vst3", linux.vst3, behaviour=behaviour)
    assert r.returncode == 1, r.stdout + r.stderr
    assert r.stdout.splitlines()[-1] == f"validate_threads: failed: {failed}"
    assert linux.made().count("xvfb-run") == 2
    assert ("the validator's own words" in r.stdout) == (behaviour == "fails")


def test_a_short_run_may_miss_its_workers_and_a_long_one_may_not(tmp_path: Path) -> None:
    mac = Runner(tmp_path, "Darwin")
    both = (tmp_path / "reports", "vst3", mac.vst3, "au", mac.au)
    r = mac.run(*both, behaviour="has none in auval")
    assert r.returncode == 0, r.stdout + r.stderr
    assert r.stdout.count("joins [0]") + r.stdout.count("joins [0, 0]") == 2  # printed all the same
    assert r.stdout.count("under 1000 blocks, so not asked for its workers' joins") == 2
    r = mac.run(*both, behaviour="has no worker")
    assert r.returncode == 1, r.stdout + r.stderr
    modes = ("offline:2", "offline:3", "realtime:2")
    runs = [f"pluginval-{kind}-{mode}-threads" for kind in ("vst3", "au") for mode in modes]
    assert r.stdout.splitlines()[-1] == f"validate_threads: failed: {' '.join(runs)}"


def test_bad_arguments_are_refused(tmp_path: Path) -> None:
    linux = Runner(tmp_path, "Linux")
    assert linux.run().returncode == 2
    assert linux.run(tmp_path / "reports", "lv2", linux.vst3).returncode == 2
    assert linux.run(tmp_path / "reports", "vst3", tmp_path / "nothing.vst3").returncode == 2
    assert linux.run(tmp_path / "reports", "vst3", linux.vst3, "au").returncode == 2  # no path
    assert linux.made() == []
