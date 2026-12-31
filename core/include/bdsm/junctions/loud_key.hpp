#pragma once
// -- Junctions / LoudKey: the stretch of a key's strings in the closed loop, and the ledger of its energy ---
// OBJECT:    one key whose strings may swing so far that they are stretched (loud_string.hpp), in the words
//            of the loop's contract (loop_contract.hpp): which of its strings are loud, what each of them has
//            to know of the bridge before it goes through a block, what the stretch adds to the pulls r and
//            dr, how it comes into the strings' motions, and the books that keep it from bringing energy. Of
//            the strings that are not loud, how they lean on the bridge and glide in pitch.
// INVARIANT: no block leaves the key more energy than it had, the bridge has done work on it and blows have
//            brought: strings, their stretch, their motion along themselves, the hammer and its felts
//            together, to rounding. What a string cannot pay at once it owes and pays in the next blocks. A
//            string that hardly swings (kStill) plays as if this file were not there, bit for bit. The same
//            bits on every thread. No function on the audio path allocates, locks or calls the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loud_key.cpp (strings alone and together on a small board: the moves that a pass
//            reckoned with against those that the bridge made; a hammer, and where in a block it strikes; the
//            books, block by block, and their law; quick hard blows at the top; who is loud, and how the
//            others lean and glide; refusals); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests wherever the compiler has it.
// SEE:       loud_string.hpp (one string's stretch: read its overview first); loop_string.hpp, loop_key.hpp
//            (the same strings without it, calm and struck); loop_strings.hpp (in which lists the parts of a
//            key are done); ADR-0009 (4: what of all this is heard).
//
// The stretch of a string depends on the square of its slopes. No table can have it, and the board's loop,
// which reckons with strings that answer like a row of fixed numbers, knows nothing of it. So a string that
// is loud goes through every block twice: once by its tables, as if it were not stretched (loop_string.hpp,
// or loop_key.hpp while its hammer is near), and once sample by sample with its stretch, which yields only
// what comes on top (LoudString::pass). This file puts the two together.
//
// When it knows enough. Most of what a loud string needs for its pass is known when the block begins. That is
// its own motion, and how the bridge would move if all strings pulled on it as they did in the last block, in
// the mean: the contract's a, with the references s. What is missing is what they do to it otherwise within
// these 32 samples. The largest part of that is the key's own, and the board has said beforehand how its loop
// answers the key's rows: L_ij(l), by how much row i moves more, l samples after row j has been pulled by one
// newton more. So the moves without any stretch are, for a row i of the key,
//
//   d0_i = a_i + sum_j L_ij * (r_j + s_j + z_j * a_j)        (* a sum over the lags, j the rows of the key)
//
// and what the string's own stretch does to its end is added within the pass, by the same L. Two things that
// move the bridge it does not hear in time: how the pulls of other keys change against the last block, and
// what the stretches of its key's other strings do in this one. Both are in the loop when the board closes
// it, so the bridge moves rightly and the string takes these moves in the end. Only the kicks of 32 samples
// were reckoned without them. For a string that sounds alone nothing is missing, and the pass knows the
// bridge's moves to rounding.
//
// So a calm key's loud strings are done in the strings' first list, before the board closes its loop at all,
// and what they find is simply more pull in r. The loop is closed once, as without them.
//
// A struck key. How its strings move depends on what the hammer does. So the key first goes through the block
// with LoopKey, and the passes follow right behind: the moves are those that LoopKey has just worked out, the
// felt's force is known for each sample, and what the stretches pull is more dr. The felt is the third that
// hears nothing of a stretch in time. Long strings do not mind, and those whose stretch is even get no kicks
// before it has let go (loud_string.hpp, "Under a hammer"). A key can be asked at two times:
//
//   after a closing   ask(), as every struck key is asked: by the moves that the board has worked out. If it
//                     is asked again, LoopKey gets to see only the dr that it has said itself, and each pass
//                     takes the moves without what its own pulls of the last time have done to them
//   ahead of it       ask_ahead(), in the strings' first list: by the moves d0 of the sum above, which the
//                     key reckons for all of its rows. What it pulls beyond r + z * d is then simply more
//                     pull in r, as with a calm key, and the loop is closed once
//
// Asked ahead, a key does not hear in time what other keys do otherwise than in the last block. Asked after a
// closing it hears that of the calm ones. But of the other struck keys that closing has no word yet beyond
// what they would pull by themselves, and what their stretches pull is missing from it altogether, even the
// part that goes on from block to block, which a and s hold. So for a key that is struck by itself the time
// after the closing is better, and if many are struck at once, hard and low, the time ahead of it is
// (loop_strings.hpp, "With the metal", has numbers).
//
// Who is loud. A string under its hammer always goes through a pass. Afterwards it stays loud while its
// stretch matters. The measure is LoudString::level(), the square of what the stretch adds to the pull inside
// the string; as that comes and goes twice in a period, the largest of late counts, which fades by 3 % a
// block. A string falls quiet when that is less than (kQuiet T0)^2 / 4, T0 its tension, or less than kShare
// of the loudest string's in the whole piano, for then that one covers it; and if there are more strings than
// a block has room for, the quieter ones of them do, too (loop_strings.hpp, "How many may be loud"). A quiet
// string is looked at now and then, unless it sleeps or its damper rests on it, and becomes loud again above
// four times these limits: a string can be driven by its neighbours, too.
//
// What a quiet string keeps. The loudest string covers its growl, but not its pitch (loud_string.hpp,
// "Without a pass"). So a string without a pass leans on the bridge: it pulls it along itself by the mean S
// of its stretch, steadily, which is simply more pull in the r of its rod's row. And at every block's end its
// partials get ahead by what S has done to them (glide()). S is worked out anew when the string is looked at,
// one block in eight. If its damper rests on it, it lets go, by a third a block; and an S below kStill T0 is
// none. For a string of C2 all that takes 0.25 us a block, a fiftieth of its pass (BM_Glide, BM_LoudKeys).
//
// This is what lets kShare be so large. A dense piece in the pedal, on a grand of 2.11 m, against the same
// piece with a pass for every string that has a stretch: how far the levels in thirds of an octave from
// 125 Hz to 8 kHz are off in windows of a quarter of a second, in roots of the mean squares; how many strings
// are loud in the mean; and what the metal takes of a block's work:
//
//                                                       off by     loud    work
//   a string is quiet from 30 dB on, and keeps nothing  0.83 dB    53      100 %
//   from 15 dB on, and keeps nothing                    1.63       13       33
//   from 15 dB on, and keeps its mean                   0.62       13       38
//   the same, and no more than there is room for        0.76        9       29
//   every key one velocity step harder                  0.64
//
// The ledger. A pass is exact for the motion that it knows. But what it did not hear in time costs energy, or
// brings some, a little in every block, and nobody could promise that this does not add up. So every loud
// string has a ledger. When a block is over it may hold what it was allowed when the block began and what the
// bridge has done on it since, by the forces that the board was given:
//
//   may = have + T sum_m pull(m) (v(m) + d(m) / 2)                              (all directions of its rows)
//
// If it holds more, stretch included, the speeds of all its partials across go down together until the books
// are right (settle()). A string that is just about to swing back has hardly any speed. If that is not
// enough, it owes the rest, stays loud and pays in the next blocks. If it holds less than it may, its damping
// has taken that, or the pass has lost it, and it may not have it back. While a hammer is near there is one
// ledger for the key: the strings, their stretches, the hammer and the felts, and what the throws have
// brought and a caught hammer has taken with it. A string that becomes loud pays at the end of its first
// block for what its stretch holds beyond its mean, for that was not counted before; and one that falls quiet
// gives it up.
//
// A string without a pass needs no ledger. A steady pull S with the end at w holds S (S L / (2 C) + w), and
// while S stays as it is, what the bridge does on that end is just the change of this; and a turn of the
// partials takes nothing. Only when S is worked out anew can there be more than before. Then the partials pay
// at once, and if they cannot, the old S stays.
//
// A string whose kicks wait for the felt has a stretch that comes and goes and costs it nothing. But when the
// kicks go on it can turn into motion, and by then it has to be paid for. So in the books stands what the
// stretch held at the last kick, or the most that it has held since (LoudString::kept()), and the speeds pay
// while it grows.
//
// Along itself. Up to B2 every string is a rod of its own that holds the bridge along the string
// (resonators/string_along.hpp), and the uneven part of its stretch drives that rod's partials. There the
// pass has the whole stretch, and the rod is in the string's ledger. Above, the strings of a key share one
// rod, and their stretches are even: they only pull on the bridge, at the rod's row. A string pulls by C p_0
// there, and the work of that is in its ledger; the rod has nothing to do with it. But all of the key's
// strings want to know where its end is, and all lean on its row. So a key's strings are one thread's.
//
// Not here: the pass (loud_string.hpp); in which list and by whom these functions are called, and how loud a
// string has to be to stay loud (loop_strings.hpp); an exact step for renders (ADR-0009, 4).

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/junctions/loud_string.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/string_along.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// The stretch of one key's strings: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the key's source and its strings, which must outlive it and
/// must not move; set_local if there is a board. Then, block after block, either for a calm key
///
///   pass       in the strings' first list, if a string is loud
///   finish     when the block is over and a rod that the strings share has taken it, for each string that
///              passed(); for each other one that is awake glide, and look now and then
///   lean       for each string, when the rods have said what they will pull in the next block
///
/// or for a struck one go_in before LoopKey's, then ask or ask_ahead, and take in the place of LoopKey's.
///
/// Its rows are counted string by string, up and across of each, and behind them the rows along: one for each
/// string if every string is a rod of its own, else a single one. It owns no memory: its arrays are views of
/// the arena. One thread at a time, any one.
class LoudKey {
 public:
  /// A string falls quiet when its stretch adds less than half this share of its tension to the pull inside
  /// it,
  static constexpr double kQuiet = 1e-4;
  /// or when the square of what it adds is less than this share of the loudest string's: 15 dB.
  static constexpr double kShare = 0.0316;
  /// It becomes loud above so many times these limits.
  static constexpr double kLouder = 4.0;
  /// What is left after a block of the most that the stretch has added of late.
  static constexpr double kFades = 0.97;
  /// A quiet string leans on the bridge while the mean of its stretch is at least this share of its tension.
  static constexpr double kStill = 1e-6;
  /// So much of it is left after a block in which its damper has rested on it.
  static constexpr double kLetsGo = 0.7;

