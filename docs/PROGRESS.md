# Progress

Milestone entries: status, tests with their numbers, benchmarks, open questions, renders to
listen to. Newest first.

## M0 Scaffold — in progress

- Repo, CMake presets (`dev`, `release`, `double`, `asan`, `rtsan`, `macos-universal`,
  `embedded-m7`), GitHub Actions workflow, clang-format and clang-tidy configs, ruff.
- uv environment (Python 3.12), scikit-build-core + pybind11 module `pmcore`, Catch2,
  pytest and Google Benchmark wired.
- `pmrender scenes/silence.json --out artifacts/silence.wav` writes one second of stereo
  silence.
