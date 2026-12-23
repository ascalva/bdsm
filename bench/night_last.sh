#!/bin/bash
# -- Bench / night_last: what the night of 2026-12-23 runs behind the parts of bench/night.sh ---------------
# OBJECT:    the last command of that one night (night.sh's PM_NIGHT_LAST), kept on its scratch branch and not
#            meant for main: P6.7's second program, who takes which unit of a job (measure_pools.sh claims);
#            the pools' own session (measure_pools.sh short); and one command more, if the night has room.
# INVARIANT: each runs after the one before has ended, whatever became of it; its files go into a folder of its
#            own; the exit status is 1 if any of them failed; the pools' session ends at PM_NIGHT_POOLS_UNTIL.
# ENFORCED:  review; a dry session goes through all of it in a few minutes.
# SEE:       bench/night.sh; scripts/measure_pools.sh.
#
#   PM_NIGHT_LAST=bench/night_last.sh bench/night.sh run DIR [--dry]
#
# Environment: PM_NIGHT_DRY=1, from night.sh in a dry session: a moment of each. PM_NIGHT_POOLS_UNTIL (HH:MM, on the
# morning of the night): the pools' session is stopped then, what it has not come to is named at the end of its log
# (measure_pools.sh, PM_MEASURE_UNTIL), and if the clock is past that time already it is left out: measure_pools.sh would
# take the time for the next day's. PM_NIGHT_THEN: the command more, a program that takes the file for its output first
# and then the rest of the words given here; it runs only if the clock then shows a time before PM_NIGHT_THEN_BEFORE
# (HH:MM, as above), and never in a dry session.
set -u
out=${1:?a folder for the files}
cd "$(dirname "$0")/.." || exit 1
session=short
[ "${PM_NIGHT_DRY:-0}" != 0 ] && session=dry
status=0
# ahead HH:MM: whether that time of the night's morning is still to come. On the evening before it is.
ahead() {
  local now
  now=$(date +%H%M)
  [ "$now" -ge 1200 ] || [ "$now" -lt "${1/:/}" ]
}

echo "$(date +%T) claims"
scripts/measure_pools.sh claims "$out/claims" || status=1
pools_until=${PM_NIGHT_POOLS_UNTIL:-}
[ $session = short ] || pools_until=
if [ -n "$pools_until" ] && ! ahead "$pools_until"; then
  echo "$(date +%T) no room for the pools' session: its end is at $pools_until"
else
  echo "$(date +%T) the pools' session, $session${pools_until:+, until $pools_until}"
  PM_NIGHT_DRY=0 PM_MEASURE_UNTIL=$pools_until scripts/measure_pools.sh $session "$out/pools" || status=1
fi
if [ -n "${PM_NIGHT_THEN:-}" ] && [ $session = short ]; then
  before=${PM_NIGHT_THEN_BEFORE:-06:00}
  if ahead "$before"; then
    echo "$(date +%T) $PM_NIGHT_THEN"
    read -r -a more <<< "$PM_NIGHT_THEN"
    "${more[0]}" "$out/then.txt" "${more[@]:1}" || status=1
  else
    echo "$(date +%T) no room for: $PM_NIGHT_THEN"
  fi
fi
echo "$(date +%T) done"
exit $status
