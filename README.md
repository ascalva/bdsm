# Bounded Dissipative Solver and Modeler (BDSM)

A physical-modeling engine for a prepared grand piano, drums and winds. Nothing is sample
playback: every sound is computed from physical parameters.

- **Bounded.** Energy comes in only through playing. The tests keep the books, and no step may
  add any beyond the solver's tolerance.
- **Dissipative.** What was struck gives its energy away, to friction and to the air, until it
  is still.
- **Solver.** Whatever touches is solved together, within the same sample: hammer, strings and
  soundboard, with no delay between them.
- **Modeler.** You give it strings, skins, plates and tubes, not recordings.

Where to read on:

- Design and decisions: [docs/DESIGN.md](docs/DESIGN.md), [docs/adr/](docs/adr/)
- Status, test numbers and renders to listen to: [docs/PROGRESS.md](docs/PROGRESS.md)
- The physics, the numerics, the parallel engine and the instruments, explained as a book:
  [docs/field-guide/field-guide.pdf](docs/field-guide/field-guide.pdf)
- Working rules for Claude Code: [CLAUDE.md](CLAUDE.md)

## Build and test

```bash
cmake --preset dev && cmake --build --preset dev
ctest --preset dev
uv sync && uv run pytest
```

The audio path computes in double. Other presets: `release`, `float` (the float
configuration, `BDSM_FLOAT`: float in the audio path, kept compiling and tested), `asan`,
`rtsan` (needs upstream clang 20 or newer, for example
`CXX=/opt/homebrew/opt/llvm/bin/clang++`), `tsan`, `embedded-m7`
(needs `arm-none-eabi-gcc`), and `plugins` and `plugins-rtsan` (below).

## Plugins

BDSM Piano builds as VST3, AU (macOS) and Standalone with JUCE 9.0.6, which CMake fetches
when it configures, pinned by SHA-256 (`cmake/BdsmDependencies.cmake`). Only the `plugins`
presets turn on `BDSM_BUILD_PLUGINS`; the core never includes JUCE.

```bash
cmake --preset plugins && cmake --build --preset plugins --target plugin_layer
ctest --preset plugins          # the plugin-layer tests (tests/plugin)
scripts/pluginval.sh "build/plugins/plugin/piano/BdsmPiano_artefacts/RelWithDebInfo/VST3/BDSM Piano.vst3"
```

- What it plays: the whole piano, 88 keys and three pedals, on one of three soundboards. On the
  simplified one, on an M2 Pro at 48 kHz, a dense performance takes a fifth of the time there is
  on four threads, and half of it in the worst block; on one thread it takes half, and nearly all
  in the worst (`docs/adr/0017-the-live-piano.md`).
  `-DBDSM_PIANO_ENGINE=stub` builds the plugin with a quiet sine per key instead, to look at
  MIDI, parameters and threads alone.
- Which piano it is, is a parameter of the plugin, `Piano`, saved with the project: a grand of
  211 cm, which every new project has, or a concert grand of 274 cm, with longer strings and a
  soundboard of its own. On the simplified soundboard it needs nothing more. On the two others
  (below) it needs its own tables and its own microphones' files, which may lie in the same folders
  as the other piano's; where its live board's table is missing the smaller grand plays on.
  Changing the piano goes as changing the soundboard does, and the microphones go to the same
  places at the other piano.
