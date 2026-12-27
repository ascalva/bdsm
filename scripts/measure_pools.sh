#!/bin/bash
# -- Scripts / The pools' measurement session: the numbers of record of ADR-0003 7.5, one after another -----
# OBJECT:    the run list of the pools' measurement night on a Mac (the P6 plan, P6.7): bdsm_pools_live's four
#            measurements (bench/bdsm_pools) and the short benches beside them (bdsm_pool_bench: TimedSpin's cost
#            per wait and the rest rule's; bdsm_pool_facts), built in the release preset, each to a log and a CSV
#            file, with the machine's state before and after; and, for another night, bdsm_pools_claims.
# INVARIANT: one thing runs at a time; nothing outside the output folder and build/release is written, and
#            no earlier session's output is; no setting of the Mac is changed (caffeinate keeps it awake while
#            the script runs, no longer); a run that fails, or takes far too long, is named at the end, and the
#            ones after it still run; what a run had measured by then is in its CSV file.
# ENFORCED:  review; "dry" goes through every run of the pools' night in about three minutes, and every
#            session starts with a moment of each measurement.
# SEE:       bench/bdsm_pools/bdsm_pools_live.cpp and bdsm_pools_claims.cpp (what each number is); docs/PROGRESS.md
#            (the results).
#
#   scripts/measure_pools.sh full|short|claims|dry [OUTPUT_FOLDER]
#
#   full    about 7 hours: hours of the stall detector quiet and beside 4, 8 and 12 busy threads
#   short   about 2 hours: half an hour each quiet and beside 8, a third of the priority's time, fewer rounds
#   claims  about 65 minutes: who takes which unit of a job, and what that costs (ADR-0003 5.4). For P3's
#           measurement night, whose own script runs it last; with BDSM_NIGHT_DRY=1 in the environment, as that
#           script sets it when it goes through its parts for a moment, half a minute
#   dry     about 3 minutes: every run of "full" for a moment, to see that all of them work
#
# Conditions (ADR-0003 7.5): mains power, applications closed, nothing else running. The script refuses to
# start on battery (but "dry"), and writes down the load, the power, the busiest processes and the thermal
# state before and after each run; it does not judge them. Whoever starts it holds the machine for its whole
# length. A "dry" beforehand saves the night's build, and is the better first look.
#
# BDSM_MEASURE_UNTIL=HH:MM in the environment ends the session at that time (within the next 24 hours): the run
# that is going then is stopped, and those after it are left out. The end of the log names them, and what the
# stopped one had measured is in its file. That is no failure.
#
# The order. What needs the coolest and quietest machine comes first (the wake), and the busy threads last.
#
# Real-time threads. Every program here has six of them at most, whatever its list says, and ends by itself, with
# status 4 or 3, where its blocks are far behind (tests/cpp/run_guard.hpp).
set -u
mode=${1:-}
out=${2:-}
case $out in "" | /*) ;; *) out=$PWD/$out ;; esac  # a folder is the caller's, wherever the script is
cd "$(dirname "$0")/.." || exit 1
self=$PWD/scripts/${0##*/}
[ -n "$out" ] || out=artifacts/m3/p6/p6-7/$(date +%Y-%m-%d-%H%M)-$mode
dry=""  # not empty: a moment of each run, on battery too, with no rests between them
case $mode in
  full)  wake="--rounds 10 --seconds 6" cool="--rounds 20" keys="--rounds 5" bench="--rounds 7"
         priority="--rounds 3 --seconds 300" stall="--hogs 0,4,8,12 --rounds 4 --seconds 900" hours=7 ;;
  short) wake="--rounds 5 --seconds 6" cool="--rounds 8" keys="--rounds 3" bench="--rounds 3"
         priority="--rounds 2 --seconds 150" stall="--hogs 0,8 --rounds 2 --seconds 900" hours=2.2 ;;
  claims) claims="--rounds 12 --seconds 6" hours=1.1
         if [ "${BDSM_NIGHT_DRY:-0}" != 0 ]; then claims="--rounds 1 --seconds 0.2" dry=1; fi ;;
  dry)   wake="--rounds 1 --seconds 0.2" cool="--rounds 1" keys="--rounds 1" bench="--smoke"
         priority="--rounds 1 --seconds 1" stall="--hogs 0,4 --rounds 1 --seconds 2" hours=0.05 dry=1 ;;
  *)     sed -n '/^#   scripts/,/^#   dry/p' "$self" | cut -c3- >&2; exit 1 ;;
esac
[ "$(uname)" = Darwin ] || { echo "measure_pools: macOS only (workgroups, time constraints)" >&2; exit 1; }
until="" # the end, in seconds since 1970
if [ -n "${BDSM_MEASURE_UNTIL:-}" ]; then
  until=$(date -j -f "%H:%M:%S" "$BDSM_MEASURE_UNTIL:00" +%s 2> /dev/null) || {
    echo "measure_pools: BDSM_MEASURE_UNTIL is a time, HH:MM" >&2
    exit 1
  }
  [ "$until" -gt "$(date +%s)" ] || until=$((until + 86400))
