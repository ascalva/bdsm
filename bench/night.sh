#!/usr/bin/env bash
# A measurement night: the numbers of record of ADR-0003 (7.5; the P1 plan's P1.5), taken while the machine
# has nothing else to do. This one is P3's: the baseline's entries, and what the job path costs and gives on
# several cores.
#
#   bench/night.sh build DIR           the programs, into DIR/bin (before the night; about 10 minutes)
#   bench/night.sh run DIR [--dry]     the session, into DIR/out; --dry: one short round of every part, and how
#                                      long the whole session will take
#   bench/night.sh -h
#
# How it measures (7.5).
#   - On mains power, or it does not start; caffeinate keeps the Mac awake while it runs.
#   - Nothing else runs: no build, no test, no agent; apps closed. Spotlight stays on (the user's decision,
#     2026-12-20), and nothing waits for a low load: every part's log says what the load was and which
#     programs had made it, and every round of the threaded runner records its own.
#   - The session is two halves with the same parts in them, so that a drift over the night (heat, a backup, an
#     index) shows as a difference between the halves instead of between two parts.
#   - Within a part the configurations run in interleaved rounds, in an order drawn anew each time; what is
#     compared, a build against another, the job path against the serial step, stands in the same rounds.
#   - The threaded runner makes a new pool and a new audio thread for every run, and records the cores they ran
#     on (bench/pm_threads/main.cpp).
#
# The parts of a half:
#   suite      every entry of pm_bench, 5 repetitions: bench/baseline.json's numbers
#   pairs      two commits against their parents, builds taking turns: what P3.3 left to measure
#   scaling    pm_threads: a sample at P = 1-8 beside the serial step; the workers in the pool's workgroup, in the
#              caller's and in none
#   worst      pm_threads: blocks of 128 samples, 1,500 a run, at P = 4 and 8
#   joins      pm_threads: the joins of a sample, the wake, the last worker
#   phases     pm_threads: the units' work and the driver's waits by phase
#   costs      pm_threads: the plan's estimates against the units' times
#   float      pm_threads: scaling in float, for ADR-0003 3.6's table
# and, once, last, what PM_NIGHT_LAST names: a command, given a directory for its files as its last argument.
#
# Environment: FETCHCONTENT_SOURCE_DIR_CATCH2 and _BENCHMARK (sources already here, for builds without a
# network); PM_NIGHT_LAST (above).
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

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
PAIR_2_FILTER+='|BM_JunctionCluster<.*>/16/300/48|BM_JunctionCluster32Proxy<.*>/.*|BM_BridgeKey<.*>/0|BM_StringKey/3/0'
PAIR_2_FILTER+='|BM_TopChordFF/(5|8|10)/1/.*|BM_DampedSubsteppedKey/(60/2/0|60/2/2|84/4/3)|BM_DamperRelease/0'
PAIR_2_FILTER+='|BM_PedalLift<.*>/1|BM_ContactFallback<.*>)$'

# ------------------------------------------------------------------------------------------------- the programs

build() {
  mkdir -p "$DIR/bin" "$DIR/tree"
  local cfg=()
  [ -n "${FETCHCONTENT_SOURCE_DIR_CATCH2:-}" ] && cfg+=("-DFETCHCONTENT_SOURCE_DIR_CATCH2=$FETCHCONTENT_SOURCE_DIR_CATCH2")
  [ -n "${FETCHCONTENT_SOURCE_DIR_BENCHMARK:-}" ] && cfg+=("-DFETCHCONTENT_SOURCE_DIR_BENCHMARK=$FETCHCONTENT_SOURCE_DIR_BENCHMARK")
  local head
  head="$(git -C "$ROOT" rev-parse --short HEAD)"
  # shellcheck disable=SC2086 # the pairs are lists
  for at in HEAD $PAIR_1 $PAIR_2; do
    local name="$at" targets=(pm_bench)
    [ "$at" = HEAD ] && name="head" && targets=(pm_bench pm_threads)
    [ -x "$DIR/bin/pm_bench.$name" ] && [ "$at" != HEAD ] && continue
    echo "building $name"
    git -C "$ROOT" worktree remove --force "$DIR/tree/$name" 2> /dev/null # a build that was stopped left it
    git -C "$ROOT" worktree add -q --detach "$DIR/tree/$name" "$at" || return 1
    (cd "$DIR/tree/$name" && cmake --preset release -B build/night -DPM_BUILD_TESTS=OFF "${cfg[@]}" &&
      cmake --build build/night --target "${targets[@]}" -j 8) > "$DIR/build-$name.log" 2>&1 ||
      { echo "$name does not build: $DIR/build-$name.log"; return 1; }
    cp "$DIR/tree/$name/build/night/bench/pm_bench" "$DIR/bin/pm_bench.$name"
    [ "$at" = HEAD ] && cp "$DIR/tree/$name/build/night/bench/pm_threads" "$DIR/bin/pm_threads"
    git -C "$ROOT" worktree remove --force "$DIR/tree/$name"
  done
  echo "$head" > "$DIR/bin/head.txt"
  echo "the programs of $head and of the pairs are in $DIR/bin"
}

# -------------------------------------------------------------------------------------------------- the session