- The soundboard is a parameter of the plugin, `Soundboard`, saved with the project. The last two
  are one computed board, in tables that `tools/bdsmtools` makes and the repository doesn't hold:

  | `Soundboard` | what sounds | what it needs |
  | --- | --- | --- |
  | `Simplified`, in a new project | a plate with 81 modes | nothing |
  | `Live` | every mode up to 10 kHz | a table of 2 to 4 MB; eight performance cores, for a second group of threads works out the board's motion ahead of the strings |
  | `Full, live` | every mode up to 16 kHz (`docs/adr/0021-the-full-soundboard-live.md`) | that table, the microphones' files (below), and a table of its own of 16 to 21 MB for the project's sample rate, 44.1 or 48 kHz; six threads, and five at least |

  On `Full, live` the parameter `Metal in the Bass`, on in a new project, lets every string also pull
  along itself, and one that is struck hard stretches in its swing
  (`docs/adr/0009-nonlinear-core.md`, 4.6). For that the board has a second table, of 19 to 24 MB, and
  the microphones' files need patterns along the strings; such a pair has 1.4 GB for the smaller grand
  and 2.5 GB for the other, and serves without the metal too. Where one of these is missing the board
  plays without the metal. A project from before there was the switch has it off.

  Build the smaller grand's live table in with `-DBDSM_LIVE_BOARD_FILE=<table>.bdsmt`, or name one
  in the environment variable `BDSM_PIANO_LIVE_BOARD`. The full one's, `<board>-blocks-48k-<...>.bdsmt`,
  and the concert grand's live one, `<board>-live-<...>.bdsmt`, the plugin looks for in its own
  bundle, in `Contents/Resources/Soundboards`, and then in the folder `Soundboards` beside its
  settings file (below); `BDSM_PIANO_BOARD_FILES` may name another.
  Where something is missing the next smaller board plays, and above 48 kHz the simplified one,
  but for renders. The window says what plays and why, and so does the log. Changing the board ends
  the notes and takes one to three seconds.
- The window has six parts: the strings, the hammers, the dampers, the soundboard, the microphones
  and the tuning. Each is a figure that the piano's own numbers draw, thirty times a second, and that
  a hand can take hold of: touch a string and it sounds, turn the piano, drag a note of the tuning
  round its circle. Beside it stand the controls of that part, and below it a value of the part for
  each of the 88 keys, over a keyboard for the mouse and the computer's letters. A double click on a
  number lets you type one, and the half circle at the right turns white on black into black on white.
- On the computed boards four microphones hear the piano, in two pairs: one over the hammers and one in
  the audience, in a new project. In the window's part *microphones* take one with the mouse and it
  moves, with the shift key up and down, and the sound follows while notes ring. Each has one of nine
  kinds, one of six listed places if you like, two angles, level, pan, delay, mute, solo and polarity,
  and any of five stereo outputs. Level, pan, delay and mute are parameters that a host can automate;
  the rest is saved with the project.
  They need two files made for the same board, 1.0 GB together for the smaller grand and 1.8 GB for
  the other, which `tools/bdsmtools/mics` computes and the repository doesn't hold: `<name>-microphones.bdsmt` and
  `<name>-microphones-open.bdsmt`. The plugin looks for them in its own bundle, in
  `Contents/Resources/Microphones`, and then in the folder `Microphones` beside its settings file
  (below); `BDSM_PIANO_MIC_FILES` may name another. Without them the live board is heard by two
  microphones of its own that stand still, and the window says what is missing.
- The strings can be tuned while the piano plays, in the window's part *tuning*: the pitch of A4,
  one of eight temperaments on any key, how far the octaves are stretched, a note moved by hand, and a
  scale and a map of the keys from Scala's `.scl` and `.kbm` files. The old piano plays on while
  another one is built, half a second on the simplified board and one or two on the others; then what
  rings fades out in 30 ms.
  The project keeps the tuning, the files' texts included. A scale that lies more than 300 cents
  from what the strings are made for is refused, unless you tell them to follow all the same.
- The bundles stay in `build/plugins/plugin/piano/BdsmPiano_artefacts/RelWithDebInfo/`
  (`VST3/`, `AU/`, `Standalone/`). The build never copies a plugin into a system plug-in
  folder: to try one in a host, add that folder to the host's search paths.
- `scripts/pluginval.sh` gets pluginval v1.0.4 for this OS (macOS, Linux or Windows) into
  `build/pluginval/` (once), checks the archive against the SHA-256 pinned in the script,
  and validates at strictness 8; options after the plugin go to pluginval (for example
  `--skip-gui-tests`). CI's `plugins` job runs it on the VST3 on macOS and on Linux (there
  under Xvfb), and fails unless pluginval ran and passed. On Linux this pluginval may crash by
  a fault of its own as it deletes the plugin; with gdb installed the script tells that fault
  from a crash of the plugin, and runs it again (`scripts/pluginval_linux.py`).
