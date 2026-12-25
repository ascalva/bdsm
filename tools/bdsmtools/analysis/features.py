# -- Analysis / Features: the numbers behind every claim about a sound -----------------------------
# OBJECT:    functions that turn a rendered sound, or the record of a hammer's contact force, into
#            numbers: when a contact begins and how long it lasts; a partial's frequency, decay rate
#            and amplitude; whether partials beat together; a pitch difference; the spectral
#            centroid; the loudness.
# INVARIANT: no function changes its input or keeps anything between calls; measure_partial gives
#            back what a single decaying cosine was made of: the frequency to 1e-6 Hz, the decay
#            rate to 1e-6 and the amplitude to 1e-3 of its value (on the test's signal).
# ENFORCED:  test: tests/python/test_features.py's test_measure_partial_recovers_a_known_partial
#            (three bandwidths, three window starts) and "test_partial_swing_tells_one_clock_from_
#            many"; convention: the untouched inputs. The other functions have no test of their own:
#            the tests of the strings and of the renderer measure with them (test_m2_string.py,
#            test_render.py), and test_ladders.py pins the loudness of a 1 kHz sine: -inf below the
#            gate, -43.0 LUFS (within 0.1) at an amplitude of 0.01.
# SEE:       docs/DESIGN.md, "Testing and acceptance criteria" (what the tests ask of these
#            numbers); plots.py (pictures, for listening reviews); t9.py (the strings' energies);
#            tools/bdsmtools/render/ladders.py (a set of renders and its table of features).
"""Feature extractors for tests and reviews.

A test cannot listen. So a claim about a sound (its pitch, its decay time, its brightness, its
loudness, how long the hammer stayed on the string) needs a number, and for a struck string the
Python tests and the listening sets take it from here (the C++ tests measure with helpers of their
own, such as partial_freq_hz in tests/cpp/test_string_key.cpp):

    contact_intervals / contact_duration   when the hammer touches, from contact-force telemetry
    stiff_string_partials                  where theory puts the partials: n f0 sqrt(1 + B n^2)
    measure_partial / partial_frequencies  where they are, how fast they decay, how large they are
    partial_swing                          whether they beat each by itself or all together
    cents                                  pitch difference
    spectral_centroid                      long-term magnitude-weighted mean frequency
    loudness_lufs / normalize_loudness     loudness, EBU R128 through pyloudnorm

(Telemetry is what a render records beside its sound: forces, velocities, energies.)

A partial, and how it is measured
---------------------------------
A struck string, heard through the soundboard, is close to a sum of partials, each a cosine that
dies away:

    x(t) = sum_k A_k exp(-sigma_k t) cos(2 pi f_k t + phi_k)

    A_k      amplitude at t = 0, in the unit of x (full scale, for a rendered sound)
    sigma_k  decay rate of the amplitude [1/s]. The partial falls by 60 dB, to a thousandth, in
             the time T60 = ln(1000) / sigma_k = 3 ln(10) / sigma_k [s]
    f_k      frequency [Hz]
    phi_k    phase [rad]

measure_partial singles one of them out and reads its numbers off two straight lines:

1. Heterodyne. x(t) exp(-2 pi i f t), with f a guess of the frequency, is x with its whole spectrum
   moved down by f. A real cosine is two rotations of half its size, one at +f_k and one at -f_k:
   the first lands at f_k - f, next to zero, the second at -(f_k + f).
2. Low-pass. A filter that lets only +- bandwidth_hz through removes the second rotation and the
   other partials. What is left turns slowly:

       z(t) = (A_k / 2) exp(-sigma_k t) exp(i (2 pi (f_k - f) t + phi_k))

3. Frequency. The angle of z is a straight line in t with the slope 2 pi (f_k - f), so a line fitted
   to it gives the correction from f to f_k. Steps 1 to 3 run once more with the corrected f, which
   puts the partial in the middle of the filter's band.
4. Decay and amplitude. ln |z| is a straight line with the slope -sigma_k, and at the start of the
   window it is ln(A / 2), A the amplitude there.

Why not the highest point of a spectrum. The bins of a window of T seconds lie 1 / T apart: 1 Hz for
one second, or 6.6 cents at C4 (261.6 Hz), and the test of the string's partials allows half a cent.
The slope of the phase uses every sample of the window. From the test's cosine (440 Hz, decaying at
3 /s, windows of 2 to 3 s) it gives the frequency back within 3e-11 Hz, the decay rate within 5e-10
and the amplitude within 4e-5 of its value (measured on 2026-12-23).

Why the lines are fitted with the weight |z|^2. What disturbs z, above all the rounding noise of the
louder partials, does not decay along with it. So the error of an angle, or of a logarithm, grows as
1 / |z| toward the end of the window, and least squares gives each point the weight one over its
squared error: |z|^2. A point more than 60 dB below the largest is not used at all, since there the
noise may be larger than the partial, and the phase of noise would tilt the line.

What it cannot do. Two partials closer together than the band, such as those of a unison's strings
or of a string's two polarizations, come through as one. Where one of them is much the larger, the
fit is that one's: test_m3_bridge.py measures the two stages of a double decay so, each in a window
of its own. Where they are of a size they beat, and the two lines mean little: for a unison of three
strings the same file compares levels, not decay times.

The contact
-----------
A hammer's felt pushes and never pulls: the contact force is positive while it presses on a string
and zero when it does not. A contact is therefore a run of samples with a positive force, and its
length is counted at the sample rate of the force's own record, which is twice the sound's in a
render made with bdsmrender --hq.

Brightness and loudness
-----------------------
The spectral centroid is the mean frequency of a sound's spectrum, with each frequency f weighted by
the magnitude |X(f)| there:

    c = sum_f f |X(f)| / sum_f |X(f)|    [Hz]

|X| is the square root of a long-term power spectrum, the average over many short overlapping
segments (Welch's method). As a ratio, c does not depend on the level.

The loudness is the integrated loudness of EBU R128 (ITU-R BS.1770), in LUFS, decibels relative to
full scale: the mean power behind a filter that imitates the ear's sensitivity, over blocks of 400
ms, without the blocks below two gates (one at -70 LUFS, one 10 dB below the mean of the others).

Not here
--------
- Spectrograms (plots.py): no claim rests on a picture.
- Levels per frequency band. The table of sub-stepped keys and the comparison of two sample rates
  measure their own (substep_table.py; aliasing_comparison in tools/bdsmtools/render/ladders.py).
- The energies of the strings (t9.py), which come from telemetry and not from the sound.
- The pitch glide that docs/DESIGN.md names among these tools: not written yet.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from scipy import signal

LN_1000 = np.log(1000.0)  # T60 = 3 ln(10) / sigma = ln(1000) / sigma


def cents(f: np.ndarray | float, ref: np.ndarray | float) -> np.ndarray | float:
    """The pitch of f relative to ref in cents, 1200 log2(f / ref): 100 to an equal-tempered
    semitone, 1200 to an octave, positive when f is the higher. Frequencies in one unit; numbers or
    arrays."""
    return 1200.0 * np.log2(np.asarray(f) / np.asarray(ref))


# -- Contact ---------------------------------------------------------------------------------------


def contact_intervals(
    force: np.ndarray, fs: float, threshold: float = 0.0
) -> list[tuple[float, float]]:
    """Contact intervals as (start_s, duration_s) where force > threshold.

    force: the contact force [N], one value per sample; fs: the sample rate of that record [Hz];
    threshold [N]: 0 finds the contacts themselves (overview, "The contact"). The list is in the
    order of time, and empty when the force never exceeds the threshold. A duration counts the
    interval's samples: a contact of one sample lasts 1 / fs."""
    on = np.asarray(force) > threshold
    if not np.any(on):
        return []
    # A contact starts where `on` steps up and ends where it steps down. int8, for a difference with
    # a sign: np.diff of booleans alone is their exclusive or, which does not tell a start from an
    # end (here the integer zeros would give it a sign without the int8). The zeros, added at both
    # ends, start and end a contact that reaches the edge of the record.
    edges = np.diff(on.astype(np.int8), prepend=0, append=0)
    starts = np.nonzero(edges == 1)[0]
    ends = np.nonzero(edges == -1)[0]  # the first sample after the contact
    return [(s / fs, (e - s) / fs) for s, e in zip(starts, ends, strict=True)]


