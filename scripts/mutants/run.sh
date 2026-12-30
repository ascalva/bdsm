#!/usr/bin/env bash
# The mutants' table: the protocol's (the P3 plan, P3.2 to P3.5; local, per adversarial round) and the
# block pool's (the P6 plan, P6.1; local). Each mutant is a patch in this directory, applied at build time to
# a copy of the header it changes (apply_patch.py: no offset, no fuzz), first on the include path of
# mutant_NAME, or of the core's source it changes, compiled into mutant_NAME in place of the core's own:
# - the protocol's, M, change a core header and are built from tests/cpp/test_mutants.cpp (M6b:
#   test_executor.cpp; P3.3's to P3.5's: t21/test_t21_mutants.cpp; P2's, M25a to M26, of the live set:
#   test_live_set.cpp; the quiet keys', M27a to M28: test_quiet_keys.cpp; both of one thread). Each must fail the checks named for it,
#   run under SpinWait or the hooked spin policy (never ParkWait), in a plain build (Leg A: the serial
#   twin's bits; the watchdog) and under ThreadSanitizer. Five of them run again on real clusters, several in
#   one job (P3.5; t21/test_t21_joint_mutants.cpp: the rows NAME_joint, the same patches in binaries of
#   their own, mutant_NAME_joint). Two of them, M18 and M19, change code that both of Leg A's sides call:
#   they run again against the frozen reference (P1.2; t21/test_t21_frozen.cpp: the rows NAME_frozen, their
#   binaries mutant_NAME_frozen), where the other side has not changed. Those that change who may run a unit,
#   or when, run once more in chosen orders (P1.4; test_turns.cpp and t21/test_t21_turns.cpp under the turns
#   pool: the rows NAME_turns), where no two threads run at once: caught on one core and at the same place
#   every time, by wrong bits or by the pool's report that nobody can go on. (M22a is not among them: only
#   the claim order of its own cases shows it.) P3.2's run once more under TimedSpin, the
#   real-time pool's policy (the P6 plan's P6.2; the tags with a "t"): caught there as under SpinWait, they
#   are the evidence that its timing adds no edge. M22a's serial half and M6b run no such policy. A row
#   marked "pass" is a control the mutant must pass: M1, M2 and M10 at P = 1, M3 with an IEEE caller, and
#   M18 and M19 in Leg A, for that reason; Leg B sees them too (scripts/level0/run.sh with the patch applied
#   to a copy of the tree). A T21 run that fails names its first difference (its "[t21-mut]", "[t21-turns]" or
#   "[t21-frozen]" report line), which the table keeps;
# - the block pool's, W, change pools/include/bdsm/pools/block_pool.hpp and are built from
#   tests/cpp/test_block_pool.cpp. Each must fail the case tagged with its number ([W1] .. [W6], and [W20]
#   and [W21] of the rests' order), which runs both pools (BlockPool<SpinWait> and OfflinePool's
#   ParkWait<UnitCount>), in a plain build; W1 and W2, the fence pairing that ThreadSanitizer does not
#   model, under ThreadSanitizer too. The real-time
#   pool's (P6.2): W9 of block_pool.hpp, W10, W10b of pools/include/bdsm/pools/thread_class.hpp and W18 and
#   W19 of timed_spin.hpp beside it, built from tests/cpp/test_realtime_pool.cpp, each failing its tagged
#   case ([W9], [W10], [W18], [W19]) in a plain build. The
#   workgroups' (P6.3, macOS only): W11 and W16 of pools/workgroups/include/bdsm/pools/work_interval.hpp and
#   W12 and W15 of workgroup_ring.hpp beside it, built from tests/cpp/test_workgroups.cpp, each failing its
#   tagged cases on the pretend libdispatch. The engine facade's and the stub piano's job's (P6.4), of the
#   core's sources: W13 of core/src/engine/stub_piano.cpp and W14 of core/src/engine/engine.cpp, built from
#   tests/cpp/test_engine_jobs.cpp, each failing its tagged cases on both pools or on the real-time one. The
#   plug-ins' pool's (P6.5): W17 of plugin/common/worker_pool.hpp, built from tests/cpp/test_worker_pool.cpp.
#   Not in this table: W7, a compile that must fail (ctest's
#   mutant_W7_compile, in every build); W8, the wake outside RealtimeOff, which only RealtimeSanitizer on
#   Linux sees (ctest's mutant_W8_wake in a Linux rtsan build, CI's rtsan job: an expected failure, as
#   M6a's); and W15's second half, the free itself on real workgroups (ctest's mutant_W15_free in a macOS
#   rtsan build, CI's macos-pools job).
# Neither the core nor the pools carry a mutant switch. The real headers' checks must pass in both builds
# (the controls).
#
#   scripts/mutants/run.sh [-o FILE] [-w SECONDS]
#     -o FILE     also write the table (Markdown) to FILE
#     -w SECONDS  the watchdog's timeout in the mutants' runs (BDSM_P3_WATCHDOG_S; default 10), unless a
#                 row names its own: W5's, W6's and W2's under TSan, whose catch is a limit of the case's
#                 own (the G1 case's 10 s for a worker's arrival, the fork child's 30 s, D6b's 2 s join
#                 bound, 10 s under TSan), which the watchdog must not pre-empt
#
# Build trees: build/dev (the dev preset) and build/tsan (the tsan preset, Homebrew clang as
# scripts/ci_local.sh tsan configures it: LLVM_PREFIX, default /opt/homebrew/opt/llvm), each configured
# here if it is not yet. Logs, one per row: build/mutants/<mutant>-<build>-<test spec>.log. Exit 0 if
# every mutant was caught in every run and every control passed.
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
# ThreadSanitizer's options: no abort after a report (its exit status is 66 instead), and the tsan preset's
# option (CMakePresets.json: on macOS it must be told to watch memcpy, memmove and memset).
TSAN_OPTS="abort_on_error=0:ignore_interceptors_accesses=0"

