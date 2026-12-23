# -- Analysis / Plots: a spectrogram, drawn for a listening review ---------------------------------
# OBJECT:    save_spectrogram, which draws one signal's spectrogram (time across, frequency upward,
#            level as color) and writes it to an image file.
# INVARIANT: the title is drawn as plain text, whatever it holds; a silent signal, or one shorter
#            than a single analysis window, still gives a file, with a note in place of the picture;
#            the figure is closed even when drawing or writing it fails.
# ENFORCED:  test: tests/python/test_render.py's test_a_scene_name_is_a_plain_spectrogram_title (the
#            title) and test_outputs_have_the_names_their_writers_give_them (image_format; pmrender
#            names the file itself), both through pmrender on 50 ms of sound: too short for a
#            window, so they take the note; structural (the finally clause closes the figure). No
#            test gives it a silent signal, a path without image_format or enough sound to draw the
#            spectrogram, which is there to be looked at.
# SEE:       features.py (the numbers a claim about a sound needs); tools/pmtools/render/cli.py
#            (pmrender --spectrogram), ladders.py and case_demo.py beside it (the callers);
#            docs/DESIGN.md, "Testing and acceptance criteria" (renders and spectrograms are for
#            the ear and the eye, at milestone stops).
"""Spectrogram plots for listening reviews (PNG files in artifacts/).

A spectrogram shows how the spectrum of a sound changes. The signal is cut into short overlapping
windows; the spectrum of each window is one column of the picture, and the color of a point gives
the level at that time and frequency:

    S(f)  = 2 |sum_n w(n) (x(n) - m) exp(-2 pi i f n / fs)|^2 / (sum_n w(n))^2
    level = 10 log10 S    [dB]

    x(n)  the window's samples, n = 0 .. nfft - 1, and m their mean, taken out first
    fs    the sample rate [Hz]
    w(n)  a Hann window: it fades the samples in and out, so that a steady tone stays a thin line
    S     a power, in the unit of x squared. The 2 counts the half of a real signal's power that
          lies at -f; at f = 0 and fs / 2 there is no such half, and no 2

A sine of amplitude A gives S = A^2 / 2 at its frequency (a little less where that lies between two
of the window's frequencies), so a full-scale one reads -3 dB.

What the picture resolves. The default window of 4096 samples lasts 85 ms at 48 kHz. Its frequencies
lie 11.7 Hz apart, and two steady tones show as two lines from about three such steps on. In time,
whatever happens within one window is smeared over it, so a strike looks wider than it is. Each
window starts an eighth of a window (10.7 ms) after the one before.

What it is for. Looking, beside listening: a partial that rings too long, a missing band, a crackle.
A claim about a sound rests on a number from features.py, never on a picture.
"""

from __future__ import annotations

from pathlib import Path

import numpy as np


def save_spectrogram(
    path: str | Path,
    x: np.ndarray,
    fs: int,
    title: str = "",
    max_freq_hz: float | None = None,
    dynamic_range_db: float = 100.0,
    nfft: int = 4096,
    image_format: str | None = None,
) -> None:
    """Save a spectrogram of x (mono samples at fs) to path, in image_format ("png",
    "pdf", ...; default: the one path's extension names, as matplotlib's savefig picks it, and
    .png appended when there is none).

    max_freq_hz [Hz] is the top of the frequency axis (default: fs / 2). The colors span the
    dynamic_range_db [dB] below the loudest point, and anything lower takes the darkest one. The
    numbers at the color bar are the overview's levels, not levels relative to the loudest point,
    although the bar's label reads "re max". nfft is the window's length in samples. Missing parent
    directories of path are created.

    The title is plain text: a '$' in it is not read as mathtext (a scene named
    'C4 $\\notacommand$' raised ParseFatalException)."""
    # Imported here, so that importing this module does not load matplotlib. Agg draws into memory
    # and needs no display.
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from scipy import signal

    x = np.asarray(x, dtype=np.float64)
    fig, ax = plt.subplots(figsize=(10, 5), dpi=120)
    try:
        if x.size >= nfft and np.any(x):
            f, t, sxx = signal.spectrogram(
                x, fs=fs, window="hann", nperseg=nfft, noverlap=nfft * 7 // 8, scaling="spectrum"
            )
            sdb = 10 * np.log10(np.maximum(sxx, 1e-30))  # the floor keeps log10 off zero
            top = float(sdb.max())
            mesh = ax.pcolormesh(
                t, f, sdb, shading="auto", cmap="magma", vmin=top - dynamic_range_db, vmax=top
            )
            fig.colorbar(mesh, ax=ax, label="dB (re max)")
        else:
            ax.text(
                0.5, 0.5, "silent or too short", ha="center", va="center", transform=ax.transAxes
            )
        ax.set_ylim(0, max_freq_hz or fs / 2)
        ax.set_xlabel("time [s]")
        ax.set_ylabel("frequency [Hz]")
        ax.set_title(title, parse_math=False)
        fig.tight_layout()
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(path, format=image_format)
    finally:
        # pyplot keeps every figure until it is closed: a script that saves dozens would hold them
        # all.
        plt.close(fig)