def contact_duration(force: np.ndarray, fs: float, merge_gap_s: float = 0.2e-3) -> float:
    """Duration [s] of the first contact, with gaps of up to merge_gap_s inside it (felt chatter).

    force [N] and fs [Hz] as for contact_intervals. A felt can let go of the string for a few
    samples and press again within one blow; such a gap counts as contact. Default: 0.2 ms, just
    under 10 samples at 48 kHz. Nothing after a longer gap is counted, and that need not be a later
    strike: in the bass one loud blow often touches twice. D#1 (MIDI 27) at velocity 127 touches for
    2.44 ms and, 0.96 ms later, for 1.21 ms more, of which this returns the 2.44 (measured on
    2026-12-23; contact_intervals gives both). 0.0 when the hammer never touches."""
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


# -- Partials --------------------------------------------------------------------------------------


def stiff_string_partials(f0: float, inharmonicity: float, n: int) -> np.ndarray:
    """The frequencies [Hz] of partials 1 to n of a stiff string: k f0 sqrt(1 + B k^2).

    f0 [Hz] is the fundamental the string would have without stiffness, sqrt(T / mu) / (2 L), with T
    its tension [N], mu its mass per length [kg/m] and L its speaking length [m]. It is not the
    first partial, which is f0 sqrt(1 + B). inharmonicity is B = pi^3 E d^4 / (64 T L^2),
    dimensionless, with E Young's modulus [Pa] and d the core's diameter [m]: the string's stiffness
    against bending relative to its tension. It pushes the upper partials sharp.

    The formula is that of a string whose ends are held still but free to turn. test_m2_string.py's
    test_t6_uncoupled_string_partials holds the engine's string on a fixed bridge to it, every
    partial up to the 20th that its hammer excites within half a cent."""
    k = np.arange(1, n + 1, dtype=np.float64)
    return k * f0 * np.sqrt(1.0 + inharmonicity * k * k)