fi
power() { pmset -g ps | head -1 | sed "s/.*'\(.*\)'.*/\1/"; }
if [ -z "$dry" ] && [ "$(power)" != "AC Power" ]; then
  echo "measure_pools: on battery; plug the Mac in" >&2
  exit 1
fi
# Awake for as long as this script runs: the same script again, under caffeinate.
if [ -z "${BDSM_MEASURE_AWAKE:-}" ]; then
  BDSM_MEASURE_AWAKE=1 exec caffeinate -i -m -s "$self" "$mode" "$out"
fi

mkdir -p "$out" || exit 1
if [ -e "$out/session.log" ]; then
  echo "measure_pools: $out holds a session already; name another folder" >&2
  exit 1
fi
log() { echo "$(date +%T) $*" | tee -a "$out/session.log"; }

# The machine now: its load, its power, its busiest processes, its thermal state.
state() {
  {
    echo "== $1, $(date '+%F %T')"
    uptime
    echo "power: $(power);$(pmset -g | grep -i lowpowermode || echo ' lowpowermode unknown')"
    ps -A -r -o %cpu,comm | sed -n 1,8p
    pmset -g therm
  } >> "$out/machine.log" 2>&1
}

{
  sw_vers
  sysctl -n machdep.cpu.brand_string hw.perflevel0.physicalcpu hw.perflevel1.physicalcpu
  git log -1 --format='%H %s'
  git status --short
  xcrun clang++ --version | head -1
} > "$out/build.log" 2>&1

log "$mode session, about $hours h${dry:+ (dry: a moment of it)}${until:+, until $BDSM_MEASURE_UNTIL}, into $out"
programs="bdsm_pools_live bdsm_pool_bench bdsm_pool_facts"
[ "$mode" = claims ] && programs=bdsm_pools_claims
# shellcheck disable=SC2086  # a list of targets
if ! { cmake --preset release && cmake --build --preset release --target $programs; } >> "$out/build.log" 2>&1; then
  log "the build failed: $out/build.log"
  exit 2
fi
pools=build/release/bench/bdsm_pools/${programs%% *}
tests=build/release/tests/cpp
if ! "$pools" --smoke > "$out/smoke.log" 2>&1; then
  log "the measurements do not work here: $out/smoke.log"
  exit 2
fi
failed=""
short="" # the runs that the end cut short, or left out
pid=""
trap '[ -z "$pid" ] || kill "$pid" 2> /dev/null' EXIT
trap 'exit 130' INT TERM
[ -n "$dry" ] || sleep 60  # the build's heat goes

# One run: its name, the minutes after which it is stopped, then its command. Twenty seconds of rest first, so
# that the last one's heat and threads go.
one() {
  local name=$1 limit=$2 begin status stopped=""
  shift 2
  if [ -n "$until" ] && [ $(($(date +%s) + 60)) -gt "$until" ]; then
    log "$name: left out, the end is at $BDSM_MEASURE_UNTIL"
    short="$short $name"
    return
  fi
  [ -n "$dry" ] || sleep 20
  state "before $name"
  begin=$(date +%s)
  log "$name: $*"
  "$@" > "$out/$name.log" 2>&1 &
  pid=$!
  while kill -0 "$pid" 2> /dev/null; do
    if [ $(($(date +%s) - begin)) -ge $((limit * 60)) ]; then
      kill "$pid" 2> /dev/null
      stopped=", stopped after $limit min"
      break
    fi
    if [ -n "$until" ] && [ "$(date +%s)" -ge "$until" ]; then
      kill "$pid" 2> /dev/null
      stopped=", stopped at $BDSM_MEASURE_UNTIL"
      short="$short $name"
      break
    fi
    if [ -n "$dry" ]; then sleep 1; else sleep 5; fi
  done
  wait "$pid"
  status=$?
  pid=""
  state "after $name"
  log "$name: status $status, $(($(date +%s) - begin)) s$stopped"
  case "$short" in *" $name") ;; *) [ $status = 0 ] || failed="$failed $name" ;; esac
}

# shellcheck disable=SC2086  # the run lists above are words
if [ "$mode" = claims ]; then
  one claims 120 "$pools" $claims --csv "$out/claims.csv"
else
  one facts 5 "$tests/bdsm_pool_facts"
  one wake 90 "$pools" wake $wake --csv "$out/wake.csv"
  one cooldown 60 "$pools" cooldown --works load,heavy $cool --csv "$out/cooldown.csv"
  one cooldown_keys 20 "$pools" cooldown --works keys $keys --csv "$out/cooldown_keys.csv"
  one pool_bench 15 "$tests/bdsm_pool_bench" $bench --csv "$out/pool_bench.csv"
  one priority 120 "$pools" priority --workers 3 $priority --csv "$out/priority.csv"
  one stall 300 "$pools" stall $stall --csv "$out/stall.csv"
fi
[ -z "$short" ] || log "cut short or left out for the end at $BDSM_MEASURE_UNTIL:$short"
if [ -n "$failed" ]; then
  log "done; failed:$failed"
  exit 2
fi
log "done, every run ended well${short:+ that had its time}"
