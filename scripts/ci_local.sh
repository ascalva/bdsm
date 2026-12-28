#!/usr/bin/env bash
# Run the CI jobs (.github/workflows/ci.yml) that a macOS dev machine can run, each in its
# own build tree, with the same presets and flags as the workflow:
#   scripts/ci_local.sh [-j N] [job...]
#   scripts/ci_local.sh -h | --help      (this text)
#   -j N, --jobs N: N parallel jobs for every build and ctest run (default 8, the presets')
#   jobs: lint apple gcc asan rtsan macos-pools tsan float release embedded python python-float
#         bench fuzz-full exit-matrix plugins plugins-rtsan mutants
#   default: lint apple gcc asan rtsan tsan float release python python-float
#   Every job name is checked before anything runs: an unknown one exits 2.
#
#   lint       lint: clang-format (pinned wheel), tests/reference against its commit, ruff, the docs that
#              must be there (scripts/docs_lint.py, against where the branch left origin/main), clang-tidy
#              (Homebrew LLVM, CI: 18)
#   apple      build-test dev entries (linux-clang, linux-gcc): dev preset, -Werror
#   gcc        build-test linux-gcc: dev preset with Homebrew gcc, -Werror
#   asan       sanitizers
#   rtsan      rtsan: Homebrew clang (CI: clang 20), -Werror (-Wfunction-effects); the job protocol's
#              block function at P = 1, 2 and 4 with SpinWait, the cluster's job path the same way on
#              T21's typical cut and wired key, and the pool's canary (a worker's allocation in a job
#              function must be reported); the block pool's cases (P6.1), the real-time pool's (P6.2:
#              a block function at P = 1, 2 and 4), the engine facade's with an instrument's jobs on
#              both pools (P6.4), a plug-in instance's threads without JUCE (P6.5) and, on macOS, the
#              workgroups' (P6.3), with mutant W15's report (a workgroup freed on the audio thread).
#              Mutant W8's is Linux's (CI)
#   macos-pools
#              macos-pools: the pools' header checks, the real-time pool's tests, its rules', the
#              platform parts', the workgroups', the engine's jobs' and a plug-in instance's
#              threads' (without JUCE) in the rtsan preset, Homebrew clang linked with its own
#              libc++, as CI's job does where Xcode's clang has no RealtimeSanitizer
#              (build/macos-pools). Not in the default list: rtsan runs the same tests
#   tsan       tsan: ThreadSanitizer, Homebrew clang (CI: clang 18), the tsan label only (the
#              threaded tests, the planted race as an expected failure, T4 with 300 scenes); the
#              job protocol's threaded checks (P3.2's mutants' under TimedSpin too), the block pool's
#              cases, the real-time pool's, the engine's jobs' and a plug-in instance's threads' at
#              P = 1-8 (BDSM_P3_MAX_P=8 unless set: the 8 performance cores; six at most where the
#              workers are real time, tests/cpp/run_guard.hpp; CI's 4-vCPU runner sets
#              4; OfflinePool's identity at P = 2 and 4), T21's Leg A in the test pool on the TSan
#              cuts at the same P, its joint scenes (several clusters in one job), T4's random scenes
#              and the sub-stepping configuration fuzz through jobs on threads, T21's real-time,
#              elastic and misuse checks, the misuse fuzzes with threads, the protocol's jobs in
#              chosen orders (the turns pool), the mutants' checks, and mutant M6a as an expected failure
#   float      float: the float configuration (float preset, BDSM_FLOAT); every other job builds
#              the default, double
#   release    build-test macos-arm64: the release preset, -Werror (Apple silicon only: no Intel
#              Mac runs this work, PROGRESS.md open question 27)
#   embedded   embedded-m7: the firmware ELFs, their sizes and each one's nm check (no pthread,
#              std::thread, atomic wait or 64-bit atomic symbol). Needs arm-none-eabi-gcc: from
#              ARM_GNU_BIN, else the path, else the newest Arm GNU Toolchain unpacked in ~/opt (Arm's
#              macOS archive, arm-gnu-toolchain-*-arm-none-eabi/bin); without one the job is
#              skipped and says so (SKIP in the summary)
#   python     python: uv sync, the sample-type check (double), pytest, reference renders
#   python-float
#              python-float: bdsmcore with BDSM_FLOAT in build/venv-float (built in
#              build/python-float), the sample-type check (float), then pytest -m 'not slow'
#   bench      bench: release benchmarks and the baseline comparison (report only)
#   fuzz-full  fuzz-full: the nightly's long tests, CI's seven jobs in one: T4 with 10 000 scenes and, on the
#              test pool's threads, 1000; the sub-stepping configuration fuzz with 20 000 sequences and, its
#              hosts in jobs on threads, 5000; T21's scenes at full length against the frozen reference with
#              2 seeds (T21_frozen_full_*); T21's Leg A at full length with 8 seeds (T21_leg_a_full_*,
#              its threaded cases in halves) and its joint scenes with one (T21_joint_full_*); the threaded
#              ones (*_full_pool*) alone, among them the pools' random lives at length (lives_full_pool_*,
#              about 10 minutes together) and jobs in more chosen orders (turns_full_pool,
#              T21_turns_full_pool_*); N of the others at once (the workflow's preset: 4)
#   exit-matrix
#              P3's exit (ADR-0003 9.1; the P3 plan, P3.6), in the dev build: every T21 scene's cut at every
#              P = 1-8, under every wait policy, under flush-to-zero and IEEE, in double and in float, each
#              test alone. Local only: it wants 8 cores of one speed
#   plugins    plugins (macOS entry): plugins preset with -Werror (fetches JUCE unless
#              FETCHCONTENT_SOURCE_DIR_JUCE is set), the plugin-layer tests, then pluginval
#              at strictness 8 on the VST3 (scripts/pluginval.sh: the pinned release, SHA-256
#              checked; its editor tests open windows), and again with the plug-in's threads on
#              (scripts/validate_threads.sh). No auval and no AU validation: both need the AU
#              installed in ~/Library, which this script never does (CI does)
#   plugins-rtsan
#              plugins-rtsan: the plugin-layer tests under RealtimeSanitizer, Homebrew clang
#              as C and C++ compiler, -Werror
#   mutants    the mutants' table (scripts/mutants/run.sh: P3.2's protocol mutants, under SpinWait and
#              TimedSpin and on real clusters, P3.3's to P3.5's, twelve of all these in chosen orders and
#              two against the frozen reference, the block pool's W1-W6, the real-time
#              pool's W9-W10b, W18 and W19, the engine facade's and its stub's W13 and W14, the plug-ins' pool's W17
#              and, on macOS, the workgroups' W11, W12, W15 and W16, each built from its patch and run
#              in build/dev and build/tsan; the table in build/mutants-table.md). Local only: CI runs
#              M6a's expected failure (tsan), W7's failed compile (every C++ job), W8's report (rtsan)
#              and W15's (macos-pools)
#
# The jobs that run the pool tests (apple, gcc, asan, rtsan, tsan, release) print the pool facts
# (build/<tree>/tests/cpp/bdsm_pool_facts, tests/cpp/pool_facts.cpp) into their logs after the build,
# as CI's pool jobs do; the facts never fail a job.
#
# Environment: LLVM_PREFIX (default /opt/homebrew/opt/llvm), GCC_CXX (default g++-16),
# ARM_GNU_BIN (the directory of arm-none-eabi-g++ for embedded; default as above),
# BDSM_CMAKE_ARGS (extra configure arguments for every CMake job), and
# FETCHCONTENT_SOURCE_DIR_CATCH2 / FETCHCONTENT_SOURCE_DIR_BENCHMARK /
# FETCHCONTENT_SOURCE_DIR_JUCE (pre-fetched sources, passed to every configure when set, for
# offline builds).
set -uo pipefail

