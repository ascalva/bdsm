#pragma once
// -- Output / MicLow: from the board to a microphone as far up as the air is solved for, one grid -----------
// OBJECT:    MicLow, which works out for a new place of a microphone how each pattern of the bridges is heard
//            there at low frequencies, on one of two or three grids of them: what a set of sources round the
//            piano gives the microphone, how that drives each of the board's lower modes, how those ring, and
//            what all the higher modes add.
// INVARIANT: a mode rings as its equation says, whatever the slow rate at which it is stepped: its drive is
//            corrected for the step beforehand. The result depends on the files and the request alone, not
//            on how the pieces of the work are shared between threads or in which order each phase's are
//            done. The pieces neither allocate nor lock nor call the system.
// ENFORCED:  test: test_mic_low.cpp's "a mode rings as its equation says", "a source is a dipole and its
//            mirror image", "a grid without modes", "the grid's own modes, and two curves", "pieces of a
//            grid in any order", "two kinds of patterns on a grid" (each sounds as if it were alone) and
//            "patterns along the strings that do not fit are refused".
// SEE:       ADR-0007 3.2, 13.3 and its derivations (the elements, and why the solution serves every place);
//            mic_band.hpp (the frequencies above); mic_kernels.hpp (the products);
//            tools/bdsmtools/mics/air.py (who makes the file, and what its numbers mean).
//
// What is wanted is what mic_band.hpp wants: the pressure T_q(f) that the microphone hears for one newton in
// pattern q. But below some kilohertz sound bends round the lid's and the rim's edges and rings between them,
// and straight ways do not tell what arrives. It has been solved for beforehand, for the board's motions one
// by one; and what the solution says is packed into sources. A few thousand dipoles close to the piano's
// surfaces together give the same sound at any place outside as the surfaces themselves.
//
// The three steps, at each frequency of the grid:
//
// 1. Sources. By reciprocity the microphone is a source of its own, and sends to each dipole
//
//      K_s = n . grad G,   G = e^(-(mu + i k) R) / (4 pi R)
//
//    R from the dipole to the microphone, n its direction, and the same once more for its mirror image under
//    the floor. A microphone that hears the air's motion takes the gradient of K_s along its aim as well.
// 2. Channels. Most of what the elements know never reaches a microphone, however strong the strings play. At
//    500 Hz 37 combinations of the sources hold all that does, at 2 kHz some 200 to 340: the channels,
//    a_c = sum_s U_cs K_s.
// 3. The board. A channel drives mode m with V_mc, and the mode answers a unit force with the acceleration
//
//      R_m(w) = -w^2 / ((i w - s) (i w - s*)),   s = -sigma + i w_d
//
//    and moves pattern q by g_mq. So T_q = sum_c a_c (sum_m g_mq R_m V_mc + rest_qc), where the file has put
//    into `rest` what all the higher modes do, and those lower ones that this grid does not step.
//
// Why modes are stepped. A mode at 60 Hz rings for a second and more, far longer than a grid's window, 160 or
// 80 ms, can hold: its frequencies are 6.25 or 12.5 Hz apart, and a response that lasts longer comes round
// and lies on top of its own beginning. The air's answer alone is short. So only that goes through the
// window, as the drive u_m of each mode, and the mode rings by its own equation, sample by sample at the
// grid's slow rate:
//
//   v[k] = u[k] + a1 v[k-1] + a2 v[k-2],   a1 = 2 e^(-sigma T) cos(w_d T),  a2 = -e^(-2 sigma T)
//
// The recursion is not an approximation. Its own response is 1 / D(w) with
//
//   D(w) = (1 - e^((s - i w) T)) (1 - e^((s* - i w) T))
//
// so a drive u = R D V a, which is short, makes v = R V a for ever after.
//
// What is not exact is that the drive ends with the window. Under a piano's lid the air itself rings: where
// the window ends it is only 33 to 54 dB below its loudest, by the grid and the place (measured on the open
// lid, 25 December 2026). And the edge between the two grids, 100 Hz wide, rings a little before the first
// sound, longer than the window's beginning is. Together that is most of the error that ADR-0007 13.4 lists
// below 2 kHz. Frequencies half as far apart would mend it, at twice the solver's work and twice the file.
//
// The last ringing. After the window no drive is left, and mode m is A e^(s t) + its conjugate from there on.
// ringing() gives A, from two samples of v; the filters' last layer is made from it (mic_tables.hpp).
//
// Two grids, or three. The fine one reaches from 0 to 600 Hz, the wide one from 500 Hz on. How far the air is
// solved for depends on the board. One that moves in waves much longer than the air's sends its sound
// straight on, and from 2.1 kHz up straight ways are good enough: there the wide grid ends (the first piano's
// plate). A computed board moves in waves as short as the air's or shorter. Most of what it does cancels
// itself out before the board, and what is left comes to a good part from the edges of board and lid, which
// straight ways do not know. For such a board the wide grid ends at 1,700 Hz, and a third one, the high grid,
// goes on to 4,700 Hz, so that the highest string's own tone lies in it as a whole (ADR-0007 13.10).
//
// The high grid steps no modes. There would be some 430 of them, and none rings as long as its window is: 80
// ms, with 60 of them behind the first sound. `rest` has them all, and joins() is nothing. What needs so
// long a window is the air, which rings between lid, board and floor up here as it does below: 30 ms after
// the first sound about a hundredth of the energy is still to come, and in every 10 ms from there on it loses
// some 6 dB (measured at places around the open lid, 26 December 2026).
//
// Where two grids meet, or a grid and a band, the file's `share` says how much of the sum each of them gives.
//
// Back to 48 kHz: sixteen samples of the slow rate make one, weighted by a sinc under a window.
//
// Two kinds of patterns. For the pulls along the strings (mic_pulls.hpp) the bridges have patterns of their
// own. The sources and the stepped modes are the same for both kinds, for the air does not ask what moves
// the board. Only g and `rest` say how a kind of pulls does it, so a file that has these patterns has both
// once more for them. The high grid steps no modes: there the channels are what its own patterns need and no
// more, and the patterns along the strings have channels of their own.
//
// Pieces: hear() takes eight frequencies, ring() eight modes or eight patterns, join() a stretch of time. The
// pieces of each phase depend on nothing but the phase before and write to places of their own.
//
// Not here: what is done with the responses (mic_builder.hpp, mic_tables.hpp).

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_band.hpp"
#include "bdsm/output/mic_kernels.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::output {

