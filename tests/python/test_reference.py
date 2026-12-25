"""python -m bdsmtools.render.reference: the reference renders CI uploads."""

from __future__ import annotations

import shutil
import subprocess
import sys
import sysconfig
from pathlib import Path

import numpy as np
import pytest

import bdsmtools
from bdsmtools.render import reference, wav

REPO = Path(__file__).resolve().parents[2]


def test_reference_scenes_default_to_the_checkout(tmp_path: Path, monkeypatch) -> None:
    """From a source checkout, the scenes come from its scenes/ directory, and --scenes
    names another one."""
    assert reference.repository_scenes() == REPO / "scenes"
    monkeypatch.setattr(reference, "REFERENCE_SCENES", {"silence.json": "silence"})
    scenes = tmp_path / "mine"
    scenes.mkdir()
    shutil.copy(REPO / "scenes" / "silence.json", scenes)
    out = tmp_path / "out"
    assert reference.main(["--out", str(out), "--scenes", str(scenes)]) == 0
    y, fs = wav.read_wav(out / "silence.wav")
    assert fs == 48000 and y.shape == (48000, 2) and not np.any(y)


def test_reference_scenes_missing_from_the_directory_is_a_usage_error(
    tmp_path: Path, capsys
) -> None:
    with pytest.raises(SystemExit) as exit_info:
        reference.main(["--out", str(tmp_path / "out"), "--scenes", str(tmp_path)])
    assert exit_info.value.code == 2
    err = capsys.readouterr().err
    assert f"argument --scenes: {tmp_path} has no silence.json, string_key_a0.json" in err, err
    assert not (tmp_path / "out").exists()


def test_reference_outside_a_checkout_asks_for_scenes(tmp_path: Path) -> None:
    """Installed from the wheel, the module looked for scenes/ three directories up, in
    <venv>/lib/python3.12, and stopped with a FileNotFoundError traceback. Only the bdsmtools
    package is here (what the wheel ships): without --scenes it is a usage error that
    names the option, and with it the renders work."""
    site = tmp_path / "site"
    src = Path(bdsmtools.__file__).resolve().parent
    shutil.copytree(src, site / "bdsmtools", ignore=shutil.ignore_patterns("__pycache__"))
    paths = sysconfig.get_paths()
    code = "\n".join(
        [
            "import sys",
            f"sys.path.insert(0, {str(site)!r})",
            # -S: no site module, so the editable install's path hook is not loaded;
            # site-packages goes last for numpy, scipy and bdsmcore only.
            f"sys.path += [{paths['purelib']!r}, {paths['platlib']!r}]",
            "from bdsmtools.render import reference",
            f"assert reference.__file__.startswith({str(site)!r}), reference.__file__",
            "assert reference.repository_scenes() is None",
            "reference.REFERENCE_SCENES = {'silence.json': 'silence'}",
            "sys.exit(reference.main(sys.argv[1:]))",
        ]
    )

    def run(*args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-S", "-c", code, "--out", str(tmp_path / "out"), *args],
            capture_output=True,
            text=True,
            check=False,
        )

    proc = run()
    assert proc.returncode == 2, proc.stderr
    assert "Traceback" not in proc.stderr
    assert "pass --scenes DIR" in proc.stderr.strip().splitlines()[-1], proc.stderr
    proc = run("--scenes", str(REPO / "scenes"))
    assert proc.returncode == 0, proc.stderr
    assert (tmp_path / "out" / "silence.wav").is_file()
