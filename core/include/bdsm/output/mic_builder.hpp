#pragma once
// -- Output / MicBuilder: a microphone's filter table for any place, quickly enough to follow a hand --------
// OBJECT:    MicBuilder, which makes the table that MicFilters needs for a microphone at a new place, with a
//            new aim, pattern or kind, from two files: one about the board, one about the air round the piano
//            with its lid in one state.
// INVARIANT: a table and its delay depend on the files, the plan and the request alone, bit for bit: not on
//            how many threads share the work, nor on what was asked for before. After init() nothing
//            allocates, locks or calls the system. The builder is not for the audio thread: a table takes
//            some fifty milliseconds.
// ENFORCED:  test: test_mic_builder.cpp's "a table is the sum of its bands and grids", "any number of
//            workers", "at every sample rate the same sound", "a real kind takes its own curves", "the pulls
//            along the strings" and "a place inside a wall is moved out", for a board that fills its
//            rectangle and for one with a bent side.
//            Against the exact fields of the air it was held once, on the files of ADR-0007 13.4 and 13.10:
//            that takes gigabytes, so it is evidence and no test.
// SEE:       ADR-0007 13 (what it is for, and how right it is); mic_ways.hpp, mic_band.hpp, mic_low.hpp and
//            mic_tables.hpp (the four parts); mic_filters.hpp (who plays the table);
//            tools/bdsmtools/mics (who makes the files).
//
// What it does. Somebody takes a microphone with the mouse and moves it. For each new place the filters want
// to know how a newton in every pattern of the bridges sounds there, for three seconds. The builder works
// that out in six phases:
//
//   0  the straight ways from the place to the board, as polygons              mic_ways.hpp
//   1  what arrives at the board along them, row of cells by row of cells,     mic_band.hpp
//      and what the sources of the solved air give, frequency by frequency     mic_low.hpp
//   2  what the board makes of it, and how its lower modes ring
//   3  back into time
//   4  the bands and grids added up to one response for each pattern
//   5  the response cut into the filters' parts                                mic_tables.hpp
//
// Every phase has a number of pieces that depend only on the phases before it and write to places of their
// own. So one thread may do them one after the other (build()), or several may share each phase, if all of
// its pieces are done before the next one begins:
//
//   builder.begin(request, table);
//   for (int phase = 0; phase < builder.kPhases; ++phase)
//     // on any thread, each with a scratch space of its own, and in any order:
//     for (int i = 0; i < builder.pieces(phase); ++i) builder.piece(phase, i, scratch);
//   filters.hand_over(t, mic, builder.delay(), from);
//
// While the hand moves (MicRequest::moving) a table is rougher above 3.7 kHz and takes half the time. When
// the hand rests, the same place is asked for once more, and the better table fades in.
//
// The delay. A table begins with the first sound, onset() samples after its beginning, not with the force.
// How long the sound was on its way is a number of its own, delay(), for the filters to delay it by. At rest
// it is a whole number of samples, which the filters need not interpolate; while the hand moves it is exact,
// so that two tables that fade into each other are in step.
//
// Two kinds of files. The first piano's plate fills its rectangle, and its sound comes from two grids and
// three bands. A computed board has an outline, which the walls of its case follow; for it the air is solved
// for up to 4.7 kHz, and its sound comes from three grids and the two upper bands, which begin there. So from
// 1.7 kHz on it is either the lowest band that comes next or the third grid.
//
// Two pulls or three. The strings pull their bridges up and down and across; in the full piano they pull them
// along themselves too. Whoever wants tables for that asks for MicPulls::three, of files that have patterns
// for it (mic_pulls.hpp). The filters' plan then has to have as many patterns as patterns() says, and what
// the strings do to them is what mic_points.hpp reads from the same file. A table for two pulls is the same
// whether the files know of a third one or not.
//
// Where a microphone may be. Within five meters of the piano on every side and up to four over the board: the
// air was solved for that. Not nearer than kNear to a wall, where the packed sources are not exact, and not
// where the strings are. allowed() moves a place to the nearest one that is.
//
// Not here: threads; which requests are worth building (the newest); the level of a microphone.

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_band.hpp"
#include "bdsm/output/mic_low.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/output/mic_tables.hpp"
#include "bdsm/output/mic_ways.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::output {