[ -f build/dev/CMakeCache.txt ] || cmake --preset dev > "$LOGS/configure-dev.log" 2>&1 || { echo "dev: configure failed"; exit 1; }
[ -f build/tsan/CMakeCache.txt ] || CXX="$LLVM/bin/clang++" cmake --preset tsan > "$LOGS/configure-tsan.log" 2>&1 ||
  { echo "tsan: configure failed"; exit 1; }
for b in dev tsan; do # configured again: a tree configured before the mutants has no mutant targets
  cmake "build/$b" > "$LOGS/reconfigure-$b.log" 2>&1 || { echo "$b: configure failed"; exit 1; }
done

# mutant | build | test spec | P | policy | form [| expected (fail by default; pass: a control) [| the row's watchdog, s]]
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
  "M7_joint|dev|[M7]|2 to min(4, cores)|SpinWait; three and four clusters in one job|M7 on real clusters: claimed drivers, whole clusters, trailing outputs"
  "M7_joint|tsan|[M7]|2 to min(4, cores)|SpinWait; three and four clusters in one job|(the same)"
  "M8_joint|dev|[M8]|2 to min(4, cores)|SpinWait; three and four clusters in one job|M8 on real clusters"
  "M8_joint|tsan|[M8]|2 to min(4, cores)|SpinWait; three and four clusters in one job|(the same)"
  "M9_joint|dev|[M9]|2 to min(4, cores)|SpinWait; three and four clusters in one job|M9 on real clusters"
  "M9_joint|tsan|[M9]|2 to min(4, cores)|SpinWait; three and four clusters in one job|(the same)"
  "M22a_joint|dev|[M22a][serial]|1|SerialSync; the claim order's clusters, a further trailing unit of each listed first|M22a on real clusters"
  "M22a_joint|dev|[M22a][spin]|min(4, cores)|SpinWait; the same, every worker dropped|(the same)"
  "M22b_joint|dev|[M22b]|3|hooked spin; the claim order's clusters, free workers pass over the trailing units|M22b on real clusters"
  "M6a_turns|dev|[protocol]|2 to 8|turns: every order with few turns taken, then drawn ones|a claim without its generation (as M6a above)"
  "M7_turns|dev|[protocol]|2 to 8|turns|completion counts shared across clusters (as M7 above)"
  "M8_turns|dev|[protocol]|2 to 8|turns|a sub-block claim without its scope (as M8 above)"
  "M9_turns|dev|[protocol]|2 to 8|turns|run() returning before the sub-block units finish (as M9 above)"
  "M14_turns|dev|[protocol]|2 to 8|turns, workers staying away from some jobs|a barrier that counts participants (as M14 above)"
  "M22b_turns|dev|[protocol]|2 to 8|turns|a driver that claims another cluster's trailing unit while it waits (as M22b above)"
  "M1_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M1 below"
  "M2_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M2 below"
  "M3_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M3 below"
  "M4_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M4 below"
  "M10_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M10 below"
  "M20_turns|dev|[drawn]~[joint]|2 to 8|turns: T21's scenes in drawn orders|M20 below"
  "M5|tsan|[M5t]|2 to min(4, cores)|TimedSpin|a count stored relaxed (as M5 above)"
  "M6a|dev|[M6t]|2 to min(4, cores)|hooked TimedSpin; the straggler held at every job and worker|a claim without its generation (as M6a above)"
  "M6a|tsan|[M6t]|2 to min(4, cores)|hooked TimedSpin; the straggler held at every job and worker|(the same)"
  "M7|dev|[M7t]|2 to min(4, cores)|TimedSpin|completion counts shared across clusters (as M7 above)"
  "M7|tsan|[M7t]|2 to min(4, cores)|TimedSpin|(the same)"
  "M8|dev|[M8t]|2 to min(4, cores)|TimedSpin|a sub-block claim without its scope (as M8 above)"
  "M8|tsan|[M8t]|2 to min(4, cores)|TimedSpin|(the same)"
  "M9|dev|[M9t]|2 to min(4, cores)|TimedSpin|run() returning before the sub-block units finish (as M9 above)"
  "M9|tsan|[M9t]|2 to min(4, cores)|TimedSpin|(the same)"
  "M14|dev|[M14t]|min(4, cores)|TimedSpin; every worker dropped, then the caller first|a barrier that counts participants (as M14 above)"
  "M22a|dev|[M22at]|min(4, cores)|TimedSpin; every worker dropped|a trailing unit claimable before its driver (as M22a above)"
  "M22b|dev|[M22bt]|3|hooked TimedSpin; free workers pass over the trailing units|a driver that claims another cluster's trailing unit while it waits (as M22b above)"
  "M1|dev|[M1]|2 to min(4, cores)|SpinWait; LPT's maps|R0H summed in per-participant partials (the free phase's units the plan's pieces, each participant chaining its pieces into its own partial of the row, the partials added in participant order)"
  "M1|dev|[M1p1]|1|SerialSync; LPT's maps|(the same: one participant chains every piece of a row in string order)|pass"
  "M2|dev|[M2]|2 to min(4, cores)|SpinWait; LPT's maps; every job audited|the audited boundary terms (F5) folded in arrival order (the order the advance units ran their strings)"
  "M2|dev|[M2p1]|1|SerialSync; LPT's maps; every job audited|(the same: on typical_rows the units' order is string order)|pass"
  "M3|dev|[M3]|2 to min(4, cores)|SpinWait; the caller under flush-to-zero|workers without the caller's floating-point control (rule R9's copy removed)"
  "M3|dev|[M3ieee]|2 to min(4, cores)|SpinWait; an IEEE caller|(the same: with an IEEE caller the workers' own control is the caller's)|pass"
  "M4|tsan|[M4]|2 to min(4, cores)|SpinWait|a missing join: the driver's solve starts before the free phase's units are complete"
  "M4|dev|[M4delays]|2 to min(4, cores)|hooked spin; delays inside units|(the same)"
  "M11|tsan|[M11]|2 to min(4, cores)|SpinWait|a cluster scratch array (scratch_[0]) shared by two participants' units as the free phase's chain"
  "M11|dev|[M11]|2 to min(4, cores)|SpinWait|(the same)"
  "M12a|dev|[M12a]|1|SerialSync|the catch (after_tail) between X6 and the sub-stepped groups' commit"
  "M12b|dev|[M12b]|1|SerialSync|at_sample_begin after X0's host updates"
  "M13|dev|[M13]|1|SerialSync|a staged input added a sample late (one staged for a job's last sample dropped)"
  "M15|dev|[M15]|1, then 2 to min(4, cores)|SerialSync, then SpinWait|a plan-fixed split of a row's R0H chain (two halves of its pieces, added in order)"
  "M16|dev|[M16]|1, then 2 to min(4, cores)|SerialSync, then SpinWait|the audited boundary fold (F5) in reverse string order"
  "M18|dev|[M18]|1, then 2 to min(4, cores)|SerialSync, then SpinWait|boundary_audit's gross fmadd split into a rounded product and an add (code both paths call)|pass"
  "M19|dev|[M19]|1, then 2 to min(4, cores)|SerialSync, then SpinWait|string_reaction_step's fmadd onto the board's row effort split (code both paths call)|pass"
  "M18_frozen|dev|[scenes]|1|today's serial step beside the frozen one|M18, in today's step alone"
  "M19_frozen|dev|[scenes]|1|today's serial step beside the frozen one|M19, in today's step alone"
  "M10|dev|[M10]|2 to min(4, cores)|SpinWait; LPT's maps|a pass's runs folded into the host's free reactions in the order their units finished, not in key order"
  "M10|dev|[M10p1]|1|SerialSync; LPT's maps|(the same: one participant runs the groups in key order)|pass"
  "M17|dev|[M17]|1|SerialSync|a port's chain split: the board's port-range units sum two halves of the modes apart, then add them"
  "M20|tsan|[M20]|2 to min(4, cores)|SpinWait; plain jobs|a port-range unit started before its phase's mode-range count (no join after B4a)"
  "M20|dev|[M20delays]|2 to min(4, cores)|hooked spin; delays inside units; plain jobs|(the same)"
  "M21|dev|[M21]|1|SerialSync|the trailing output unit reads the live board (its drives and mode velocities), not its sample's capture"
  "M21|tsan|[M21threads]|2 to min(4, cores)|SpinWait|(the same)"
  "M23|dev|[M23]|1|SerialSync; flush-to-zero; plain jobs|a split string's port-range units skip its segment's padding (seen where every lane is -0)"
  "M23|dev|[M23threads]|2 to min(4, cores)|SpinWait; flush-to-zero; plain jobs|(the same)"
  "M24|dev|[M24]|1|SerialSync; plain jobs|a split string's fused apply takes the free increment from dv, stale after a precomputed free pass"
  "M24|dev|[M24threads]|2 to min(4, cores)|SpinWait; plain jobs|(the same)"
  "M25a|dev|[M25a]|1|the serial step, its live set on against off|an idle contact whose gap has passed its floor stays out of the step"
  "M25b|dev|[M25b]|1|the serial step, its live set on against off|an idle contact stays out though the rows have moved past its certificate, before the step or in it"
  "M25c|dev|[M25c]|1|the serial step, its live set on against off|an idle contact stays out of a solve whose forces move the rows past its certificate"
  "M26|dev|[M26]|1|the serial step, its live set on against off|an idle contact's compression frozen (the tail's d += dd left out)"
  "M27a|dev|[M27a]|1|the serial step, the predicate beside the certificate|a quiet key's certificate that forgets how its strings may grow"
  "M27b|dev|[M27b]|1|the serial step, one key beside its double|a quiet key's contact above its floor goes unseen"
  "M28|dev|[M28]|1|the serial step, one key beside its double|a quiet key's relation formed ahead stands over its damper's commit"
  "W1|dev|[W1]|3 (both workers held before they count themselves, then parked)|BlockPool<SpinWait> and OfflinePool, with hold points|begin_block's wake without the sleeper check (D6a)"
  "W1|tsan|[W1]|3 (both workers held before they count themselves, then parked)|BlockPool<SpinWait> and OfflinePool, with hold points|(the same)"
  "W2|dev|[W2]|2 (the worker held before it counts itself; the caller between its read and its store)|BlockPool<SpinWait> and OfflinePool, with hold points|the sleepers read before the word's store, the hold point between the two (D6b)"
  "W2|tsan|[W2]|2 (the worker held before it counts itself; the caller between its read and its store)|BlockPool<SpinWait> and OfflinePool, with hold points|(the same)||30"
  "W3a|dev|[W3]|3 (worker 1 held at its first claim)|BlockPool<ParkWait<StragglerHooks>>|quiesce() raises no floor"
  "W3b|dev|[W3]|3 (worker 1 held at its first claim)|BlockPool<ParkWait<StragglerHooks>>|take() reads no floor"
  "W4|dev|[W4]|min(4, cores), 3 s back to back|BlockPool<SpinWait> and OfflinePool|no rest: a worker that finds the next block open always joins it"
  "W20|dev|[W20]|min(4, cores), 3 at least, back to back|BlockPool<SpinWait> and OfflinePool|every worker whose rest is due rests at once, not one after the other"
  "W21|dev|[W21]|min(4, cores), 3 at least, long blocks back to back|BlockPool<SpinWait> and OfflinePool|a worker waits for a block of its own to rest in, however long"
  "W5|dev|[W5]|every cap, up to min(8, cores) (spin) and 8 (offline)|BlockPool<SpinWait> and OfflinePool|a cap one smaller published than run() was given (G1)||30"
  "W6a|dev|[W6]|min(4, cores) (spin) and 4 (offline), three forks each|BlockPool<SpinWait> and OfflinePool|a dead pool's quiesce() waits for its workers||90"
  "W6b|dev|[W6]|min(4, cores) (spin) and 4 (offline), three forks each|BlockPool<SpinWait> and OfflinePool|a dead pool's stop() runs a live one's: the word moved, a wake, the joins||90"
  "W9|dev|[W9]|min(4, cores), 3 at least (one worker's class calls made to fail)|RealtimePool<TimedSpin, TestHolds>|a worker whose class call failed still admitted (every running worker, once not pending)"
  "W10|dev|[W10]|none (the clamp, pure; macOS: declarations on fresh threads)|the clamp; time constraints|the clamp without its 50 ms ceiling on the computation"
  "W10b|dev|[W10]|none (the clamp, pure; macOS: declarations on fresh threads)|the clamp; time constraints|the clamp without its 50 us floor (the constraint's and the computation's)"
  "W13|dev|[W13]|1 to min(8, cores) (spin) and 1 to 8 (offline), a new count before every block|RealtimePool<TimedSpin> and OfflinePool|the stub piano's units mixed in the order they finished, not in key order"
  "W14|dev|[W14]|2, then min(4, cores), every worker parked before each block|RealtimePool<TimedSpin>|the facade leaves the executor's block open (no end_block)"
  "W18|dev|[W18]|min(4, cores), 3 at least (one worker held in a unit, the others waiting for it)|RealtimePool<TimedSpin>|a worker's wait without its end: no block is ever too old for a real-time worker to spin on in it"
  "W19|dev|[W19]|none (one wait on one thread), then min(4, cores), 3 at least, and min(3, cores) (one worker held in a unit)|TimedSpin; RealtimePool<TimedSpin>|nobody has any patience: whoever waits in vain for work does so until the block is too old"
  "W17|dev|[W17]|2|both pools, behind a plug-in instance's WorkerPool|a prepare taken for one on the render thread because its thread called the last block, whatever that thread's class"
)
if [ "$(uname -s)" = Darwin ]; then # the workgroups are macOS's
  ROWS+=(
    "W11|dev|[W11]|min(4, cores) (every set of failing joins)|RealtimePool<TimedSpin>, its workgroups on fakes|a failed join taken for one that worked: the driver chosen without checking its join"
    "W12|dev|[W12]|1 worker stepped, then min(4, cores)|the ring stepped; RealtimePool<TimedSpin>, on fakes|a slot reclaimed while a worker is in it"
    "W15|dev|[W15]|none (the ring stepped on one thread)|the ring stepped, on fakes|the workgroup a delivery replaces released in push(), on the audio thread"
    "W16|dev|[W16]|2|RealtimePool<TimedSpin>, its workgroups on fakes, their clock 10 s behind the counter|the interval's start stamped with counter_now()"
  )
