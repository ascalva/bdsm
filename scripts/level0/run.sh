#!/usr/bin/env bash
# Level 0 (ADR-0003 2.1): check that the working tree computes the same bits as a base commit.
#
#   scripts/level0/run.sh BASE WORKDIR [-j N]
#
# First, kernel_digest.patch must be make_patch.py's for the working tree's call sites
# (make_patch.py --check: applied with no fuzz it gives the files make_patch.py gives); if not, the
# run stops: regenerate it (make_patch.py) after a change to a hooked call site, rather than let
# a stale patch hook another line. Then, for the base commit and for the working tree (tracked
# and untracked files, without build trees), each copied into WORKDIR:
#   1. its digest patch applied: the first of kernel_digest.patch (the working tree's call sites),
#      the patch make_patch.py makes for that tree (the block layout's call sites, P5b on, as an
#      older tree writes them) and kernel_digest.contiguous.patch (the contiguous columns' call
#      sites, e1d1bd1 and before) that applies with no fuzz. Each adds the same digest hook
#      (kernel_digest.hpp) at the string kernels' call sites in StringLayout and ModalBank and at
#      ModalBank's generic passes (a board's), hashing the same values in the same order (q, v and
#      dv mode by mode; of a layout segment its modes, and whether its padding is inert, so that
#      trees that pad segments to different lengths compare), so the two trees' digests compare
#      whichever patch each took. Then the test suite
#      built with -DBDSM_KERNEL_DIGEST=1 in the double default and in the float configuration
#      (BDSM_FLOAT), and every ctest test run in its own process (those ctest runs alone, RUN_SERIAL,
#      alone after the others): digests.py ctest records each test's exit status and the digest of
#      every string-kernel pass it made;
#   2. Leg B's scene digest (scene_digest.cpp, P3.1) built without the hook against each tree's
#      core (CMakeLists.txt here), from the working tree's sources and T21's scene library
#      (tests/cpp/t21) for both, so it is compiled unchanged against both trees: every scene of the
#      library stepped serially in double and in float, IEEE and flush-to-zero, audited on odd
#      samples, every value the public accessors show hashed after every sample (digests.py
#      scenes), and the doubles an assembly hands process()'s observer (its outputs before their
#      cast) as a digest of their own, where the tree's process() takes one (P3.3 on): compared
#      where both trees' records carry it, listed where one does; where the trees differ,
#      digests.py localize names the first value that differs;
#   3. bdsmcore built without the hook (uv sync, each tree its own environment) and every reference
#      scene rendered in double and in float, the MIDI scenes with tests/python/data's T19 files:
#      digests.py render records the SHA-256 of each output and telemetry array;
#   4. every pair compared (digests.py compare); the base is run twice for the test digests and the
#      scene digests, so a test or scene whose digest is not deterministic shows as such rather
#      than as a difference, and fails the run. A test whose work depends on thread timing (ctest's
#      timing-dependent label, from its Catch2 tag) is compared by its exit status alone, in both
#      comparisons: its digest is not the build's but the run's. The base's two runs take the
#      marks from the working tree's records (--timing-from), so that a base from before the label
#      compares so too. A test ctest expects to fail (WILL_FAIL) is compared as failed or passed.
# Exits non-zero if any digest differs (the base's two runs included), any test fails in one tree
# and not in the other, a test the working tree adds fails, a scene run fails, or a test or scene of
# the base is missing from the working tree (the tests the working tree adds are listed: digests.py
# compare --allow-added; the scene digest runs one library in both trees, so no scene is added).
# The test digests compare a NaN as a NaN: tests whose
# NaN bits alone differ (a NaN's sign or payload, which no source form pins) are listed and counted
# apart; digests.py compare --nan-bits on the outputs holds every bit (docs/PROGRESS.md, P5a,
# question 2). Every comparison also lists and counts the tests and renders whose zero signs alone
# differ (every value equal, a zero as +0); they fail, as at Level 0, unless LEVEL0_ZERO_SIGNS=1
# (a Level-1 step of signed zeros, docs/PROGRESS.md, P5b), which lets them pass.
#
# Environment: FETCHCONTENT_SOURCE_DIR_CATCH2 (pre-fetched Catch2 sources, for offline builds);
# LEVEL0_BUILD_TYPE (the tests' CMAKE_BUILD_TYPE, RelWithDebInfo by default: Release for -O3);
# LEVEL0_CMAKE_ARGS (more configure arguments, split at spaces: CMAKE_CXX_COMPILER for another
# compiler); LEVEL0_RENDERS=0 (no bdsmcore or renders: for builds other than the reference's);
# LEVEL0_TESTS=0 (no test digests: the scene digests and renders alone, no patch applied, so that a
# base older than both patches' call sites compares too); LEVEL0_SCENES=0 (no scene digests);
# LEVEL0_SCENE_LENGTH (the scenes' length: quick, the default, tsan or full);
# LEVEL0_ZERO_SIGNS=1 (the comparisons with --zero-signs).
set -uo pipefail