@dataclass(frozen=True)
class Partial:
    """One partial as measure_partial found it. From the start t0 of the analysis window on it is
    amplitude exp(-decay_per_s (t - t0)) cos(2 pi freq_hz (t - t0) + a phase that is not kept)."""

    freq_hz: float
    decay_per_s: float  # amplitude decay rate sigma
    amplitude: float  # at the start of the analysis window

    @property
    def t60_s(self) -> float:
        """The time [s] in which the partial falls by 60 dB, ln(1000) / sigma; inf when it does not
        decay (sigma <= 0)."""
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

    Heterodyne to baseband, low-pass to +/- bandwidth_hz, then fit the unwrapped phase (frequency)
    and log magnitude (decay) by amplitude-weighted least squares: the overview's steps 1 to 4.

    x, fs             a mono signal and its sample rate [Hz]
    f_guess           [Hz], well within bandwidth_hz of the partial
    bandwidth_hz      half the width of the filter's band [Hz]: that far from f the filter is 6 dB
                      down, and from 1.7 times that on more than 80 dB, so it must be well below the
                      distance to the neighboring partials
    t0, t1            the analysis window [s]; t1 None: to the end of x
    iterations        how often steps 1 to 3 run, at least once; the second time at the refined
                      frequency, so that the low-pass sees the partial at DC
    dynamic_range_db  how far below the largest |z| a point may lie and still be used

    The amplitude is the partial's at t0, although the lines are fitted only where the whole filter
    lies inside the window, from about 2 / bandwidth_hz seconds after t0 to as long before t1.
    ValueError when nothing of the window is left between the two: it must be longer than about
    4 / bandwidth_hz seconds."""
    x = np.asarray(x, dtype=np.float64)
    i0 = round(t0 * fs)
    i1 = len(x) if t1 is None else min(len(x), round(t1 * fs))
    seg = x[i0:i1]
    t = np.arange(len(seg)) / fs  # from the window's start, so both lines start there
    # Windowed-sinc low-pass, about 4 / bandwidth long. Symmetric and of odd length (| 1), so its
    # delay is a whole number of samples, which mode="same" below takes out: z stays aligned with t.
    ntaps = int(4.0 * fs / bandwidth_hz) | 1
    taps = signal.firwin(ntaps, bandwidth_hz, fs=fs, window=("kaiser", 8.0))
    # Over the first and the last half length the filter reaches past the window, where there is
    # nothing but zeros: those samples are cut off.
    guard = ntaps // 2
    if len(seg) <= 2 * guard + 16:
        raise ValueError("analysis window too short for the requested bandwidth")
    f = f_guess
    for _ in range(max(1, iterations)):
        # Steps 1 and 2: the partial moved next to zero, everything else filtered away.
        z = seg * np.exp(-2j * np.pi * f * t)
        zf = signal.fftconvolve(z, taps, mode="same")[guard:-guard]
        tt = t[guard:-guard]
        mag = np.abs(zf)
        # Fit only the top `dynamic_range_db` of the envelope, weighted by magnitude^2:
        # a decaying partial ends below other partials' rounding noise, and the phase of
        # noise would bias the slope.
        keep = mag > mag.max() * 10.0 ** (-dynamic_range_db / 20.0)
        # lstsq takes no weights: each equation is multiplied by the square root of its weight.
        sw = mag[keep] / mag.max()
        tk = tt[keep]
        # Step 3. Unwrapped before the selection, since unwrapping needs neighboring samples.
        phase = np.unwrap(np.angle(zf))[keep]
        a_ph = np.vstack([tk, np.ones_like(tk)]).T * sw[:, None]
        slope, _ = np.linalg.lstsq(a_ph, phase * sw, rcond=None)[0]
        f = f + slope / (2.0 * np.pi)
    # Step 4, on the last round's envelope: its correction of f would turn z and leave |z| alone.
    a_lm = np.vstack([tk, np.ones_like(tk)]).T * sw[:, None]
    dslope, intercept = np.linalg.lstsq(a_lm, np.log(mag[keep]) * sw, rcond=None)[0]
    # t is 0 at the window start (t0), so the fitted envelope there is exp(intercept);
    # x 2 for the two sidebands of a real cosine.
    amp = 2.0 * np.exp(intercept)
    return Partial(freq_hz=float(f), decay_per_s=float(-dslope), amplitude=float(amp))


def partial_frequencies(
    x: np.ndarray, fs: float, guesses: np.ndarray, t0: float = 0.0, t1: float | None = None
) -> np.ndarray:
    """Refined frequency [Hz] of each partial in guesses (sorted, distinct).

    guesses [Hz] is ascending and names every partial to be told apart, for example
    stiff_string_partials' prediction; x, fs, t0 and t1 as for measure_partial."""
    guesses = np.asarray(guesses, dtype=np.float64)
    out = np.empty_like(guesses)
    for i, g in enumerate(guesses):
        # The band is a quarter of the distance to the nearest neighbor (0 and fs / 2 count as
        # neighbors of the first and the last), so the neighbor lies at four times the bandwidth,
        # far into the filter's stop band.
        lo = guesses[i - 1] if i > 0 else 0.0
        hi = guesses[i + 1] if i + 1 < len(guesses) else fs / 2
        spacing = min(g - lo, hi - g)
        out[i] = measure_partial(x, fs, g, bandwidth_hz=0.25 * spacing, t0=t0, t1=t1).freq_hz
    return out


