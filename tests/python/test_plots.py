# -- Tests / plots: a spectrogram is drawn, and its colors are levels ------------------------------
# OBJECT:    the tests of bdsmtools.analysis.plots.save_spectrogram on enough sound to draw, on
#            silence and on less than one window; its title is test_render.py's.
# INVARIANT: the levels drawn are absolute ones, as the overview of plots.py defines them.
# ENFORCED:  by construction (what matplotlib is given to draw is caught on its way).
# SEE:       tools/bdsmtools/analysis/plots.py; test_render.py (bdsmrender --spectrogram).
"""The spectrogram for listening reviews: the file is written, and a sine reads its level."""

import numpy as np
import pytest

from bdsmtools.analysis.plots import save_spectrogram

FS = 48000


def test_a_full_scale_sine_reads_minus_three_db_at_its_frequency(tmp_path, monkeypatch):
    """The overview's rule: a sine of amplitude A gives A^2 / 2 at its frequency, -3.01 dB for
    A = 1, not 0 dB as a level relative to the loudest point would. The sine sits on one of the
    window's frequencies (step 100 of 48000 / 4096 Hz), where the Hann window loses nothing, so the
    level holds to rounding; 1e-6 dB leaves room for it."""
    from matplotlib.axes import Axes

    drawn = {}
    pcolormesh = Axes.pcolormesh

    def caught(self, t, f, level_db, **kwargs):
        if not drawn:  # the picture; the color bar beside it is drawn by the same call, after it
            drawn.update(freq_hz=f, level_db=level_db, top=kwargs["vmax"], bottom=kwargs["vmin"])
        return pcolormesh(self, t, f, level_db, **kwargs)

    monkeypatch.setattr(Axes, "pcolormesh", caught)
    tone_hz = 100 * FS / 4096
    x = np.sin(2 * np.pi * tone_hz * np.arange(FS // 2) / FS)
    path = tmp_path / "new" / "tone.png"  # the directory is made
    save_spectrogram(path, x, FS, dynamic_range_db=80.0)
    assert path.read_bytes().startswith(b"\x89PNG")
    loudest = drawn["level_db"].argmax(axis=0)  # in every window
    assert (drawn["freq_hz"][loudest] == tone_hz).all()
    assert drawn["level_db"].max(axis=0) == pytest.approx(10 * np.log10(0.5), abs=1e-6)
    assert drawn["top"] - drawn["bottom"] == pytest.approx(80.0)


@pytest.mark.parametrize("x", [np.zeros(FS // 2), np.ones(100)], ids=["silent", "too short"])
def test_nothing_to_draw_still_gives_a_file(tmp_path, x):
    """Silence has no loudest point to hang the colors on, and a signal shorter than one window no
    spectrum: both get a note in place of the picture. The path has no extension, so matplotlib
    appends its own."""
    save_spectrogram(tmp_path / "nothing", x, FS, title="nothing")
    assert (tmp_path / "nothing.png").stat().st_size > 0
