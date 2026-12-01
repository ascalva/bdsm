# pm-engine

A modal physical-modeling engine for a prepared grand piano, drums and winds. Nothing is
sample playback: every sound is computed from physical parameters.

- Design and decisions: [docs/DESIGN.md](docs/DESIGN.md), [docs/adr/](docs/adr/)
- Status, test numbers and renders to listen to: [docs/PROGRESS.md](docs/PROGRESS.md)
- Working rules for Claude Code: [CLAUDE.md](CLAUDE.md)

## Build and test

```bash
cmake --preset dev && cmake --build --preset dev
ctest --preset dev
uv sync && uv run pytest
```

Other presets: `release`, `double` (double-precision audio path for energy audits),
`asan`, `rtsan` (needs upstream clang 20 or newer, for example
`CXX=/opt/homebrew/opt/llvm/bin/clang++`), `macos-universal`, `embedded-m7`
(needs `arm-none-eabi-gcc`).

## Render

```bash
uv run pmrender scenes/string_key_c4.json --out artifacts/c4.wav --telemetry artifacts/c4.npz
```

```bash
uv run pmrender scenes/string_key_c4_midi.json --midi notes.mid --out artifacts/c4_midi.wav --hq
```

Before M3 a scene plays one key: a string_key scene plays only its `assembly.note`, and
notes for other keys, from `--midi` or scripted, are dropped and reported on stderr.
`string_key_c4_midi.json` is the C4 key without scripted events, for MIDI renders; the
other `string_key_*` scenes strike their key at 10 ms, with or without `--midi`.

With `--midi` the render lasts at least to the last MIDI event plus the scene's `tail_s`
(`--duration` sets an exact length; events too close to the end to sound are reported on
stderr). Telemetry is sampled at the internal rate, 2x `--fs` with `--hq`; the `.npz`
stores that rate as `fs`.

`pmrender` exits with 2 for a usage error: a bad argument, an output it cannot write, a
scene or MIDI file that cannot be read or is not valid, or a scene value the engine
rejects (the message names the field). It exits with 1 when the render holds a NaN or inf
sample (the message gives the time of the first one). Either way no output file is created
or changed: outputs go to temporary files that are moved into place only once all of them
are written. An output that is a symbolic link is followed (the link stays), and
`--out /dev/null` keeps only the telemetry or spectrogram.

```bash
uv run python -m pmtools.render.reference --out artifacts/reference
```

renders the reference scenes, as CI does. An installed wheel has no `scenes/` beside it:
add `--scenes` with the repository's `scenes/` directory.

```bash
uv run python -m pmtools.render.ladders --out artifacts/m2
```

The last one writes the M2 listening set: velocity ladders on A0, C4 and C7, the
loudness-normalized C4 ladder, spectrograms and a feature table (see docs/PROGRESS.md).

## Layout

| Path | Contents |
| --- | --- |
| `core/` | dependency-free C++20 engine (`namespace pm`) |
| `bindings/python/` | pybind11 module `pmcore` |
| `tools/pmtools/` | Python tools: render, analysis, fem, impedance, calibrate |
| `scenes/` | reference JSON scenes; `scenes/schema/` holds a copy of the schema, whose source is `tools/pmtools/render/scene.schema.json` (it ships with the package) |
| `tests/cpp`, `tests/python` | Catch2 and pytest suites |
| `bench/` | Google Benchmark |
| `artifacts/` | renders for listening (gitignored) |

## License

Copyright (C) 2026 the pm-engine contributors.

pm-engine is free software: you can redistribute it and/or modify it under the terms of the
GNU Affero General Public License as published by the Free Software Foundation, either
version 3 of the License, or (at your option) any later version (SPDX
`AGPL-3.0-or-later`). It is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE. See [LICENSE](LICENSE) for the full text.

The plugins will link JUCE 8, which they use under its AGPLv3 option.