# -- How partials beat -----------------------------------------------------------------------------


@dataclass(frozen=True)
class Swing:
    """How far partials go up and down about their decays, as root mean squares [dB]."""

    common_db: float  # together: what they all do at one product of frequency and time
    own_db: float  # each by itself: what is left when the common part is taken out
    partials: int  # how many were measured


def partial_swing(
    x: np.ndarray,
    fs: float,
    freqs_hz: np.ndarray,
    onset_s: float = 0.0,
    span: tuple[float, float] = (400.0, 3500.0),
) -> Swing:
    """Whether the partials of notes struck together at onset_s beat each by itself or all at once.

    The strings of a unison, a relative step eps apart in pitch, beat in a partial of frequency f
    with the rate f eps. If eps is the same for every key, all partials of all notes have their dips
    at the same products f t of frequency and time since the strike, wherever they lie in the
    spectrum: a comb that sweeps down through the sound, as a flanger makes it
    (core/include/bdsm/assemblies/unison_table.hpp). So the levels are compared at equal f t.

    x is a mono signal at fs [Hz]; freqs_hz the partials to look at, which should stand 40 Hz or
    more from any other. The level of each is read every 256 samples through a Hann window of 4096
    (85 ms and +- 23 Hz at 48 kHz) that begins after the strike, as long as it stays within 50 dB of
    its loudest; a parabola through the levels [dB over s] is its decay, and what is left its
    swing. The swings are averaged over steps of 100 Hz s from span[0] to span[1]: the mean over
    all partials (of eight or more) in a step is the common part. With partials that have nothing
    to do with each other the common part is not zero but about own_db over the square root of their
    number."""
    n, hop, step = 4096, 256, 100.0
    x = np.asarray(x, dtype=np.float64)[round(onset_s * fs) :]
    frames = np.lib.stride_tricks.sliding_window_view(x, n)[::hop] * signal.windows.hann(n)
    t = (np.arange(len(frames)) * hop + n / 2) / fs
    turns = np.outer(np.arange(n) / fs, np.asarray(freqs_hz, dtype=np.float64))
    level = 10.0 * np.log10(
        (frames @ np.cos(2.0 * np.pi * turns)) ** 2
        + (frames @ np.sin(2.0 * np.pi * turns)) ** 2
        + 1e-300
    )
    edges = np.arange(span[0], span[1] + step, step)
    swing = np.full((len(freqs_hz), len(edges) - 1), np.nan)
    for i, f in enumerate(freqs_hz):
        heard = level[:, i] > level[:, i].max() - 50.0
        if np.count_nonzero(heard) < 20:
            continue
        left = level[heard, i] - np.polyval(np.polyfit(t[heard], level[heard, i], 2), t[heard])
        where = np.digitize(f * t[heard], edges) - 1
        for k in range(len(edges) - 1):
            if np.any(where == k):
                swing[i, k] = np.mean(left[where == k])
    seen = np.count_nonzero(~np.isnan(swing), axis=0) >= 8
    if not np.any(seen):
        raise ValueError("fewer than eight partials at every product of frequency and time")
    common = np.nanmean(swing[:, seen], axis=0)
    return Swing(
        common_db=float(np.sqrt(np.mean(common**2))),
        own_db=float(np.sqrt(np.nanmean((swing[:, seen] - common) ** 2))),
        partials=int(np.count_nonzero(~np.isnan(swing[:, seen]).all(axis=1))),
    )


