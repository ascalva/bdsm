#pragma once
// -- Output / MicBand: from the board to a microphone above 1.7 kHz, one band of frequencies ----------------
// OBJECT:    MicBand, which works out for a new place of a microphone how each pattern of the bridges is
//            heard there, in one of three bands of frequencies above 1.7 kHz: the pressure that the
//            microphone, used as a source, makes on the board; how much of it each of the board's waves
//            takes; and what the bridges have to do with those waves, which a file holds.
// INVARIANT: the result depends on the file, the ways and the request alone, not on how the pieces of the
//            work are shared between threads or in which order each phase's are done. begin() and the pieces
//            neither allocate nor lock nor call the system.
// ENFORCED:  test: test_mic_band.cpp's "one wave of the board over an endless mirror", which holds the band
//            against an integral that is summed by hand, "two curves are a pattern", "pieces in any order"
//            and "two kinds of patterns" (each sounds as if it were alone); test_mic_builder.cpp's "any
//            number of workers" (the whole builder on several threads).
// SEE:       ADR-0007 3.2, 13.3 and 13.4 (the method, and how far it is off); mic_ways.hpp (the ways);
//            mic_kernels.hpp (the products); tools/bdsmtools/mics/bands.py (who makes the file, and what its
//            numbers mean); L. Greengard and J.-Y. Lee, "Accelerating the nonuniform fast Fourier
//            transform", SIAM Review 46 (2004), for the way with bumps, and A. Barnett, J. Magland and L.
//            af Klinteberg, SIAM Journal on Scientific Computing 41 (2019), for their shape.
//
// What is wanted. A force of one newton in pattern q of the bridges makes the board move with an acceleration
// A(x, y), and every piece of the board sends sound to the microphone. By reciprocity we may put a source
// where the microphone is and ask what pressure p(x, y) it makes on the board, upper face less lower one:
//
//   T_q(f) = integral over the board of rho A(x, y) p(x, y) dx dy                          [Pa per N]
//
// A and p are both sums of the board's waves sin(i pi x / a) sin(j pi y / b), i half waves along and j
// across, n for short. So T_q is a sum over them of what the place does times what the bridges do:
//
//   F_n(f) = integral of p(x, y) sin(i pi x / a) sin(j pi y / b) dx dy        from the place: worked out here
//   T_q(f) = sum_n B_qn(f) F_n(f)                                             B from the file
//
// The five steps, for one place:
//
// 1. Arrivals. The sound comes along the ways of mic_ways.hpp. A way of length L from the eye to a cell of
//    the board arrives after L / c with the strength e^(-mu (L - L0)) / (2 pi L) times what the microphone's
//    pattern makes of its direction; 1/(2 pi) and not 1/(4 pi), because the board reflects it. Each cell
//    keeps a history of what arrives, the sound's own frequency taken out: turned down by the middle of the
//    band, a band that is 2.5 kHz wide needs no more than 3,000 numbers a second. An arrival falls between
//    two of them, so it is written as a smooth bump over four or five.
// 2. One Fourier transform for each cell takes the histories to the band's frequencies. The bump's own
//    spectrum, known beforehand, is divided out.
// 3. At each frequency, sums over sines across the board and then along it: F_n.
// 4. The sum over n. Of up to 8,600 waves a place hears one or two thousand at each frequency, those whose
//    sound happens to run its way. choose() sees which from F_n, and only their columns of B are read.
// 5. Back into time, for eight patterns at a time: the response of each pattern as samples at 48 kHz.
//
// The window. The band's frequencies lie 1/window apart, so its responses repeat after the window: 43, 32 and
// 21 ms in the three bands, long enough for the last reflection to arrive and for the board to die away. The
// response begins kLead samples before the first sound, because the band's edges ring a little before it.
//
// While the hand moves the two upper bands take only every second frequency, so their windows and histories
// are half as long, and leave out more waves. That halves the time.
//
// Pieces. Steps 1 to 3 (the sums across) go by four rows of cells, the rest of 3 and 4 by four frequencies,
// 5 by eight patterns. The pieces of each of the three phases depend on nothing but the phase before, and
// write to places of their own. So several threads may take them, each with a scratch of its own.
//
// Two kinds of patterns. The full piano's strings pull their bridges along themselves as well
// (mic_pulls.hpp). The file has patterns of their own for these pulls, with waves of their own and a B of
// their own. The sound field on the board is the same for both, so steps 1 and 2 and the sums of step 3 are
// made once, for all the waves that either kind wants; 4 and 5 go through both, first the pulls up and down
// and across.
//
// Which bands there are. The first one runs from 1.7 to 4.2 kHz, the second from there to 8.2 kHz and the
// third to 14 kHz. For a board that moves in waves as short as the air's, straight ways are no good in the
// first one, nor at the second one's beginning: the air is solved for up to 4.7 kHz, a grid of mic_low.hpp
// takes the first one's place, and the file has only the other two, the second from where that grid ends.
//
// Not here: the sound below the bands (mic_low.hpp); how they are joined (mic_builder.hpp).

