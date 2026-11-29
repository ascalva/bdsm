#!/usr/bin/env bash
# Run the CI jobs that a macOS dev machine can run, each in its own build tree.
#   scripts/ci_local.sh [job...]     jobs: apple gcc asan rtsan double universal embedded python
# Needs Homebrew llvm (asan/rtsan), gcc (gcc job), arm-none-eabi-gcc (embedded).
set -uo pipefail
cd "$(dirname "$0")/.."

LLVM="${LLVM_PREFIX:-/opt/homebrew/opt/llvm}"
GCC="${GCC_CXX:-g++-16}"
JOBS=("$@")
[ ${#JOBS[@]} -eq 0 ] && JOBS=(apple gcc asan rtsan double universal python)

declare -a SUMMARY=()
run() { # name, then a command string
  local name="$1"; shift
  echo "=== $name"
  if bash -c "$*" > "build/ci-$name.log" 2>&1; then
    SUMMARY+=("PASS $name")
  else
    SUMMARY+=("FAIL $name (see build/ci-$name.log)")
  fi
}
mkdir -p build

for job in "${JOBS[@]}"; do
  case "$job" in
    apple)
      run apple "cmake --preset dev -DPM_WERROR=ON && cmake --build --preset dev && ctest --preset dev" ;;
    gcc)
      run gcc "CXX=$GCC cmake --preset dev -B build/gcc -DPM_WERROR=ON -DPM_BUILD_BENCH=OFF && cmake --build build/gcc -j 8 && ctest --test-dir build/gcc -j 8 --output-on-failure -LE fuzz-full" ;;
    asan)
      run asan "CXX=$LLVM/bin/clang++ cmake --preset asan && cmake --build --preset asan && ctest --preset asan" ;;
    rtsan)
      run rtsan "CXX=$LLVM/bin/clang++ cmake --preset rtsan && cmake --build --preset rtsan && ctest --preset rtsan" ;;
    double)
      run double "cmake --preset double && cmake --build --preset double && ctest --preset double" ;;
    universal)
      # Build arm64+x86_64, then run the tests natively and under Rosetta.
      run universal "cmake --preset macos-universal -DPM_BUILD_BENCH=OFF && cmake --build --preset macos-universal && ctest --preset macos-universal && for t in build/macos-universal/tests/cpp/test_*; do if [ -f \"\$t\" ] && [ -x \"\$t\" ]; then arch -x86_64 \"\$t\" --reporter compact || exit 1; fi; done" ;;
    embedded)
      run embedded "cmake --preset embedded-m7 && cmake --build --preset embedded-m7" ;;
    python)
      run python "uv sync && uv run pytest -q -m 'not slow' && uv run ruff check tools tests/python bench && uv run ruff format --check tools tests/python bench && git ls-files '*.cpp' '*.hpp' | xargs uv run clang-format --dry-run --Werror" ;;
    *) echo "unknown job $job"; exit 2 ;;
  esac
done

printf '%s\n' "${SUMMARY[@]}"
! printf '%s\n' "${SUMMARY[@]}" | grep -q '^FAIL'