- pluginval and auval find an AU only through the system's component registry, so CI's
  `plugins` job installs the AU on its runner and runs `auval -v aumu Bdpn Bdsm` and
  pluginval on it. Locally only the VST3 is validated.
- `scripts/validate_threads.sh build/thread-reports vst3 <the VST3>` runs pluginval again with
  the plugin's threads on: every block is opened for 2 threads, then for 3, and on a Mac once
  more for 2 real-time ones. After each run it reads the plugin's own report: did the threads do
  their part of the work? CI does the same, with the AU and auval too.
- Threads: the plugin can share its work among several threads. How many is your setting, not
  the project's: the `threads` entry of `BDSM Piano.settings`, which is `auto` (the default: as
  many as this machine should give, and no more than each block needs), `off`, or a number
  from 2 to 8. The file is in `~/Library/Application Support/BDSM/` on macOS and in
  `~/.config/BDSM/` on Linux. Until the editor sets it, write it by hand:

  ```xml
  <PROPERTIES><VALUE name="threads" val="off"/></PROPERTIES>
  ```

  The plugin reads it whenever a host prepares it to play, and never writes it. If you want
  a change to count at once, add `<VALUE name="threads_read" val="live"/>` beside it: the
  plugin then also looks at the file twice a second while it plays. Fewer threads, or back
  up to as many as it had, apply from the next block on; more than that wait until the host
  prepares it again. The environment variables `BDSM_PIANO_THREADS` and
  `BDSM_PIANO_THREADS_READ` come before the file. The count changes how long a block takes,
  never a sample of the sound.
- RealtimeSanitizer: `plugins-rtsan` (upstream clang 20 or newer as both C and C++
  compiler, for example `CC=/opt/homebrew/opt/llvm/bin/clang
  CXX=/opt/homebrew/opt/llvm/bin/clang++`) builds the tests but no plugin binaries, and
  `ctest --preset plugins-rtsan` runs `processBlock` in a real-time context;
  `rtsan_canary` checks that a violation there is reported.
- Offline: pass `-DFETCHCONTENT_SOURCE_DIR_JUCE=<extracted JUCE 9.0.6>` (and
  `-DFETCHCONTENT_SOURCE_DIR_CATCH2=...`). Linux needs JUCE's development packages: the
  `plugins` job in `.github/workflows/ci.yml` lists them.
- `scripts/ci_local.sh plugins plugins-rtsan` runs the CI jobs locally (the VST3 only).
- The plugin's names, AU codes and bundle ID are placeholders, all in
  `plugin/identity.cmake`: they become permanent at the first release.

## Render

```bash
uv run bdsmrender scenes/string_key_c4.json --out artifacts/c4.wav --telemetry artifacts/c4.npz
```

```bash
uv run bdsmrender scenes/string_key_c4_midi.json --midi notes.mid --out artifacts/c4_midi.wav --hq
```

A string_key scene plays one key, its `assembly.note`: notes for other keys, from `--midi` or
scripted, are dropped and reported on stderr.
`string_key_c4_midi.json` is the C4 key without scripted events, for MIDI renders; the
other `string_key_*` scenes strike their key at 10 ms, with or without `--midi`.

Scenes are versioned by their `schema` field. `bdsm-scene/1` (silence and string_key) is
frozen. `bdsm-scene/2` adds the piano assembly (`scenes/piano.json`, every block optional with
the defaults the schema states), `control` events (pedals, CC88, CC120-127, any controller)
and event channels; `--midi` passes a file's control changes through, which string_key
scenes ignore (they have no pedals). A piano plays notes 21-108 and reports the others:

```bash
uv run bdsmrender scenes/piano.json --midi piece.mid --out artifacts/piece.wav
```