/// Kinds of microphones (ADR-0007 2.3): one with an ideal pattern, and eight real ones whose curves for the
/// pressure and for the air's motion are in the air's file.
enum class MicKind : std::uint8_t {
  ideal,           ///< any mixture of pressure and motion, the same at all frequencies
  small_omni,      ///< a small capsule that hears the pressure
  wide_cardioid,   ///< between an omni and a cardioid
  small_cardioid,  ///< a small capsule that hears what comes from before it
  large_omni,      ///< a large capsule, which hears the treble mostly from before it
  large_cardioid,  ///< the usual large studio microphone
  large_figure_8,  ///< hears before and behind, not at its sides
  ribbon,          ///< the same with a softer treble
  moving_coil,     ///< a dynamic microphone
};
inline constexpr int kMicKinds = 9;  ///< how many there are

/// The array of the air's file that has a kind's curves; null for the ideal kind.
[[nodiscard]] const char* curves_of(MicKind kind) noexcept;

/// What is asked for.
struct MicRequest {
  Vec3 place;                     ///< where the microphone is [m]
  Vec3 aim{0.0, 0.0, -1.0};       ///< the way it points, of any length but zero
  MicKind kind = MicKind::ideal;  ///< which one
  double pressure = 1.0;          ///< for the ideal kind: 1 an omni, 0.5 a cardioid, 0 a figure-8
  bool moving = false;            ///< the hand moves: quicker and rougher
};

