# -- Tests / The piano's physics: DESIGN.md's T3, T6, T7 and T9 on the whole instrument, and more --
# OBJECT:    the assembled piano (bdsmcore.Piano) measured as an instrument: its energy over five
#            seconds of playing, its strings' partials, its hammer's contact time, how a chord's
#            partials beat, how long a damped string rings, a string that rings because another
#            was struck, and a key on a computed board against the exact answer.
# INVARIANT: the reference values are computed here from the physical inputs, never read back from
#            the engine.
# ENFORCED:  by themselves. T3's five seconds are marked slow (a minute and a half): CI runs the
#            shorter performance in tests/cpp/test_piano.cpp instead.
# SEE:       docs/DESIGN.md (the tests' definitions); ADR-0002 9.6 (what they ask of the piano) and
#            its question 4 (T9's damped half); tests/python/test_m2_string.py (the same for one
#            key); bdsmtools/analysis/t9.py and features.py (the measurements).
"""The acceptance tests of a single key, asked again of the whole piano (ADR-0002 step A7).

A key that passes them alone could still fail them here: its strings could be built from the wrong
row of the table, its hammer could meet two strings instead of three, a damper could sit on the
wrong key. And T9 needs a second key: C3's strings, held without being struck, must take up energy
from C4 through the bridge, and must not when their damper lies on them. Two more tests hold what
is only wrong with many keys at once, or on some of them: unisons that all beat to one clock, and a
partial that its damper does not stop. And one test asks for everything between the hammer and the
microphones at once: after the blow the piano is linear, so its sound can be worked out exactly
without a time step, and compared.
"""

from __future__ import annotations

from dataclasses import replace
from typing import Any

import numpy as np
import pytest

import bdsmcore
from bdsmtools.analysis import features as F
from bdsmtools.analysis import rod, t9
from bdsmtools.fem import mode_table
from bdsmtools.render.t19 import SplitMix64

FS = 48000
C3, C4 = 48, 60


def note_on(note: int, velocity: int) -> bytes:
    return bytes([0x90, note, velocity])


def note_off(note: int, velocity: int = 64) -> bytes:
    return bytes([0x80, note, velocity])


def control(controller: int, value: int) -> bytes:
    return bytes([0xB0, controller, value])


# --------------------------------------------------------------------------- T3