fi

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
  local log="$1" what="" reports first t21 expanded
  reports=$(grep -c 'WARNING: ThreadSanitizer' "$log")
  [ "$reports" -gt 0 ] && what="ThreadSanitizer, $reports reports"
  local stuck='^turns: (nobody can go on|a job goes round)' # the turns pool ended the program (turns.hpp)
  if grep -qE "$stuck" "$log"; then
    what="${what:+$what; }$(grep -m1 -E "$stuck" "$log" | sed 's/^turns: /the turns pool: /')"
  fi
  if grep -q 'BDSM watchdog: no progress' "$log"; then
    what="${what:+$what; }the watchdog ($(grep -m1 -o 'no progress for [0-9]* s in [^,]*' "$log"))"
  fi
  first=$(grep -m1 -A1 'FAILED:' "$log" | tail -1 | sed -E 's/^ +//')
  # A T21 run's report names its first difference (scene, P, policy, then sample, quantity, index); a joint
  # run's first line, what its candidate saw, where it stopped by itself.
  t21=$(grep -m1 -E '^\[t21-(mut|turns|frozen)\].*FAILED' "$log")
  if [ -n "$t21" ]; then
    against="Leg A"
    case "$t21" in "[t21-frozen]"*) against="the frozen reference" ;; esac
    first="$against: $(echo "$t21" | sed -E \
      -e 's/^\[t21-[a-z]+\] scene=([^ ]+) .* P=([0-9]+) policy=([^ ]+) .*the first at (.*)$/\1, P = \2, \3: first difference at \4/' \
      -e 's/^\[t21-[a-z]+\] scene=([^ ]+) P=([0-9]+) policy=([^ ]+): FAILED; (.*)$/\1, P = \2, \3: \4/' | cut -c1-400)"
  fi
  # The first failed check's expansion, if Catch2 printed one (the block pool's checks: what the values were).
  expanded=$(awk '/FAILED:/ { f = 1; next } f && /with expansion:/ { getline; sub(/^ +/, ""); print; exit }
                  f && /^-+$/ { exit }' "$log")
  case "$first" in
    "Leg A: "* | "the frozen reference: "*) what="${what:+$what; }$first" ;;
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
TABLE+=("| mutant | form | expected | how caught | P | policy | build | result |")
TABLE+=("| --- | --- | --- | --- | --- | --- | --- | --- |")
CONTROLS=(test_mutants test_executor test_t21_mutants test_t21_joint_mutants test_t21_frozen test_turns
  test_t21_turns test_block_pool test_realtime_pool test_engine_jobs test_worker_pool)
