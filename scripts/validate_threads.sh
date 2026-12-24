#!/usr/bin/env bash
# -- Scripts / The validators with the plug-in's threads on ------------------------------------------
# OBJECT:    runs pluginval (and, for an AU, auval) on PM Piano in its test mode, where every block is
#            opened for exactly N threads, and after each run checks that the threads were there.
# INVARIANT: a run counts only if the validator passed and scripts/check_pool_report.py found the
#            threads at work; every run is made, and those that failed are named at the end.
# ENFORCED:  test: tests/python/test_validate_threads.py (on a stand-in for the validators); run by CI's
#            `plugins` job (macOS, Linux) and `scripts/ci_local.sh plugins`.
# SEE:       plugin/common/thread_settings.hpp (the test mode and its environment variables);
#            scripts/check_pool_report.py (what "at work" means); scripts/pluginval.sh; ADR-0003 9.1.
#
#   scripts/validate_threads.sh REPORTS vst3 <bundle> [au <installed component>]
#
# Why. The rules that protect the audio thread let it play alone, with the same samples, whenever a
# worker is missing. So a plug-in whose threads never start passes every validator, and only its own
# report shows it (worker_pool.hpp). REPORTS is a folder for those reports and the validators' logs.
#
# A validator calls from an ordinary thread, so the offline pool is the one it would get, whose workers
# are ordinary too: 2 and 3 threads, all that a hosted macOS runner's 3 virtual cores can run at once. On
# macOS one more pass has the real-time pool, though its caller is no real-time thread: so the workers'
# class, their private workgroup and pluginval's prepares and releases meet once in CI.
#
# Every worker must have joined a quarter of the blocks at least. In CI's first runs they joined 59 to
# 99% of them, the least on macOS: a quarter leaves room for a busy runner, and finds a pool whose workers
# mostly stay away.
#
# Exit status: 0 if every run passed, 1 if one failed, 2 for a bad argument.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 2
[ $# -ge 3 ] || { sed -n 's/^#   \(scripts.*\)/usage: \1/p' "$0" >&2; exit 2; }
mkdir -p "$1" || exit 2
reports="$(cd "$1" && pwd)"
shift
[ $(($# % 2)) = 0 ] || { echo "validate_threads: a format and its plug-in come in pairs" >&2; exit 2; }
modes="offline:2 offline:3"
[ "$(uname -s)" = Darwin ] && modes="$modes realtime:2"
display=()  # expanded as ${display[@]+...} below: macOS's bash 3.2 calls an empty array unset
[ "$(uname -s)" = Linux ] && command -v xvfb-run > /dev/null && display=(xvfb-run -a)
failed=""

# One run: its name, the format JUCE reports, the mode, then the validator's command.
one() {
  local name=$1 format=$2 mode=$3 folder status=0
  shift 3
  folder="$reports/$name-${mode/:/-}"
  mkdir -p "$folder"
  rm -f "$folder"/*.jsonl  # an earlier run's lines would pass for this one's
  echo "== $name with $mode"
  PM_PIANO_TEST_POOL=$mode PM_PIANO_POOL_REPORT=$folder "$@" > "$folder/validator.log" 2>&1 || status=$?
  if [ $status != 0 ]; then
    echo "$name with $mode: the validator failed (status $status); the end of its log:"
    tail -60 "$folder/validator.log"
    failed="$failed $name-$mode"
  fi
  python3 scripts/check_pool_report.py "$folder" --expect "$format=$mode" --together 0.25 ||
    failed="$failed $name-$mode-threads"
}

while [ $# -ge 2 ]; do
  kind=$1 plugin=$2
  shift 2
  [ -e "$plugin" ] || { echo "validate_threads: no plug-in at '$plugin'" >&2; exit 2; }
  for mode in $modes; do
    case $kind in
      vst3) one pluginval-vst3 VST3 "$mode" ${display[@]+"${display[@]}"} scripts/pluginval.sh "$plugin" ;;
      au)
        one pluginval-au AU "$mode" scripts/pluginval.sh "$plugin"
        if [ "${mode%%:*}" = offline ]; then
          plist="$plugin/Contents/Info.plist"
          code() { plutil -extract "AudioComponents.0.$1" raw -o - "$plist"; }
          one auval AU "$mode" auval -v "$(code type)" "$(code subtype)" "$(code manufacturer)"
        fi ;;
      *) echo "validate_threads: '$kind' is neither vst3 nor au" >&2; exit 2 ;;
    esac
  done
done
if [ -n "$failed" ]; then
  echo "validate_threads: failed:$failed"
  exit 1
fi
echo "validate_threads: every run passed, with its threads"
