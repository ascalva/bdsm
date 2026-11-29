"""Feature extractors for tests and reviews.

Every audio claim in this repository is backed by one of these numbers:

    contact_intervals / contact_duration   from contact-force telemetry
    stiff_string_partials                  n f0 sqrt(1 + B n^2)
    measure_partial / partial_frequencies  heterodyne phase-slope frequency and decay
    cents                                  pitch difference
    spectral_centroid                      long-term magnitude-weighted mean frequency
    loudness_lufs / normalize_loudness     EBU R128 through pyloudnorm
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from scipy import signal

LN_1000 = np.log(1000.0)  # T60 = 3 ln(10) / sigma = ln(1000) / sigma


def cents(f: np.ndarray | float, ref: np.ndarray | float) -> np.ndarray | float:
    return 1200.0 * np.log2(np.asarray(f) / np.asarray(ref))


# --------------------------------------------------------------------------- contact


def contact_intervals(
    force: np.ndarray, fs: float, threshold: float = 0.0
) -> list[tuple[float, float]]:
    """Contact intervals as (start_s, duration_s) where force > threshold."""
    on = np.asarray(force) > threshold
    if not np.any(on):
        return []
    edges = np.diff(on.astype(np.int8), prepend=0, append=0)
    starts = np.nonzero(edges == 1)[0]
    ends = np.nonzero(edges == -1)[0]
    return [(s / fs, (e - s) / fs) for s, e in zip(starts, ends, strict=True)]


def contact_duration(force: np.ndarray, fs: float, merge_gap_s: float = 0.2e-3) -> float:
    """Duration of the first contact, merging gaps shorter than merge_gap_s (felt chatter)."""
    iv = contact_intervals(force, fs)
    if not iv:
        return 0.0
    start, dur = iv[0]
    end = start + dur
    for s, d in iv[1:]:
        if s - end > merge_gap_s:
            break
        end = s + d
    return end - start


# --------------------------------------------------------------------------- partials


def stiff_string_partials(f0: float, inharmonicity: float, n: int) -> np.ndarray:
    k = np.arange(1, n + 1, dtype=np.float64)
    return k * f0 * np.sqrt(1.0 + inharmonicity * k * k)


@dataclass(frozen=True)
class Partial:
    freq_hz: float
    decay_per_s: float  # amplitude decay rate sigma
    amplitude: float  # at the start of the analysis window

    @property
    def t60_s(self) -> float:
        return LN_1000 / self.decay_per_s if self.decay_per_s > 0 else float("inf")


def measure_partial(
    x: np.ndarray,
    fs: float,
    f_guess: float,
    bandwidth_hz: float,
    t0: float = 0.0,
    t1: float | None = None,
    iterations: int = 2,
    dynamic_range_db: float = 60.0,
) -> Partial:
    """Frequency, decay and amplitude of the partial near f_guess.

    Heterodyne to baseband, low-pass to +/- bandwidth_hz (well below the distance to the
    neighboring partials), then fit the unwrapped phase (frequency) and log magnitude
    (decay) by amplitude-weighted least squares. Iterates once with the refined
    frequency so the low-pass sees the partial at DC.
    """
    x = np.asarray(x, dtype=np.float64)
    i0 = round(t0 * fs)
    i1 = len(x) if t1 is None else min(len(x), round(t1 * fs))
    seg = x[i0:i1]
    t = np.arange(len(seg)) / fs
    # Windowed-sinc low-pass, about 4 / bandwidth long.
    ntaps = int(4.0 * fs / bandwidth_hz) | 1
    taps = signal.firwin(ntaps, bandwidth_hz, fs=fs, window=("kaiser", 8.0))
    guard = ntaps // 2
    if len(seg) <= 2 * guard + 16:
        raise ValueError("analysis window too short for the requested bandwidth")
    f = f_guess
    for _ in range(max(1, iterations)):
        z = seg * np.exp(-2j * np.pi * f * t)
        zf = signal.fftconvolve(z, taps, mode="same")[guard:-guard]
        tt = t[guard:-guard]
        mag = np.abs(zf)
        # Fit only the top `dynamic_range_db` of the envelope, weighted by magnitude^2:
        # a decaying partial ends below other partials' rounding noise, and the phase of
        # noise would bias the slope.
        keep = mag > mag.max() * 10.0 ** (-dynamic_range_db / 20.0)
        sw = mag[keep] / mag.max()
        tk = tt[keep]
        phase = np.unwrap(np.angle(zf))[keep]
        a_ph = np.vstack([tk, np.ones_like(tk)]).T * sw[:, None]
        slope, _ = np.linalg.lstsq(a_ph, phase * sw, rcond=None)[0]
        f = f + slope / (2.0 * np.pi)
    a_lm = np.vstack([tk, np.ones_like(tk)]).T * sw[:, None]
    dslope, intercept = np.linalg.lstsq(a_lm, np.log(mag[keep]) * sw, rcond=None)[0]
    # t is 0 at the window start (t0), so the fitted envelope there is exp(intercept);
    # x 2 for the two sidebands of a real cosine.
    amp = 2.0 * np.exp(intercept)
    return Partial(freq_hz=float(f), decay_per_s=float(-dslope), amplitude=float(amp))


def partial_frequencies(
    x: np.ndarray, fs: float, guesses: np.ndarray, t0: float = 0.0, t1: float | None = None
) -> np.ndarray:
    """Refined frequency of each partial in guesses (sorted, distinct)."""
    guesses = np.asarray(guesses, dtype=np.float64)
    out = np.empty_like(guesses)
    for i, g in enumerate(guesses):
        lo = guesses[i - 1] if i > 0 else 0.0
        hi = guesses[i + 1] if i + 1 < len(guesses) else fs / 2
        spacing = min(g - lo, hi - g)
        out[i] = measure_partial(x, fs, g, bandwidth_hz=0.25 * spacing, t0=t0, t1=t1).freq_hz
    return out


# --------------------------------------------------------------------------- spectrum


def spectral_centroid(
    x: np.ndarray,
    fs: float,
    t0: float = 0.0,
    t1: float | None = None,
    nperseg: int = 4096,
    fmin: float = 20.0,
) -> float:
    """Magnitude-weighted mean frequency of the long-term (Welch) spectrum in [t0, t1]."""
    x = np.asarray(x, dtype=np.float64)
    i0 = round(t0 * fs)
    i1 = len(x) if t1 is None else min(len(x), round(t1 * fs))
    f, pxx = signal.welch(x[i0:i1], fs=fs, nperseg=min(nperseg, i1 - i0), scaling="spectrum")
    mag = np.sqrt(pxx)
    band = f >= fmin
    return float(np.sum(f[band] * mag[band]) / np.sum(mag[band]))


def loudness_lufs(x: np.ndarray, fs: float) -> float:
    """Integrated loudness (EBU R128 / ITU-R BS.1770) through pyloudnorm."""
    import pyloudnorm

    meter = pyloudnorm.Meter(int(fs))
    return float(meter.integrated_loudness(np.asarray(x, dtype=np.float64)))


def normalize_loudness(x: np.ndarray, fs: float, target_lufs: float = -23.0) -> np.ndarray:
    """Scale x to target_lufs integrated loudness.

    The signal is peak-normalized first, so quiet renders (below BS.1770's -70 LUFS
    absolute gate) still measure.
    """
    x = np.asarray(x, dtype=np.float64)
    peak = float(np.max(np.abs(x)))
    if peak == 0.0:
        return x.copy()
    y = x / peak
    gain_db = target_lufs - loudness_lufs(y, fs)
    return y * 10.0 ** (gain_db / 20.0)