usage() { # the header comment above, without its '#' marks
  awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"
}
known_job() {
  case "$1" in
    lint | apple | gcc | asan | rtsan | macos-pools | tsan | float | release | embedded | python | python-float | bench | fuzz-full | exit-matrix | plugins | plugins-rtsan | mutants) return 0 ;;
    *) return 1 ;;
  esac
}

# Arguments first, before the script changes directory or creates anything.
for arg in "$@"; do
  case "$arg" in
    -h | --help) usage; exit 0 ;;
  esac
done
JOBS=()
PAR=8
while [ $# -gt 0 ]; do
  case "$1" in
    -j | --jobs) PAR="${2:-}"; shift $(($# < 2 ? 1 : 2)) ;;
    -j*) PAR="${1#-j}"; shift ;;
    *) JOBS+=("$1"); shift ;;
  esac
  if ! [[ "$PAR" =~ ^[1-9][0-9]*$ ]]; then
    echo "-j needs a positive number of parallel jobs; nothing was run" >&2
    exit 2
  fi
done
[ ${#JOBS[@]} -eq 0 ] && JOBS=(lint apple gcc asan rtsan tsan float release python python-float)
for job in "${JOBS[@]}"; do
  if ! known_job "$job"; then
    echo "unknown job '$job' (scripts/ci_local.sh --help lists the jobs); nothing was run" >&2
    exit 2
  fi
done

cd "$(dirname "$0")/.." || exit 1

LLVM="${LLVM_PREFIX:-/opt/homebrew/opt/llvm}"
GCC="${GCC_CXX:-g++-16}"

CFG=""
for var in FETCHCONTENT_SOURCE_DIR_CATCH2 FETCHCONTENT_SOURCE_DIR_BENCHMARK FETCHCONTENT_SOURCE_DIR_JUCE; do
  if [ -n "${!var:-}" ]; then CFG+=" $(printf '%q' "-D$var=${!var}")"; fi
done
CFG+=" ${BDSM_CMAKE_ARGS:-}"

declare -a SUMMARY=()
run() { # name, then a command string; pipefail as in the workflow (shell: bash)
  local name="$1"; shift
  echo "=== $name"
  if bash -o pipefail -c "$*" > "build/ci-$name.log" 2>&1; then
    SUMMARY+=("PASS $name")
  else
    SUMMARY+=("FAIL $name (see build/ci-$name.log)")
  fi
}
mkdir -p build

for job in "${JOBS[@]}"; do
  case "$job" in
    lint)
      run lint "git ls-files '*.cpp' '*.hpp' ':!tests/reference' | xargs uv run --only-group dev clang-format --dry-run --Werror && python3 scripts/freeze_reference.py check --with-commit && uv run --only-group dev ruff check tools tests/python bench scripts && uv run --only-group dev ruff format --check tools tests/python bench scripts && python3 scripts/docs_lint.py --base \$(git merge-base HEAD origin/main) && CXX=$LLVM/bin/clang++ cmake --preset dev -B build/lint -DBDSM_BUILD_BENCH=OFF$CFG && $LLVM/bin/run-clang-tidy -clang-tidy-binary $LLVM/bin/clang-tidy -p build/lint -quiet \"^\$PWD/core/src/.*\" 'build/lint/core/bdsm_all_headers.cpp'" ;;
    apple)
      run apple "cmake --preset dev -DBDSM_WERROR=ON$CFG && cmake --build --preset dev -j $PAR && (build/dev/tests/cpp/bdsm_pool_facts || true) && ctest --preset dev -j $PAR" ;;
    gcc)
      run gcc "CXX=$GCC cmake --preset dev -B build/gcc -DBDSM_WERROR=ON$CFG && cmake --build build/gcc -j $PAR && (build/gcc/tests/cpp/bdsm_pool_facts || true) && ctest --test-dir build/gcc -j $PAR --output-on-failure --no-tests=error -LE 'fuzz-full|exit-matrix'" ;;
    asan)
      run asan "CXX=$LLVM/bin/clang++ cmake --preset asan$CFG && cmake --build --preset asan -j $PAR && (build/asan/tests/cpp/bdsm_pool_facts || true) && ctest --preset asan -j $PAR" ;;
    rtsan)
      run rtsan "CXX=$LLVM/bin/clang++ cmake --preset rtsan -DBDSM_WERROR=ON$CFG && cmake --build --preset rtsan -j $PAR && (build/rtsan/tests/cpp/bdsm_pool_facts || true) && ctest --preset rtsan -j $PAR" ;;
    macos-pools)
      run macos-pools "export LDFLAGS='-L$LLVM/lib/c++ -Wl,-rpath,$LLVM/lib/c++' && CXX=$LLVM/bin/clang++ cmake --preset rtsan -B build/macos-pools -DBDSM_WERROR=ON$CFG && cmake --build build/macos-pools -j $PAR --target bdsm_pools_header_check bdsm_pools_workgroups_header_check test_realtime_pool test_participation test_pool_platform test_workgroups test_engine_jobs test_worker_pool mutant_W15 bdsm_pool_facts && (build/macos-pools/tests/cpp/bdsm_pool_facts || true) && build/macos-pools/tests/cpp/test_pool_platform && build/macos-pools/tests/cpp/test_participation && build/macos-pools/tests/cpp/test_realtime_pool && build/macos-pools/tests/cpp/test_workgroups && build/macos-pools/tests/cpp/test_engine_jobs && build/macos-pools/tests/cpp/test_worker_pool && ctest --test-dir build/macos-pools --output-on-failure --no-tests=error -R '^mutant_W15_free\$'" ;;
    tsan)
      run tsan "export BDSM_P3_MAX_P=${BDSM_P3_MAX_P:-8} && CXX=$LLVM/bin/clang++ cmake --preset tsan -DBDSM_WERROR=ON$CFG && cmake --build --preset tsan -j $PAR && (build/tsan/tests/cpp/bdsm_pool_facts || true) && ctest --preset tsan -j $PAR" ;;
    float)
      run float "cmake --preset float$CFG && cmake --build --preset float -j $PAR && ctest --preset float -j $PAR" ;;
    release)
      run release "cmake --preset release -DBDSM_WERROR=ON$CFG && cmake --build --preset release -j $PAR && (build/release/tests/cpp/bdsm_pool_facts || true) && ctest --preset release -j $PAR" ;;
    embedded)
      ARM_BIN="${ARM_GNU_BIN:-}"
      if [ -z "$ARM_BIN" ] && ! command -v arm-none-eabi-g++ > /dev/null; then
        for d in "$HOME"/opt/arm-gnu-toolchain-*-arm-none-eabi/bin; do # the glob's last: the newest version
          if [ -x "$d/arm-none-eabi-g++" ]; then ARM_BIN="$d"; fi
        done
      fi
      if [ -n "$ARM_BIN" ] || command -v arm-none-eabi-g++ > /dev/null; then
        ARM_PATH=""
        if [ -n "$ARM_BIN" ]; then ARM_PATH="export PATH=$(printf '%q' "$ARM_BIN"):\$PATH && "; fi
        run embedded "${ARM_PATH}arm-none-eabi-g++ --version | head -1 && cmake --preset embedded-m7$CFG && cmake --build --preset embedded-m7 -j $PAR 2>&1 | tee build/embedded-size.txt"
      else
        echo "=== embedded"
        SUMMARY+=("SKIP embedded (no arm-none-eabi-g++ in ARM_GNU_BIN, on the path or in ~/opt: CI's embedded-m7 job builds it)")
      fi ;;
    python)
      run python "uv sync && uv run python -c \"import bdsmcore; t = bdsmcore.sample_type(); assert t == 'double', t; print('bdsmcore sample type:', t)\" && uv run pytest -q -m 'not slow' && uv run bdsmrender scenes/silence.json --out artifacts/silence.wav && uv run python -m bdsmtools.render.reference --out artifacts/reference" ;;
    python-float) # --no-sync after the build: a syncing 'uv run' reinstalls bdsm without BDSM_FLOAT
      run python-float "export UV_PROJECT_ENVIRONMENT=build/venv-float && uv sync -C cmake.define.BDSM_FLOAT=ON -C build-dir=build/python-float --reinstall-package bdsm && uv run --no-sync python -c \"import bdsmcore; t = bdsmcore.sample_type(); assert t == 'float', t; print('bdsmcore sample type:', t)\" && uv run --no-sync pytest -q -m 'not slow'" ;;
    bench)
      run bench "cmake --preset release -B build/bench -DBDSM_BUILD_TESTS=OFF$CFG && cmake --build build/bench --target bdsm_bench -j $PAR && ./build/bench/bench/bdsm_bench --benchmark_min_time=0.2s --benchmark_out=build/bench.json --benchmark_out_format=json && uv run --no-project python bench/compare.py bench/baseline.json build/bench.json --threshold 0.15" ;;
    fuzz-full)
      run fuzz-full "cmake --preset release -B build/fuzz-full -DBDSM_BUILD_BENCH=OFF$CFG && cmake --build build/fuzz-full -j $PAR && ctest --test-dir build/fuzz-full -C long -j $PAR --output-on-failure --no-tests=error -L fuzz-full" ;;
    exit-matrix)
      run exit-matrix "cmake --preset dev -DBDSM_WERROR=ON$CFG && cmake --build --preset dev -j $PAR --target test_t21 && ctest --preset exit-matrix" ;;
    plugins)
      run plugins "cmake --preset plugins -DBDSM_WERROR=ON$CFG && cmake --build --preset plugins --target plugin_layer -j $PAR && ctest --preset plugins -j $PAR && scripts/pluginval.sh 'build/plugins/plugin/piano/BdsmPiano_artefacts/RelWithDebInfo/VST3/BDSM Piano.vst3' --output-dir build/pluginval-logs && scripts/validate_threads.sh build/thread-reports vst3 'build/plugins/plugin/piano/BdsmPiano_artefacts/RelWithDebInfo/VST3/BDSM Piano.vst3'" ;;
    plugins-rtsan)
      run plugins-rtsan "CC=$LLVM/bin/clang CXX=$LLVM/bin/clang++ cmake --preset plugins-rtsan -DBDSM_WERROR=ON$CFG && cmake --build --preset plugins-rtsan --target plugin_layer -j $PAR && ctest --preset plugins-rtsan -j $PAR" ;;
    mutants)
      run mutants "LLVM_PREFIX=$LLVM scripts/mutants/run.sh -o build/mutants-table.md" ;;
    *) echo "unknown job $job"; exit 2 ;; # unreachable: known_job checked every name above
  esac
done

printf '%s\n' "${SUMMARY[@]}"
! printf '%s\n' "${SUMMARY[@]}" | grep -q '^FAIL'