#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_kernels.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/output/mic_ways.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::output {

/// The rate at which the builder works out every response [Hz], whatever rate the engine runs at.
inline constexpr double kMicRate = 48000.0;
/// The largest number that the microphones' files may hold: single precision can still square it.
inline constexpr double kMicMost = 1e12;

/// One microphone at one place, in the form in which the bands and the grids below them need it.
struct MicShot {
  Vec3 place;             ///< where it is [m]
  Vec3 aim;               ///< the way it points: a unit vector
  double pressure = 1.0;  ///< the ideal kind's share of the pressure, A: 1 an omni, 0.5 a cardioid
  double motion = 0.0;    ///< and of the air's motion, B: 0 and 0.5
  /// A real kind's curves instead: real and imaginary part of A, then of B, for every frequency of the bands
  /// and then of the grids; null for the ideal kind.
  const float* curves = nullptr;
  bool moving = false;       ///< the hand moves: quicker and rougher
  double first_s = 0.0;      ///< when the first sound comes: the way to the nearest point of the board over c
  double straight_m = 0.0;   ///< the way from which on the air's loss counts
  double sound_m_s = 343.0;  ///< c
  double absorb_per_m = 0.0;  ///< mu, what the pressure loses for each meter above 1.7 kHz
};

/// One band (the overview). init() at plan time; begin() for each place, on one thread; then the pieces of
/// gather(), all of them; then those of answer(), then those of back().
class MicBand {
 public:
  static constexpr int kBands = 3;     ///< bands that a file may have; the first one may be missing
  static constexpr int kTogether = 4;  ///< rows of cells, or frequencies, in one piece
  static constexpr int kLead = 24;     ///< the response begins so many samples before the first sound

  // -- Plan time --------------------------------------------------------------------------------------------