/// The modes that are stepped one by one: the board's lower ones, as the board's file has them. A view of
/// that file, once missing() has found nothing amiss.
struct MicModes {
  TableArray decay;    ///< [modes] sigma [1/s]
  TableArray angular;  ///< [modes] w_d, the damped angular frequency [rad/s]
  TableArray pattern;  ///< [modes][low patterns] g: how far a unit of the mode moves each pattern
  TableArray along;    ///< [modes][low patterns] the same for the patterns along the strings
  bool both;           ///< whether these are asked for

  /// The board's modes, and how they move the patterns for `pulls`.
  explicit MicModes(const ModeTable& board, MicPulls pulls = MicPulls::two) noexcept;
  /// The name of the first array that is missing or does not fit the others; null if there is none.
  [[nodiscard]] const char* missing() const noexcept;
  /// How many modes there are.
  [[nodiscard]] int modes() const noexcept { return static_cast<int>(decay.rows); }
  /// How many patterns they move, in groups of eight: first those for the pulls up and down and across, so
  /// many, and behind them those for the pulls along the strings.
  [[nodiscard]] int groups() const noexcept {
    return others() + (both ? static_cast<int>(along.cols / 8) : 0);
  }
  /// How many of these groups are the first.
  [[nodiscard]] int others() const noexcept { return static_cast<int>(pattern.cols / 8); }
  /// The angular frequency of mode m without its loss [rad/s], by which the modes are in order. The damped
  /// one need not rise: where the air takes most of a mode's energy it is a few percent lower.
  [[nodiscard]] double undamped(int m) const noexcept {
    const auto i = static_cast<std::size_t>(m);
    return std::hypot(decay.number(i), angular.number(i));
  }
  /// s of mode m.
  [[nodiscard]] std::complex<double> pole(int m) const noexcept {
    const auto i = static_cast<std::size_t>(m);
    return {-decay.number(i), angular.number(i)};
  }
};