say() { printf '%s %s\n' "$(date '+%F %T')" "$*" | tee -a "$OUT/session.log"; }
# The load, the power and the programs that used the most CPU, into the log.
state() {
  say "state ($1): load $(sysctl -n vm.loadavg); $(pmset -g batt | head -1)"
  ps -Ao %cpu,comm -r | sed -n '2,6s#^#    #p' >> "$OUT/session.log"
}
# part NAME COMMAND...: its output into $OUT/NAME.txt, its time into the log and, dry, into the estimate.
part() {
  local name="$1" s e
  shift
  state "before $name"
  s=$(date +%s)
  "$@" > "$OUT/$name.txt" 2>&1
  e=$?
  LAST_S=$(($(date +%s) - s))
  say "$name: exit $e, $LAST_S s"
  [ "$e" -eq 0 ] || FAILED+=("$name")
}
suite() { "$DIR/bin/pm_bench.head" --benchmark_min_time="$1" --benchmark_repetitions="$2" --benchmark_out="$3" --benchmark_out_format=json; }
# pair_run COMMIT FILTER FILE: that commit's entries, once.
pair_run() {
  "$DIR/bin/pm_bench.$1" --benchmark_filter="$2" --benchmark_min_time=0.3s --benchmark_out="$3" \
    --benchmark_out_format=json
}
# pairs ROUNDS STEM: both pairs in every round, the commit and its parent one after the other.
pairs() {
  local r at
  for ((r = 1; r <= $1; ++r)); do
    for at in $PAIR_1; do pair_run "$at" "$PAIR_1_FILTER" "$2-$at-$r.json" || return 1; done
    for at in $PAIR_2; do pair_run "$at" "$PAIR_2_FILTER" "$2-$at-$r.json" || return 1; done
  done
}
threads() { local name="$1"; shift; "$DIR/bin/pm_threads" "$@" --json "$OUT/$name.jsonl"; }

# half K: every part once; the rounds are full, or one short one each (dry), whose times become ESTIMATE.
half() {
  local k="$1"
  ESTIMATE=0
  # NAME ROUNDS COMMAND...: @R@ in the command stands for the rounds, one in a dry session, whose time counts
  # for as many as a half has.
  run() {
    local name="$1" rounds="$2" now="$2"
    shift 2
    [ "$DRY" = 1 ] && now=1
    part "$k-$name" "${@//@R@/$now}"
    ESTIMATE=$((ESTIMATE + LAST_S * rounds / now))
  }
  run suite 5 suite 0.2s @R@ "$OUT/$k-suite.json"
  run pairs 10 pairs @R@ "$OUT/$k-pair"
  run scaling 10 threads "$k-scaling" --parts scaling --arms own,host,none --rounds @R@ --seed "$k"
  run worst 6 threads "$k-worst" --parts worst --arms own,host,none --worst-rounds @R@ --seed "$k"
  run joins 20 threads "$k-joins" --parts joins --arms own,host,none --rounds @R@ --seed "$k"
  run phases 10 threads "$k-phases" --parts phases --arms own,none --rounds @R@ --seed "$k"
  run costs 1 threads "$k-costs" --parts costs --cost-jobs 3000 --seed "$k"
  run float 10 threads "$k-float" --parts scaling --float --arms own --loads typical_rows,wired_rows,proxy_8_rows:idle \
    --rounds @R@ --seed "$k"
}

session() {
  DRY=0
  [ "${1:-}" = --dry ] && DRY=1
  OUT="$DIR/out"
  [ $DRY = 1 ] && OUT="$DIR/dry"
  if [ -e "$OUT/session.log" ] && [ $DRY = 0 ]; then
    echo "$OUT holds a session already: move it away first"
    return 1
  fi
  mkdir -p "$OUT"
  [ $DRY = 1 ] && rm -f "${OUT:?}"/*.*
  for f in pm_bench.head pm_threads; do
    [ -x "$DIR/bin/$f" ] || { echo "no $DIR/bin/$f: run '$0 build $DIR' first"; return 1; }
  done
  if [[ "$(pmset -g batt)" != *"'AC Power'"* ]]; then
    echo "on battery: the session needs mains power"
    return 3
  fi
  caffeinate -dims -w $$ &
  FAILED=()
  say "session of $(cat "$DIR/bin/head.txt") on $(sysctl -n machdep.cpu.brand_string), macOS $(sw_vers -productVersion)$([ $DRY = 1 ] && echo ', dry')"
  local start total
  start=$(date +%s)
  half 1
  total=$((2 * ESTIMATE))
  [ $DRY = 1 ] || half 2
  if [ -n "${PM_NIGHT_LAST:-}" ]; then
    mkdir -p "$OUT/last"
    # shellcheck disable=SC2086 # a command with its arguments
    part last ${PM_NIGHT_LAST} "$OUT/last"
    total=$((total + LAST_S))
  fi
  state end
  say "done in $(($(date +%s) - start)) s; failed: ${FAILED[*]:-none}"
  [ $DRY = 1 ] && say "the session would take about $((total / 60)) minutes$([ -n "${PM_NIGHT_LAST:-}" ] && echo ' (the last command as long as here)')"
  [ ${#FAILED[@]} -eq 0 ]
}

case "$WHAT" in
  build) build ;;
  run) session "${1:-}" ;;
  *) usage; exit 2 ;;
esac
