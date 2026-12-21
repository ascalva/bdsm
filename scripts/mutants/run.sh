#!/usr/bin/env bash
# The protocol mutants' table (the P3 plan, P3.2; local, per adversarial round), and the block pool's (the
# P6 plan, P6.1; local). Each mutant is a patch in this directory, applied at build time to a copy of the
# header it changes (apply_patch.py: no offset, no fuzz), first on the include path of mutant_NAME:
# - the protocol's, M, change a core header and are built from tests/cpp/test_mutants.cpp (M6b:
#   test_executor.cpp). Each must fail the checks named for it, run under SpinWait or the hooked spin
#   policy (never ParkWait), in a plain build (Leg A: the serial twin's bits; the watchdog) and under
#   ThreadSanitizer;
# - the block pool's, W, change pools/include/pm/pools/block_pool.hpp and are built from
#   tests/cpp/test_block_pool.cpp. Each must fail the case tagged with its number ([W1] .. [W6]), which
#   runs both pools (BlockPool<SpinWait> and OfflinePool's ParkWait<UnitCount>), in a plain build; W1 and
#   W2, the fence pairing that ThreadSanitizer does not model, under ThreadSanitizer too.
# Neither the core nor the pools carry a mutant switch. The real headers' checks must pass in both
# builds (the controls).
#
#   scripts/mutants/run.sh [-o FILE] [-w SECONDS]
#     -o FILE     also write the table (Markdown) to FILE
#     -w SECONDS  the watchdog's timeout in the mutants' runs (PM_P3_WATCHDOG_S; default 10), unless a
#                 row names its own: W5's, W6's and W2's under TSan, whose catch is a limit of the case's
#                 own (the G1 case's 10 s for a worker's arrival, the fork child's 30 s, D6b's 2 s join
#                 bound, 10 s under TSan), which the watchdog must not pre-empt
#
# Build trees: build/dev (the dev preset) and build/tsan (the tsan preset, Homebrew clang as
# scripts/ci_local.sh tsan configures it: LLVM_PREFIX, default /opt/homebrew/opt/llvm), each configured
# here if it is not yet. Logs: build/mutants/<mutant>-<build>.log. Exit 0 if every mutant was caught in
# every run and every control passed.
set -uo pipefail

OUT=""
WATCH=10
while [ $# -gt 0 ]; do
  case "$1" in
    -o) OUT="${2:-}"; shift 2 ;;
    -w) WATCH="${2:-}"; shift 2 ;;
    -h | --help) awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"; exit 0 ;;
    *) echo "unknown argument '$1' (--help)" >&2; exit 2 ;;
  esac
done
cd "$(dirname "$0")/../.." || exit 1
LLVM="${LLVM_PREFIX:-/opt/homebrew/opt/llvm}"
LOGS=build/mutants
mkdir -p "$LOGS"

[ -f build/dev/CMakeCache.txt ] || cmake --preset dev > "$LOGS/configure-dev.log" 2>&1 || { echo "dev: configure failed"; exit 1; }
[ -f build/tsan/CMakeCache.txt ] || CXX="$LLVM/bin/clang++" cmake --preset tsan > "$LOGS/configure-tsan.log" 2>&1 ||
  { echo "tsan: configure failed"; exit 1; }
for b in dev tsan; do # configured again: a tree configured before the mutants has no mutant targets
  cmake "build/$b" > "$LOGS/reconfigure-$b.log" 2>&1 || { echo "$b: configure failed"; exit 1; }
done