plays a MIDI file on all 88 keys, with the sustain, sostenuto and una corda pedals. The piano's
`tuning` block says how its strings are tuned. Empty (`{}`) it is a tuner's usual work: equal
temperament, A4 at 440 Hz, octaves stretched as these strings ask for. `a4_hz`, `temperament` and
`tonic` choose another tuning, `scale` and `key_map` take Scala's `.scl` and `.kbm` files, and
`key_cents` moves single keys. Without the block the octaves are exactly 2:1. On a computed
soundboard the strings are then set as a tuner would do it, so that each key sounds at its pitch
there although the bridge pulls it up to 3.5 cents away.

A render is slower than real time: a minute of music takes about four on one core of an M2 Pro.

With `--midi` the render lasts at least to the last MIDI event plus the scene's `tail_s`
(`--duration` sets an exact length; events too close to the end to sound are reported on
stderr). A string_key's telemetry is sampled at the internal rate, 2x `--fs` with `--hq`,
which the `.npz` stores as `fs`; a piano's has one value for each tenth of a second.

`--threads N` shares a render's work among N threads (1 by default); the files are the same to
the bit at every N. A single key has too little work per sample to gain by it: it is for the
piano, whose step runs on one thread for now. Batch renders that run in several processes at
once should leave it at 1.

`bdsmrender` exits with 2 for a usage error: a bad argument, an output it cannot write, a
scene or MIDI file that cannot be read or is not valid, or a scene value the engine
rejects (the message names the field). It exits with 1 when the render holds a NaN or inf
sample (the message gives the time of the first one). Either way no output file is created
or changed: outputs go to temporary files that are moved into place only once all of them
are written. An output that is a symbolic link is followed (the link stays), and
`--out /dev/null` keeps only the telemetry or spectrogram.

```bash
uv run python -m bdsmtools.render.reference --out artifacts/reference
```

renders the reference scenes, as CI does. An installed wheel has no `scenes/` beside it:
add `--scenes` with the repository's `scenes/` directory.

```bash
uv run python -m bdsmtools.render.ladders --out artifacts/m2
```

writes the M2 listening set: velocity ladders on A0, C4 and C7, the loudness-normalized C4
ladder, spectrograms and a feature table (see docs/PROGRESS.md).

```bash
uv run python -m bdsmtools.render.piano_demo --out artifacts/m3/piano --jobs 4
```

writes the piano's: single notes from A0 to C8, chords and pedals, fast repeated notes, two dense
test files and a Bach prelude, each as MIDI, WAV and spectrogram, with an `INDEX.md` of what to
listen for and what was measured.

## Layout

| Path | Contents |
| --- | --- |
| `core/` | dependency-free C++20 engine (`namespace bdsm`) |
| `pools/` | the worker pools that run the core's parallel jobs, header-only |
| `bindings/python/` | pybind11 module `bdsmcore` |
| `tools/bdsmtools/` | Python tools: render, analysis, fem, impedance, calibrate |
| `scenes/` | reference JSON scenes; `scenes/schema/` holds a copy of the schema, whose source is `tools/bdsmtools/render/scene.schema.json` (it ships with the package) |
| `plugin/` | JUCE plugins: the shared template in `plugin/common` (with `cmake/BdsmPlugin.cmake`), BDSM Piano in `plugin/piano` |
| `tests/cpp`, `tests/python`, `tests/plugin` | Catch2 and pytest suites; the plugin-layer tests |
| `bench/` | Google Benchmark; `bench/bdsm_threads` times the job path on one to eight threads, and `bench/night.sh` runs a night's session of both; `bench/bdsm_pools` measures the worker pools under a live host on a Mac, for hours if need be (`scripts/measure_pools.sh`) |
| `docs/` | the design document, the ADRs, the progress log and the field guide (LaTeX and PDF) |
| `artifacts/` | renders for listening (gitignored) |

## License

Copyright (C) 2026 the BDSM contributors.

BDSM is free software: you can redistribute it and/or modify it under the terms of the
GNU Affero General Public License as published by the Free Software Foundation, either
version 3 of the License, or (at your option) any later version (SPDX
`AGPL-3.0-or-later`). It is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See [LICENSE](LICENSE) for the full text.

The plugins link JUCE 9.0.6, which they use under its AGPLv3 option.
