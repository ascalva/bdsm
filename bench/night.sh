#!/usr/bin/env bash
# A measurement night: the numbers of record of ADR-0003 (7.5; the P1 plan's P1.5), taken while the machine
# has nothing else to do. This one is P3's: the baseline's entries, and what the job path costs and gives on
# several cores.
#
#   bench/night.sh build DIR           the programs, into DIR/bin (before the night; about 10 minutes)
#   bench/night.sh run DIR [--dry]     the session, into DIR/out; --dry: one short round of every part, into
#                                      DIR/dry, and how long the whole session will take
#   bench/night.sh -h
#
# How it measures (7.5).
#   - On mains power, or it does not start; a part that ends on battery counts as failed. caffeinate keeps the
#     Mac awake while it runs, but not a MacBook whose lid is closed: leave it open. The terminal may be closed.
#   - Nothing else runs: no build, no test, no agent; apps closed. Spotlight stays on (the user's decision,
#     2026-12-20), and nothing waits for a low load: before each part the log says what the load is and which
#     programs use the processors then, and every run of the threaded runner records the load it began at.
#   - It gives way to the Mac's user: a part begins when nobody has touched the keyboard, the mouse or the
#     trackpad for five minutes. How long it waits for that, a clock time says if there is one
#     (PM_NIGHT_PARTS_UNTIL, PM_NIGHT_LAST_UNTIL below): what has not begun by then is left out and named, so
#     somebody at the Mac costs the night's end and not all of it. Without a clock time all the waits of a night
#     together last WAIT_S at most. A part in which somebody did is run to its end, and named in the log.
#   - The session is two halves with the same parts in them, so that a drift over the night (heat, a backup, an
#     index) shows as a difference between the halves instead of between two parts.
#   - Within a part the configurations run in interleaved rounds, the threaded runner's in an order drawn anew
#     each time, the pairs' two builds taking turns at being first; what is compared, a build against another,
#     the job path against the serial step, stands in the same rounds. (The suite is pm_bench as the baseline
#     takes it: each entry's repetitions stand together.)
#   - A run or a program that fails is counted and named, and what is left goes on; none runs for more than
#     LIMIT_S, a program of the pairs and the live sets, which are many and short, for more than PAIR_LIMIT_S.
#     The session ends with status 1 if anything failed.
#   - The threaded runner makes a new pool and a new audio thread for every run, and records the cores they ran
#     on (bench/pm_threads/main.cpp).
#
# The parts of a half:
#   suite      every entry of pm_bench, 5 repetitions: bench/baseline.json's numbers
#   pairs      two commits against their parents, builds taking turns: what P3.3 left to measure; and the
#              night's tree without P2 (hammers at rest leave the step) against the same with it
#   live-set, live-set-t19   the same two trees in pm_threads, programs taking turns: the piano at rest, ringing,
#              struck, its pedal moving, a sample's time at P = 1, 4 and 8 beside the serial step; and the blocks
#              of T19's typical performance on the serial step and at P = 4
#   scaling    pm_threads: a sample at P = 1-8 beside the serial step; the workers in the pool's workgroup, in the
#              caller's and in none
#   worst      pm_threads: blocks of 128 samples, 1,500 a run, at P = 1, 4 and 8
#   joins      pm_threads: the joins of a sample, the wake, the last worker
#   phases     pm_threads: the units' work and the driver's waits by phase
#   costs      pm_threads: the plan's estimates against the units' times
#   float      pm_threads: scaling in float, for ADR-0003 3.6's table
#   piano      pm_threads: the piano itself, all 88 keys (loads.hpp's kPianoPlays), a sample's time at P = 1-8 beside
#              the serial step: at rest, ringing with its board split and in one piece, struck, its pedal moving
#   piano-worst    its blocks at P = 1, 2, 4, 6 and 8: a loud chord ten times a second and the three blocks from
#              each strike on, the pedal, every key at once
#   piano-t19  the first ten seconds of T19's typical performance, at the same P
#   piano-phases   the units' work and the waits, at rest and ringing
# and, once, last, what PM_NIGHT_LAST names: a command, run from the repository's root (P3's night:
# PM_NIGHT_LAST="scripts/measure_pools.sh claims", P6.7's), given a directory for its files as its last argument,
# and PM_NIGHT_DRY=1 in its environment in a dry session, whose length it then says itself. It must not wait for
# the lock that this script is run under.
#
# Environment: FETCHCONTENT_SOURCE_DIR_CATCH2 and _BENCHMARK (sources already here, for builds without a
# network); PM_NIGHT_JOBS, how many compilers a build may run at a time (8); PM_NIGHT_LAST (above); PM_NIGHT_ONLY,
# the names of the parts to run (all if it is empty): to try a change of this script dry; PM_NIGHT_PARTS_UNTIL and
# PM_NIGHT_LAST_UNTIL, HH:MM within the next 24 hours: no part of the halves begins later than the first, nor the
# last command later than the second. A dry session does not look at the clock.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LIMIT_S=5400     # a program's: three times what the longest part takes
PAIR_LIMIT_S=600 # that of one run of a pair's or a live set's program, which takes a minute at most
WAIT_S=2700      # for the Mac's user, all night, if no clock time is given