# mutant | build | test spec | P | policy | form [| the row's watchdog, s]
ROWS=(
  "M5|tsan|[M5]|2 to min(4, cores)|SpinWait|a count stored relaxed (advance(): the owner's release store made relaxed)"
  "M6a|dev|[M6]|2 to min(4, cores)|hooked spin; the straggler held at every job and worker|a claim without its generation: try_claim takes a word holding any other ticket, a newer job's included (the ticket's order unchecked)"
  "M6a|tsan|[M6]|2 to min(4, cores)|hooked spin; the straggler held at every job and worker|(the same)"
  "M6b|dev|[slots]|1 (a reader held between its field loads); 3 readers at full rate|none (JobSlots alone)|the sequence lock's re-check removed (JobSlots::read)"
  "M7|dev|[M7]|2 to min(4, cores)|SpinWait|completion counts shared across clusters (every cluster's units count, and every driver sums, row 0)"
  "M7|tsan|[M7]|2 to min(4, cores)|SpinWait|(the same)"
  "M8|dev|[M8]|2 to min(4, cores)|SpinWait|a sub-block claim without its scope (a worker's ticket per sample of the main cluster)"
  "M8|tsan|[M8]|2 to min(4, cores)|SpinWait|(the same)"
  "M9|dev|[M9]|2 to min(4, cores)|SpinWait|run() returning before the sub-block units finish (participant 0 waits for none)"
  "M9|tsan|[M9]|2 to min(4, cores)|SpinWait|(the same)"
  "M14|dev|[M14]|min(4, cores)|SpinWait; every worker dropped, then the caller first|a barrier that counts participants (the job ends once each of the cap's workers has left fn)"
  "M22a|dev|[M22a][serial]|1|SerialSync (the serial executor)|a trailing unit claimable before its driver (R8b removed, R8c's order unchecked, sub-block units in plan order)"
  "M22a|dev|[M22a][spin]|min(4, cores)|SpinWait; every worker dropped|(the same)"
  "M22b|dev|[M22b]|3|hooked spin; free workers pass over the trailing units|a driver that claims another cluster's trailing unit while it waits (R8a broken; R8b kept)"
  "W1|dev|[W1]|3 (both workers held before they count themselves, then parked)|BlockPool<SpinWait> and OfflinePool, with hold points|begin_block's wake without the sleeper check (D6a)"
  "W1|tsan|[W1]|3 (both workers held before they count themselves, then parked)|BlockPool<SpinWait> and OfflinePool, with hold points|(the same)"
  "W2|dev|[W2]|2 (the worker held before it counts itself; the caller between its read and its store)|BlockPool<SpinWait> and OfflinePool, with hold points|the sleepers read before the word's store, the hold point between the two (D6b)"
  "W2|tsan|[W2]|2 (the worker held before it counts itself; the caller between its read and its store)|BlockPool<SpinWait> and OfflinePool, with hold points|(the same)|30"
  "W3a|dev|[W3]|3 (worker 1 held at its first claim)|BlockPool<ParkWait<StragglerHooks>>|quiesce() raises no floor"
  "W3b|dev|[W3]|3 (worker 1 held at its first claim)|BlockPool<ParkWait<StragglerHooks>>|take() reads no floor"
  "W4|dev|[W4]|min(4, cores), 3 s back to back|BlockPool<SpinWait> and OfflinePool|no rest: a worker that finds the next block open always joins it"
  "W5|dev|[W5]|every cap, up to min(8, cores) (spin) and 8 (offline)|BlockPool<SpinWait> and OfflinePool|a cap one smaller published than run() was given (G1)|30"
  "W6a|dev|[W6]|min(4, cores) (spin) and 4 (offline), three forks each|BlockPool<SpinWait> and OfflinePool|a dead pool's quiesce() waits for its workers|90"
  "W6b|dev|[W6]|min(4, cores) (spin) and 4 (offline), three forks each|BlockPool<SpinWait> and OfflinePool|a dead pool's stop() runs a live one's: the word moved, a wake, the joins|90"
)

