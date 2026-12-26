#!/usr/bin/env python3
# -- Scripts / Pool report check: did a validator's run of the plug-in have its threads? ----------
# OBJECT:    the check for a run of the plug-in with its threads on, a validator's above all: it
#            reads the reports the plug-in wrote (one line of JSON per span between two prepares)
#            and says, for each plug-in format, mode and thread count expected, whether the pool
#            asked for was there, every block was opened for all its threads, and, in a run of 1,000
#            blocks or more, every worker did some of the work.
# INVARIANT: it passes only on evidence: no report, a report without blocks, a span whose pool was
#            refused, a line that could not be written, an expected run that is missing, or a line
#            of a run that nobody expects is a failure, never a pass; it reads files and changes
#            none. The folder must hold this run's lines only: those of an earlier run in the same
#            mode would pass for it.
# ENFORCED:  test: tests/python/test_check_pool_report.py (each rule, by a report that breaks it
#            alone; the empty folder; the exit statuses); ctest's plugin_pool_report (a real run of
#            the plug-in's processor, tests/plugin).
# SEE:       plugin/common/worker_pool.hpp (PoolReport and json_line, which write the lines, and the
#            test mode); plugin/common/thread_settings.hpp (the environment variables);
#            tests/cpp/test_worker_pool.cpp (the lines themselves, against the pool's own counts).
"""Check the thread reports a plug-in wrote while a validator ran it.

    check_pool_report.py DIR --expect FORMAT=MODE:N [--expect ...] [--together SHARE]
                         [--joins-from BLOCKS]

Why. When something goes wrong with the plug-in's threads, nothing sounds wrong: every rule that
protects the audio thread does so by letting it run alone, with the same samples. A validator would
pass such a plug-in, and a run meant to test the threads would have tested nothing. So the plug-in
counts what its threads did and, with BDSM_PIANO_POOL_REPORT naming a folder, writes a line per span
(from one prepare to the next, or to the release). This script reads the lines and fails the run
if the threads were not there.

What is checked, for each `--expect`, over all lines of that format, mode and count:

- there is at least one line, and its spans had blocks with work to share;
- in every span: the engine took the pool; it is the pool the mode names, its workers in the class
  the mode names (as the system reports it), all of them ready and none refused its class; every
  block of the host's was opened on the pool, and for all N participants; and, in `realtime` on
  macOS, every worker that joined a block was in a workgroup;
- over the spans together, if they have 1,000 blocks or more (`--joins-from`), every worker joined
  blocks and ran some of their units; and in a run of 20 spans or more, in each half of them, since
  threads that worked only until the second prepare would leave one good span to hide behind.

A span may be short, a block or two, and end before a worker has woken: so the last rule is asked
of many spans together, and the others of each. And of a run with few blocks it is not asked at
all, since there it would judge chance. auval renders 25 short blocks, and a piano that nobody has
touched leaves next to nothing to share in them: on 2026-12-24 no worker came in time for any, in a
job whose pluginval runs, of 26,000 to 44,000 blocks, all had their threads at work. What such a
run's workers did is printed. A caller that knows its few blocks to be full of work can ask all the
same (`--joins-from 1`, ctest's plugin_pool_report).

And of the whole folder: every line belongs to a run that is expected (an instance that did not see
the mode it was asked for would write another), and none was lost on its way to the file.

Blocks that did not end. A real-time worker that waits in a block which is a tenth of a second late
gives its class up, for the sake of the machine, and is in no block until the plug-in's timer has
given it back (block_pool.hpp: a block that is far too late). On a virtual machine whose cores are
taken away for so long this is as it should be. So a worker without its class for that reason is not
missed, a span in which it happened may have blocks for fewer threads, and the line about the run
says how often it did.

What is printed but not checked: the share of blocks that every worker joined, since on a virtual
machine a worker's core may be taken away at any time (`--together` sets a floor for it); the spans
in which a worker ran nothing; and, for the real-time modes, how often the safety rules would have
lowered the count, had this not been a test (the offline pool has no such rule).

MODE is offline, realtime or realtime-normal (thread_settings.hpp). FORMAT is JUCE's name for the
plug-in's format: VST3, AU, Standalone. `any=` takes every format as one.

Exit status: 0 if every expectation holds, 1 if one fails, 2 for a bad argument or a line that is no
report. It runs on Python 3.9 and later, with nothing installed: a Mac's own (it comes with the
command line tools), or a CI runner's.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

EXPECT = re.compile(r"^(?P<format>[^=]+)=(?P<mode>offline|realtime|realtime-normal):(?P<n>[1-8])$")

# What this script reads of a line. The plug-in writes them all, always, and `in_none` and `started`
# where the system has workgroups.
FIELDS = frozenset(
    "format mode asked pool participants ready realtime_workers class_failed out_of_class pending "
    "unmatched host_blocks blocks full together stalls lowered late too_late gave_up lost_lines "
    "joins units".split()
)

HALVES_FROM = 20  # spans: from here on each half of a run is asked by itself
JOINS_FROM = 1000  # blocks: a run with fewer is not asked what its workers did
SHOWN = 3  # of the same complaint about several spans, how many are printed


@dataclass(frozen=True)
class Span:
    """One line of a report, and where it stands."""

    place: str
    line: dict

    def __getitem__(self, field: str):
        return self.line[field]


@dataclass(frozen=True)
class Expected:
    """One run a caller expects: a plug-in format ("any": all of them), a test mode, a count."""

    format: str
    mode: str
    participants: int

    @classmethod
    def parse(cls, text: str) -> Expected:
        """`FORMAT=MODE:N`; raises ValueError for anything else."""
        m = EXPECT.match(text)
        if m is None:
            raise ValueError(f"{text!r} is not FORMAT=MODE:N")
        return cls(m["format"], m["mode"], int(m["n"]))

    def covers(self, span: Span) -> bool:
        """`span` is from this run: what was asked for, whether or not the engine took it."""
        return (
            self.format in ("any", span["format"])
            and span["mode"] == self.mode
            and span["asked"] == self.participants
        )

    def __str__(self) -> str:
        return f"{self.format} {self.mode}:{self.participants}"


def read_spans(folder: Path) -> list[Span]:
    """Every line of every *.jsonl file in `folder`, in the files' order. ValueError for a line that
    is no report (cut short, or another program's)."""
    spans = []
    for path in sorted(folder.glob("*.jsonl")):
        for number, text in enumerate(path.read_text().splitlines(), start=1):
            try:
                line = json.loads(text)
                if not isinstance(line, dict):
                    raise ValueError("it is no object")
                if not FIELDS <= line.keys():
                    raise ValueError("it lacks " + ", ".join(sorted(FIELDS - line.keys())))
                if not len(line["joins"]) == len(line["units"]) == line["participants"]:
                    raise ValueError("a participant's joins or units are missing")
            except (ValueError, TypeError) as error:
                raise ValueError(f"{path.name}, line {number}: not a report ({error})") from error
            spans.append(Span(f"{path.name}:{number}", line))
    return spans


def span_faults(e: Expected, span: Span) -> list[tuple[str, str]]:
    """What is wrong with one span of the run `e`: the rule it breaks, and the words for it."""
    if span["pool"] == "none":  # one participant, and none of the numbers below
        return [("pool", "it had no pool: the engine refused the prepare or the pool")]
    workers = e.participants - 1
    out = []
    pool = "offline" if e.mode == "offline" else "realtime"
    if span["pool"] != pool:
        out.append(("pool", f"it had the {span['pool']} pool"))
    given_up = span["out_of_class"]  # in a block that did not end, and not given back yet
    if not workers - given_up <= span["ready"] <= workers:
        out.append(("ready", f"{span['ready']} of {workers} workers were ready"))
    if span["class_failed"] != 0 or span["pending"] or span["unmatched"]:
        out.append(("class", "a worker was refused its scheduling class, or waited for one"))
    realtime = workers if e.mode == "realtime" else 0
    if not realtime - given_up <= span["realtime_workers"] <= realtime:
        out.append(
            ("class", f"{span['realtime_workers']} workers were real time, {realtime} expected")
        )
    if span["blocks"] < span["host_blocks"]:
        missing = span["host_blocks"] - span["blocks"]
        out.append(
            ("opened", f"{missing} of {span['host_blocks']} host blocks went round the pool")
        )
    if span["full"] != span["blocks"] and span["gave_up"] == 0:
        missing = span["blocks"] - span["full"]
        text = f"{missing} of {span['blocks']} blocks had fewer than {e.participants} participants"
        out.append(("full", text))
    if span["lost_lines"] != 0:  # counted by the instance from its start
        out.append(("lost", f"{span['lost_lines']} lines before it could not be written"))
    never = sum(span["joins"][w] == 0 for w in range(1, e.participants))
    if e.mode == "realtime" and span.line.get("in_none", 0) > never:
        out.append(("workgroup", f"{span['in_none'] - never} workers were in no workgroup"))
    return out


def worker_faults(e: Expected, spans: list[Span], where: str) -> list[str]:
    """The workers that did nothing in all of `spans` together; `where` names them in the text."""
    out = []
    for w in range(1, e.participants):
        joined = sum(s["joins"][w] for s in spans)
        if joined == 0:
            out.append(f"worker {w} joined no block{where}")
        elif sum(s["units"][w] for s in spans) == 0:
            out.append(f"worker {w} joined {joined} blocks and ran none of their units{where}")
    return out


def check(
    e: Expected, spans: list[Span], together: float, joins_from: int
) -> tuple[list[str], str]:
    """What is wrong with the run `e` in `spans` (empty: nothing), and one line about it.
    `together`: the least share of blocks that every worker must have joined; `joins_from`: the
    blocks a run must have to be asked for that share, and for its workers' joins and units."""
    mine = [s for s in spans if e.covers(s)]
    if not mine:
        held = sorted({f"{s['format']} {s['mode']}:{s['asked']}" for s in spans})
        return [
            "no report: the plug-in did not see the mode or the folder, could not write there, or "
            f"was given nothing to play (the folder holds: {', '.join(held) or 'nothing'})"
        ], "no spans"
    wrong: list[str] = []
    seen: Counter[str] = Counter()
    for i, span in enumerate(mine, start=1):
        for rule, text in span_faults(e, span):
            seen[rule] += 1
            if seen[rule] <= SHOWN:
                wrong.append(f"span {i} of {len(mine)} ({span.place}): {text}")
    wrong += [f"... and {n - SHOWN} more like it ({rule})" for rule, n in seen.items() if n > SHOWN]

    good = [s for s in mine if s["pool"] != "none"]
    blocks = sum(s["blocks"] for s in good)
    if blocks == 0:
        return [*wrong, "no block had work to share"], f"{len(mine)} spans, no blocks"
    asked = blocks >= joins_from  # with fewer, a worker that stays away looks like bad luck
    if asked and len(good) < HALVES_FROM:
        wrong += worker_faults(e, good, "")
    elif asked:
        half = len(good) // 2
        wrong += worker_faults(e, good[:half], " in the first half of the spans")
        wrong += worker_faults(e, good[half:], " in the second half of the spans")
    if any("started" in s.line for s in good) and e.mode == "realtime":
        if sum(s.line.get("started", 0) for s in good) == 0:
            wrong.append("the workers' private interval was never started")
    share = sum(s["together"] for s in good) / blocks
    if asked and share < together:
        wrong.append(
            f"every worker joined {share:.1%} of the blocks, under the floor {together:.1%}"
        )

    workers = range(1, e.participants)
    idle = sum(any(s["units"][w] == 0 for w in workers) for s in good)
    about = (
        f"{len(mine)} spans ({idle} in which a worker ran nothing), {blocks} blocks, {share:.1%} "
        f"of them with every worker; joins {[sum(s['joins'][w] for s in good) for w in workers]}, "
        f"units {[sum(s['units'][w] for s in good) for w in workers]}"
    )
    if not asked:
        about += f"; under {joins_from} blocks, so not asked for its workers' joins"
    if e.mode != "offline":
        rules = ", ".join(
            f"{sum(s[key] for s in good)} {name}"
            for key, name in (
                ("stalls", "stalls"),
                ("lowered", "steps down"),
                ("late", "late"),
                ("too_late", "rows of late blocks"),
            )
        )
        about += f"; the rules, asked but not followed: {rules}"
        if given_up := sum(s["gave_up"] for s in good):
            about += f"; in blocks that did not end {given_up} workers gave their class up"
    return wrong, about


def share_of(text: str) -> float:
    """A share from 0 to 1 (argparse's type for --together)."""
    value = float(text)
    if not 0.0 <= value <= 1.0:
        raise ValueError
    return value


def blocks_of(text: str) -> int:
    """A count of blocks, 1 or more (argparse's type for --joins-from)."""
    value = int(text)
    if value < 1:
        raise ValueError
    return value


def main(argv: list[str] | None = None) -> int:
    """The command line above."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("folder", type=Path, help="where BDSM_PIANO_POOL_REPORT pointed")
    parser.add_argument("--expect", action="append", required=True, metavar="FORMAT=MODE:N")
    parser.add_argument("--together", type=share_of, default=0.0, metavar="SHARE")
    parser.add_argument("--joins-from", type=blocks_of, default=JOINS_FROM, metavar="BLOCKS")
    args = parser.parse_args(argv)
    try:
        expected = [Expected.parse(text) for text in args.expect]
        spans = read_spans(args.folder)
    except ValueError as error:
        print(f"check_pool_report: {error}", file=sys.stderr)
        return 2
    failed = False
    for e in expected:
        wrong, about = check(e, spans, args.together, args.joins_from)
        failed = failed or bool(wrong)
        print(f"{'FAIL' if wrong else 'ok  '} {e}: {about}")
        for text in wrong:
            print(f"     {text}")
    strangers = [s for s in spans if not any(e.covers(s) for e in expected)]
    if strangers:
        first = strangers[0]
        print(
            f"FAIL {len(strangers)} of {len(spans)} spans are of a run that nobody expects, the "
            f"first {first['format']} {first['mode']}:{first['asked']} ({first.place})"
        )
    return 1 if failed or strangers else 0


if __name__ == "__main__":
    sys.exit(main())