def performance(seconds: float, seed: int = 3) -> list[tuple[int, bytes]]:
    """A seeded performance that uses everything the piano has: 12 notes a second over the whole
    keyboard at velocities 1 to 127, restrikes included, held 20 to 600 ms and let go at any release
    velocity; the sustain pedal moving through its half-way range; sostenuto and una corda switched
    now and then."""
    rng = SplitMix64(seed)
    events: list[tuple[int, bytes]] = []
    end = round(seconds * FS)
    at = 100
    while at < end:
        note = rng.integer(21, 108)
        events.append((at, note_on(note, rng.integer(1, 127))))
        off = at + rng.integer(FS // 50, 3 * FS // 5)
        events.append((off, note_off(note, rng.integer(0, 127))))
        if rng.below(3) == 0:  # struck again before it is let go
            events.append((at + rng.integer(200, 4000), note_on(note, rng.integer(60, 127))))
        at += rng.integer(FS // 24, FS // 8)
    for t in range(0, end, FS // 20):
        events.append((t + rng.below(FS // 20), control(64, rng.integer(0, 127))))
    for t in range(0, end, FS // 2):
        events.append((t + rng.below(FS // 2), control(66, 127 * rng.below(2))))
        events.append((t + rng.below(FS // 2), control(67, 127 * rng.below(2))))
    return sorted((e for e in events if e[0] < end), key=lambda e: e[0])


def play(piano: Any, events: list[tuple[int, bytes]], frames: int, **options: Any) -> Any:
    """Render frames samples in blocks of 480, each event at its sample; the last block's dict."""
    result, at = None, 0
    for start in range(0, frames, 480):
        n = min(480, frames - start)
        now = []
        while at < len(events) and events[at][0] < start + n:
            now.append((events[at][0] - start, events[at][1]))
            at += 1
        result = piano.render(n, now, **options)
    return result


@pytest.mark.slow
def test_t3_five_seconds_of_playing_keep_their_energy() -> None:
    """T3: every step's balance below 1e-9 of the energy in play, no contact solve that missed its
    tolerance, and the books of the whole performance closed."""
    piano = bdsmcore.PianoD(bdsmcore.default_piano_spec(float(FS)))
    play(piano, performance(5.0), 5 * FS, audit=True)
    books = piano.books
    assert books["max_step_error"] < 1e-9
    assert piano.solver_failures == 0
    assert abs(piano.energy - books["expected_energy"]) < 1e-11 * books["turnover"]
    assert books["thrown"] > 1.0 and books["dampers"] > 0 and books["caught"] > 0


# --------------------------------------------------------------------------- T6


def string_reference(s: Any, detune_cents: float) -> tuple[float, float]:
    """f0 [Hz] and B of a string from its physical inputs, as test_m2_string.py's, with its unison
    detune. The builder detunes a string by its tension, which moves B by the inverse of what it
    moves f0 squared."""
    mu = s.density_kg_m3 * np.pi * s.core_diameter_m**2 / 4.0 + s.winding_mass_kg_m
    ratio = 2.0 ** (detune_cents / 1200.0)
    f0 = np.sqrt(s.tension_n / mu) / (2.0 * s.length_m) * ratio
    b = np.pi**3 * s.youngs_pa * s.core_diameter_m**4 / (64.0 * s.tension_n * s.length_m**2)
    return float(f0), float(b / ratio**2)


def rigid_board(spec: Any, by: float = 1.0e8) -> None:
    """Make the board by times as heavy and as stiff: the same modes, a bridge that hardly moves."""
    plate = spec.board.plate
    for name in ("density_kg_m3", "youngs_x_pa", "youngs_y_pa", "shear_xy_pa", "crown_modulus_pa"):
        setattr(plate, name, by * getattr(plate, name))


def test_t6_every_string_is_tuned_as_its_physics_says() -> None:
    """T6 for the table: each of the 236 strings' first 20 partials within 0.5 cent of
    n f0 sqrt(1 + B n^2), with f0, B and the detune computed here. The 32 wound ones are rods with
    bare ends, which have no such formula: theirs lie the detune away from those of the string in
    tune, which test_bare_ends.py holds against a solution by another method."""
    spec = bdsmcore.default_piano_spec(float(FS))
    worst = 0.0
    for i, key in enumerate(spec.keys):
        for u in range(key.key.unison):
            s, detune = key.key.strings[u], key.key.detune_cents[u]
            assert s.rod == (s.winding_mass_kg_m > 0.0)
            for polarization in (0, 1):
                got = bdsmcore.piano_string(spec, 21 + i, u, polarization)["freq_hz"][:20]
                if s.rod:
                    want = np.array([s.mode_freq(n) for n in range(1, len(got) + 1)])
                    want *= 2.0 ** (detune / 1200.0)
                else:
                    want = F.stiff_string_partials(*string_reference(s, detune), len(got))
                worst = max(worst, float(np.max(np.abs(F.cents(got, want)))))
    assert worst < 0.5


@pytest.mark.parametrize("note,seconds", [(21, 6.0), (45, 3.0), (60, 3.0), (84, 0.25), (96, 0.25)])
def test_t6_an_uncoupled_string_of_the_piano_sounds_its_partials(note: int, seconds: float) -> None:
    """T6 through the piano: with a board 1e8 times as heavy the strings are uncoupled, and the
    struck key's string, measured at its pickup, has its partials within 0.5 cent, at the host rate
    (A0 to C4) and sub-stepped (C6 and C7) alike. Checked are the partials the string has, up to the
    20th, but for those at a node of the hammer or the pickup, which nothing excites or shows. The
    time is short enough for the shortest of them: C6's 11th falls by 60 dB in 0.6 s, and over 0.7 s
    its neighbors drown it (17 cents off there, a millionth of a cent in the 0.25 s used)."""
    spec = bdsmcore.default_piano_spec(float(FS))
    for i, key in enumerate(spec.keys):
        key.present = 21 + i == note
    spec.pickups = True
    spec.fdn = False
    spec.case_noise = False
    rigid_board(spec)
    key = spec.keys[note - 21].key
    key.unison = 1
    key.detune_cents = [0.0, 0.0, 0.0]
    piano = bdsmcore.PianoD(spec)
    frames = round(seconds * FS)
    x = piano.render(frames, [(0, note_on(note, 80))], watch=note)["pickup"]
    s = key.strings[0]
    k = np.arange(1, min(20, bdsmcore.piano_string(spec, note)["modes_kept"]) + 1)
    places = np.array([key.hammer.strike_position, key.pickup_position])
    shapes = [np.sin(p.wave * places + p.phase) for p in (s.partial(int(n)) for n in k)]
    seen = np.min(np.abs(shapes), axis=1) > 0.05
    if s.rod:  # A0, solved as test_bare_ends.py's reference, with the steel that this string has
        string = next(w for w in rod.STRINGS if w.note == note)
        string = replace(string, steel_pa=s.youngs_pa)
        want = np.array([p.freq_hz for p in rod.partials(string, s.tension_n, most=len(k))])
    else:
        want = F.stiff_string_partials(*string_reference(s, 0.0), len(k))
    want = want[seen]
    got = F.partial_frequencies(x, FS, want, t0=0.05)
    assert np.max(np.abs(F.cents(got, want))) < 0.5


# --------------------------------------------------------------------------- T7


def test_t7_c4s_contact_time_on_the_piano() -> None:
    """T7 with C4's three strings on the board: 1.5 to 5 ms, and shorter the harder it is struck."""
    spec = bdsmcore.default_piano_spec(float(FS))
    durations = []
    for velocity in (10, 30, 50, 70, 90, 110, 127):
        piano = bdsmcore.PianoD(spec)
        r = piano.render(FS // 20, [(0, note_on(C4, velocity))], watch=C4)
        durations.append(1e3 * F.contact_duration(r["force"], FS))
    d = np.array(durations)
    assert np.all((d >= 1.5) & (d <= 5.0)), d
    assert np.all(np.diff(d) < 0.0), d


# --------------------------------------------------------------------------- the whole chain


def one_keys_board(strings: int, modes: int = 60, seed: int = 5) -> dict[str, np.ndarray]:
    """The table of a computed board that nobody has computed, with places for one key's strings:
    modes at random up to 21.6 kHz, a hundredth of whose energy goes per radian, two microphones,
    and at rest a little more give than the modes have, as a real table's left-out modes leave."""
    rng = np.random.default_rng(seed)
    f = np.sort(rng.uniform(60.0, 21600.0, modes))
    weight = 0.3 * rng.standard_normal((2 * strings, modes))
    more = 3e-5 * rng.standard_normal((2 * strings, 2 * strings))
    give = (weight / (2.0 * np.pi * f) ** 2) @ weight.T + more @ more.T
    return {
        "mode.complete_to_hz": np.array([21600.0]),
        "mode.freq_hz": f,
        "mode.decay_per_s": 0.01 * np.pi * f,
        "mode.mass_kg": np.ones(modes),
        "mode.role": np.zeros(modes, dtype=np.uint8),
        "string.note": np.full(strings, C4, dtype=np.uint8),
        "string.unison": np.arange(strings, dtype=np.uint8),
        "port.weight": weight,
        "port.compliance": 0.5 * (give + give.T),
        "mic.place_m": np.array([[0.35, -0.40, 2.5], [0.05, 0.45, 2.5]]),
        "mic.acceleration": 0.01 * rng.standard_normal((2, modes)),
        "mic.velocity": 30.0 * rng.standard_normal((2, modes)),
    }


def exact_sound(spec: Any, struck: int, board: dict[str, np.ndarray], s: np.ndarray) -> np.ndarray:
    """The pressure at the microphones for each newton of the hammer on one of C4's strings, at the
    complex frequencies s [1/s], shape (2, len(s)): strings, bridge and board solved together, from
    the strings' physics and the board's table, with no time step in it.

    With D = s^2 + 2 sigma s + omega^2 for any mode, a string whose end at the bridge moves by U
    and which the hammer pushes with E at the fraction x of its length needs there the force
    R = K U + G E (cb_string.hpp's matrices, solved for the modes):

        K = mu L s^2 / 3 + T / L - sum_n s^4 b_n^2 / (m D_n),   m = mu L / 2,
        G = sum_n s^2 b_n h_n / (m D_n) - x,                    b_n = mu L (-1)^(n+1) / (n pi).

    The board gives way to the opposite of these forces, U = -C R, where C is the sum of its modes,
    w_k w_k^T / (m_k D_k), and what the table's compliance at rest has beyond that sum at s = 0.
    The hammer pushes down and a little to the side: -cos(tilt) of E on the vertical axis and
    sin(tilt) on the other (board_frame.hpp). And its push reaches partial n cos(pi f_n T) times
    too weakly, with T the engine's step: a known error of the step, so the reference makes it
    too, until ADR-0006 7's correction is in."""
    key = spec.keys[C4 - 21].key
    strings, sz = key.unison, s[:, None]
    tilt = np.arctan2(key.hammer.horizontal_fraction, 1.0 - key.hammer.horizontal_fraction)
    push = (-np.cos(tilt), np.sin(tilt))
    end = np.zeros((len(s), 2 * strings), dtype=complex)  # K, a string and its two axes by columns
    blow = np.zeros_like(end)  # G E for E = 1 N
    for u in range(strings):
        for axis in (0, 1):
            row, physics = bdsmcore.piano_string(spec, C4, u, axis), key.strings[u]
            n = np.arange(1, row["modes_kept"] + 1)
            f, sigma = row["freq_hz"][: len(n)], row["decay_per_s"][: len(n)]
            mu = physics.density_kg_m3 * np.pi * physics.core_diameter_m**2 / 4.0
            kg = (mu + physics.winding_mass_kg_m) * physics.length_m
            b = kg * (-1.0) ** (n + 1) / (n * np.pi)
            d = 0.5 * kg * (sz**2 + 2.0 * sigma * sz + (2.0 * np.pi * f) ** 2)
            column = axis * strings + u
            end[:, column] = kg * s**2 / 3.0 + row["boundary_stiffness_n_m"]
            end[:, column] -= s**4 * np.sum(b**2 / d, axis=1)
            if u == struck:
                h = row["hammer"][: len(n)] * np.cos(np.pi * f / FS)
                through = s**2 * np.sum(b * h / d, axis=1) - key.hammer.strike_position
                blow[:, column] = push[axis] * through
    w, omega = board["port.weight"], 2.0 * np.pi * board["mode.freq_hz"]
    beyond = board["port.compliance"] - (w / (board["mode.mass_kg"] * omega**2)) @ w.T
    out = np.zeros((2, len(s)), dtype=complex)
    for i, z in enumerate(s):
        per_newton = 1.0 / (
            board["mode.mass_kg"] * (z**2 + 2.0 * board["mode.decay_per_s"] * z + omega**2)
        )
        give = (w * per_newton) @ w.T + beyond
        moved = np.linalg.solve(np.eye(2 * strings) + give * end[i], -give @ blow[i])
        q = per_newton * (w.T @ -(end[i] * moved + blow[i]))
        out[:, i] = (board["mic.acceleration"] * z**2 + board["mic.velocity"] * z) @ q
    return out


@pytest.mark.parametrize("struck", [0, 1, 2])
def test_a_key_on_a_computed_board_sounds_as_the_exact_answer(struck: int) -> None:
    """C4 with one of its three strings struck, the other two hanging out of the felt's reach. The
    hammer's force is known then, and all that follows is linear: the string, its place on the
    bridge, the board, the other two strings that ring with it, the microphones. So the sound per
    force has an exact answer, and the piano must give it: within 0.15% up to 2 kHz and 1% up to 8.
    So little is enough to see the strings' own loss off by a tenth, the board's by a fiftieth, or
    a sign turned round between the two axes, which no energy book can show.

    The two are compared at s = s0 + i omega, not on the imaginary axis: with s0 = 12 / s the
    render's end, 1.4 s on, weighs e^-16, and nothing needs to have died away by then."""
    spec = bdsmcore.default_piano_spec(float(FS))
    for i, k in enumerate(spec.keys):
        k.present = 21 + i == C4
    spec.high_band = spec.fdn = spec.case_noise = False
    spec.set_highest_damped_note(0)
    spec.keys[C4 - 21].hammer_gap_m = [0.0 if u == struck else 5.0e-3 for u in range(3)]
    spec.keys[C4 - 21].key.substeps = 1
    board = one_keys_board(3)
    piano = bdsmcore.PianoD(spec, bdsmcore.FullBoard(mode_table.to_bytes(board), float(FS)))
    n, s0 = 1 << 16, 12.0
    r = piano.render(n, [(0, note_on(C4, 76))], parts=True, watch=C4)
    assert 0.0 < np.max(r["compression"]) < 2.0e-3  # far less than the others' distance

    fades = np.exp(-s0 * np.arange(n) / FS) / FS
    f = np.fft.rfftfreq(n, 1.0 / FS)
    at = np.flatnonzero((f > 40.0) & (f < 8000.0))[::4]
    force = np.fft.rfft(r["force"] * fades)[at]
    want = exact_sound(spec, struck, board, s0 + 2j * np.pi * f[at]) * force
    got = np.fft.rfft(r["board"] * fades, axis=1)[:, at]
    for low, high, within in ((40.0, 2000.0, 1.5e-3), (2000.0, 8000.0, 1e-2)):
        band = (f[at] >= low) & (f[at] < high)
        off = np.linalg.norm((got - want)[:, band], axis=1) / np.linalg.norm(want[:, band], axis=1)
        print(f"string {struck}, {low:.0f} to {high:.0f} Hz: {100.0 * off} % off")
        assert np.all(off < within), (low, high, off)


# --------------------------------------------------------------------------- the unisons

CHORD = (48, 55, 60, 64, 67, 72, 76, 79)  # C3 G3 C4 E4 G4 C5 E5 G5


def chord_swing(even_offsets: bool = False, even_steel: bool = False) -> F.Swing:
    """How the partials of a loud chord beat between 0.7 and 8 kHz, at the first mic: its eight keys
    alone on the board, struck together at velocity 110 and held for three seconds. even_offsets:
    tuned +1, 0 and -1 cent on every key; even_steel: the three strings of a key equally stiff."""
    spec = bdsmcore.default_piano_spec(float(FS))
    for i, key in enumerate(spec.keys):
        key.present = 21 + i in CHORD
        if even_steel:
            key.key.strings = bdsmcore.default_piano_key(21 + i, float(FS)).strings
        if even_offsets:
            key.key.detune_cents = [1.0, 0.0, -1.0]
    lines = np.sort(np.concatenate([bdsmcore.piano_string(spec, n, 1)["freq_hz"] for n in CHORD]))
    apart = np.diff(lines, prepend=-np.inf, append=np.inf)
    alone = (apart[:-1] > 40.0) & (apart[1:] > 40.0)
    lines = lines[alone & (lines > 700.0) & (lines < 8000.0)]
    r = bdsmcore.PianoD(spec).render(3 * FS, [(0, note_on(n, 110)) for n in CHORD])
    return F.partial_swing(r["out"][0], FS, lines)


def test_the_partials_of_a_loud_chord_do_not_beat_together() -> None:
    """Every unison has offsets and steel of its own (unison_table.hpp), so each partial beats by
    itself, by 5.0 dB rms, and all together by 0.6: no more than 34 partials that know nothing of
    one another have in common (5.0 / sqrt(34) is 0.9). With the same unison on every key, as it was
    until 2026-12-23, their dips come together at the same products of frequency and time and sweep
    down through the sound like a flanger's: 5.5 dB. Both parts of the table work: with its offsets
    alone it is 1.6 dB, with its steel alone 1.4, so the bound of 1.2 notices if either is gone."""
    both = chord_swing()
    assert both.common_db < 1.2 and both.own_db > 2.5, both
    even = chord_swing(even_offsets=True, even_steel=True)
    assert even.common_db > 4.0, even
    offsets, steel = chord_swing(even_steel=True), chord_swing(even_offsets=True)
    assert max(offsets.common_db, steel.common_db) < 0.6 * even.common_db, (offsets, steel)
    print("\ncommon and own swing [dB]:", both, even, offsets, steel)


# --------------------------------------------------------------------------- the dampers


def longest_ring(row: Any, damping: Any, top_hz: float = 4000.0) -> float:
    """The T60 [s] of what dies away last in a string with both ends held still and a felt on it:
    the slowest eigenvalue of q'' + (2 Sigma + D) q' + Omega^2 q = 0, over the partials below
    top_hz. D is the felt's damping matrix over the modal mass."""
    keep = row["freq_hz"] < top_hz
    w = 2.0 * np.pi * row["freq_hz"][keep]
    loss = np.diag(2.0 * row["decay_per_s"][keep]) + damping[np.ix_(keep, keep)]
    still = np.zeros_like(loss)
    slowest = np.linalg.eigvals(np.block([[still, np.diag(w)], [-np.diag(w), -loss]])).real.max()
    return float(np.log(1000.0) / -slowest)


def spread_felt(wave: Any, phase: Any, position: float, half: float) -> Any:
    """A felt that resists the string at every point of its length, over the modal shapes sin(wave_n
    u + phase_n), n pi u where a string is alike from pin to pin: the mean of the product of any two
    of them for u within `half` of `position` (fractions of the string)."""
    minus, plus = wave[:, None] - wave[None, :], wave[:, None] + wave[None, :]
    apart, both = phase[:, None] - phase[None, :], phase[:, None] + phase[None, :]
    return 0.5 * (
        np.cos(minus * position + apart) * np.sinc(minus * half / np.pi)
        - np.cos(plus * position + both) * np.sinc(plus * half / np.pi)
    )


def test_no_partial_rings_on_under_its_damper() -> None:
    """Below 4 kHz nothing in a damped string rings longer than 0.9 s (T60), on any of the 69 keys
    that have a damper, and each key's longest time is a spread-out felt's to a hundredth (1.000 to
    1.012 of it).

    A damper lies at about an eighth of its string, where the 8th partial has a node: that partial
    turns the string about the middle of the felt and hardly lifts it. So it matters that the
    string feels the felt at two points, its average motion there and what the average leaves. With
    the average alone, as it was until 2026-12-23, a partial would ring for more than 10 s on 25
    keys; with one point that has the loss of both, as it was for two days after, the longest time
    was off by up to a twentieth and half of all partials by more than 7% (now 3%)."""
    spec = bdsmcore.default_piano_spec(float(FS))
    ring, felt, average = [], [], []
    for note in range(21, 90):
        key = spec.keys[note - 21]
        row = bdsmcore.piano_string(spec, note)
        s = key.key.strings[0]
        place, half = key.damper.position, 0.5 * key.damper.width_m / s.length_m
        shapes = [s.partial(n) for n in range(1, len(row["freq_hz"]) + 1)]
        wave, phase = np.array([[p.wave, p.phase] for p in shapes]).T
        # Both sides of each matrix are over the root of a partial's mass.
        full, light = row["damper_full_kg_s"], 1.0 / np.sqrt(row["mass_kg"])
        middle = np.sin(wave * place + phase) * np.sinc(wave * half / np.pi) * light
        points = [row[name] * light for name in ("damper", "damper_rest")]
        ring.append(longest_ring(row, full * sum(np.outer(w, w) for w in points)))
        spread = spread_felt(wave, phase, place, half) * np.outer(light, light)
        felt.append(longest_ring(row, full * spread))
        average.append(longest_ring(row, full * np.outer(middle, middle)))
    ratio = np.array(ring) / np.array(felt)
    assert max(ring) < 1.0, (21 + int(np.argmax(ring)), max(ring))
    assert ratio.min() > 0.995 and ratio.max() < 1.02, (ratio.min(), ratio.max())
    assert sum(t > 5.0 for t in average) > 10  # so the first assertion can tell the two apart


# --------------------------------------------------------------------------- T9


def string_energies(piano: Any, note: int, unison: int) -> list[float]:
    """The energy of each string of a key [J], both polarizations."""
    return [piano.string_state(note, u, p)["energy"] for u in range(unison) for p in (0, 1)]


def partial_energies(piano: Any, note: int, unison: int, n: int) -> list[float]:
    """The energy of partial n of each string of a key [J]: m v^2 / 2 + k q^2 / 2 of its mode."""
    out = []
    for u in range(unison):
        for p in (0, 1):
            s = piano.string_state(note, u, p)
            q, v = s["q"][n - 1], s["v"][n - 1]
            out.append(0.5 * s["mass"][n - 1] * v * v + 0.5 * s["stiffness"][n - 1] * q * q)
    return out


def t9_run(cls: Any, velocity: int, hold: bool) -> t9.T9Run:
    """C4 struck on the whole piano, C3 held silently or left under its damper. The run is recorded
    at the one sample T9 reads: 200 ms after the hammer meets C4's strings."""
    spec = bdsmcore.default_piano_spec(float(FS))
    piano = cls(spec)
    if hold:
        assert piano.hold_silently(C3)
    piano.render(480)
    r = piano.render(480, [(0, note_on(C4, velocity))], watch=C4)
    onset = t9.contact_onset(r["force"])
    last = onset + round(t9.T9_AT_S * FS)
    piano.render(last + 1 - 480)  # through sample `last` after the note-on
    columns = {}
    for name, energies in (
        ("c3", string_energies(piano, C3, spec.keys[C3 - 21].key.unison)),
        ("c4", string_energies(piano, C4, spec.keys[C4 - 21].key.unison)),
        ("c3_partial2", partial_energies(piano, C3, spec.keys[C3 - 21].key.unison, 2)),
    ):
        columns[name] = np.zeros((len(energies), last + 1))
        columns[name][:, last] = energies
    return t9.T9Run(fs=FS, onset=onset, **columns)


@pytest.mark.parametrize("cls", [bdsmcore.PianoF, bdsmcore.PianoD], ids=["float", "double"])
@pytest.mark.parametrize("velocity", [112, 127])
def test_t9_sympathetic_resonance(cls: Any, velocity: int) -> None:
    """T9. Held, C3's strings take up energy to 11.0 dB below C4's own (the bound: 40). Damped, they
    hold 26.7 dB less than held, and their partial 2, C4's fundamental, 25.1 dB less (at least 20
    for both; measured on 2026-12-24). Partial 2 was asked for 30 dB until 2026-12-23, a number
    found with a damper that stops C3 in 0.1 s; the table's takes 0.26 s (ADR-0002, question 4)."""
    held_run, damped_run = t9_run(cls, velocity, True), t9_run(cls, velocity, False)
    held = t9.held(held_run)
    damped = t9.damped(held_run, damped_run)
    assert held.passed, held
    assert damped.passed, damped