  /// Whether the board's file has a band `number`. One that is not there is never init()ed: it has no pieces
  /// and no samples.
  [[nodiscard]] static bool there(const ModeTable& file, int number) noexcept;
  /// The name of the first array of band `number` that is missing from the board's file or does not fit the
  /// others; null if there is none. What the file has for pulls that are not asked for does not count.
  [[nodiscard]] static const char* missing(const ModeTable& file, int number,
                                           MicPulls pulls = MicPulls::two) noexcept;
  /// The bytes of arena that init() takes; for a file without anything missing.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& file, int number,
                                                  MicPulls pulls = MicPulls::two) noexcept;
  /// Takes band `number` from the board's file, whose bytes must stay where they are: the answers are read
  /// from there each time. invalid_argument if something is missing, out_of_memory if the arena is too small.
  Status init(Arena& arena, const ModeTable& file, int number, MicPulls pulls = MicPulls::two) noexcept;

  /// Bytes of scratch, at a multiple of 64, that a thread needs for any piece.
  [[nodiscard]] std::size_t scratch() const noexcept { return scratch_; }
  /// Frequencies in the band: so many entries of a kind's curves are its own.
  [[nodiscard]] int frequencies() const noexcept { return frequencies_; }
  /// Frequency i [Hz].
  [[nodiscard]] double frequency_hz(int i) const noexcept { return (first_ + i) / window_s_; }
  /// The patterns that it answers for, in groups of eight: the first ones of either kind.
  [[nodiscard]] int groups() const noexcept { return groups_; }
  /// How many of these groups are for the pulls up and down and across. They come first; behind them come
  /// those for the pulls along the strings.
  [[nodiscard]] int others() const noexcept { return kind_[0].groups; }
  /// The groups of one kind from the file, before init().
  [[nodiscard]] static int groups(const ModeTable& file, int number, bool along) noexcept;

  // -- For each place ---------------------------------------------------------------------------------------

  /// Ready for a new place: how much of the band is worked out.
  void begin(bool moving) noexcept;

  /// Pieces of the first phase: four rows of cells each.
  [[nodiscard]] int gathers() const noexcept { return nx_ / kTogether; }
  /// What arrives at four rows of cells, and how much of each wave across the board it has. `curves`: where
  /// the band's own entries of the shot's curves begin.
  void gather(int piece, const MicWays& ways, const MicShot& shot, int curves, std::byte* scratch) noexcept;

  /// Pieces of the second phase: four frequencies each.
  [[nodiscard]] int answers() const noexcept { return (used_ + kTogether - 1) / kTogether; }
  /// What the board's patterns make of it, at four frequencies.
  void answer(int piece, std::byte* scratch) noexcept;

  /// Pieces of the third phase: eight patterns each.
  [[nodiscard]] int backs() const noexcept { return groups_; }
  /// Eight patterns' responses.
  void back(int piece, std::byte* scratch) noexcept;

  // -- The result -------------------------------------------------------------------------------------------

  /// Samples in the window, at kMicRate: the responses repeat after so many.
  [[nodiscard]] int turn() const noexcept { return turn_; }
  /// How many of them count: in the rest the edges of the next turn ring already.
  [[nodiscard]] int samples() const noexcept { return turn_ - ringing_; }
  /// The last so many of those fade out.
  [[nodiscard]] int fade() const noexcept { return ringing_ / 2; }
  /// The responses for one newton during one sample [Pa]: sample t, from kLead samples before the first sound
  /// on, group g of eight patterns.
  [[nodiscard]] const float* at(int t, int g) const noexcept {
    return time_ + (static_cast<std::ptrdiff_t>(t) * groups_ + g) * 8;
  }

 private:
  static constexpr int kGroup = 16;  ///< so many neighboring frequencies share a choice of waves

  static constexpr int kKinds = 2;  ///< of patterns: for the pulls up and down and across, and along

  /// The waves that the file has for sixteen neighboring frequencies and one kind of patterns, and what it
  /// says about them. `filled` stands for the number of waves filled up to a multiple of eight.
  struct Group {
    int waves = 0;                        ///< how many
    const std::int32_t* place = nullptr;  ///< [waves]: where each lies among the sums over sines
    const std::byte* answer = nullptr;    ///< B in bytes, from the first frequency on; they lie in the file
    const float* scale = nullptr;         ///< [frequency][filled]: what 1 in B is worth, a cell's area in it
    const float* power = nullptr;         ///< [frequency][filled]: the sum of |B|^2 over the patterns
  };
  /// Which sums over sines are made at sixteen neighboring frequencies: those that a wave of either kind
  /// needs.
  struct Sums {
    int across = 0;                       ///< the most half waves across the board that a wave has
    const std::int32_t* reach = nullptr;  ///< [most_j_]: for each j the most half waves along, or 0
  };
  /// One kind of patterns.
  struct Kind {
    const Group* group = nullptr;  ///< [frequencies / kGroup, rounded up]
    int first = 0;                 ///< the groups of eight patterns before its own
    int groups = 0;                ///< its patterns in groups of eight; even; 0: the kind is not asked for
  };
  /// How many there are of everything, as the file says it or the builder chooses it.
  struct Shape;
  /// A band's arrays in the file.
  struct Arrays;
  /// The tables that init() fills in.
  struct Tables;
  /// Finds room for them and for what the three phases hand on.
  Tables lay_out(Taker& taker, const Shape& s) noexcept;
  /// init()'s first step: the lengths, and what a place may leave out.
  void take_sizes(const Arrays& a, const Shape& s, int number) noexcept;
  /// Its second: each group's waves, and what the file's bytes are worth.
  void take_groups(const Arrays& a, const Shape& s, const Tables& t) noexcept;
  /// Its third: the bump at every place between two numbers of a history.
  void take_bumps(const Tables& t) noexcept;
  /// How sharply a bump falls off, beta: the most that leaves its spectrum clear of the band.
  [[nodiscard]] double sharpness() const noexcept;

  /// Where the parts of a thread's scratch lie, for each of the three phases.
  struct Gather;
  struct Answer;
  struct Back;

  /// Step 4 for one kind of patterns: their sums over the waves, at the four frequencies of a piece.
  void sum_over_waves(const Kind& kind, int piece, Answer& s) noexcept;

  /// The histories of one row of cells, and their spectra: lines [four frequencies][cell]{real, imaginary}.
  void row_of_cells(int row, const MicWays& ways, const MicShot& shot, int curves, Gather& s,
                    float* lines) const noexcept;
  /// One region's arrivals at a row of cells, written into the histories.
  void arrive(const MicRegion& region, int row, const MicWays& ways, const MicShot& shot,
              Gather& s) const noexcept;
  /// The histories of eight cells, from `cell` on, into frequencies: re, im [bin][cell]. `from`: the
  /// histories' real and imaginary parts.
  void to_frequencies(const float* const (&from)[2], int cell, float* re, float* im,
                      float* work) const noexcept;

  // The band, in frequency and in time:
  int first_ = 0;          ///< the number of the first frequency, which is even
  int frequencies_ = 0;    ///< how many there are
  double window_s_ = 0.0;  ///< after so long the responses repeat [s]
  int out_ = 0;            ///< samples in the window at rest
  int ringing_ = 0;        ///< samples at the window's end that belong to the next turn's edges

  // The board, cut into cells, and its waves:
  int nx_ = 0, ny_ = 0;          ///< cells along and across
  float dx_ = 0.0F, dy_ = 0.0F;  ///< a cell's sides [m]
  int most_i_ = 0, most_j_ = 0;  ///< the most half waves along and across that any wave has
  int widest_ = 0;               ///< the most waves that a group has, filled up to eights
  int groups_ = 0;               ///< patterns of both kinds in groups of eight; even

  // A cell's history:
  int length_ = 0;               ///< its numbers at rest
  int middle_ = 0;               ///< the number of the frequency that it is turned down by; even
  int taps_ = 0;                 ///< numbers that a bump covers
  const float* bump_ = nullptr;  ///< [kBump + 1][8]: a bump at each place between two numbers

  // What makes a table quicker:
  float share_[2] = {};  ///< the part of the energy that may be left out: at rest, while the hand moves
  bool halves_ = false;  ///< every second frequency does while the hand moves

  // What the phases work with, and what they hand on:
  Kind kind_[kKinds];           ///< the pulls up and down and across; and along the strings
  const Sums* sums_ = nullptr;  ///< [frequencies / kGroup, rounded up]
  RealFft<float> to_f_[2];      ///< of a history's length: at rest, and half as long
  RealFft<float> to_t_[2];      ///< of the window: the same
  SineSums along_, across_;     ///< of nx_ and ny_ cells
  float* rows_ = nullptr;       ///< [four frequencies][j - 1][row of cells][4]{re, im}: phase 1 to 2
  float* sound_ = nullptr;      ///< [frequency]{re, im}[pattern]: phase 2 to 3
  float* time_ = nullptr;       ///< [sample][pattern]: the result
  std::size_t scratch_ = 0;     ///< scratch()

  // This place:
  int every_ = 1;        ///< 2: only every second frequency
  int used_ = 0;         ///< frequencies that are worked out
  int turn_ = 0;         ///< samples in the window
  bool moving_ = false;  ///< as begin() was told
};

}  // namespace bdsm::output
