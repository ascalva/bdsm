# -- Tests / Pool report check: each rule of scripts/check_pool_report.py, broken alone -----------
# OBJECT:    scripts/check_pool_report.py on made-up reports: a run with its threads passes; each
#            thing that can go wrong with them, alone, fails it and is named; and so does a run that
#            is not there.
# INVARIANT: the made-up line has every field the checker reads, as the plug-in writes it
#            (worker_pool.hpp's json_line), and a few more.
# ENFORCED:  test (these).
# SEE:       scripts/check_pool_report.py; tests/cpp/test_worker_pool.cpp (the plug-in's own lines).
"""The thread report's check passes a run whose threads were there, and only such a run."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "check_pool_report.py"

GOOD = {
    "format": "VST3",
    "mode": "offline",
    "asked": 3,
    "pool": "offline",
    "participants": 3,
    "workers": 2,
    "ready": 2,
    "realtime_workers": 0,
    "class_failed": 0,
    "out_of_class": 0,
    "pending": False,
    "unmatched": False,
    "host_blocks": 98,
    "blocks": 100,
    "full": 100,
    "together": 80,
    "late": 1,
    "stalls": 2,
    "lowered": 0,
    "too_late": 0,
    "gave_up": 0,
    "lost_lines": 0,
    "joins": [0, 90, 85],
    "jobs": [0, 70, 60],
    "units": [1500, 400, 300],
}
# The same in the real-time test mode, on macOS: its workers real time and in the private interval.
LIVE = GOOD | {
    "mode": "realtime",
    "pool": "realtime",
    "realtime_workers": 2,
    "in_none": 0,
    "started": 88,
}
# A span whose pool the engine refused: json_line's words for one participant.
REFUSED = GOOD | {
    "pool": "none",
    "participants": 1,
    "ready": 0,
    "blocks": 0,
    "full": 0,
    "together": 0,
    "joins": [0],
    "jobs": [0],
    "units": [0],
}


def run(folder: Path, *args: str, joins_from: int | None = 1) -> subprocess.CompletedProcess:
    # GOOD has 100 blocks, so most cases here have a run of any length asked for its workers' joins.
    asked = [] if joins_from is None else ["--joins-from", str(joins_from)]
    return subprocess.run(
        [sys.executable, str(SCRIPT), str(folder), *args, *asked],
        capture_output=True,
        text=True,
        check=False,
    )


def write(folder: Path, *lines: dict, name: str = "bdsm-pool-1.jsonl") -> Path:
    (folder / name).write_text("".join(json.dumps(line) + "\n" for line in lines))
    return folder


def test_a_run_with_its_threads_passes_over_several_files(tmp_path: Path) -> None:
    short = {"host_blocks": 1, "blocks": 1, "full": 1, "together": 0}
    write(tmp_path, GOOD, GOOD | short | {"joins": [0, 0, 0], "units": [22, 0, 0]})
    write(tmp_path, GOOD | {"format": "AU"}, name="bdsm-pool-2.jsonl")
    r = run(tmp_path, "--expect", "VST3=offline:3", "--expect", "AU=offline:3")
    assert r.returncode == 0, r.stdout + r.stderr
    assert "2 spans (1 in which a worker ran nothing), 101 blocks" in r.stdout
    assert "stalls" not in r.stdout  # the offline pool asks no rule
    assert run(tmp_path, "--expect", "any=offline:3").returncode == 0


def test_the_real_time_mode_passes_with_its_workers_and_their_interval(tmp_path: Path) -> None:
    linux = {k: v for k, v in LIVE.items() if k not in ("in_none", "started")}
    asleep = {"joins": [0, 90, 0], "in_none": 1}  # a short span: worker 2 never woke
    r = run(write(tmp_path, LIVE, linux, LIVE | asleep), "--expect", "VST3=realtime:3")
    assert r.returncode == 0, r.stdout + r.stderr
    assert "6 stalls" in r.stdout


@pytest.mark.parametrize(
    ("change", "named"),
    [
        ({"full": 99}, "1 of 100 blocks had fewer than 3 participants"),
        ({"host_blocks": 105}, "5 of 105 host blocks went round the pool"),
        ({"ready": 1}, "1 of 2 workers were ready"),
        ({"class_failed": 1}, "scheduling class"),
        ({"pending": True}, "scheduling class"),
        ({"unmatched": True}, "scheduling class"),
        ({"pool": "realtime"}, "it had the realtime pool"),
        ({"realtime_workers": 2}, "2 workers were real time, 0 expected"),
        ({"joins": [0, 90, 0]}, "worker 2 joined no block"),
        ({"units": [1500, 0, 300]}, "worker 1 joined 90 blocks and ran none"),
        ({"host_blocks": 0, "blocks": 0, "full": 0, "together": 0}, "no block had work to share"),
        ({"mode": "realtime"}, "no report"),
        ({"asked": 2}, "no report"),
        ({"format": "AU"}, "the folder holds: AU offline:3"),
        (REFUSED, "it had no pool"),
    ],
)
def test_each_thing_that_goes_wrong_fails_it_and_is_named(
    tmp_path: Path, change: dict, named: str
) -> None:
    r = run(write(tmp_path, GOOD | change), "--expect", "VST3=offline:3")
    assert r.returncode == 1, r.stdout + r.stderr
    assert named in r.stdout


@pytest.mark.parametrize(
    ("change", "named"),
    [
        ({"realtime_workers": 1}, "1 workers were real time, 2 expected"),
        ({"in_none": 1}, "1 workers were in no workgroup"),
        ({"started": 0}, "the workers' private interval was never started"),
        ({"pool": "offline"}, "it had the offline pool"),
    ],
)
def test_the_real_time_mode_fails_without_its_class_or_its_interval(
    tmp_path: Path, change: dict, named: str
) -> None:
    r = run(write(tmp_path, LIVE | change), "--expect", "VST3=realtime:3")
    assert r.returncode == 1, r.stdout + r.stderr
    assert named in r.stdout


def test_a_worker_that_gave_its_class_up_is_not_missed(tmp_path: Path) -> None:
    # Two workers did so in blocks that did not end, and one of them has its class again.
    lost = {"gave_up": 2, "out_of_class": 1, "ready": 1, "realtime_workers": 1, "full": 60}
    r = run(write(tmp_path, LIVE, LIVE | lost), "--expect", "VST3=realtime:3")
    assert r.returncode == 0, r.stdout + r.stderr
    assert "in blocks that did not end 2 workers gave their class up" in r.stdout
    assert (
        "gave their class up" not in run(write(tmp_path, LIVE), "--expect", "any=realtime:3").stdout
    )
    # One that is missing beside it, or in a span where it did not happen, is missed.
    for change in ({"ready": 0}, {"realtime_workers": 0}, {"gave_up": 0}, {"out_of_class": 0}):
        r = run(write(tmp_path, LIVE | lost | change), "--expect", "VST3=realtime:3")
        assert r.returncode == 1, change


def test_bad_spans_among_good_ones_fail_the_run(tmp_path: Path) -> None:
    r = run(write(tmp_path, GOOD, GOOD | {"full": 50}, GOOD), "--expect", "VST3=offline:3")
    assert r.returncode == 1
    assert "span 2 of 3 (bdsm-pool-1.jsonl:2): 50 of 100 blocks" in r.stdout
    r = run(write(tmp_path, GOOD, *[REFUSED] * 9), "--expect", "VST3=offline:3")
    assert r.returncode == 1
    assert r.stdout.count("it had no pool") == 3  # the first few, and how many more there are
    assert "... and 6 more like it (pool)" in r.stdout


def test_threads_that_work_only_at_first_fail_a_long_run(tmp_path: Path) -> None:
    dead = GOOD | {"together": 0, "joins": [0, 0, 0], "jobs": [0, 0, 0], "units": [2200, 0, 0]}
    r = run(write(tmp_path, GOOD, *[dead] * 29), "--expect", "VST3=offline:3")
    assert r.returncode == 1
    assert "worker 1 joined no block in the second half of the spans" in r.stdout
    # A short run cannot be told from bad luck: its spans are asked together.
    r = run(write(tmp_path, GOOD, *[dead] * 9), "--expect", "VST3=offline:3")
    assert r.returncode == 0, r.stdout


def test_a_run_of_few_blocks_is_not_asked_for_its_workers_joins(tmp_path: Path) -> None:
    alone = {"together": 0, "joins": [0, 0, 0], "jobs": [0, 0, 0], "units": [2200, 0, 0]}
    for blocks, status in ((25, 0), (999, 0), (1000, 1)):
        counts = {"host_blocks": blocks, "blocks": blocks, "full": blocks}
        write(tmp_path, GOOD | alone | counts)
        r = run(tmp_path, "--expect", "VST3=offline:3", "--together", "0.5", joins_from=None)
        assert r.returncode == status, r.stdout
        assert f"{blocks} blocks" in r.stdout and "joins [0, 0]" in r.stdout  # printed either way
        assert ("under 1000 blocks, so not asked" in r.stdout) == (status == 0)
        assert ("worker 2 joined no block" in r.stdout) == (status == 1)
        assert ("under the floor 50.0%" in r.stdout) == (status == 1)
    # Its other rules hold for a short run too.
    write(tmp_path, GOOD | alone | {"host_blocks": 25, "blocks": 25, "full": 24})
    r = run(tmp_path, "--expect", "VST3=offline:3", joins_from=None)
    assert r.returncode == 1
    assert "1 of 25 blocks had fewer than 3 participants" in r.stdout


def test_a_line_of_another_run_fails_the_folder(tmp_path: Path) -> None:
    # One instance as asked, and nine that did not see the mode: the one must not speak for them.
    other = GOOD | {"mode": "none", "asked": 1}
    r = run(write(tmp_path, GOOD, *[other] * 9), "--expect", "VST3=offline:3")
    assert r.returncode == 1
    assert "ok   VST3 offline:3" in r.stdout
    assert "9 of 10 spans are of a run that nobody expects, the first VST3 none:1" in r.stdout
    assert "(bdsm-pool-1.jsonl:2)" in r.stdout


def test_a_line_that_was_not_written_fails_the_run(tmp_path: Path) -> None:
    r = run(write(tmp_path, GOOD, GOOD | {"lost_lines": 4}), "--expect", "VST3=offline:3")
    assert r.returncode == 1
    assert "span 2 of 2 (bdsm-pool-1.jsonl:2): 4 lines before it could not be written" in r.stdout


def test_a_floor_for_the_blocks_every_worker_joined(tmp_path: Path) -> None:
    write(tmp_path, GOOD)
    assert run(tmp_path, "--expect", "VST3=offline:3", "--together", "0.8").returncode == 0
    r = run(tmp_path, "--expect", "VST3=offline:3", "--together", "0.81")
    assert r.returncode == 1
    assert "80.0% of the blocks, under the floor 81.0%" in r.stdout


def test_an_empty_folder_and_bad_input_never_pass(tmp_path: Path) -> None:
    assert run(tmp_path, "--expect", "VST3=offline:3").returncode == 1
    for bad in ("VST3", "VST3=offline", "VST3=offline:9", "=offline:2", "VST3=fast:2"):
        assert run(tmp_path, "--expect", bad).returncode == 2, bad
    for share in ("nan", "-0.1", "1.5", "most"):
        assert run(tmp_path, "--expect", "VST3=offline:2", "--together", share).returncode == 2
    for few in (0, -1):
        assert run(tmp_path, "--expect", "VST3=offline:2", joins_from=few).returncode == 2
    lacking = json.dumps({k: v for k, v in GOOD.items() if k != "ready"})
    for text, why in (
        ('{"format": "VST3", "mode"', "not a report"),
        ("[1, 2]", "it is no object"),
        (lacking, "it lacks ready"),
        (json.dumps(GOOD | {"joins": [0, 90]}), "a participant's joins or units are missing"),
    ):
        (tmp_path / "bdsm-pool-3.jsonl").write_text(text + "\n")
        r = run(tmp_path, "--expect", "VST3=offline:3")
        assert r.returncode == 2, text
        assert "bdsm-pool-3.jsonl, line 1" in r.stderr
        assert why in r.stderr