/// One grid (the overview). init() at plan time; then for each place the pieces of hear(), all of them; then
/// those of ring(); then those of join().
class MicLow {
 public:
  static constexpr int kGrids = 3;      ///< grids that a file may have; the third one may be missing
  static constexpr int kTogether = 8;   ///< frequencies in one piece of hear()
  static constexpr int kStretch = 128;  ///< samples of the slow rate in one piece of join()
  static constexpr int kLead = 960;  ///< samples at kMicRate by which a window begins before the first sound
  static constexpr int kEarliest = -700;  ///< the first sample that add() may be asked for

  // -- Plan time --------------------------------------------------------------------------------------------

  /// Whether the air's file has a grid `number`. One that is not there is never init()ed: it has no pieces,
  /// and adds nothing.
  [[nodiscard]] static bool there(const ModeTable& air, int number) noexcept;
  /// The name of the first array of grid `number` that is missing from the air's file or does not fit the
  /// others or the modes; null if there is none.
  [[nodiscard]] static const char* missing(const ModeTable& air, const MicModes& modes, int number) noexcept;
  /// The bytes of arena that init() takes; for files without anything missing.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& air, const MicModes& modes, int number,
                                                  int samples) noexcept;
  /// Takes grid `number` from the air's file, whose bytes must stay where they are, for responses of
  /// `samples` samples at kMicRate from the first sound on. invalid_argument if something is missing,
  /// out_of_memory if the arena is too small.
  Status init(Arena& arena, const ModeTable& air, const MicModes& modes, int number, int samples) noexcept;

  /// Bytes of scratch, at a multiple of 64, that a thread needs for any piece.
  [[nodiscard]] std::size_t scratch() const noexcept { return scratch_; }
  /// Frequencies in the grid: so many entries of a kind's curves are its own.
  [[nodiscard]] int frequencies() const noexcept { return frequencies_; }
  /// Frequency i [Hz].
  [[nodiscard]] double frequency_hz(int i) const noexcept { return at_[i].number * step_hz_; }
  /// The patterns that it answers for, in groups of eight, of both kinds.
  [[nodiscard]] int groups() const noexcept { return groups_; }
  /// How many of these groups are for the pulls up and down and across.
  [[nodiscard]] int others() const noexcept { return others_; }

  // -- For each place ---------------------------------------------------------------------------------------

  /// Pieces of the first phase: eight frequencies each.
  [[nodiscard]] int hears() const noexcept { return (frequencies_ + kTogether - 1) / kTogether; }
  /// What the microphone hears of the sources at some frequencies, and what that drives. `curves`: where the
  /// grid's own entries of the shot's curves begin.
  void hear(int piece, const MicShot& shot, int curves, std::byte* scratch) noexcept;

  /// Pieces of the second phase: eight modes, or eight patterns, each.
  [[nodiscard]] int rings() const noexcept { return mode_groups_ + groups_; }
  /// Eight modes' ringing, or what the other modes do in eight patterns, as samples at the slow rate.
  void ring(int piece, std::byte* scratch) noexcept;

  /// Pieces of the third phase: a stretch of time each.
  [[nodiscard]] int joins() const noexcept {
    return modes_ > 0 ? (steps_ + kStretch - 1) / kStretch : 0;  // without modes there is nothing to join
  }
  /// The modes' motion made the patterns', for a stretch of time.
  void join(int piece) noexcept;

  // -- The result -------------------------------------------------------------------------------------------

  /// Adds sample t of the responses at kMicRate, for one newton during one sample [Pa]: to[group][8] for the
  /// pulls up and down and across, along[group][8] for those along the strings, which may be null if there
  /// are none. t counts from the first sound; it is kEarliest or more, and less than init()'s `samples`.
  void add(int t, float* to, float* along = nullptr) const noexcept;
  /// Adds what each stepped mode rings with once nothing drives it any more: A in A e^(s t) + its conjugate,
  /// t in seconds from the first sound, for one newton during one sample at kMicRate. a [all modes of the
  /// board].
  void ringing(std::complex<double>* a) const noexcept;

 private:
  /// One frequency.
  struct One {
    int number = 0;                 ///< it lies at number x step_hz_
    float turns_per_m = 0.0F;       ///< k / (2 pi), waves to a meter
    float loss_per_m = 0.0F;        ///< mu
    const float* source = nullptr;  ///< [6][sources, filled up to eights]: places, then directions
    Blocks16 strength;              ///< [channels][sources]
    Blocks16 drive;                 ///< [stepped modes][channels]: V
    Blocks16 rest;                  ///< [patterns][channels]
    Blocks16 along_strength;        ///< the strengths for the patterns along the strings; empty: the same
    Blocks16 along_rest;            ///< [patterns along the strings][their channels]
    float share = 0.0F;             ///< of the sum of all grids and bands
  };
  /// The grid's arrays in the file, and how many there are of everything.
  struct Arrays;
  struct Shape;
  /// The tables that init() fills in.
  struct Tables;
  /// Finds room for them and for what the three phases hand on.
  Tables lay_out(Taker& taker, const Shape& s) noexcept;
  /// init()'s first step: the sources, set after set.
  void take_sources(const ModeTable& air, const Shape& s, const Tables& t) noexcept;
  /// Its second: how each mode steps on, and how it moves the patterns.
  void take_modes(const MicModes& modes, const Tables& t) noexcept;
  /// Its third: where each frequency's numbers lie in the file, and what each mode makes of its drive there.
  void take_frequencies(const ModeTable& air, const Arrays& a, const Shape& s, const Tables& t) noexcept;
  /// The same for what only the patterns along the strings need.
  void take_along(const Arrays& a, const Shape& s, const ModeTable& air, const Tables& t) noexcept;
  /// Its fourth: the weights that bring the slow samples to kMicRate.
  void take_weights(const Tables& t) noexcept;

  /// Where the parts of a thread's scratch lie, for the first two phases; the third needs none.
  struct Hear;
  struct Ring;

  /// What each source gives the microphone at one frequency, for its pressure times `a` less its motion times
  /// `b`: re, im [sources, filled up to eights].
  void sources(const One& one, const MicShot& shot, std::complex<float> a, std::complex<float> b, float* re,
               float* im) const noexcept;

  // The grid, in frequency and in time:
  double step_hz_ = 0.0;  ///< from one frequency to the next
  int frequencies_ = 0;   ///< how many
  One* at_ = nullptr;     ///< [frequencies]
  double rate_ = 0.0;     ///< the slow rate [Hz]: size_ x step_hz_
  int size_ = 0;          ///< samples of it in the window
  int steps_ = 0;         ///< samples of it that are worked out

  // The sources:
  double floor_m_ = 0.0;   ///< z of the floor, which mirrors them
  int most_sources_ = 0;   ///< at any frequency
  int most_channels_ = 0;  ///< the same

  // The stepped modes and the patterns:
  int first_ = 0;                               ///< the first of the board's modes that is stepped here
  int modes_ = 0;                               ///< how many of them
  int mode_groups_ = 0;                         ///< the same in groups of eight
  int groups_ = 0;                              ///< patterns of both kinds in groups of eight
  int others_ = 0;                              ///< how many of these are for the pulls up, down and across
  const std::complex<double>* pole_ = nullptr;  ///< [mode of the grid]: s
  const float* again_ = nullptr;                ///< [group of modes]{8 of a1, 8 of a2}
  const float* answer_ = nullptr;  ///< [frequency][group of modes]{8 real, 8 imaginary}: share x R D
  const float* moves_ = nullptr;   ///< [mode of the grid][pattern of either kind]: g

  // Back to kMicRate:
  RealFft<float> to_t_;             ///< of size_ samples
  int phases_ = 1;                  ///< after so many samples at kMicRate the slow samples lie as before
  const float* between_ = nullptr;  ///< [phase][16]: weights of the slow samples round one at kMicRate

  // What the phases hand on:
  float* drive_ = nullptr;   ///< [group of modes]{real, imaginary}[bin][8]: phase 1 to 2
  float* rest_ = nullptr;    ///< [group of patterns], the same
  float* motion_ = nullptr;  ///< [step][mode]: phase 2 to 3
  float* time_ = nullptr;    ///< [step][pattern]: the result
  std::size_t scratch_ = 0;  ///< scratch()
};

}  // namespace bdsm::output