/// The builder (the overview). A plain object without memory of its own; the arena, the plan and the files'
/// bytes must outlive it.
class MicBuilder {
 public:
  static constexpr int kPhases = 6;           ///< phases of the work
  static constexpr double kNear = 0.08;       ///< a microphone's least distance from a wall [m]
  static constexpr double kOverBoard = 0.13;  ///< and over the board: 5 cm over the strings [m]
  static constexpr double kFar = 5.0;         ///< the most that it may be away from the board's edges [m]
  static constexpr double kHigh = 4.0;        ///< the most that it may be over the board [m]

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The name of the first thing that is missing from the two files for tables with `pulls`, or in which they
  /// do not fit each other; null if there is none.
  [[nodiscard]] static const char* missing(const ModeTable& board, const ModeTable& air,
                                           MicPulls pulls = MicPulls::two) noexcept;
  /// The bytes of arena that init() takes; for files without anything missing.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& board, const ModeTable& air,
                                                  const MicPlan& plan,
                                                  MicPulls pulls = MicPulls::two) noexcept;
  /// Ready for tables of `plan`, whose last layer may take no more patterns than the board's lower modes
  /// move. For three pulls its layers have to have just the patterns that patterns() says. The two files'
  /// bytes must stay where they are. invalid_argument if something is missing or does not fit; out_of_memory
  /// if the arena is too small.
  Status init(Arena& arena, const ModeTable& board, const ModeTable& air, const MicPlan& plan,
              MicPulls pulls = MicPulls::two) noexcept;
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return plan_ != nullptr; }
  /// What the tables are cut by, once ready().
  [[nodiscard]] const MicPlan& plan() const noexcept { return *plan_; }
  /// The board's length along x, from its front edge to the tail [m].
  [[nodiscard]] double long_m() const noexcept { return long_m_; }
  /// Its width along y, from the bass side to the side at which the lid opens [m].
  [[nodiscard]] double wide_m() const noexcept { return wide_m_; }
  /// The corners of its outline, x and y of each in a row [m], counterclockwise: an array of the board's
  /// file. Without a first number for a board that fills the rectangle of these two sides.
  [[nodiscard]] TableArray outline_m() const noexcept { return outline_; }
  /// How many patterns each layer of the filters should take for this board, all kinds of pulls together: for
  /// MicPlan::Spec. Zeros if the file does not say it: MicPlan refuses them.
  [[nodiscard]] static std::array<int, MicPlan::kLayers> patterns(const ModeTable& board,
                                                                  MicPulls pulls = MicPulls::two) noexcept {
    return MicOrder(board, pulls).patterns();
  }
  /// Bytes of scratch, at a multiple of 64, that a thread needs for any piece.
  [[nodiscard]] std::size_t scratch() const noexcept { return scratch_; }

  // -- A table ----------------------------------------------------------------------------------------------

  /// The nearest place to `place` at which a microphone may be. Const, and for any thread at any time: also
  /// for the one that draws the microphone.
  [[nodiscard]] Vec3 allowed(Vec3 place) const noexcept;

  /// Begins a table: `table` is MicPlan::numbers() numbers, written in the last phase. The request's place is
  /// taken as allowed() gives it.
  void begin(const MicRequest& request, std::span<double> table) noexcept;
  /// Pieces of a phase, once the phases before are done.
  [[nodiscard]] int pieces(int phase) const noexcept;
  /// One of them. `scratch` is scratch() bytes that no other thread uses meanwhile.
  void piece(int phase, int i, std::byte* scratch) noexcept;
  /// The whole table on this thread. Returns delay().
  double build(const MicRequest& request, std::span<double> table, std::byte* scratch) noexcept;

  /// For the request that began last: how many samples of the plan's rate the sound is on its way beyond what
  /// the table holds. Negative for a microphone so near that its sound comes later than it should.
  [[nodiscard]] double delay() const noexcept { return way_ - tables_.onset(); }
  /// All of its way from the nearest point of the board [samples].
  [[nodiscard]] double way() const noexcept { return way_; }
  /// Whether all of the straight ways had room; false for a place among more walls than a piano has.
  [[nodiscard]] bool complete() const noexcept { return ways_.complete(); }

 private:
  static constexpr int kStretch = 256;  ///< samples of the response in one piece of phase 4
  /// The bands, then the grids.
  static constexpr int kParts = MicBand::kBands + MicLow::kGrids;

  /// What init() fills in that is not a part's own.
  struct Tables;
  /// Finds room for it, for the response and for the modes' ringing.
  Tables lay_out(Taker& taker, std::size_t frequencies) noexcept;
  /// init()'s first step: the bands, the grids and the tables, each by its own init().
  Status take_parts(Arena& arena, const ModeTable& board, const ModeTable& air, const MicPlan& plan,
                    MicPulls pulls) noexcept;
  /// Its second: the walls, the air and the kinds' curves.
  Status take_air(Arena& arena, const ModeTable& air, const Tables& t, std::size_t frequencies) noexcept;
  /// The point of the board that is nearest to p.
  [[nodiscard]] Vec3 on_board(Vec3 p) const noexcept;
  /// Phase 4: some samples of the response.
  void add_up(int piece) noexcept;

  // The parts:
  const MicPlan* plan_ = nullptr;              ///< the filters'; null before init()
  MicWays ways_;                               ///< phase 0
  std::array<MicBand, MicBand::kBands> band_;  ///< phases 1 to 3 where straight ways do; some may be empty
  std::array<MicLow, MicLow::kGrids> low_;     ///< and where the air is solved for; the same
  MicTables tables_;                           ///< phase 5
  std::size_t scratch_ = 0;                    ///< scratch()

  // The piano and the air round it:
  double long_m_ = 0.0, wide_m_ = 0.0;  ///< the sides of the rectangle around the board [m]
  TableArray outline_;                  ///< outline_m()
  double floor_m_ = 0.0;                ///< z of the floor [m]
  double sound_m_s_ = 0.0;              ///< c
  double absorb_per_m_ = 0.0;           ///< the air's loss in the bands

  // The microphones' curves:
  std::array<int, kParts + 1> curve_{};           ///< the frequencies of all parts before each one
  std::array<const float*, kMicKinds> curves_{};  ///< [frequency][4] of each kind; null: not in the file

  // The response, from phase 4 to phase 5:
  int groups_ = 0;                           ///< its patterns of both kinds in groups of eight
  int others_ = 0;                           ///< those for pulls up and down and across; they come first
  int samples_ = 0;                          ///< its samples from the first sound on
  float* response_ = nullptr;                ///< [MicResponse::kBefore + samples + kBehind][group][8]
  int modes_ = 0;                            ///< the board's lower modes
  std::complex<double>* ringing_ = nullptr;  ///< [modes]: what each goes on with

  // The request that began last:
  MicShot shot_;             ///< as the parts want it
  std::span<double> table_;  ///< where the table goes
  double way_ = 0.0;         ///< way()
};

}  // namespace bdsm::output
