"""Spectrogram and partial plots for listening reviews (PNG files in artifacts/)."""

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
) -> None:
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from scipy import signal

    x = np.asarray(x, dtype=np.float64)
    fig, ax = plt.subplots(figsize=(10, 5), dpi=120)
    if x.size >= nfft and np.any(x):
        f, t, sxx = signal.spectrogram(
            x, fs=fs, window="hann", nperseg=nfft, noverlap=nfft * 7 // 8, scaling="spectrum"
        )
        sdb = 10 * np.log10(np.maximum(sxx, 1e-30))
        top = float(sdb.max())
        mesh = ax.pcolormesh(
            t, f, sdb, shading="auto", cmap="magma", vmin=top - dynamic_range_db, vmax=top
        )
        fig.colorbar(mesh, ax=ax, label="dB (re max)")
    else:
        ax.text(0.5, 0.5, "silent or too short", ha="center", va="center", transform=ax.transAxes)
    ax.set_ylim(0, max_freq_hz or fs / 2)
    ax.set_xlabel("time [s]")
    ax.set_ylabel("frequency [Hz]")
    ax.set_title(title)
    fig.tight_layout()
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(path)
    plt.close(fig)