build_target() { # build target -> status
  cmake --build "build/$1" --target "$2" > "$LOGS/build-$2-$1.log" 2>&1
}
run_capped() { # seconds log command... : the command's status, 124 after the cap
  local cap="$1" log="$2"
  shift 2
  perl -e 'my $c = shift; my $pid = fork(); if ($pid == 0) { exec @ARGV or exit 127 }
           local $SIG{ALRM} = sub { kill "KILL", $pid; waitpid($pid, 0); exit 124 }; alarm $c;
           waitpid($pid, 0); exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$cap" "$@" > "$log" 2>&1
}
how() { # log -> how the run failed, or "nothing"
  local log="$1" what="" reports first
  reports=$(grep -c 'WARNING: ThreadSanitizer' "$log")
  [ "$reports" -gt 0 ] && what="ThreadSanitizer, $reports reports"
  if grep -q 'PM watchdog: no progress' "$log"; then
    what="${what:+$what; }the watchdog ($(grep -m1 -o 'no progress for [0-9]* s in [^,]*' "$log"))"
  fi
  first=$(grep -m1 -A1 'FAILED:' "$log" | tail -1 | sed -E 's/^ +//')
  # The first failed check's expansion, if Catch2 printed one (the block pool's checks: what the values were).
  expanded=$(awk '/FAILED:/ { f = 1; next } f && /with expansion:/ { getline; sub(/^ +/, ""); print; exit }
                  f && /^-+$/ { exit }' "$log")
  case "$first" in
    *leg_a*) what="${what:+$what; }Leg A (the serial twin's bits: $first)" ;;
    *straggler_units*) what="${what:+$what; }a straggler's unit ($first)" ;;
    *torn_accepted* | *rejected* | *t.torn*) what="${what:+$what; }torn reads accepted ($first)" ;;
    "") ;;
    *) what="${what:+$what; }$first${expanded:+, which was $expanded}" ;;
  esac
  echo "${what:-nothing}"
}

declare -a TABLE=()
status=0
TABLE+=("| mutant | form | how caught | P | policy | build | result |")
TABLE+=("| --- | --- | --- | --- | --- | --- | --- |")
for b in dev tsan; do # the controls: the real headers' checks pass
  for t in test_mutants test_executor test_block_pool; do
    if ! build_target "$b" "$t"; then
      echo "control $t ($b): build failed ($LOGS/build-$t-$b.log)"; status=1; continue
    fi
    spec=""
    [ "$t" = test_executor ] && spec="[slots]"
    [ "$t" = test_block_pool ] && spec="[W1],[W2],[W3],[W4],[W5],[W6]" # the cases the W mutants must fail
    log="$LOGS/control-$t-$b.log"
    TSAN_OPTIONS="abort_on_error=0" run_capped 1800 "$log" "build/$b/tests/cpp/$t" $spec
    rc=$?
    n=$(grep -c 'WARNING: ThreadSanitizer' "$log")
    if [ $rc -eq 0 ] && [ "$n" -eq 0 ]; then
      echo "control $t ($b): passed ($(grep -m1 -oE 'All tests passed[^)]*\)' "$log"))"
    else
      echo "control $t ($b): FAILED, status $rc, $n TSan reports ($log)"; status=1
    fi
  done
done
for row in "${ROWS[@]}"; do
  IFS='|' read -r name build spec p policy form watch <<< "$row"
  target="mutant_$name"
  log="$LOGS/$name-$build.log"
  if ! build_target "$build" "$target"; then
    result="BUILD FAILED"; caught="($LOGS/build-$target-$build.log)"; status=1
  else
    start=$(date +%s)
    PM_P3_WATCHDOG_S="${watch:-$WATCH}" TSAN_OPTIONS="abort_on_error=0" ASAN_OPTIONS="abort_on_error=0" \
      run_capped 1800 "$log" "build/$build/tests/cpp/$target" "$spec"
    rc=$?
    secs=$(($(date +%s) - start))
    caught=$(how "$log")
    if [ $rc -ne 0 ] && [ "$caught" != nothing ]; then
      result="caught (status $rc, ${secs} s)"
    elif [ $rc -ne 0 ]; then
      result="failed with status $rc, unclassified (${secs} s)"; status=1
    else
      result="SURVIVED (${secs} s)"; status=1
    fi
  fi
  echo "$name ($build): $result: $caught"
  TABLE+=("| $name | $form | $caught | $p | $policy | $build | $result |")
done
printf '%s\n' "${TABLE[@]}"
if [ -n "$OUT" ]; then printf '%s\n' "${TABLE[@]}" > "$OUT"; fi
exit $status