[ "$(uname -s)" = Darwin ] && CONTROLS+=(test_workgroups)
for b in dev tsan; do # the controls: the real headers' checks pass
  for t in "${CONTROLS[@]}"; do
    [ "$t" = test_t21_frozen ] && [ "$b" = tsan ] && continue # no threads: not built there
    [ "$t" = test_t21_turns ] && [ "$b" = tsan ] && continue  # no two threads at once: nothing for it to see
    if ! build_target "$b" "$t"; then
      echo "control $t ($b): build failed ($LOGS/build-$t-$b.log)"; status=1; continue
    fi
    spec=""
    [ "$t" = test_executor ] && spec="[slots]"
    [ "$t" = test_block_pool ] && spec="[W1],[W2],[W3],[W4],[W5],[W6],[W20],[W21]" # the cases the W mutants must fail
    [ "$t" = test_realtime_pool ] && spec="[W8],[W9],[W10],[W18],[W19]"
    [ "$t" = test_engine_jobs ] && spec="[W13],[W14]"
    [ "$t" = test_worker_pool ] && spec="[W17]"
    [ "$t" = test_workgroups ] && spec="[W11],[W12],[W15],[W16]"
    log="$LOGS/control-$t-$b.log"
    TSAN_OPTIONS="$TSAN_OPTS" run_capped 1800 "$log" "build/$b/tests/cpp/$t" $spec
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
  IFS='|' read -r name build spec p policy form expect watch <<< "$row"
  expect="${expect:-fail}"
  target="mutant_$name"
  log="$LOGS/$name-$build-$(printf '%s' "$spec" | tr -cd 'A-Za-z0-9').log" # one log per row
  if ! build_target "$build" "$target"; then
    result="BUILD FAILED"; caught="($LOGS/build-$target-$build.log)"; status=1
  else
    start=$(date +%s)
    BDSM_P3_WATCHDOG_S="${watch:-$WATCH}" TSAN_OPTIONS="$TSAN_OPTS" ASAN_OPTIONS="abort_on_error=0" \
      run_capped 1800 "$log" "build/$build/tests/cpp/$target" "$spec" --order decl # so the first failure is the same
    rc=$?
    secs=$(($(date +%s) - start))
    caught=$(how "$log")
    if [ "$expect" = pass ]; then # a control: the mutant must pass this check
      if [ $rc -eq 0 ]; then
        result="passed, as expected (${secs} s)"; caught="nothing, as expected"
      else
        result="FAILED a check it must pass (status $rc, ${secs} s)"; status=1
      fi
    elif [ $rc -ne 0 ] && [ "$caught" != nothing ]; then
      result="caught (status $rc, ${secs} s)"
    elif [ $rc -ne 0 ]; then
      result="failed with status $rc, unclassified (${secs} s)"; status=1
    else
      result="SURVIVED (${secs} s)"; status=1
    fi
  fi
  echo "$name ($build): $result: $caught"
  TABLE+=("| $name | $form | $expect | $caught | $p | $policy | $build | $result |")
done
printf '%s\n' "${TABLE[@]}"
if [ -n "$OUT" ]; then printf '%s\n' "${TABLE[@]}" > "$OUT"; fi
exit $status