usage() { awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"; }
if [ $# -lt 2 ]; then
  usage
  [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ] && exit 0
  exit 2
fi
WHAT="$1"
mkdir -p "$2" && DIR="$(cd "$2" && pwd)" || exit 1
shift 2

# The pairs: each commit against its parent, and the entries it is to be judged on (read-tests.md 5.1's list for
# the second; docs/PROGRESS.md, P3.3's open questions).
PAIR_1="9256e23 8cb1ff7"
PAIR_1_FILTER='^BM_PianoScaleTwoAxisWired<.*>/230/48/1$'
PAIR_2="06640ca 178a588"
PAIR_2_FILTER='^(BM_DamperTypical/[02]|BM_PianoScaleTwoAxisWired<.*>/230/48/1|BM_PianoScaleCluster<.*>/230/48'
PAIR_2_FILTER+='|BM_JunctionCluster<.*>/.*|BM_JunctionCluster32Proxy<.*>/.*|BM_BridgeKey<.*>/0|BM_StringKey/3/0'
PAIR_2_FILTER+='|BM_TopChordFF/(5|8|10)/1/.*|BM_DampedSubsteppedKey/(60/2/0|60/2/2|84/4/3)|BM_DamperRelease/0'
PAIR_2_FILTER+='|BM_PedalLift<.*>/1|BM_ContactFallback<.*>)$'
# P2 (f7f6788 on main): the night's tree with it, and without it. pm_bench's entries of a whole piano, and
# pm_threads' piano from both.
PAIR_3="9f85faa c70fbf5"
PAIR_3_FILTER='^BM_(ProxyIdle/.*|ProxyChord/.*|Piano<.*>/.*)$'

# ------------------------------------------------------------------------------------------------- the programs

build() {
  mkdir -p "$DIR/bin" "$DIR/tree"
  local cfg=()
  [ -n "${FETCHCONTENT_SOURCE_DIR_CATCH2:-}" ] && cfg+=("-DFETCHCONTENT_SOURCE_DIR_CATCH2=$FETCHCONTENT_SOURCE_DIR_CATCH2")
  [ -n "${FETCHCONTENT_SOURCE_DIR_BENCHMARK:-}" ] && cfg+=("-DFETCHCONTENT_SOURCE_DIR_BENCHMARK=$FETCHCONTENT_SOURCE_DIR_BENCHMARK")
  local head
  head="$(git -C "$ROOT" rev-parse --short HEAD)"
  # shellcheck disable=SC2086 # the pairs are lists
  for at in HEAD $PAIR_1 $PAIR_2 $PAIR_3; do
    local name="$at" targets=(pm_bench)
    [ "$at" = HEAD ] && name="head"
    [[ " HEAD $PAIR_3 " == *" $at "* ]] && targets=(pm_bench pm_threads)
    [ "$at" != HEAD ] && [ -x "$DIR/bin/pm_bench.$name" ] &&
      { [ ${#targets[@]} = 1 ] || [ -x "$DIR/bin/pm_threads.$name" ]; } && continue
    echo "building $name"
    git -C "$ROOT" worktree remove --force "$DIR/tree/$name" 2> /dev/null # a build that was stopped left it
    git -C "$ROOT" worktree add -q --detach "$DIR/tree/$name" "$at" || return 1
    # An empty array is an unbound variable to macOS's bash 3.2, hence the +.
    (cd "$DIR/tree/$name" && cmake --preset release -B build/night -DPM_BUILD_TESTS=OFF ${cfg[@]+"${cfg[@]}"} &&
      cmake --build build/night --target "${targets[@]}" -j "${PM_NIGHT_JOBS:-8}") > "$DIR/build-$name.log" 2>&1 ||
      { echo "$name does not build: $DIR/build-$name.log"; return 1; }
    cp "$DIR/tree/$name/build/night/bench/pm_bench" "$DIR/bin/pm_bench.$name" || return 1
    if [ "$at" = HEAD ]; then
      cp "$DIR/tree/$name/build/night/bench/pm_threads" "$DIR/tree/$name"/tests/python/data/t19_*.mid "$DIR/bin/" ||
        return 1
    elif [ ${#targets[@]} = 2 ]; then
      cp "$DIR/tree/$name/build/night/bench/pm_threads" "$DIR/bin/pm_threads.$name" || return 1
    fi
    git -C "$ROOT" worktree remove --force "$DIR/tree/$name"
  done
  echo "$head" > "$DIR/bin/head.txt"
  echo "the programs of $head and of the pairs are in $DIR/bin"
}

# -------------------------------------------------------------------------------------------------- the session

say() { printf '%s %s\n' "$(date '+%F %T')" "$*" | tee -a "$OUT/session.log"; }
on_mains() { [[ "$(pmset -g batt)" == *"'AC Power'"* ]]; }
# How long ago somebody last touched the keyboard, the mouse or the trackpad, in seconds; a day where the system
# does not say.
untouched_s() {
  ioreg -r -c IOHIDSystem -d 1 |
    awk '/"HIDIdleTime"/ { print int($NF / 1e9); found = 1; exit } END { if (!found) print 86400 }'
}
# clock_s HH:MM: the next time that the clock shows this, in seconds since 1970; 0 for an empty one.
clock_s() {
  local at
  [ -n "$1" ] || { echo 0; return; }
  at=$(date -j -f "%H:%M:%S" "$1:00" +%s) || return 1
  [ "$at" -gt "$(date +%s)" ] || at=$((at + 86400))
  echo "$at"
}
# in_time: whether a part may still begin, by the clock (LATEST, in seconds since 1970; 0: any time).
LATEST=0
in_time() { ((LATEST == 0)) || (($(date +%s) <= LATEST)); }
# unused: wait until nobody has touched the Mac for five minutes; false if LATEST passes meanwhile or, without one,
# once the night's waits have lasted WAIT_S. A dry session does not wait.
WAITED=0
unused() {
  [ "$DRY" = 1 ] && return 0
  local said=""
  while (($(untouched_s) < 300)); do
    in_time || return 1
    ((LATEST == 0 && WAITED >= WAIT_S)) && return 1
    [ -n "$said" ] || say "somebody uses the Mac: waiting"
    said=1
    sleep 30
    WAITED=$((WAITED + 30))
  done
}
# The load, the power and the programs that use the most CPU now, into the log.
state() {
  say "state ($1): load $(sysctl -n vm.loadavg); $(pmset -g batt | head -1);$(pmset -g | grep -i lowpowermode)"
  ps -Ao %cpu,comm -r | sed -n '2,6s#^#    #p' >> "$OUT/session.log"
}
# part NAME COMMAND...: its output into $OUT/NAME.txt, its time into the log and, dry, into the estimate.
part() {
  local name="$1" s e
  shift
  LAST_S=0
  in_time || { say "$name: left out: too late"; FAILED+=("$name (too late)"); return; }
  unused || { say "$name: left out: the Mac is in use"; FAILED+=("$name (the Mac in use)"); return; }
  state "before $name"
  s=$(date +%s)
  "$@" > "$OUT/$name.txt" 2>&1
  e=$?
  LAST_S=$(($(date +%s) - s))
  say "$name: exit $e, $LAST_S s"
  (($(untouched_s) >= LAST_S)) || say "$name: somebody used the Mac while it ran"
  [ "$e" -eq 0 ] || FAILED+=("$name")
  on_mains || { say "$name: ended on battery"; FAILED+=("$name (on battery)"); }
}
# limited PROGRAM ARGUMENT...: it, ended by a signal (status 142) if it runs for more than LIMIT_S: the alarm that
# perl sets outlives its exec.
limited() { perl -e 'alarm shift; exec @ARGV or die "$ARGV[0]: $!"' "$LIMIT_S" "$@"; }
suite() {
  limited "$DIR/bin/pm_bench.head" --benchmark_min_time="$1" --benchmark_repetitions="$2" --benchmark_out="$3" \
    --benchmark_out_format=json
}
# pair_run COMMIT FILTER FILE: that commit's entries, once.
pair_run() {
  LIMIT_S=$PAIR_LIMIT_S limited "$DIR/bin/pm_bench.$1" --benchmark_filter="$2" --benchmark_min_time=0.3s --benchmark_out="$3" \
    --benchmark_out_format=json
}
# pairs ROUNDS STEM: every pair in every round, a commit and its parent one after the other, first one, then the
# other first. A run that fails is named, and the rest go on.
pairs() {
  local r at bad=0
  # shellcheck disable=SC2086 # the pairs are lists
  for ((r = 1; r <= $1; ++r)); do
    for at in $(turned "$r" $PAIR_1); do
      pair_run "$at" "$PAIR_1_FILTER" "$2-$at-$r.json" || { echo "round $r of $at failed"; bad=1; }
    done
    for at in $(turned "$r" $PAIR_2); do
      pair_run "$at" "$PAIR_2_FILTER" "$2-$at-$r.json" || { echo "round $r of $at failed"; bad=1; }
    done
    for at in $(turned "$r" $PAIR_3); do
      pair_run "$at" "$PAIR_3_FILTER" "$2-$at-$r.json" || { echo "round $r of $at failed"; bad=1; }
    done
  done
  return $bad
}
# live_set ROUNDS STEM OPTION...: pm_threads' piano with P2 and without it, one round of each program at a time,
# first one, then the other first; both of a round in the same order, drawn from the half (k) and the round. A run
# that fails is named, and the rest go on.
live_set() {
  local rounds="$1" stem="$2" r at bad=0
  shift 2
  # shellcheck disable=SC2086 # the pair is a list
  for ((r = 1; r <= rounds; ++r)); do
    for at in $(turned "$r" $PAIR_3); do
      LIMIT_S=$PAIR_LIMIT_S limited "$DIR/bin/pm_threads.$at" --arms own --midi "$DIR/bin" --rounds 1 --worst-rounds 1 \
        --seed "$((100 * ${k:-1} + r))" "$@" \
        --json "$stem-$at-$r.jsonl" || { echo "round $r of $at failed"; bad=1; }
    done
  done
  return $bad
}
# turned R A B: A B in the odd rounds, B A in the even ones.
turned() { if (($1 % 2)); then echo "$2 $3"; else echo "$3 $2"; fi; }
threads() { local name="$1"; shift; limited "$DIR/bin/pm_threads" "$@" --json "$OUT/$name.jsonl"; }

# half K: every part once; the rounds are full, or one short one each (dry), whose times become ESTIMATE.
half() {
  local k="$1"
  ESTIMATE=0
  # NAME ROUNDS COMMAND...: @R@ in the command stands for the rounds, one in a dry session, whose time counts
  # for as many as a half has.
  run() {
    local name="$1" rounds="$2" now="$2"
    shift 2
    [[ -z "${PM_NIGHT_ONLY:-}" || " $PM_NIGHT_ONLY " == *" $name "* ]] || return 0
    [ "$DRY" = 1 ] && now=1
    part "$k-$name" "${@//@R@/$now}"
    ESTIMATE=$((ESTIMATE + LAST_S * rounds / now))
  }
  run suite 5 suite 0.2s @R@ "$OUT/$k-suite.json"
  run pairs 10 pairs @R@ "$OUT/$k-pair"
  run live-set 8 live_set @R@ "$OUT/$k-liveset" --parts scaling --participants 0,1,4,8 \
    --loads piano:rest,piano:ring,piano:chord,piano:pedal
  run live-set-t19 2 live_set @R@ "$OUT/$k-livet19" --parts worst --worst-participants 0,4 --worst-blocks 3750 \
    --loads piano:typical
  run scaling 4 threads "$k-scaling" --parts scaling --arms own,host,none --rounds @R@ --seed "$k"
  run worst 2 threads "$k-worst" --parts worst --worst-participants 1,4,8 --arms own,host,none --worst-rounds @R@ \
    --seed "$k"
  run joins 20 threads "$k-joins" --parts joins --arms own,host,none --rounds @R@ --seed "$k"
  run phases 10 threads "$k-phases" --parts phases --arms own,none --rounds @R@ --seed "$k"
  run costs 1 threads "$k-costs" --parts costs --cost-jobs 3000 --seed "$k"
  run float 10 threads "$k-float" --parts scaling --float --arms own --loads typical_rows,wired_rows,proxy_8_rows:idle \
    --rounds @R@ --seed "$k"
  local piano="--arms own --midi $DIR/bin --seed $k" at="1,2,4,6,8"
  # shellcheck disable=SC2086 # options and their values
  {
    run piano 8 threads "$k-piano" $piano --parts scaling --rounds @R@ \
      --loads piano:rest,piano:ring,piano_whole:ring,piano:chord,piano:pedal
    run piano-worst 3 threads "$k-piano-worst" $piano --parts worst --worst-participants $at --worst-rounds @R@ \
      --loads piano:ring,piano:chord,piano:pedal,piano:all
    run piano-t19 2 threads "$k-piano-t19" $piano --parts worst --worst-participants $at --worst-rounds @R@ \
      --worst-blocks 3750 --loads piano:typical
    run piano-phases 8 threads "$k-piano-phases" $piano --parts phases --rounds @R@ --loads piano:rest,piano:ring
  }
}

session() {
  DRY=0
  case "${1:-}" in
    '') ;;
    --dry) DRY=1 ;;
    *) usage; return 2 ;;
  esac
  OUT="$DIR/out"
  [ $DRY = 1 ] && OUT="$DIR/dry"
  if [ -e "$OUT/session.log" ] && [ $DRY = 0 ]; then
    echo "$OUT holds a session already: move it away first"
    return 1
  fi
  local f
  # shellcheck disable=SC2086 # the pairs are lists
  for f in pm_threads t19_typical.mid $(printf 'pm_bench.%s ' head $PAIR_1 $PAIR_2 $PAIR_3) \
    $(printf 'pm_threads.%s ' $PAIR_3); do
    [ -s "$DIR/bin/$f" ] || { echo "no $DIR/bin/$f: run '$0 build $DIR' first"; return 1; }
  done
  on_mains || { echo "on battery: the session needs mains power"; return 3; }
  [ $DRY = 1 ] && rm -rf "${DIR:?}/dry"
  mkdir -p "$OUT" || return 1
  trap '' HUP # the terminal may go
  caffeinate -dims -w $$ &
  echo "leave the lid open and the power connected"
  FAILED=()
  local parts_until=0 last_until=0
  if [ $DRY = 0 ]; then
    parts_until=$(clock_s "${PM_NIGHT_PARTS_UNTIL:-}") && last_until=$(clock_s "${PM_NIGHT_LAST_UNTIL:-}") ||
      { echo "PM_NIGHT_PARTS_UNTIL and PM_NIGHT_LAST_UNTIL are times, HH:MM"; return 2; }
  fi
  LATEST=$parts_until
  say "session of $(cat "$DIR/bin/head.txt") on $(sysctl -n machdep.cpu.brand_string), macOS $(sw_vers -productVersion)$([ $DRY = 1 ] && echo ', dry')"
  local start total
  start=$(date +%s)
  half 1
  total=$((2 * ESTIMATE))
  [ $DRY = 1 ] || half 2
  if [ -n "${PM_NIGHT_LAST:-}" ]; then
    mkdir -p "$OUT/last"
    [ $DRY = 1 ] && export PM_NIGHT_DRY=1
    cd "$ROOT" || return 1
    LATEST=$last_until
    # shellcheck disable=SC2086 # a command with its arguments
    part last ${PM_NIGHT_LAST} "$OUT/last"
  fi
  state end
  say "done in $(($(date +%s) - start)) s; failed: ${FAILED[*]:-none}"
  if [ $DRY = 1 ]; then
    say "the session would take about $((total / 60)) minutes${PM_NIGHT_LAST:+, and the last command as long as last.txt says}"
  fi
  [ ${#FAILED[@]} -eq 0 ]
}

case "$WHAT" in
  build) build ;;
  run) session "${1:-}" ;;
  *) usage; exit 2 ;;
esac