if [ $# -lt 2 ]; then
  awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"
  exit 2
fi
BASE="$1"
WORK="$2"
shift 2
JOBS=6
if [ "${1:-}" = "-j" ] && [ -n "${2:-}" ]; then JOBS="$2"; fi

REPO="$(cd "$(dirname "$0")/../.." && pwd)"
SCRIPTS="$REPO/scripts/level0"
mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"
CFG=()
if [ -n "${FETCHCONTENT_SOURCE_DIR_CATCH2:-}" ]; then
  CFG+=("-DFETCHCONTENT_SOURCE_DIR_CATCH2=$FETCHCONTENT_SOURCE_DIR_CATCH2")
fi
BUILD_TYPE="${LEVEL0_BUILD_TYPE:-RelWithDebInfo}"
for a in ${LEVEL0_CMAKE_ARGS:-}; do CFG+=("-D$a"); done
CMP=()
if [ "${LEVEL0_ZERO_SIGNS:-0}" = 1 ]; then CMP+=(--zero-signs); fi

echo "=== the digest patch against the working tree's call sites"
python3 "$SCRIPTS/make_patch.py" --check --tree "$REPO" || exit 1
echo "=== trees: $BASE and the working tree of $REPO, in $WORK"
rm -rf "$WORK/base" "$WORK/work"
mkdir -p "$WORK/base" "$WORK/work" "$WORK/out"
git -C "$REPO" archive "$BASE" | tar -x -C "$WORK/base" || exit 1
(cd "$REPO" && git ls-files -co --exclude-standard -z | rsync -a --from0 --files-from=- ./ "$WORK/work/") || exit 1
cp -R "$WORK/base" "$WORK/base-render"
cp -R "$WORK/work" "$WORK/work-render"
# The hooks are for the test digests alone: without those, a base that neither patch fits will do too.
if [ "${LEVEL0_TESTS:-1}" = 1 ]; then
  for t in base work; do
    applied=""
    python3 "$SCRIPTS/make_patch.py" --tree "$WORK/$t" --out "$WORK/$t.patch" > /dev/null 2>&1 || : > "$WORK/$t.patch"
    for p in "$SCRIPTS/kernel_digest.patch" "$WORK/$t.patch" "$SCRIPTS/kernel_digest.contiguous.patch"; do
      [ -s "$p" ] || continue
      if patch -s -p1 -F0 --dry-run -d "$WORK/$t" < "$p" > /dev/null 2>&1; then
        patch -s -p1 -F0 -d "$WORK/$t" < "$p" || exit 1
        applied="$p"
        break
      fi
    done
    [ -n "$applied" ] || { echo "no digest patch applies to $t (LEVEL0_TESTS=0 needs none)"; exit 1; }
    echo "=== $t: $(basename "$applied")"
  done
fi

status=0
if [ "${LEVEL0_TESTS:-1}" = 1 ]; then
  for t in base work; do
    for c in double float; do
      fl=OFF
      [ "$c" = float ] && fl=ON
      b="$WORK/build-$t-$c"
      echo "=== build $t ($c)"
      cmake -S "$WORK/$t" -B "$b" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DBDSM_BUILD_TESTS=ON -DBDSM_BUILD_BENCH=OFF \
        -DBDSM_FLOAT=$fl -DCMAKE_CXX_FLAGS=-DBDSM_KERNEL_DIGEST=1 ${CFG[@]+"${CFG[@]}"} > "$WORK/out/config-$t-$c.log" 2>&1 &&
        cmake --build "$b" -j "$JOBS" > "$WORK/out/build-$t-$c.log" 2>&1 || { echo "build failed: $WORK/out/build-$t-$c.log"; exit 1; }
      python3 "$SCRIPTS/digests.py" ctest --build "$b" --out "$WORK/out/ctest-$t-$c.json" -j "$JOBS" ||
        { echo "digests.py ctest failed: $b"; exit 1; }
    done
  done
  for c in double float; do
    python3 "$SCRIPTS/digests.py" ctest --build "$WORK/build-base-$c" --out "$WORK/out/ctest-base2-$c.json" -j "$JOBS" ||
      { echo "digests.py ctest failed: $WORK/build-base-$c"; exit 1; }
    echo "=== tests, $c: base against itself (determinism)"
    python3 "$SCRIPTS/digests.py" compare "$WORK/out/ctest-base-$c.json" "$WORK/out/ctest-base2-$c.json" \
      --timing-from "$WORK/out/ctest-work-$c.json" || status=1
    echo "=== tests, $c: base against the working tree"
    python3 "$SCRIPTS/digests.py" compare --allow-added ${CMP[@]+"${CMP[@]}"} "$WORK/out/ctest-base-$c.json" "$WORK/out/ctest-work-$c.json" || status=1
  done
else
  echo "=== test digests: skipped (LEVEL0_TESTS=0)"
fi

if [ "${LEVEL0_SCENES:-1}" = 1 ]; then
  LENGTH="${LEVEL0_SCENE_LENGTH:-quick}"
  for t in base work; do
    b="$WORK/build-scenes-$t"
    echo "=== scene digest: built against $t"
    cmake -S "$SCRIPTS" -B "$b" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DLEVEL0_TREE="$WORK/$t-render" \
      -DLEVEL0_LIBRARY="$WORK/work-render/tests/cpp" ${CFG[@]+"${CFG[@]}"} > "$WORK/out/config-scenes-$t.log" 2>&1 &&
      cmake --build "$b" --target scene_digest -j "$JOBS" > "$WORK/out/build-scenes-$t.log" 2>&1 ||
      { echo "scene digest build failed: $WORK/out/build-scenes-$t.log"; exit 1; }
  done
  for r in base base2 work; do
    t="${r%2}"
    python3 "$SCRIPTS/digests.py" scenes --binary "$WORK/build-scenes-$t/scene_digest" --length "$LENGTH" \
      --out "$WORK/out/scenes-$r.json" -j "$JOBS" > "$WORK/out/scenes-$r.log" 2>&1 ||
      { echo "scene runs failed ($r): $WORK/out/scenes-$r.log"; status=1; }
    tail -1 "$WORK/out/scenes-$r.log"
  done
  echo "=== scenes ($LENGTH): base against itself (determinism)"
  python3 "$SCRIPTS/digests.py" compare "$WORK/out/scenes-base.json" "$WORK/out/scenes-base2.json" || status=1
  echo "=== scenes ($LENGTH): base against the working tree"
  if ! python3 "$SCRIPTS/digests.py" compare ${CMP[@]+"${CMP[@]}"} "$WORK/out/scenes-base.json" "$WORK/out/scenes-work.json"; then
    status=1
    python3 "$SCRIPTS/digests.py" localize "$WORK/out/scenes-base.json" "$WORK/out/scenes-work.json" \
      --a-binary "$WORK/build-scenes-base/scene_digest" --b-binary "$WORK/build-scenes-work/scene_digest"
  fi
else
  echo "=== scene digests: skipped (LEVEL0_SCENES=0)"
fi

if [ "${LEVEL0_RENDERS:-1}" = 0 ]; then
  echo "=== renders: skipped (LEVEL0_RENDERS=0)"
  exit $status
fi
MIDI=(--midi "$REPO/tests/python/data/t19_typical.mid" --midi "$REPO/tests/python/data/t19_dense.mid")
for t in base work; do
  echo "=== bdsmcore and renders: $t"
  (cd "$WORK/$t-render" && uv sync > "$WORK/out/uv-$t.log" 2>&1 &&
    uv run --no-sync python "$SCRIPTS/digests.py" render --scenes "$REPO/scenes" "${MIDI[@]}" \
      --out "$WORK/out/render-$t.json" > "$WORK/out/render-$t.log" 2>&1) || { echo "render failed: $WORK/out/render-$t.log"; status=1; }
done
echo "=== renders: base against the working tree"
python3 "$SCRIPTS/digests.py" compare ${CMP[@]+"${CMP[@]}"} "$WORK/out/render-base.json" "$WORK/out/render-work.json" || status=1
exit $status
