"""Render the reference scenes into a directory (CI uploads them as build artifacts).

python -m pmtools.render.reference --out artifacts/reference
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from .cli import render_scene
from .scene import load_scene
from .wav import write_wav

REPO = Path(__file__).resolve().parents[3]

# Scene file -> output stem. Extended as assemblies land.
REFERENCE_SCENES: dict[str, str] = {
    "silence.json": "silence",
    "string_key_a0.json": "string_key_a0",
    "string_key_c4.json": "string_key_c4",
    "string_key_c7.json": "string_key_c7",
}


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--fs", type=int, default=48000)
    args = p.parse_args(argv)
    for scene_file, stem in REFERENCE_SCENES.items():
        scene = load_scene(REPO / "scenes" / scene_file)
        audio, _ = render_scene(scene, None, args.fs)
        write_wav(args.out / f"{stem}.wav", audio, args.fs)
        print(f"reference: {args.out / (stem + '.wav')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
