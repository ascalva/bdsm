#pragma once
// -- Output / microphone levels: how loud the instrument is, read from a filter table -----------------------
// OBJECT:    loudness_of(), which tells how loud a microphone hears the instrument from its table alone,
//            before anybody has played a note through it; and scale(), which makes a table louder.
// INVARIANT: a table made r times louder is r times as loud. The number does not depend on the sample rate,
//            nor on when the sound arrives.
// ENFORCED:  test: test_mic_level.cpp's "the loudness is that of what the filters play", at two sample rates,
//            and "each tone counts as its weight says".
// SEE:       mic_placer.hpp (its user: a level that stays while a microphone moves); mic_plan.hpp (what the
//            numbers of a table are); ADR-0007 6; ITU-R BS.1770 (what the measurement below calls loud).
//
// What for. Close to the strings a microphone hears the piano some twenty decibels louder than from the other
// end of the room. Whoever compares two places wants to hear how they differ otherwise, and the louder one
// always seems the better one. So the player may have the level taken back; and for that it has to be known
// as soon as the table is there.
//
// How. Nobody knows what will be played. But over some time the strings push in all patterns of the bridges
// about alike, and less and less high up. For forces that are independent of each other, each with a spectrum
// w(f) [N^2/Hz], the mean square of the pressure is
//
//   loudness^2 = sum_q integral |H_q(f)|^2 w(f) df = (fs / N) sum_q sum_p sum_k w(f_k) |T_qp(k)|^2   [Pa^2]
//
// with H_q the response of pattern q and T_qp(k) the table's numbers: bin k, f_k = k fs / N, of its part p.
// (The parts follow each other in time, so their energies add up. N is the block's length in the part's
// layer.) The first parts are only a few milliseconds long, and their spectra are blurred: a bass tone counts
// 1 dB too little, one at 4 kHz 2.5 dB too much. The weight is that of the forces and that of the ear in one:
//
//   w(f) = [x^2 / (1 + x^2)]^2 / (1 + y^2)^1.5,   x = f / 35 Hz, y = f / 500 Hz
//
// It says that nobody hears much below 35 Hz, and that a string's force falls by 9 dB in each octave above
// 500 Hz.
//
// How well. A passage of piano music was played to an omni and a cardioid at 20 places, from a hand's breadth
// over the strings to five meters away. The loudest was 22 dB over the softest after BS.1770, and this number
// followed the passage with a spread of 0.7 dB, 1.3 dB at worst (25 December 2026, ADR-0007's evidence).

#include <span>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_plan.hpp"

namespace bdsm::output {

/// How loud a microphone with this table hears the instrument (the overview) [Pa]. It reads the whole table,
/// some megabytes: not for the audio thread.
[[nodiscard]] double loudness_of(const MicPlan& plan, std::span<const double> table) noexcept;

/// Every number of the table times `gain`.
void scale(std::span<double> table, double gain) noexcept;

}  // namespace bdsm::output
