"""Render the reference scenes into a directory (CI uploads them as build artifacts).

python -m bdsmtools.render.reference --out artifacts/reference [--scenes scenes]

The scenes are read from --scenes, by default the scenes/ directory of the source checkout
this module runs from. Installed from a wheel, the module has no checkout around it, so
--scenes must name the directory (the repository's scenes/).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from .cli import render_scene
from .scene import SceneError, load_scene
from .wav import write_wav

# Scene file -> output stem. Extended as assemblies land.
REFERENCE_SCENES: dict[str, str] = {
    "silence.json": "silence",
    "string_key_a0.json": "string_key_a0",
    "string_key_c4.json": "string_key_c4",
    "string_key_c7.json": "string_key_c7",
}


def repository_scenes() -> Path | None:
    """The scenes/ directory of the source checkout this module runs from (it sits at
    tools/bdsmtools/render/ there), or None when there is none: installed from a wheel, the
    path three levels up is <venv>/lib/pythonX.Y, and reading scenes from it raised
    FileNotFoundError."""
    parents = Path(__file__).resolve().parents
    if len(parents) < 4:
        return None
    candidate = parents[3] / "scenes"
    return candidate if all((candidate / f).is_file() for f in REFERENCE_SCENES) else None


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--fs", type=int, default=48000)
    p.add_argument(
        "--scenes",
        type=Path,
        default=None,
        help="directory holding the reference scenes (default: the source checkout's scenes/)",
    )
    args = p.parse_args(argv)
    scenes = args.scenes if args.scenes is not None else repository_scenes()
    if scenes is None:
        p.error(
            "no source checkout around this module to read scenes/ from (an installed "
            "package): pass --scenes DIR, the repository's scenes/ directory"
        )
    missing = [f for f in REFERENCE_SCENES if not (scenes / f).is_file()]
    if missing:
        p.error(f"argument --scenes: {scenes} has no {', '.join(missing)}")
    for scene_file, stem in REFERENCE_SCENES.items():
        try:
            scene = load_scene(scenes / scene_file)
            audio, _ = render_scene(scene, None, args.fs)
        except (SceneError, OSError) as e:
            p.error(f"{scenes / scene_file}: {e}")
        write_wav(args.out / f"{stem}.wav", audio, args.fs)
        print(f"reference: {args.out / (stem + '.wav')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