# -- Spectrum and loudness -------------------------------------------------------------------------


def spectral_centroid(
    x: np.ndarray,
    fs: float,
    t0: float = 0.0,
    t1: float | None = None,
    nperseg: int = 4096,
    fmin: float = 20.0,
) -> float:
    """Magnitude-weighted mean frequency [Hz] of the long-term (Welch) spectrum in [t0, t1].

    x is a mono signal at fs [Hz]; t0 and t1 [s] bound the window (t1 None: to the end). nperseg is
    the length of Welch's segments in samples (at most the window's), Hann-windowed and
    half-overlapped as scipy does by default. Bins below fmin [Hz] are left out: under 20 Hz there
    is an offset or a slow drift, and nothing to hear. A silent window has no centroid: NaN."""
    x = np.asarray(x, dtype=np.float64)
    i0 = round(t0 * fs)
    i1 = len(x) if t1 is None else min(len(x), round(t1 * fs))
    f, pxx = signal.welch(x[i0:i1], fs=fs, nperseg=min(nperseg, i1 - i0), scaling="spectrum")
    mag = np.sqrt(pxx)  # welch gives power, the centroid weighs by magnitude
    band = f >= fmin
    return float(np.sum(f[band] * mag[band]) / np.sum(mag[band]))


def loudness_lufs(x: np.ndarray, fs: float) -> float:
    """Integrated loudness (EBU R128 / ITU-R BS.1770) through pyloudnorm.

    x is a mono signal at fs [Hz]; the result is in LUFS. It is -inf when every 400 ms block lies
    under the absolute gate, -70 LUFS: a very quiet render has no loudness (normalize_loudness gets
    round that). pyloudnorm raises ValueError for a signal shorter than one block."""
    import pyloudnorm

    meter = pyloudnorm.Meter(int(fs))
    return float(meter.integrated_loudness(np.asarray(x, dtype=np.float64)))


def normalize_loudness(x: np.ndarray, fs: float, target_lufs: float = -23.0) -> np.ndarray:
    """Scale x to target_lufs integrated loudness.

    x is a mono signal at fs [Hz]; the default target is EBU R128's own, -23 LUFS. The result is a
    new array; a signal of zeros comes back unscaled. ValueError for a signal shorter than 400 ms
    (loudness_lufs).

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