  /// The strings of the key without their stretch.
  struct Strings {
    std::array<LoopString*, kLoopUnison> across{};  ///< each string, up and across
    /// The rod that each has along itself: its own, or the one that all of the key's share.
    std::array<LoopString*, kLoopUnison> along{};
  };

  /// Without strings until init.
  LoudKey() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoudKey(const LoudKey&) = delete;
  LoudKey& operator=(const LoudKey&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Whether this key's strings are to be stretched: the source of one of them at least has something else
  /// than 0 for it. Whether that can be done is init()'s to say.
  [[nodiscard]] static bool wanted(const LoopKeySource& key) noexcept;
  /// How many rods the key has along itself: as many as strings, or one, or none.
  [[nodiscard]] static int rods_of(const LoopKeySource& key) noexcept;

  /// Arena bytes init() uses (exactly); 0 for a key that is not wanted() and for what init() refuses.
  [[nodiscard]] static std::size_t required_bytes(const LoopKeySource& key) noexcept;
  /// Carves everything from the arena. invalid_argument, the arena untouched, for a key that is not wanted(),
  /// without strings or with more than kLoopUnison; for one in which only some strings have the numbers of a
  /// stretch, or which has neither a rod for each string nor a single one; for more than kMostAlong partials
  /// along; out_of_memory if it does not fit. Plan time.
  Status init(Arena& arena, const LoopKeySource& key) noexcept;
  /// Makes the tables. `strings` are the key's, built from the same source, `hammer` its LoopKey, or nullptr
  /// for a key without a hammer; row[q] is the number of its row q in the contract's arrays; sample_s: a
  /// sample [s]. Then clear(), and no answers of a board are known. invalid_argument for a key that init()
  /// was not made for, a tension that is not above 0 and finite, and what LoudString::build refuses. Plan
  /// time.
  Status build(const LoopKeySource& key, const Strings& strings, LoopKey* hammer,
               const std::array<int, kLoopKeyRows>& row, double sample_s) noexcept;
  /// The contract's: L for the board's loop `which`, answers[i][j][l], rows() x rows() x 32 numbers
  /// [m/(N s)]; nullptr: they are not known. LoopKey gets its part of them. Plan time.
  void set_local(LoopDampers which, const double* answers) noexcept;

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a calm key
  // ---------------------------------------------------------------------------------------------------------

  /// At a block's start, all strings having said what they pull in it: the loud ones go through it under what
  /// is known of the bridge's moves, a being those that it would make by itself under the references `steady`
  /// and `swinging` (the contract's s), and what their stretches pull is added to r. `loop`: the loop that
  /// the board will close.
  void pass(LoopDampers loop, const double* a, const double* steady, const double* swinging,
            double* r) noexcept BDSM_NONBLOCKING;
  /// Whether string i has gone through a pass in the block under way: then finish() has to end it.
  [[nodiscard]] bool passed(int i) const noexcept BDSM_NONBLOCKING { return one_[at(i)].passed; }
  /// The block is over for string i, d and e being the board's last moves and forces: both of its ways
  /// through it come into the string's motion, and into its rod's, if that is its own; then the ledger, and
  /// whether it stays loud. floor: LoudString::level() below which nobody stays so. The string, and its own
  /// rod, have to turn() and pull() anew.
  void finish(int i, const double* d, const double* e, double floor) noexcept BDSM_NONBLOCKING;
  /// The block is over for string i, which has not passed(), is awake and goes by its free partials, `state`
  /// (LoopString::free_motion()): these get ahead by what it has leaned with. anew: what it leans with from
  /// now on is to be worked out. rests: its damper rests on it.
  void glide(int i, bool anew, bool rests, double* state) noexcept BDSM_NONBLOCKING;
  /// Between two blocks: whether such a string has become loud.
  void look(int i, double floor) noexcept BDSM_NONBLOCKING;
  /// What string i leans with in the coming block, if it goes without a pass, is added to r.
  void lean(int i, double* r) const noexcept BDSM_NONBLOCKING;

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a struck key
  // ---------------------------------------------------------------------------------------------------------

  /// Before LoopKey::go_in(): the strings' ledgers become the key's, and what they lean with is taken out of
  /// r again, for all of them go through passes now.
  void go_in(double* r) noexcept BDSM_NONBLOCKING;
  /// LoopKey::ask(), and then the passes: their pulls are added to dr, and the lines of the rows along are
  /// written.
  void ask(LoopDampers loop, std::span<const LoopKey::Throw> throws, const double* d, const double* r,
           double* dr) noexcept BDSM_NONBLOCKING;
  /// The same ahead of the board's closing, r being what the key's strings have said: the key goes by moves
  /// that it reckons itself, from what pass() is given. They are written into `moves`, an array of the
  /// contract, in the key's lines, and what the key pulls beyond is written into dr and added to r. Then it
  /// may not be asked any more in this block.
  void ask_ahead(LoopDampers loop, std::span<const LoopKey::Throw> throws, const double* a,
                 const double* steady, const double* swinging, double* r, double* moves,
                 double* dr) noexcept BDSM_NONBLOCKING;
  /// LoopKey::take(), the passes' part of the motions, the rods that are the strings' own, and the ledger. A
  /// rod that they share has taken the moves d before. e: the board's last forces.
  void take(LoopDampers loop, const double* d, const double* e) noexcept BDSM_NONBLOCKING;

  /// All strings are quiet, and there is nothing in the books.
  void clear() noexcept BDSM_NONBLOCKING;
  /// String i has got another motion from outside, and nothing that was known of its stretch holds. What it
  /// leans with is taken out of r again.
  void forget(int i, double* r) noexcept BDSM_NONBLOCKING;

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// How many strings it has: 0 until init, and for a key whose strings are never loud.
  [[nodiscard]] int strings() const noexcept BDSM_NONBLOCKING { return strings_; }
  /// How many rows it has: two for each string, and those along.
  [[nodiscard]] int rows() const noexcept BDSM_NONBLOCKING { return strings_ * kD + rods_; }
  /// Whether each string is a rod of its own.
  [[nodiscard]] bool own_rods() const noexcept BDSM_NONBLOCKING { return own_; }
  /// How loud string i has been of late [N^2]; 0: it is quiet.
  [[nodiscard]] double level(int i) const noexcept BDSM_NONBLOCKING { return one_[at(i)].level; }
  /// What it leans on the bridge with if it is quiet [N], else 0.
  [[nodiscard]] double leans(int i) const noexcept BDSM_NONBLOCKING {
    return one_[at(i)].way == Way::mean ? one_[at(i)].mean : 0.0;
  }
  /// What the stretch of string i has pulled in the block under way in direction `axis` [N], 32 numbers.
  [[nodiscard]] const double* pulls(int i, int axis) const noexcept BDSM_NONBLOCKING {
    return one_[at(i)].pulls[at(axis)].data();
  }
  /// Between two blocks: what the ledgers have for the stretches of the strings, and what the means of the
  /// quiet ones hold [J].
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING;
  /// What the strings have paid for their stretches since clear() [J], and
  [[nodiscard]] double paid() const noexcept;
  /// how the stretch of string i is reckoned, to look at.
  [[nodiscard]] const LoudString& string(int i) const noexcept { return one_[at(i)].string; }

  // ---------------------------------------------------------------------------------------------------------
  // The ledger's law
  // ---------------------------------------------------------------------------------------------------------

  /// The partials' speeds of some strings: sum m v^2 / 2 [J], and the end's speed times sum M_n v_n [J].
  struct Speeds {
    double square = 0.0;  ///< the first,
    double mixed = 0.0;   ///< and the second
  };
  /// What a ledger asks of the speeds.
  struct Settled {
    double keep = 1.0;  ///< they become so much of what they are;
    double took = 0.0;  ///< that takes so much energy [J],
    bool done = true;   ///< and the books are right then
  };
  /// What the energy loses if the speeds become 1 - `by` of what they are [J].
  [[nodiscard]] static double lost(const Speeds& of, double by) noexcept BDSM_NONBLOCKING;
  /// How the speeds have to change if there is `over` too much energy [J].
  [[nodiscard]] static Settled settle(double over, const Speeds& of) noexcept BDSM_NONBLOCKING;

 private:
  static constexpr int kB = kLoopBlock;            ///< samples in a block
  static constexpr int kD = kPairDirections;       ///< directions across
  static constexpr int kLead = LoudString::kLead;  ///< zeros before a row of answers,
  static constexpr int kLed = kLead + kB;          ///< and the row with them
  static constexpr int kRows = kLoopKeyRows;       ///< most rows of a key
  using Lines = std::array<double, kB>;            ///< a number for each sample
  using RowLines = std::array<Lines, kRows>;       ///< the same for each row of a key
  using Ends = std::array<double, kD>;             ///< and a number for each direction across
  /// A string's motion by its free partials, and a rod's.
  using State = std::array<double, static_cast<std::size_t>(pair_state_size(LoopString::kMostPartials))>;
  using AlongState = std::array<double, static_cast<std::size_t>(pair_state_size(kMostAlong))>;

  /// How a string goes through the coming block (the overview, "What a quiet string keeps").
  enum class Way : std::uint8_t {
    mean,   ///< without a pass, by the mean of its stretch;
    comes,  ///< by a pass in which the stretch takes over from the mean,
    loud,   ///< by a whole one,
    goes    ///< or by one in which it hands over to the mean
  };

  /// What is known of a string's stretch. On cache lines of its own: its neighbour may be another thread's.
  struct alignas(rt::kSharingGranule) One {
    LoudString string;                     ///< its tables, and what its last pass has found
    LoopString* calm = nullptr;            ///< the string without a stretch,
    LoopString* rod = nullptr;             ///< and what it has along itself
    std::array<int, kLoopAxes> row{};      ///< its rows among the key's
    std::array<double, kD> share{};        ///< its part in how its felt closes (LoopHammerSource)
    double quiet = 0.0;                    ///< the level below which it falls quiet [N^2]
    double level = 0.0;                    ///< level()
    double still = 0.0;                    ///< kStill T0 [N]
    double mean = 0.0;                     ///< the mean of its stretch, if it comes from it or goes over [N]
    double have = 0.0;                     ///< its ledger, unless it goes by the mean: what it may hold [J]
    double stretch = 0.0;                  ///< and under a hammer, what of it the stretch holds [J]
    double paid = 0.0;                     ///< what its stretch has cost it so far [J]
    double along_speed = 0.0;              ///< the speed of its rod's end where the last pass began [m/s]
    Way way = Way::mean;                   ///< how it goes on
    bool passed = false;                   ///< passed()
    std::array<Lines, kLoopAxes> pulls{};  ///< pulls()
  };

  /// An index, as the containers want it.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Whether init() can take a key.
  static bool fits(const LoopKeySource& key) noexcept;
  /// Numbers for the answers of both loops,
  static std::size_t local_size(int rows) noexcept { return at(kLoopKinds * rows * rows * kLed); }
  /// and for those of the key's own strings.
  static std::size_t own_size(int rows) noexcept { return at(kLoopKinds * rows * kLed); }

  /// Row q's line in an array of the contract.
  template <class T>
  [[nodiscard]] T* line(T* x, int q) const noexcept BDSM_NONBLOCKING {
    return x + kB * row_[at(q)];
  }
  /// L_ij of a loop, at its first number; nullptr if it is not known.
  [[nodiscard]] const double* answers(LoopDampers loop, int i, int j) const noexcept BDSM_NONBLOCKING {
    const int which = static_cast<int>(loop);
    return has_local_[at(which)] ? local_.data() + ((which * rows() + i) * rows() + j) * kLed + kLead
                                 : nullptr;
  }
  /// The key's row q answers by this, z, likewise.
  [[nodiscard]] const double* own_answers(LoopDampers loop, int q) const noexcept BDSM_NONBLOCKING {
    return answers_.data() + (static_cast<int>(loop) * rows() + q) * kLed + kLead;
  }

  /// What all rows of the key pull if the bridge moves by a, that is under its references alone:
  /// r + s + z * a (the overview, "When it knows enough"),
  void push(LoopDampers loop, const double* a, const double* steady, const double* swinging, const double* r,
            RowLines& pushed) const noexcept BDSM_NONBLOCKING;
  /// and by that the moves of its row q without any stretch: a + sum_j L_qj * pushed_j.
  void reckon(LoopDampers loop, int q, const double* a, const RowLines& pushed,
              double* moves) const noexcept BDSM_NONBLOCKING;
  /// The motion of string x as LoudString wants it: `state` across, `along` its rod's.
  [[nodiscard]] static LoudString::Motion motion(const One& x, const double* state, const double* along,
                                                 double along_place,
                                                 double along_speed) noexcept BDSM_NONBLOCKING;
  /// String x through the block from `state`, under `moves` without what its stretch does.
  void run(One& x, const double* state, LoopDampers loop, const std::array<Lines, kLoopAxes>& moves,
           const double* felt) noexcept BDSM_NONBLOCKING;
  /// The bridge's work on string x in the block under way [J]: its last moves and forces.
  [[nodiscard]] double work(const One& x, const double* d, const double* e) const noexcept BDSM_NONBLOCKING;
  /// String x's own rod takes the block's moves and what the pass has found, and its motion comes into
  /// `along`. Nothing if it shares one.
  void take_rod(One& x, const double* d, AlongState& along) noexcept BDSM_NONBLOCKING;
  /// What string x holds in the motion `state`, `along`, with its own rod but without its stretch [J],
  [[nodiscard]] double holds(const One& x, const double* state, const double* along,
                             double along_place) const noexcept BDSM_NONBLOCKING;
  /// and what the stretch holds.
  [[nodiscard]] static double stretch(const One& x, const double* state, const double* along,
                                      double along_place) noexcept BDSM_NONBLOCKING;
  /// String x gets a ledger: it may hold what it holds now, without a stretch but for its mean.
  void book(One& x) noexcept BDSM_NONBLOCKING;
  /// A steady pull `by` of string x along itself, added to its line of r.
  void steady(const One& x, double by, double* r) const noexcept BDSM_NONBLOCKING;
  /// Nothing is known of string x.
  static void reset(One& x) noexcept BDSM_NONBLOCKING;
  /// The speeds of its partials in `state`, added to `all`.
  static void add_speeds(const One& x, const double* state, Speeds& all) noexcept BDSM_NONBLOCKING;
  /// All speeds in string x's `state` become `keep` of what they are.
  static void slow(const One& x, double keep, double* state) noexcept BDSM_NONBLOCKING;
  /// The ends' places of string x now, or their speeds.
  [[nodiscard]] static Ends places(const One& x) noexcept BDSM_NONBLOCKING {
    return {x.calm->place(0), x.calm->place(1)};
  }
  /// See places().
  [[nodiscard]] static Ends speeds(const One& x) noexcept BDSM_NONBLOCKING {
    return {x.calm->speed(0), x.calm->speed(1)};
  }

  std::span<One> one_;                        ///< [i]: the strings
  std::span<double> local_;                   ///< [loop][i][j][kLed]: L, zeros first
  std::span<double> answers_;                 ///< [loop][row][kLed]: z, zeros first
  std::array<bool, kLoopKinds> has_local_{};  ///< whether L is known
  std::array<int, kRows> row_{};              ///< build()'s
  LoopKey* hammer_ = nullptr;                 ///< likewise
  double sample_ = 0.0;                       ///< T [s]
  int strings_ = 0;                           ///< strings()
  int rods_ = 0;                              ///< rows along
  bool own_ = false;                          ///< own_rods()

  // -- While a hammer is near ----------------------------------------------------------------------------
  std::array<Lines, kLoopUnison * kD> said_{};  ///< the dr that LoopKey has said itself, when asked last
  double have_ = 0.0;                           ///< the key's ledger [J]
  bool asked_ = false;                          ///< it has been asked in the block under way
  bool struck_ = false;                         ///< from go_in() to the block in which the hammer is caught
};

}  // namespace bdsm
