#pragma once
// -- Junctions / ClusterBlocks: strings, hammers and bridge, 16 samples at a time ---------------------------
// OBJECT:    a second way through the samples of a cluster whose strings all hang on one body: each string is
//            visited once in a block of B samples, and in between only the bridge goes on sample by sample,
//            with the keys whose hammers are near their strings. It takes the motion over from the cluster,
//            carries it on under dampers that move and hammers that strike at any sample, and gives it back
//            at any sample.
// INVARIANT: the step is the cluster's own, the same equations at every sample, rounded in another order: no
//            string is felt late by the bridge, and no move of the bridge by a string; a string's end moves
//            with its row of the bridge exactly (it is given the differences of the row's speeds); every sum
//            has one order, so the bits do not depend on the vector width, nor on how many samples a call
//            takes, nor on who asks or audits meanwhile; the audio path neither allocates nor locks nor calls
//            the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_cluster_blocks.cpp (the accuracy gate against the step with 32 digits, on pianos,
//            under dampers that rest and that move, with hammers thrown at any sample; the energy balance of
//            every audited sample, string by string and key by key; the same bits for calls of any length,
//            asked, audited or not; to and fro between both forms, at any sample, and in at rest; what init
//            refuses); test_own_in_blocks.cpp (the gate with every damped string by its own partials; when a
//            string goes over to them and back); structural (move() is the board's own difference of speeds);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0017 3 and Appendix A (why blocks, what may happen in one, the derivations); cluster.hpp
//            (the step; its overview's step 2 is the bridge's solution); resonators/block_tables.hpp and
//            junctions/block_damper.hpp (a string's tables); resonators/own_partials.hpp (its table under a
//            damper that rests); junctions/block_key.hpp (a struck key); assemblies/board_blocks.hpp (the
//            body's); assemblies/piano.hpp (who goes in blocks, and when).
//
// Why. A piano has some 20,000 partials in 472 strings. The step visits every one of them in every sample,
// 48,000 times a second, and most of the time goes into fetching their numbers from memory. But for most of
// the time a string meets nothing but the bridge it stands on. Then its partials can run ahead by themselves,
// and what the bridge does to them meanwhile comes down to one short sum. So a string is fetched once in 16
// samples and does 16 samples' work at a time. Nothing about the physics changes.
//
// One sample of the bridge. The strings that stand on one row r of the bridge (a place on it and a direction)
// share the row's motion. Let u and v be its place and speed at the sample's start, d the change of its speed
// in the sample, T the sample, h = T / 2. The body gives, and the strings answer with a force e on it:
//
//   d = a + Y e                      a: by how much the row's speed changes if no string pulls;
//                                    Y: by how much per force on each row, within the sample
//   e = -(Z d + R)                   Z: the strings' answer to the very move, of all strings on the row
//   R = K (u + h v) + p + sum h_l d_l + s
//        K  their ends' stiffness, the sum over the row's strings of w^2 K_bb
//        p  what their partials push if the row keeps the speed that it had at the block's start
//        h_l d_l  what they push now because of the row's move l samples ago in this block
//        s  what the partials of strings push whose hammer is near, all of it: those are in neither of the
//           two sums before ("Hammers", below)
//
// That is the cluster's own system (cluster.hpp, "The host elimination"), with the free reaction R put
// together in another way, and the cluster's matrix M Y, M = (I + Y Z)^-1, solves it: d = a - M Y (Z a + R).
// The matrix belongs to the plan: since every damper keeps its touches (ADR-0016), none of them is in Z.
//
//   p(m), m = 0 .. B - 1    each string's head, added up over the row's strings
//   h_l, l = 1 .. B - 1     each string's answers, added up likewise: they change only when a damper moves or
//                           a string goes over to its hammer or comes back
//
// One block:
//
//   strings   every string: the last block's moves into its state (the tail), then what it will push in this
//             block (the head). One visit to its numbers. The strings of a row go in pieces, each with sums
//             of its own, which the row then adds up in their order: so any thread could take any piece.
//   bridge    B times: s from the struck keys, a from the body, R by the short sum, d by the matrix, e to the
//             body, which moves; its rows' moves are kept for the next visit. The body runs in blocks of its
//             own length, a divisor of B: for few modes shorter blocks cost less (board_blocks.hpp, "What it
//             costs").
//   after     after every sample whatever listens: the microphones, the network behind the board.
//
// A body that solves. The live board (assemblies/live_body.hpp) has a row for every string's end, 472 of
// them, and a matrix between all of these would be too large to multiply by in every sample. But it knows a
// shorter way. So it is told Z once and R in every sample, and finds d and e itself (SolvesInChunks). It does
// that in chunks of eight keys: what a chunk's rows have to do before the solution and after it needs no
// other chunk. With such a body a sample is
//
//   each chunk   its struck keys' small steps; R of its rows; what that comes to for the body
//   the body     its solution
//   each chunk   the forces; its rows' motion; its struck keys' moves
//
// so several threads can take the chunks (cluster_chunks_job.hpp). The rows in here are the body's seats
// then: a chunk's stand one after the other, one string on each, some empty; only whoever asks from outside
// still counts them as the cluster does.
//
// run(n) takes n samples, whatever n is: the bridge goes on from where the last call left it, and wherever a
// block is complete the next one begins. So a buffer may end inside a block, and nothing depends on where.
//
// The state. During a block the strings and the body's modes stand in their tables at its start, and its
// moves are still to be taken in. The next visit does that along with its own work. settle() does it at once
// where a block is complete, for whoever wants the state itself; the next block then costs a visit more.
//
// What a string does now, inside a block, is found by a walk: a copy of its state takes the block's samples
// one by one, as the step would (block_partials.hpp, "The walk"). The table does not notice, so asking
// changes no bit. That is how the energy, a pickup, the distance of a resting felt and the audit are had, at
// the step's price for the strings that are asked for; and how the motion is given back in the middle of a
// block (stop()).
//
// Hammers. A string whose hammer is near cannot run ahead: how hard the felt pushes depends on where the
// string is under it at that moment. But only its key has to be followed, and that on some hundred numbers
// (block_key.hpp). So a string has one more kind of table (SpineString, in its key's BlockKey), and while it
// goes by that one, its key works out in every sample, before the bridge is solved, what hammer and strings
// do to each other and all that the strings' partials push on their rows. That is s. No move of the bridge
// reaches a felt within the sample in which it happens (ADR-0016), so every key is solved by itself, and the
// bridge's matrix knows nothing of hammers.
//
//   strike()   At a block's edge: the hammer's strings go over with the next block. Inside one, at sample n:
//              the key takes their states as they stood at the block's start, goes through the samples 0 to
//              n - 1 again on its few numbers with the moves that the bridge has made, and is there; what
//              their heads and their answers had added to the row's sums is taken off from sample n on. No
//              other string notices. The key's dampers lift with the throw.
//   a sample   the key's small steps, its push into s; the bridge; the bridge's moves back to the key
//   clear(),   Hammer and strings have parted: whoever plays catches the hammer then. Its strings stay with
//   hold()     the key to the end of the block and go back among the others with the next: into the tables
//              without a damper, and from there, if the damper lies on them, into its own in the same visit.
//
// How far a resting hammer is from its strings changes with the strings' motion, and nobody follows it: the
// felt's distance less what the parts' places make of it is a number that stays (Felt::gap), and from it a
// strike finds the distance when it is needed. A blow changes that number by how far the hammer itself has
// come, and that is the same for all its felts (Key::place). So it is kept once for the hammer, and by how
// much one string of a key hangs farther from the felt than the next is the plan's number for good: what the
// arithmetic of a blow has rounded there does not come back in the next one, however long somebody plays.
//
// In and out. enter() reads every string's partials from its bank, as seen from its end, the body's modes,
// the felts' distances and the hammers that are in flight; leave() writes all of it back and has the strings'
// ends move with the bridge again (their speeds: that is Cluster::sync_boundaries; their places are the
// rows'). Three things the cluster has to be told by whoever plays: the dampers' strengths, the law of a felt
// that strike() has been given, and what it wants to know of a hammer's own place, which nothing here needs.
// Where nothing moves at all the motion may also come in between two edges of blocks: stay_at_rest() brings
// the blocks to their place in the one under way without making the samples before it.
//
// What may move. The body, the strings, and each hammer that can strike in here: a body of one mode without a
// spring, free to fly, with one felt that lies on one to three strings, which move in two directions each,
// are struck at the same place and keep the touches there; it touches nothing else, and no other hammer
// strikes these strings (read_hammer, build_keys). Everything else that a cluster can hold has to be at rest:
// other banks, known efforts, staged changes of strings; enter() refuses while it is not. Nobody follows a
// hammer that rests: that its felts are open and stay open is the caller's to know. While the motion is in
// here, nobody may step the cluster.
//
// Dampers. A string under its damper has tables of its own (BlockDampedString), which hold the felt's answer
// as well; lifted, it goes as a free one. enter() reads which of the two it is and how hard the felt presses.
// A damper that moves is told by set_damper(), and counts from the next block's start: the block under way is
// finished with the strength it began with, then the state goes into the other table by a copy, or the felt's
// answers are made anew, and the row's answers are added up again. A piano moves its dampers at its control
// ticks, every kControlPeriod samples, and those are edges of blocks.
//
// Dampers at rest. Most of the time most dampers just lie on their strings, and computing them would be two
// thirds of all the strings' work. But a string with a felt on it that stays as it is has partials too, only
// others than the free string's, and by those it goes like a free one (own_partials.hpp). init() makes a
// table for that, for the one strength that a damper has at rest. When does a string change over?
//
//   to its own partials   in its visit, when its damper has lain at that strength for some blocks. One in
//                         sixty-four does in the same block, because a pedal that comes up lets all dampers
//                         down at once. On a body that solves (the live board) none does before a second has
//                         gone by without a pedal (kCalm). A string in which nothing moves need not wait: it
//                         has nothing to change
//   back                  at the edge of the block in which its damper moves, or its hammer is thrown. For
//                         all strings of a piano together that is a millisecond's work. But a pedal that is
//                         pressed takes some milliseconds to the first damper, and whoever plays knows that
//                         it is coming (expect_dampers): then a few come back in each block
//
// Why the second after a pedal? To change a string over, its numbers have to be fetched, some hundred
// kilobytes each, and for all strings of a piano that is more than the processor keeps at hand. In the mean
// it is next to nothing. But it falls into a few blocks, just when a pedal is on its way and there is most to
// do, and who plays live waits for the longest buffer, not for the mean one. On the live board, whose own
// tables are large too, in a piece whose pedal goes down every two seconds, the buffer of 128 samples in
// which it did took 91% of its time when the strings had changed over in between, and 74% when they had not;
// any other buffer 61% (2026-12-27; engine/grand_piano.hpp, "How near it comes to a buffer's end"). Whoever
// plays with the pedal presses it again within a second or so. There the strings stay with their computed
// dampers; and without the pedal, where the dampers lie for long and cost the most, the strings go by their
// own partials. On the simplified board every buffer has room enough for the change, and the mean counts.
//
// It depends on the damper, on what is known of a pedal and on the string's own motion, so the bits are the
// same whoever takes a piece and whoever asks. And whoever asks for such a string gets it by the free
// string's partials: the table under the computed damper takes the state that the string had at the block's
// start, and walks from there. For all strings of a piano that is a millisecond and a half, too long for a
// buffer of samples that someone waits for. Who only wants to know whether the strings are as good as still
// asks for a bound (energy_at_most), which takes a sum over the partials.
//
// Twins. A string of a piano is the same string in both directions of its motion, so it stands in here twice
// with the same numbers. On a body that solves each of the two is a piece by itself, and one visit takes both
// (Visit). If the string has a damper, which lies on it alike in both directions, they go through the visit
// side by side: their tails, then whatever the damper asks for, then their heads. So all that does not depend
// on the motion is found once for the two:
//
//   a damper that moves   its answers at the new strength (BlockDampedString::set_strength_as): half the work
//   changing over         both in the same block, in one pass over the table of own partials that they share
//                         (BlockOwnString::take_both, give_both): some 70% of the time on the way back, some
//                         85% on the way over (own_partials.hpp, "Two at once")
//
// The strings of a key that is struck leave their own partials in such pairs too, on any body. Two directions
// under dampers that press differently are no twins: they have other answers, and other partials.
//
// The two change over in the same block because the order in which strings do goes by visits (Member::turn).
// In which block a string changes over is not heard: it is the same motion before and after. But the bits
// after it depend on it, as on every change of the order in which numbers are added up.
//
// Rounding. A row's speed comes from the body, which keeps the rounding of its sums and takes the speeds anew
// from the modes at every control tick (board_blocks.hpp); the strings are given its differences, so that
// their idea of the bridge never drifts from the bridge. A row's place is a sum over every sample since
// enter(); what each addition's rounding leaves is given back at the next one. Against the step with 32
// digits the bridge is at most 0.6 of the engine's distance away, the microphones and the felts' forces 0.1,
// all states after 20 ms at most 0.4 (2026-12-25: the whole piano ringing, held, at rest, under a moving
// pedal, and with chords struck, let go at once, at any sample and again within 40 ms; 40 starts each at
// 44.1, 48 and 96 kHz; ADR-0017 3.2 says why blocks round better). And it does not grow: in a minute of
// playing the bridge is off by 1e-15 of what sounds, in the first ten seconds as in the last, where the
// engine's distance goes from 3e-12 to 9e-12.
//
// The audit, run<true>(). Every string walks, and after each sample the books say what the step's own would:
// the energy before and after against what partials, felts and body lost. Beside that every string must
// balance by itself, or with its hammer and its key's other strings if they are struck; what the strings push
// one by one must be what the bridge was solved with; and where a block ends, the walks' state must be the
// tails' (ClusterBlocksAudit).
//
// What it costs (2026-12-25, Apple M2 Pro, one core, the whole piano at 48 kHz, us a sample): the strings 8.4
// with every damper up and 22.3 with every damper down, the bridge with the simplified board 1.0; sample by
// sample the step takes 41 and 51. Ten keys struck at once, C2 to E5, take 5 to 7 more for as long as their
// hammers are near.
//
// Not here: what a blow does (block_key.hpp), how fast a hammer is thrown and when it is caught (whoever
// plays); sleep (whoever plays decides it, at a tick, from energy()); the threads (ADR-0017's step 8); loud
// strings, whose partials feel each other (ADR-0006); more than one host body, and linear junctions, which no
// cluster with strings in blocks has.

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// What the strings stand on, and the books of a block
// ===========================================================================================================

/// A body that finds its motion and the strings' forces itself, in chunks of rows (the overview's "A body
/// that solves"): LiveBody says what each function does. Its chunks are of kChunkSeats seats, and a seat is a
/// row in here.
template <class B>
concept SolvesInChunks = requires(B& b, const B& c, const double* x, int i) {
  { B::kChunkSeats } -> std::convertible_to<int>;
  { b.take_strings(x) } -> std::same_as<Status>;
  { c.built() } -> std::same_as<bool>;
  { c.chunks() } -> std::same_as<int>;
  { c.seats() } -> std::same_as<int>;
  { c.seat_of(i) } -> std::same_as<int>;
  { c.later_pieces() } -> std::same_as<int>;
  { c.ahead() } -> std::same_as<int>;
  { c.forces() } -> std::same_as<const double*>;
  { c.flows() } -> std::same_as<const double*>;
  { c.moves() } -> std::same_as<const double*>;
  b.turn();
  b.open_ahead();
  b.gather(i, x);
  b.solve();
  b.spread(i);
  b.heard();
  b.soon(i);
  b.offer();
  b.later(i);
};
/// A body whose rows are solved in here, with the cluster's matrix: BoardBlocks (board_blocks.hpp says what
/// each function does).
template <class B>
concept SolvedInRows = requires(B& b, const B& c, const double* e, double* a, int i) {
  { c.ready() } -> std::same_as<bool>;
  { c.parts() } -> std::same_as<int>;
  { c.move(i) } -> std::same_as<double>;
  b.part(i);
  b.free_moves(a);
  b.push(e);
  b.finish(i);
  b.settle();
  b.stay_at_rest(i);
};
/// The body under the strings in blocks, of one kind or the other: its rows are the ports of the cluster's
/// host bank, in the bank's order.
template <class B, class T>
concept BodyInBlocks = (SolvesInChunks<B> || SolvedInRows<B>) &&
                       requires(B& b, const B& c, const ModalBank<T>& from, ModalBank<T>& to, int i) {
                         { B::kSamples } -> std::convertible_to<int>;
                         { c.rows() } -> std::same_as<int>;
                         { c.fits(from) } -> std::same_as<bool>;
                         { c.flow(i) } -> std::same_as<double>;
                         { b.energy() } -> std::same_as<double>;
                         b.load(from);
                         c.store(to);
                         b.begin();
                         b.stop();
                         // What the last sample did with its energy (BoardSampleAudit).
                         { b.audit_sample().energy } -> std::convertible_to<double>;
                         { b.audit_sample().dissipated } -> std::convertible_to<double>;
                         { b.audit_sample().element_dissipated } -> std::convertible_to<double>;
                         { b.audit_sample().gross_work } -> std::convertible_to<double>;
                       };

/// The books of an audited sample (the overview's "The audit"). Energies in joules.
struct ClusterBlocksAudit {
  /// What was lost, and the scale that rounding follows, as the cluster's own step books them. Nothing is
  /// given from outside in here: those entries are 0.
  ClusterAudit step;
  double before = 0.0;  ///< what strings, body, hammers and felts held before the sample
  double after = 0.0;   ///< and after it
  /// The worst string, or struck key with its hammer and all its strings: by how much its own balance
  /// H+ - H = T Rbar vbar_b - losses fails, over the largest of its energy and the work in the sample.
  double string_error = 0.0;
  /// The largest difference between a row's force as the bridge was solved with it and as the row's strings
  /// push it one by one, over the largest force on any row.
  double push_error = 0.0;
  /// Where the sample ended a block: the largest distance of a string's walk from its tail
  /// (BlockPartials::walk_apart). Else 0.
  double apart = 0.0;

  /// By how much the sample's balance fails, over the largest of the energies and the work in it.
  [[nodiscard]] double error() const noexcept BDSM_NONBLOCKING {
    const double scale = std::fmax(std::fmax(before, after), step.gross_work + step.dissipated);
    const double off = std::fabs(after - before + step.dissipated);
    return scale > 0.0 ? off / scale : off;
  }
};

// ===========================================================================================================
// ClusterBlocks
// ===========================================================================================================

/// Shares a stretch of these blocks among threads (cluster_blocks_job.hpp).
template <class T, class Body, int B>
class ClusterBlocksJob;
/// The same on a body that solves in chunks (cluster_chunks_job.hpp).
template <class T, class Body, int B>
class ClusterChunksJob;

/// The strings and the bridge of one cluster in blocks of B samples: the overview at the top of this file.
///
/// Life cycle: init at plan time, from a prepared cluster and its body in blocks; then enter(), any number of
/// run() with set_damper(), strike(), hold() and queries in between, leave(), and again. Both the cluster
/// and the body must outlive it, as must the arena: it owns no memory. After a change of the plan's constants
/// (a string retuned, a weight) init it again. One thread at a time; everything but init is real-time safe.
template <class T, class Body, int B>
class ClusterBlocks {
  friend class ClusterBlocksJob<T, Body, B>;
  friend class ClusterChunksJob<T, Body, B>;
  static_assert(BodyInBlocks<Body, T>);
  static_assert(kControlPeriod % B == 0 && B % Body::kSamples == 0,
                "the body's blocks divide a block, and blocks divide a control tick");

 public:
  static constexpr int kBlock = B;                       ///< the samples in a block
  static constexpr bool kSolves = SolvesInChunks<Body>;  ///< the body finds the bridge's motion

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Arena bytes for the tables of one string: `partials` partials at `steps` small steps a sample, with a
  /// damper of `points` points (0: it has none).
  static std::size_t string_bytes(int partials, int steps, int points) noexcept {
    return BlockString<B>::required_bytes(partials) +
           (points > 0 ? BlockDampedString<B>::required_bytes(partials, steps, points) : 0);
  }
  /// Arena bytes, besides, for a string that init() gives own partials under its resting damper; `first` for
  /// the first of the strings that have the same numbers, which share them.
  static std::size_t own_bytes(int partials, bool first) noexcept {
    return BlockOwnString<B>::required_bytes(partials) + (first ? OwnPartials::required_bytes(partials) : 0);
  }
  /// And once, if there is any such string among the cluster's `strings`: the lists of these, and what it
  /// takes to find the own partials of the longest, which has `most` partials.
  static std::size_t own_work_bytes(int strings, int most) noexcept {
    return Arena::bytes_for<BlockOwnString<B>>(at(strings)) + Arena::bytes_for<Shape>(at(strings)) +
           Arena::bytes_for<la::Dd>(OwnPartials::scratch(most));
  }
  /// Arena bytes for the tables of one hammer that can strike in blocks, and its strings (BlockKey).
  static std::size_t key_bytes(const typename BlockKey<B>::Size& size) noexcept {
    return BlockKey<B>::required_bytes(size);
  }
  /// Arena bytes for everything else: `strings` strings, `felts` contacts of hammers (the sub-stepped keys'
  /// included), on `rows` rows (a body's seats, if it solves in chunks) of a body with `ports` ports, and
  /// `keys` hammers that are made as the overview says ("What may move"), whether their strings turn out to
  /// keep their touches or not. init() takes these, string_bytes() of every string, own_bytes() and
  /// own_work_bytes() where it is asked for own partials, and key_bytes() of every such hammer, exactly.
  static std::size_t fixed_bytes(int strings, int felts, int rows, int ports, int keys) noexcept {
    const std::size_t n = at(strings), r = at(padded(rows));
    return Arena::bytes_for<BlockString<B>>(n) + Arena::bytes_for<BlockDampedString<B>>(n) +
           Arena::bytes_for<Member>(n) + Arena::bytes_for<Piece>(n) + Arena::bytes_for<Visit>(n) +
           Arena::bytes_for<Felt>(at(felts)) + Arena::bytes_for<Key>(at(keys)) +
           Arena::bytes_for<int>(at(keys)) + Arena::bytes_for<int>(n) + Arena::bytes_for<int>(at(rows)) +
           kRowColumns * Arena::bytes_for<double, kRowAlign>(r) +
           (kSolves ? 0 : Arena::bytes_for<double>(r * r)) +
           kBlockColumns * Arena::bytes_for<double, kRowAlign>(kB * r) + 2 * Arena::bytes_for<Sums>(n) +
           2 * Arena::bytes_for<double>(at(ports));
  }

  /// Makes the tables of every string of `cluster`, which is prepared, and of its bridge on `body`, which has
  /// been built from the cluster's one host bank. No motion is read (enter() does that). out_of_reach_m: by
  /// how much more than it is the owner makes a felt's distance in the cluster while the felt cannot touch,
  /// so that the step leaves it alone (Piano::kAwayM); 0 if it does no such thing. resting: per string of the
  /// cluster how hard its damper presses when it lies on the string and nobody moves it [kg/s], 0 for a
  /// string that has none; under just that strength the string then goes by partials of its own (the
  /// overview's "Dampers at rest"). Shorter or empty: the strings beyond it never do.
  ///
  /// invalid_argument for a cluster that blocks cannot take (the overview's "Not here"; a string on no row; a
  /// damper that does not keep its touches, which is solved together with the bridge, or one on a string of
  /// more than block_touch.hpp's kMaxTouchSteps small steps a sample) or a body of another size;
  /// out_of_memory for an arena too small. Then it is not ready(), and the cluster goes on sample by sample.
  /// Plan time: some 2 us a partial, and for own partials 3 ms a string, half of that where two share them.
  Status init(Arena& arena, Cluster<T>& cluster, Body& body, double out_of_reach_m = 0.0,
              std::span<const double> resting = {}) noexcept {
    ready_ = false;
    keys_ = shapes_ = 0;
    drop();
    out_ = out_of_reach_m;
    if (!cluster.prepared_ || cluster.n_hosts_ != 1 || cluster.n_junctions_ != 0 || !built(body))
      return Status::invalid_argument;
    const auto& host = cluster.hosts_[0];
    ModalBank<T>& bank = *cluster.banks_[at(host.bank)];
    if (!body.fits(bank)) return Status::invalid_argument;
    for (int i = 0; i < cluster.n_strings_; ++i)
      if (cluster.strings_[at(i)].hidx < 0) return Status::invalid_argument;
    cluster_ = &cluster, body_ = &body, bank_ = &bank;
    strings_ = cluster.n_strings_, rows_ = host.count, loaded_ = host.loaded;
    if constexpr (kSolves) rows_ = body.seats();
    stride_ = padded(rows_);
    T_ = cluster.T_, h_ = 0.5 * cluster.T_;
    if (const Status s = carve(arena); s != Status::ok) return s;
    // 1. The rows, and on each its strings in the cluster's order, cut into pieces. A body that solves hears
    //    how they answer to a move.
    for (int& port : port_) port = kNoPort;
    for (int j = 0; j < host.count; ++j) port_[at(row_of_host(j))] = port_of_host(j);
    int k = 0;
    pieces_ = 0;
    for (int r = 0; r < rows_; ++r) {
      const int first = k;
      for (int i = 0; i < strings_; ++i)
        if (row_of_host(cluster.strings_[at(i)].hidx - host.first) == r) {
          where_[at(i)] = k;
          member_[at(k++)] = member_of(i, r);
        }
      cut(r, first, k - first);
    }
    pair_up();
    if constexpr (kSolves) {
      for (int j = 0; j < host.count; ++j) body_push_[at(port_of_host(j))] = cluster.ZH_[at(host.first + j)];
      if (const Status s = body.take_strings(body_push_.data()); s != Status::ok) return s;
    }
    // 2. Their tables, in the order in which a block visits them: first the free ones, which a piano with its
    //    pedal down goes through one after the other, then the damped ones.
    Status s = each_visited([&](const Member& m) noexcept { return build_free(arena, m); });
    if (s == Status::ok) s = each_visited([&](const Member& m) noexcept { return build_damped(arena, m); });
    if (s == Status::ok) s = build_own(arena, resting);
    if (s != Status::ok) return s;
    find_twins();
    // 3. The hammers' felts, the cluster's own and each sub-stepped key's; and the hammers that can strike in
    //    here, with their strings' tables for that.
    k = 0;
    for (int j = 0; j < cluster.n_contacts_; ++j) felt_[at(k++)] = Felt{-1, j};
    for (int g = 0; g < cluster.n_groups_; ++g)
      for (int j = 0; j < cluster.groups_[at(g)]->fast()->n_contacts_; ++j) felt_[at(k++)] = Felt{g, j};
    if (s = build_keys(arena); s != Status::ok) return s;
    ready_ = true;
    return Status::ok;
  }

  /// Not ready() any more, until the next init(): the cluster or the arena is about to go, or has gone, so
  /// nothing in it is written any more.
  void release() noexcept {
    ready_ = false;
    keys_ = 0;
    drop();
  }
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }

  // =========================================================================================================
  // In and out
  // =========================================================================================================

  /// Takes the motion over from the cluster as it stands between two steps. False, changing nothing, if
  /// something moves that cannot go on in here, or will, from a spring that is drawn (the overview's "What
  /// may move"; a hammer in flight through felts of different laws is such a thing), or a known effort or a
  /// change of a string waits for the next step (Cluster::apply_host_updates makes the change at once).
  /// O(partials), and for a damper whose strength has changed since it was last in here its answers
  /// (BlockDampedString::set_strength). Audio thread.
  bool enter() noexcept BDSM_NONBLOCKING { return ready_ && enter(*cluster_); }
  /// The same from another cluster of the same plan, whose motion this one then carries on (leave() writes
  /// into its own). For tests that compare two forms of the step from one state.
  bool enter(const Cluster<T>& from) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !can_take(from)) return false;
    calm_ = calm_needed_ + kSpread;  // nobody knows of a pedal
    // 1. The body. Its rows' speeds are known once its first block has begun.
    body_->load(*from.banks_[at(cluster_->hosts_[0].bank)]);
    begin_body();
    for (int r = 0; r < rows_; ++r) speed_[at(r)] = on_board(r) ? body_->flow(port_[at(r)]) : 0.0;
    if constexpr (!kSolves) take_matrix(from);
    // 2. The rows' places: the first string on each knows it. (Strings of weight 1 on one row have the same
    //    place to the last bit. Others may differ by a rounding: that stays theirs.) Only where no string
    //    stands the body is asked, for that is a sum over all its modes, and for all 472 ends on the live
    //    board they were 2.9 ms of the 5.3 that a buffer has (2026-12-27).
    const ModalBank<T>& host = *from.banks_[at(cluster_->hosts_[0].bank)];
    for (int r = 0, i = 0; r < rows_; ++r) {
      bool known = false;
      for (; i < strings_ && member_[at(i)].row == r; ++i) {
        const Member& m = member_[at(i)];
        if (known || m.weight == 0.0) continue;
        place_[at(r)] = held_by(from, m.string).end->u_b / m.weight;
        known = true;
      }
      if (!known)
        place_[at(r)] = on_board(r) ? static_cast<double>(host.port_displacement(port_[at(r)])) : 0.0;
      rest_[at(r)] = bias_[at(r)] = 0.0;
    }
    // 3. The strings.
    for (Member& m : member_) {
      const Held s = held_by(from, m.string);
      m.offset = s.end->u_b - m.weight * place_[at(m.row)];
      bias_[at(m.row)] = fmadd(m.weight * m.own->boundary_stiffness(), m.offset, bias_[at(m.row)]);
      m.strength = s.strength;
      m.lain = 0;
      m.form = s.strength > 0.0 ? Form::damped : Form::free;
      if (m.form == Form::damped) {
        BlockDampedString<B>& table = damped_[at(m.string)];
        table.abandon();  // a block that drop() left open would refuse the new strength
        if (table.strength() != s.strength) (void)table.set_strength(s.strength);
      }
      table_of(m).load_state(*s.string, m.weight * speed_[at(m.row)] - s.frame);
    }
    for (int p = 0; p < pieces_; ++p) {
      piece_[at(p)].stale = false;
      answers_of(p);
    }
    gather(piece_answers_, answers_);
    // 4. The felts' distances, less what the parts' places make of them; the hammers' own places count from
    //    here. Where the owner holds a felt away, that distance comes off first, exactly: beside a metre a
    //    double cannot tell the felts of a hammer apart to better than 1e-16 m, which would be the largest
    //    error of a blow.
    for (Felt& f : felt_) {
      f.held = held_away(from, f) ? out_ : 0.0;
      f.gap = (holder_of(from, f.group).contact_state(f.contact).compression + f.held) - closed_by(from, f);
    }
    for (int k = 0; k < keys_; ++k) key_[at(k)].place = 0.0;
    // 5. A hammer in flight goes on in its key, from the first block on.
    drop();
    for (int k = 0; k < keys_; ++k) take_hammer(from, key_[at(k)]);
    at_an_edge();
    begun_ = true;
    inside_ = true;
    return true;
  }

  /// What run(count) does right after enter() where nothing moves, no string, no hammer, not the body: the
  /// clock goes on, and with it the place in the block. The bits are the same, but next to no sample is made,
  /// and on the live board one takes 70 us on one thread. It is for a piano that wakes between two control
  /// ticks: its blocks still begin at ticks. That nothing moves is the caller's to know.
  void stay_at_rest(int count) noexcept BDSM_NONBLOCKING {
    // 1. The body's own blocks. One that solves does the same in each; the other does something once in a
    //    control tick, and has to know how many have gone by.
    if constexpr (!kSolves) body_->stay_at_rest(count / Body::kSamples);
    // 2. A block of nothing leaves nothing behind.
    count %= B;
    // 3. The block that is then under way: the strings' part of it, which its first sample has to find done,
    //    and as many samples without a move as end with a block of the body's.
    const int passed = count - count % Body::kSamples;
    if (passed > 0) {
      next_block();
      if constexpr (kSolves) open_rows_of(0, rows_), answers_cut_ = false;
      std::fill(moves_.begin(), moves_.end(), 0.0);
      std::fill(row_moves_.begin(), row_moves_.end(), 0.0);
      m_ = passed;
    }
    // 4. The last few are made: only the body knows its place in a block of its own.
    run(count - passed, [](int) noexcept BDSM_NONBLOCKING {});
  }

  /// Ends the block under way where it stands: strings and body are then at the present sample, and the next
  /// run() begins a block there. Its bits are no longer those of a run without a stop. Where a block is
  /// complete that is settle(). Inside one every string walks: O(partials) for each sample since its start.
  void stop() noexcept BDSM_NONBLOCKING {
    if (starting_ > 0) next_block();  // a hammer that has been thrown since the last sample goes in first
    const bool inside = m_ < B && (member_[0].due || spines_ > 0);
    if (!inside) {
      settle();
      // settle() leaves a body that solves where its passes have brought it, blocks before the strings.
      if constexpr (kSolves) body_->stop(), begun_ = false;
      return;
    }
    for (Member& m : member_) {
      (void)walk_to(m, m_);
      if (m.form == Form::struck)
        m.spine->take_walk();
      else
        table_of(m).take_walk();
      if (m.form == Form::own) {  // it has walked by the free string's partials, and stays with them for now
        m.form = Form::damped;
        m.lain = 0;
        piece_[at(m.piece)].stale = true;
      }
      if (m.form == Form::damped) damped_[at(m.string)].abandon();
      m.due = false;
    }
    for (int i = 0; i < spines_; ++i) key_[at(spine_[at(i)])].due = false;
    body_->stop();
    begun_ = false;  // the block that enter() had begun, if no sample has been taken since
    at_an_edge();
  }

  /// Gives the motion back to the cluster, which goes on from here by itself. Nothing if it is not in here.
  /// The strength of a damper that moved meanwhile and the law of the felt that a hammer was thrown with are
  /// not the cluster's to learn here: whoever set them commits them there as well. O(partials), inside a
  /// block stop()'s work more. Audio thread.
  void leave() noexcept BDSM_NONBLOCKING {
    if (!inside_) return;
    stop();
    // 1. The body; then every string's end on it, and with it the speed that a sub-stepped key's partials are
    //    counted from. But an end's place stays what it has been in here, its row's and its own offset. The
    //    cluster adds that place up step by step, so it stands off the body's displacement by what the
    //    roundings of all steps so far have come to, and to put it there would be a small jump of the string.
    body_->store(*bank_);
    cluster_->sync_boundaries();
    for (const Member& m : member_)
      cluster_->strings_[at(m.string)].bd->u_b = fmadd(m.weight, place_[at(m.row)], m.offset);
    // 2. The strings' partials, each in its bank's frame.
    for (const Member& m : member_)
      state_of(m).store_state(*m.own, m.weight * speed_[at(m.row)] - held_by(*cluster_, m.string).frame);
    // 3. The felts, now that every place is known; those of a hammer that is near know it themselves.
    for (const Felt& f : felt_)
      holder_of(*cluster_, f.group)
          .set_contact_compression(f.contact, open_by(f) + closed_by(*cluster_, f) - f.held);
    for (int i = 0; i < spines_; ++i) {
      const Key& key = key_[at(spine_[at(i)])];
      Cluster<T>& home = holder_of(*cluster_, key.group);
      for (int c = 0; c < key.spine.felts(); ++c)
        home.set_contact_compression(felt_of(key, c).contact,
                                     key.spine.compression(c) - felt_of(key, c).held);
    }
    // 4. The hammers' speeds. One that was handed back in flight before, and has been caught in here since,
    //    still has its old one out there.
    for (int k = 0; k < keys_; ++k) {
      const Key& key = key_[at(k)];
      ModalBank<T>& hammer = *holder_of(*cluster_, key.group).banks_[at(key.bank)];
      const double speed = key.in ? key.spine.speed() : 0.0;
      if (key.spine.built() && hammer.velocity(0) != speed) hammer.set_state(0, hammer.position(0), speed);
    }
    drop();
  }
  /// Forgets the motion: the cluster's parts have been given another one, or are about to be.
  void drop() noexcept BDSM_NONBLOCKING {
    inside_ = begun_ = false;
    m_ = spines_ = starting_ = 0;
    for (int k = 0; k < keys_; ++k) {
      key_[at(k)].in = key_[at(k)].due = false;
      key_[at(k)].start = Key::Start::none;
    }
  }

  /// The motion is in here, and what the cluster's parts hold is an earlier one.
  [[nodiscard]] bool inside() const noexcept BDSM_NONBLOCKING { return inside_; }

  // =========================================================================================================
  // The audio path
  // =========================================================================================================

  /// From the next block on the felt on string s of the cluster presses with c [kg/s]; 0: it is off the
  /// string. What is said last before a block begins counts. invalid_argument, changing nothing, for a c that
  /// is negative or not finite, or above 0 on a string that has no damper. O(1): the string's next visit does
  /// the work, for a felt that presses otherwise than before some three times a block's short sums.
  Status set_damper(int s, double c) noexcept BDSM_NONBLOCKING {
    if (!ready_ || s < 0 || s >= strings_ || !(c >= 0.0) || !std::isfinite(c))
      return Status::invalid_argument;
    if (c > 0.0 && damped_[at(s)].partials() == 0) return Status::invalid_argument;
    member_[at(where_[at(s)])].strength = c;
    return Status::ok;
  }
  /// Whoever plays knows sometimes that dampers will move before they do: a pedal is on its way and has not
  /// reached them yet. While `soon` holds, and on a body that solves for kCalm blocks after it, no string
  /// goes over to its own partials, and those that go by them come back a few in each block, all of them
  /// within kWayBack blocks. It only spreads the work: what is not back when its damper moves comes back in
  /// that block. O(1).
  void expect_dampers(bool soon) noexcept BDSM_NONBLOCKING {
    if (soon)
      calm_ = 0;
    else
      back_ = 0;
    soon_ = soon;
  }

  // ---------------------------------------------------------------------------------------------------------
  // Hammers
  // ---------------------------------------------------------------------------------------------------------

  /// The number of the hammer that has contact `contact` of `holder` (the cluster, or the fast cluster of one
  /// of its sub-stepped keys), for the calls below; -1 if it cannot strike in here (read_hammer; a string
  /// that does not keep the touches at its strike point). Plan time.
  [[nodiscard]] int hammer_of(const Cluster<T>& holder, int contact) const noexcept {
    for (int k = 0; k < keys_; ++k) {
      const Key& key = key_[at(k)];
      if (!key.spine.built() || &holder_of(*cluster_, key.group) != &holder) continue;
      for (int c = 0; c < key.spine.felts(); ++c)
        if (felt_of(key, c).contact == contact) return k;
    }
    return -1;
  }
  /// Hammer k is thrown before the next sample, at `speed` > 0 [m/s] through a felt of law `felt`, from
  /// wherever it is: the nearest of the strings that it is to strike is two samples of travel away then
  /// (Piano::throw_hammer). It passes by the first `missed` ones. The damper leaves its strings with it.
  /// Returns what the throw adds to the stored energy [J]: the hammer's motion, less what hammer and felts
  /// still had from an earlier one. Only while inside(), k from hammer_of(). Audio thread: inside a block
  /// some 20 samples' work for the key's strings, else as much with the next sample.
  double strike(int k, double speed, int missed, const ContactLaw& felt) noexcept BDSM_NONBLOCKING {
    Key& key = key_[at(k)];
    const double before = energy_of(key);
    for (int s = 0; s < key.spine.strings(); ++s) string_of(key, s).strength = 0.0;
    for (int c = 0; c < key.spine.felts(); ++c) felt_of(key, c).held = c < missed ? out_ : 0.0;
    if (!key.in && m_ % B == 0) {  // between two blocks: the tick may still move the other dampers
      starting_ += key.start == Key::Start::none ? 1 : 0;
      key.start = Key::Start::thrown;
      key.speed = speed, key.first = missed, key.law = felt;
    } else {
      if (!key.in) go_in(key, m_);
      for (int s = 0; s < key.spine.strings(); ++s)
        (void)key.spine.set_strength(s / kDirections, s % kDirections, 0.0);
      set_off(key, speed, missed, felt);
    }
    return key.spine.kinetic(speed) - before;
  }
  /// Hammer k is on its way back, and every felt that can reach its string is open by `distance` [m] or more:
  /// its owner may catch it. After a sample.
  [[nodiscard]] bool clear(int k, double distance) const noexcept BDSM_NONBLOCKING {
    return key_[at(k)].in && key_[at(k)].spine.clear(distance);
  }
  /// The owner catches hammer k: it stops where it is, out of its strings' reach from now on. Returns the
  /// energy that it had [J]. Its strings go back among the others with the next block.
  double hold(int k) noexcept BDSM_NONBLOCKING {
    Key& key = key_[at(k)];
    for (int c = 0; c < key.spine.felts(); ++c) felt_of(key, c).held = out_;
    return key.spine.stop();
  }
  /// Hammer k's speed [m/s], towards the strings positive; 0 at rest.
  [[nodiscard]] double hammer_speed(int k) const noexcept BDSM_NONBLOCKING {
    const Key& key = key_[at(k)];
    return key.in ? key.spine.speed() : key.start != Key::Start::none ? key.speed : 0.0;
  }
  /// The mean force of contact `contact` of `holder` in the last sample [N]; 0 for one that is open.
  [[nodiscard]] double force(const Cluster<T>& holder, int contact) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < spines_; ++i) {
      const Key& key = key_[at(spine_[at(i)])];
      if (&holder_of(*cluster_, key.group) != &holder) continue;
      for (int c = 0; c < key.spine.felts(); ++c)
        if (felt_of(key, c).contact == contact) return key.spine.force(c);
    }
    return 0.0;
  }
  /// Small steps whose forces were not found within the rounds that they have, since init() (BlockKey).
  [[nodiscard]] std::uint64_t misses() const noexcept BDSM_NONBLOCKING {
    std::uint64_t all = 0;
    for (int k = 0; k < keys_; ++k) all += key_[at(k)].spine.misses();
    return all;
  }

  /// The next `count` samples, after(s) called after each of them, s = 0 .. count - 1: then the body's
  /// readers (pressure, element drives), row_speed() and the queries are that sample's. Only while inside().
  /// The motion's bits do not depend on how a stretch is cut into calls. With Audit also last_audit(), for
  /// each sample; then every string walks, 10 to 15 times the work.
  template <bool Audit = false, class After>
  void run(int count, After&& after) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < count; ++s) {
      if (m_ % B == 0) next_block();
      if (m_ % Body::kSamples == 0) next_of_body();
      [[maybe_unused]] double body_before = 0.0;
      if constexpr (Audit) body_before = body_->energy();
      sample<Audit>(m_);
      ++m_;
      if constexpr (kSolves) answers_cut_ = answers_cut_ && m_ > 1;  // the first sample has seen to it
      if constexpr (Audit) book_sample(body_before);
      after(s);
    }
  }

  /// Where a block is complete: takes its moves into the state, so that strings and body stand at the present
  /// sample. The next block costs a visit more, and its bits are the same. Elsewhere, and a second time,
  /// nothing.
  void settle() noexcept BDSM_NONBLOCKING {
    if (m_ == B) (void)finish_block<false>();
  }

  // =========================================================================================================
  // Queries
  // =========================================================================================================
  // Of the present sample. None changes a bit of the motion.

  /// How many samples of the block under way are done; 0 at its edges.
  [[nodiscard]] int position() const noexcept BDSM_NONBLOCKING { return m_ % B; }
  /// The energy of the strings, the body, the hammers in flight and their felts [J], which is the cluster's:
  /// what else it holds rests. O(partials), and inside a block for each sample since the last question, or
  /// since the block's start; and a change of coordinates for every string that goes by its own partials, 4
  /// us each.
  [[nodiscard]] double energy() noexcept BDSM_NONBLOCKING {
    settle();
    double e = body_->energy();
    for (Member& m : member_) e += energy_of(m);
    for (int k = 0; k < keys_; ++k) e += energy_of(key_[at(k)]);
    return e;
  }
  /// energy(), or a number above it that takes no change of coordinates: a string by its own partials counts
  /// with the most that its state can hold (BlockOwnString::energy_at_most). For whoever asks while someone
  /// plays whether everything is as good as still. O(partials) between two blocks; inside one it is energy().
  [[nodiscard]] double energy_at_most() noexcept BDSM_NONBLOCKING {
    settle();
    double e = body_->energy();
    for (Member& m : member_) e += at_most_of(m);
    for (int k = 0; k < keys_; ++k) e += energy_of(key_[at(k)]);
    return e;
  }
  /// The energy of string s of the cluster [J], at the same price for one string.
  [[nodiscard]] double string_energy(int s) noexcept BDSM_NONBLOCKING {
    return energy_of(member_[at(where_[at(s)])]);
  }
  /// Adds to `to` what each partial of string s holds by itself [J], the first one first, as far as `to` goes
  /// (BlockPartials::walk_partial_energy). How many partials the string has. Not of the present sample, but
  /// of the edge at which the block under way began, B samples ago at most (or of a later one, if string s
  /// has been asked for something else since): a picture cannot tell, and the walk to the present sample is
  /// what a question costs, up to 0.04 ms for a damped string in the bass. Without it there are O(partials)
  /// for a string that swings freely, and the change of coordinates for one that goes by its own partials.
  int add_partial_energies(int s, std::span<double> to) noexcept BDSM_NONBLOCKING {
    Member& m = member_[at(where_[at(s)])];
    (void)walk_to(m, 0);
    const BlockPartials& table = table_of(m);
    const int n = std::min(table.partials(), static_cast<int>(to.size()));
    for (int i = 0; i < n; ++i) to[at(i)] += table.walk_partial_energy(i);
    return table.partials();
  }
  /// How fast string s moves at its interior port `port` [m/s], at the end of the last sample
  /// (CBString::flow_end; on a sub-stepped string that one goes by the mean speed of the string's end in the
  /// sample, so it lacks half of the end's last move). O(the string's partials) as string_energy().
  [[nodiscard]] double port_speed(int s, int port) noexcept BDSM_NONBLOCKING {
    Member& m = member_[at(where_[at(s)])];
    (void)walk_to(m, m_);
    const BlockPartials& partials = table_of(m);
    double v = m.own->psi(port) * m.v;
    for (int n = 0; n < partials.partials(); ++n)
      v = fmadd(m.own->bank().weight(port, n), partials.walk_velocity(n), v);
    return v;
  }
  /// The compression of contact `contact` [m] of `holder`, which is the cluster or the fast cluster of one of
  /// its sub-stepped keys; negative by the distance of the open felt. 0 for a contact that is not theirs.
  /// O(the partials of its strings) as string_energy().
  [[nodiscard]] double compression(const Cluster<T>& holder, int contact) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < static_cast<int>(felt_.size()); ++i) {
      const Felt& f = felt_[at(i)];
      const Cluster<T>& own = holder_of(*cluster_, f.group);
      if (f.contact != contact || &own != &holder) continue;
      if (f.key < 0) return f.gap + closed_now(own, f);
      const Key& key = key_[at(f.key)];
      if (key.in) {  // a hammer that is near knows its distance itself
        int c = 0;
        while (key.felt[at(c)] != i) ++c;
        return key.spine.compression(c) - f.held;
      }
      double d = open_by(f) + closed_now(own, f);
      if (key.start == Key::Start::thrown) {  // since the last sample: as BlockKey::strike will place it
        double nearest = -std::numeric_limits<double>::infinity();
        for (int c = key.first; c < key.spine.felts(); ++c)
          nearest = std::fmax(nearest, open_by(felt_of(key, c)) + closed_now(own, felt_of(key, c)));
        d -= nearest + 2.0 * T_ * key.speed;
      }
      return d - f.held;
    }
    return 0.0;
  }
  /// String s's partials: their places, and their speeds as seen from the string's end, at the start of the
  /// block under way; after settle(), where a block is complete, now.
  [[nodiscard]] const BlockPartials& string(int s) const noexcept {
    return state_of(member_[at(where_[at(s)])]);
  }
  /// Row r's speed after the last sample [m/s]. Rows as the cluster numbers them (Cluster::host_bank_port).
  [[nodiscard]] double row_speed(int r) const noexcept BDSM_NONBLOCKING { return speed_[at(row_of_host(r))]; }
  /// Its place then [m].
  [[nodiscard]] double row_place(int r) const noexcept BDSM_NONBLOCKING { return place_[at(row_of_host(r))]; }
  /// The strings' force on it in that sample [N].
  [[nodiscard]] double row_force(int r) const noexcept BDSM_NONBLOCKING { return -pull_[at(row_of_host(r))]; }
  /// The bridge's rows, as the cluster numbers them.
  [[nodiscard]] int rows() const noexcept { return kSolves ? cluster_->hosts_[0].count : rows_; }
  /// The cluster's strings.
  [[nodiscard]] int strings() const noexcept { return strings_; }
  /// How many of them go by their own partials at present; 0 unless inside().
  [[nodiscard]] int own_strings() const noexcept {
    int n = 0;
    for (int i = 0; inside_ && i < strings_; ++i) n += member_[at(i)].form == Form::own ? 1 : 0;
    return n;
  }
  /// How many have such partials, for the time when their dampers rest; 0 unless ready().
  [[nodiscard]] int own_strings_built() const noexcept {
    int n = 0;
    for (int i = 0; ready_ && i < strings_; ++i) n += member_[at(i)].resting > 0.0 ? 1 : 0;
    return n;
  }
  /// How many of them have a twin with which they are visited (the overview's "Twins"); 0 unless ready().
  [[nodiscard]] int twins() const noexcept {
    int n = 0;
    for (int v = 0; ready_ && v < visits_; ++v) n += visit_[at(v)].alike ? 2 : 0;
    return n;
  }
  /// The body under the strings.
  [[nodiscard]] const Body& body() const noexcept { return *body_; }
  /// The books of the last audited sample.
  [[nodiscard]] const ClusterBlocksAudit& last_audit() const noexcept BDSM_NONBLOCKING { return audit_; }

 private:
  // =========================================================================================================
  // Types and sizes
  // =========================================================================================================

  static constexpr auto kB = static_cast<std::size_t>(B);
  static constexpr int kLane = 4;    ///< rows are filled up to a multiple of this, so that vectors fit
  static constexpr int kStrip = 24;  ///< rows of a chunk whose short sums go side by side
  using Vec = simd::vec<double, simd::chunk_width<double, kLane>()>;
  static constexpr int kW = Vec::width;

  /// The four forms of a string in here, each with tables of its own.
  enum class Form : unsigned char {
    free,    ///< nothing touches it but the bridge (BlockString)
    damped,  ///< its damper lies on it (BlockDampedString)
    own,  ///< ... and has come to rest: by the partials that string and felt have together (BlockOwnString)
    struck,  ///< its hammer is near, its damper may lie on it as well (SpineString, in its key)
  };
  /// One string in here.
  struct Member {
    CBString<T>* own = nullptr;       ///< the cluster's string (a sub-stepped key's: of its fast cluster)
    SpineString<B>* spine = nullptr;  ///< its table while its hammer is near; null if none can strike it here
    int string = 0;                   ///< its index in the cluster, and of its tables
    int row = 0;                      ///< the row it stands on
    int piece = 0;                    ///< the piece that visits it
    int key = -1;                     ///< the key whose hammer can strike it, in key_
    int steps = 1;                    ///< the small steps it takes in a sample
    int walked = kNotWalked;          ///< how many samples of the block under way its walk has taken
    double weight = 1.0;              ///< w: its end moves with w times the row
    double offset = 0.0;              ///< its end's place less w times the row's [m]: a rounding, or 0
    double strength = 0.0;            ///< c of its damper from the next block on [kg/s]; 0: off it, or none
    double resting = 0.0;             ///< the one c for which it has own partials [kg/s]; 0: it has none
    int lain = 0;                     ///< for how many blocks its damper has lain at that c, while it waits
    int turn = 0;                     ///< its place in the order in which strings change over; twins share it
    double u = 0.0;                   ///< its end's place where its walk is [m]
    double v = 0.0;                   ///< ... and speed [m/s]
    Form form = Form::free;           ///< the tables that it goes by in this block
    bool due = false;                 ///< the block's moves are not in its state yet: a tail is due
  };
  static constexpr int kNotWalked = -1;  ///< Member::walked: the walk has not begun
  /// The own partials that one or more strings have (init's `resting`).
  struct Shape {
    OwnPartials own;       ///< the partials, and the way to them; not built() if they could not be kept
    int string = 0;        ///< the string of the cluster from whose numbers they were found
    double resting = 0.0;  ///< ... and its damper's strength at rest [kg/s]
  };
  /// Some strings of one row, neighbours in member_, that are visited one after the other and have sums of
  /// their own.
  struct Piece {
    int row = 0;         ///< their row
    int first = 0;       ///< the first of them in member_
    int count = 0;       ///< how many
    bool stale = false;  ///< its answers are other ones than those that it has added up
    bool moved = false;  ///< they have been added up anew for this block
  };
  /// What a thread takes in one go at a block's edge: a piece; or, on a body that solves, two pieces of one
  /// string each which have the same partials: mostly one string in its two directions.
  struct Visit {
    int piece = 0;      ///< the piece
    int other = kNone;  ///< ... and the second one, or kNone
    /// The two are twins: strings with dampers, the same to the last bit, and so are their felts, what these
    /// press at rest, and their weights.
    bool alike = false;
  };
  static constexpr int kNone = -1;  ///< Visit::other: there is only one
  /// The B numbers that a piece adds to its row, on cache lines of their own: several threads may write
  /// their pieces' at the same time.
  struct alignas(rt::kSharingGranule) Sums {
    double x[B];  ///< by samples
  };
  /// A hammer's felt on a string or two: how far apart they are while the hammer is not near. (While it is,
  /// its key knows.)
  struct Felt {
    int group = -1;     ///< its sub-stepped key's group in the cluster, or -1: the cluster's own contact
    int contact = 0;    ///< its index there
    int key = -1;       ///< its hammer's place in key_, or -1 for one that cannot strike in here
    double held = 0.0;  ///< by how much its owner holds it out of reach [m]: out_, or 0
    /// What its compression would be if it were not held and its hammer stood where it did at enter(), less
    /// what the places of its parts add up to [m]. Nothing in here changes it.
    double gap = 0.0;
  };
  /// What a sample did with the energy of a string, or of a key: after - before = work - lost [J].
  struct Books {
    double before = 0.0;  ///< stored before the sample
    double after = 0.0;   ///< and after it
    double work = 0.0;    ///< what the bridge did on the strings' ends
    double lost = 0.0;    ///< the partials', the dampers' and the hammer's felts' losses
  };
  /// A hammer that can strike in here: a key of a piano, its one to three strings in both directions.
  struct Key {
    static constexpr int kFelts = BlockKey<B>::kMaxFelts;      ///< most of them
    static constexpr int kStrings = BlockKey<B>::kMaxStrings;  ///< and of strings, counted by direction
    /// How its hammer is set off, for a key that goes in with the next block.
    enum class Start : unsigned char { none, thrown, flying };

    BlockKey<B> spine;                     ///< hammer, felts and strings while the hammer is near
    int group = -1;                        ///< the sub-stepped group that has its contacts, or -1
    int bank = 0;                          ///< its hammer among that cluster's banks
    std::array<int, kFelts> felt{};        ///< per unison string the hammer's felt on it, in felt_
    std::array<int, kStrings> member{};    ///< per string, as BlockKey numbers them, its place in member_
    std::array<int, kStrings> row{};       ///< the rows it stands on, as BlockKey numbers them
    int rows = 0;                          ///< how many
    double place = 0.0;                    ///< how far its hammer has come since enter(), while it rests [m]
    std::array<double, kStrings> push{};   ///< per row of these: what its strings push on it in a sample [N]
    bool in = false;                       ///< its strings are out of their pieces
    bool due = false;                      ///< ... and the block under way is still to be closed
    Start start = Start::none;             ///< it goes in with the next block, set off like this:
    double speed = 0.0;                    ///< ... at this speed [m/s]
    int first = 0;                         ///< ... the first unison string that the hammer can reach
    std::array<double, kFelts> pressed{};  ///< ... flying: the felts' compressions [m]
    ContactLaw law;                        ///< ... through a felt of this law
    Books books;                           ///< an audited sample's
  };
  /// A string's motion and damper as a cluster holds them between two steps.
  struct Held {
    const CBString<T>* string = nullptr;  ///< its partials
    const CBBoundary* end = nullptr;      ///< its end's place and speed
    double frame = 0.0;                   ///< the speed that its partials' speeds are counted from [m/s]
    double strength = 0.0;                ///< its damper's coefficient c [kg/s], 0 lifted or without one
  };

  /// i as an index of an array.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// So many rows, filled up to whole vectors.
  static constexpr int padded(int rows) noexcept { return (rows + kLane - 1) / kLane * kLane; }
  /// Row r's B numbers of an array that has each row's one after the other.
  [[nodiscard]] static double* row_of(std::span<double> x, int r) noexcept BDSM_NONBLOCKING {
    return x.data() + at(r) * kB;
  }
  /// Sample m's stride_ numbers of an array that has each sample's one after the other.
  [[nodiscard]] double* sample_of(std::span<double> x, int m) const noexcept BDSM_NONBLOCKING {
    return x.data() + at(m) * at(stride_);
  }
  /// The strings of piece p.
  [[nodiscard]] std::span<Member> in_piece(int p) const noexcept BDSM_NONBLOCKING {
    return member_.subspan(at(piece_[at(p)].first), at(piece_[at(p)].count));
  }
  /// The table that string m goes by in this block: what all kinds have in common. Of one that goes by its
  /// own partials that is its twin under the computed damper, which walks for it whenever somebody asks.
  [[nodiscard]] BlockPartials& table_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    if (m.form == Form::struck) return *m.spine;
    if (m.form == Form::free) return free_[at(m.string)];
    return damped_[at(m.string)];
  }
  /// The same with the string's state in it, as it stood at the block's start.
  [[nodiscard]] BlockPartials& state_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    BlockPartials& table = table_of(m);
    if (m.form == Form::own) own_[at(m.string)].give(table, speed0_[at(m.row)]);
    return table;
  }
  /// The felt of key k's hammer on unison string c.
  [[nodiscard]] Felt& felt_of(const Key& k, int c) const noexcept BDSM_NONBLOCKING {
    return felt_[at(k.felt[at(c)])];
  }
  /// What felt f's compression would be with every string at 0, if it were not held [m]; not while its
  /// hammer is near.
  [[nodiscard]] double open_by(const Felt& f) const noexcept BDSM_NONBLOCKING {
    return f.key >= 0 ? f.gap + key_[at(f.key)].place : f.gap;
  }
  /// String s of key k, as BlockKey numbers them: unison string s / kDirections in direction s % kDirections.
  [[nodiscard]] Member& string_of(const Key& k, int s) const noexcept BDSM_NONBLOCKING {
    return member_[at(k.member[at(s)])];
  }
  /// Its table for the spine.
  [[nodiscard]] static SpineString<B>& spine_of(Key& k, int s) noexcept BDSM_NONBLOCKING {
    return k.spine.string(s / kDirections, s % kDirections);
  }
  static constexpr int kDirections = BlockKey<B>::kDirections;  ///< in which a string of a key moves

  // =========================================================================================================
  // Building
  // =========================================================================================================

  /// A damper has lain still for so many blocks at least before its string goes over to its own partials.
  static constexpr int kWait = 2;
  /// ... and one string in so many goes over in the same block, when a pedal has let all dampers down.
  static constexpr int kSpread = 64;
  /// And for so many blocks at least nobody has expected the dampers to move (expect_dampers): on a body that
  /// solves a second at 48 kHz. Why: the overview's "Dampers at rest".
  static constexpr int kCalm = kSolves ? 48000 / B : 0;
  /// The strings come back within so many blocks, 160 samples, when their dampers are expected to move
  /// (expect_dampers): 3.6 ms at 44.1 kHz. A pedal that is pressed at once reaches the first damper after
  /// 4.7 ms, of which the next control tick may take 0.7.
  static constexpr int kWayBack = 160 / B;
  static constexpr std::size_t kRowColumns = 15;   ///< arrays of a number for each row
  static constexpr std::size_t kBlockColumns = 4;  ///< arrays of B numbers for each row
  /// How they are aligned. On a body that solves the rows go to different threads by chunks of 48: with each
  /// array on a cache line of its own no two chunks share one.
  static constexpr std::size_t kRowAlign = kSolves ? Arena::kMaxAlign : alignof(double);
  /// A row with more partials than this is cut into pieces that have fewer. On the piano the longest of 38
  /// pieces is then 3.4% of all partials (the longest of 32 rows: 7.2%). The plan fixes the pieces and they
  /// fix the order of the sums: the bits are the same whoever takes them.
  static constexpr int kPiecePartials = 700;

  /// Every array but the tables', at the sizes of the cluster: what fixed_bytes() counts.
  Status carve(Arena& arena) noexcept {
    const std::size_t n = at(strings_), r = at(stride_);
    int felts = cluster_->n_contacts_;
    for (int g = 0; g < cluster_->n_groups_; ++g) felts += cluster_->groups_[at(g)]->fast()->n_contacts_;
    free_ = arena.alloc<BlockString<B>>(n);
    damped_ = arena.alloc<BlockDampedString<B>>(n);
    member_ = arena.alloc<Member>(n);
    felt_ = arena.alloc<Felt>(at(felts));
    piece_ = arena.alloc<Piece>(n);  // at most a string each
    visit_ = arena.alloc<Visit>(n);  // ... and a piece each
    where_ = arena.alloc<int>(n);
    port_ = arena.alloc<int>(at(rows_));
    std::span<double>* const by_row[] = {&place_, &rest_,   &speed_,  &spring_, &bias_,
                                         &z_,     &alone_,  &pull_,   &load_,   &delta_,
                                         &later_, &place0_, &speed0_, &walked_, &struck_};
    static_assert(std::size(by_row) == kRowColumns);
    for (std::span<double>* x : by_row) *x = arena.alloc<double, kRowAlign>(r);
    if constexpr (!kSolves) my_ = arena.alloc<double>(r * r);
    std::span<double>* const by_block[] = {&answers_, &moves_, &pushes_, &row_moves_};
    static_assert(std::size(by_block) == kBlockColumns);
    for (std::span<double>* x : by_block) *x = arena.alloc<double, kRowAlign>(kB * r);
    piece_answers_ = arena.alloc<Sums>(n);
    piece_pushes_ = arena.alloc<Sums>(n);
    body_free_ = arena.alloc<double>(at(body_->rows()));
    body_push_ = arena.alloc<double>(at(body_->rows()));
    return arena.failed() ? Status::out_of_memory : Status::ok;
  }

  /// The body has been built. (One that solves is ready only when it knows the strings.)
  [[nodiscard]] static bool built(const Body& b) noexcept {
    if constexpr (kSolves)
      return b.built();
    else
      return b.ready();
  }
  static constexpr int kNoPort = -1;  ///< a row's port in port_: it is an empty seat of the body
  /// Row r is one of the board's.
  [[nodiscard]] bool on_board(int r) const noexcept BDSM_NONBLOCKING { return port_[at(r)] != kNoPort; }
  /// The host's port behind its row j, as the cluster numbers its rows.
  [[nodiscard]] int port_of_host(int j) const noexcept BDSM_NONBLOCKING {
    return cluster_->host_port_list_[at(cluster_->hosts_[0].first + j)];
  }
  /// The row in here that is this row j of the cluster's.
  [[nodiscard]] int row_of_host(int j) const noexcept BDSM_NONBLOCKING {
    if constexpr (kSolves)
      return body_->seat_of(port_of_host(j));
    else
      return j;
  }
  /// The cluster's string i, which stands on row r.
  [[nodiscard]] Member member_of(int i, int r) const noexcept {
    const auto& slot = cluster_->strings_[at(i)];
    Member m;
    m.own = slot.s;
    m.string = i;
    m.row = r;
    m.weight = slot.w;
    if (slot.sub >= 0) {  // its partials are its key's fast cluster's, in K small steps a sample
      const SubstepGroup<T>& g = *cluster_->groups_[at(slot.sub)];
      m.own = g.fast()->strings_[at(g.string(slot.sub_str).fast)].s;
      m.steps = g.substeps();
    }
    return m;
  }
  /// The `count` strings of row r from member_[first] on into as many pieces as kPiecePartials asks for, of
  /// about the same number of partials.
  void cut(int r, int first, int count) noexcept {
    const auto partials = [this](int i) noexcept { return member_[at(i)].own->bank().modes(); };
    int all = 0;
    for (int i = first; i < first + count; ++i) all += partials(i);
    const int pieces = (all + kPiecePartials - 1) / kPiecePartials;
    int done = 0;  // partials in the row's strings so far
    for (int j = 1, i = first; i < first + count; ++j) {
      Piece& p = piece_[at(pieces_++)];
      p = Piece{r, i, 0};
      do {
        member_[at(i)].piece = pieces_ - 1;
        done += partials(i++), ++p.count;
      } while (i < first + count && (j == pieces || done * pieces < j * all));
    }
  }
  /// What the visits take (Visit), in the pieces' order: each piece by itself; but on a body that solves,
  /// where a piece is one string, with the next one that has the same partials, wherever that one stands.
  void pair_up() noexcept {
    const auto taken = [this](int p) noexcept {
      for (int v = 0; v < visits_; ++v)
        if (visit_[at(v)].other == p) return true;
      return false;
    };
    const auto pair = [this](int p, int q) noexcept {
      return piece_[at(p)].count == 1 && piece_[at(q)].count == 1 &&
             same_partials(in_piece(p)[0], in_piece(q)[0]);
    };
    visits_ = 0;
    for (int p = 0; p < pieces_; ++p) {
      if (taken(p)) continue;
      Visit mine{p};
      for (int q = p + 1; kSolves && q < pieces_ && mine.other == kNone; ++q)
        if (pair(p, q) && !taken(q)) mine.other = q;
      visit_[at(visits_++)] = mine;
    }
  }
  /// Two strings have the same partials, to the last bit, and take the same small steps.
  [[nodiscard]] static bool same_partials(const Member& a, const Member& b) noexcept {
    const ModalBank<T>&x = a.own->bank(), &y = b.own->bank();
    bool same = x.modes() == y.modes() && a.steps == b.steps;
    for (int n = 0; same && n < x.modes(); ++n)
      same = x.stiffness(n) == y.stiffness(n) && x.mass(n) == y.mass(n) && x.delta(n) == y.delta(n);
    return same;
  }
  /// Once the tables are built, those of their own partials too: which of the pairs are twins; and every
  /// string's turn: its own number, or on a body that solves its visit's, so that twins have the same.
  void find_twins() noexcept {
    for (int i = 0; i < visits_; ++i) {
      Visit& v = visit_[at(i)];
      each_in(v, [i](Member& m) noexcept { m.turn = kSolves ? i : m.string; });
      if (v.other == kNone) continue;
      const Member &a = in_piece(v.piece)[0], &b = in_piece(v.other)[0];
      const BlockDampedString<B>&x = damped_[at(a.string)], &y = damped_[at(b.string)];
      v.alike = x.partials() > 0 && y.partials() > 0 && a.weight == b.weight && a.resting == b.resting &&
                OwnPartials::same(x.touch_source(), y.touch_source());
    }
  }
  /// f(m) for every string of a visit. It blocks if f does.
  template <class F>
  void each_in(const Visit& v, F&& f) const noexcept {
    for (Member& m : in_piece(v.piece)) f(m);
    if (v.other != kNone)
      for (Member& m : in_piece(v.other)) f(m);
  }
  /// f(m) for every string, in the order in which the visits come to them, until it says anything but ok.
  template <class F>
  Status each_visited(F&& f) const noexcept {
    Status s = Status::ok;
    for (const Visit& v : visit_.first(at(visits_)))
      each_in(v, [&](Member& m) noexcept {
        if (s == Status::ok) s = f(m);
      });
    return s;
  }

  /// A string's tables without its damper, and its share of its row's stiffness.
  Status build_free(Arena& arena, const Member& m) noexcept {
    BlockString<B>& table = free_[at(m.string)];
    if (const Status s = table.init(arena, m.own->bank().modes()); s != Status::ok) return s;
    spring_[at(m.row)] = fmadd(m.weight * m.weight, m.own->boundary_stiffness(), spring_[at(m.row)]);
    return table.build(*m.own, m.steps, T_, m.weight, true);
  }
  /// Its tables under its damper, if it has one.
  Status build_damped(Arena& arena, const Member& m) noexcept {
    const int points = m.own->dashpot_points();
    if (points == 0) return Status::ok;
    BlockDampedString<B>& table = damped_[at(m.string)];
    if (const Status s = table.init(arena, m.own->bank().modes(), m.steps, points); s != Status::ok) return s;
    if (const Status s = table.build(*m.own, T_, m.weight); s != Status::ok) return s;
    return table.set_strength(held_by(*cluster_, m.string).strength);  // which enter() then finds
  }

  /// The own partials of every string that is to have them (init's `resting`), and its table for them. A
  /// string whose own partials cannot be found or kept (OwnPartials::build) goes without.
  Status build_own(Arena& arena, std::span<const double> resting) noexcept {
    const auto strength = [&](const Member& m) noexcept {
      const bool has = at(m.string) < resting.size() && damped_[at(m.string)].partials() > 0;
      return has && std::isfinite(resting[at(m.string)]) ? std::fmax(resting[at(m.string)], 0.0) : 0.0;
    };
    int most = 0;
    for (const Member& m : member_)
      if (strength(m) > 0.0) most = std::max(most, damped_[at(m.string)].partials());
    own_ = {}, shape_ = {};
    if (most == 0) return Status::ok;
    own_ = arena.alloc<BlockOwnString<B>>(at(strings_));
    shape_ = arena.alloc<Shape>(at(strings_));  // at most one a string
    const std::span<la::Dd> work = arena.alloc<la::Dd>(OwnPartials::scratch(most));
    if (arena.failed()) return Status::out_of_memory;
    return each_visited([&](Member& m) noexcept {
      const double c = strength(m);
      if (c == 0.0) return Status::ok;
      const TouchSource source = damped_[at(m.string)].touch_source();
      const int partials = damped_[at(m.string)].partials();
      int k = 0;
      while (k < shapes_ && !(shape_[at(k)].resting == c &&
                              OwnPartials::same(damped_[at(shape_[at(k)].string)].touch_source(), source)))
        ++k;
      if (k == shapes_) {
        ++shapes_;
        shape_[at(k)].string = m.string, shape_[at(k)].resting = c;
        if (const Status s = shape_[at(k)].own.init(arena, partials); s != Status::ok) return s;
        (void)shape_[at(k)].own.build(source, c, work);
      }
      BlockOwnString<B>& table = own_[at(m.string)];
      if (const Status s = table.init(arena, partials); s != Status::ok) return s;
      if (table.build(shape_[at(k)].own, m.weight) == Status::ok) m.resting = c;
      return Status::ok;
    });
  }

  /// A hammer of a cluster, as build_keys() reads it.
  struct Reading {
    typename BlockKey<B>::Size size;                                             ///< its tables' size
    std::array<typename BlockKey<B>::template Unison<T>, Key::kFelts> unison{};  ///< its strings
    std::array<int, Key::kFelts> felt{};                                         ///< ... its felts on them
    std::array<int, Key::kStrings> member{};                                     ///< ... in member_
    int group = -1;                                                              ///< whose it is
    int port = -1;                                                               ///< where it strikes them
    ContactLaw law;                                                              ///< its felt's
  };
  /// Reads bank b of `home`, which is the cluster (group -1) or its sub-stepped group's fast one, as a
  /// hammer: a free body of one mode, whose one to three felts each lie on one string that moves in two
  /// directions, all at the same interior port, and which touches nothing else. False if it is anything else,
  /// or if its strings take more small steps than a struck string's tables can (kMaxTouchSteps).
  [[nodiscard]] bool read_hammer(const Cluster<T>& home, int group, int b, Reading& r) const noexcept {
    const ModalBank<T>& bank = *home.banks_[at(b)];
    if (&bank == bank_ || bank.modes() != 1 || bank.stiffness(0) != 0.0 || bank.delta(0) != 0.0) return false;
    r = Reading{};
    r.group = group;
    for (int f = 0; f < static_cast<int>(felt_.size()); ++f) {
      if (felt_[at(f)].group != group) continue;
      const auto& contact = home.contacts_[at(felt_[at(f)].contact)];
      int on = 0, askew = 0, strings = 0;  // terms on this bank, as a hammer has them or not, and on strings
      const int c = r.size.felts;
      for (int t = 0; t < contact.count; ++t) {
        const Term& term = home.terms_[at(contact.first + t)];
        const auto& p = home.ports_[at(term.port)];
        if (p.kind == 0 && p.owner == b) ++(term.coeff == 1.0 && bank.weight(p.port, 0) == 1.0 ? on : askew);
      }
      if (on + askew == 0) continue;
      if (on != 1 || askew > 0 || contact.count != 1 + kDirections || c == Key::kFelts) return false;
      for (int t = 0; t < contact.count; ++t) {
        const Term& term = home.terms_[at(contact.first + t)];
        const auto& p = home.ports_[at(term.port)];
        if (p.kind == 0) continue;
        if (r.port >= 0 && p.port != r.port) return false;
        r.port = p.port;
        const CBString<T>* const string = home.strings_[at(p.owner)].s;
        const int k = member_with(string);
        const Member& m = member_[at(k)];
        const int s = c * kDirections + strings;
        if (s > 0 && (m.steps != r.size.steps || string->dashpot_points() != r.size.points)) return false;
        if (m.steps > kMaxTouchSteps) return false;
        r.size.steps = m.steps;
        r.size.points = string->dashpot_points();
        r.size.partials[at(s)] = string->bank().modes();
        r.member[at(s)] = k;
        r.unison[at(c)].string[at(strings)] = string;
        r.unison[at(c)].weight[at(strings)] = m.weight;
        r.unison[at(c)].share[at(strings)] = term.coeff;
        ++strings;
      }
      if (strings != kDirections) return false;
      r.felt[at(c)] = f;
      r.law = contact.law;
      ++r.size.felts;
    }
    return r.size.felts > 0;
  }
  /// f(home, group, bank, reading) for every hammer that can strike in here.
  template <class F>
  void each_hammer(F&& f) const noexcept {
    Reading r;
    for (int g = -1; g < cluster_->n_groups_; ++g) {
      const Cluster<T>& home = g < 0 ? *cluster_ : *cluster_->groups_[at(g)]->fast();
      for (int b = 0; b < home.n_banks_; ++b)
        if (read_hammer(home, g, b, r)) f(home, b, r);
    }
  }
  /// The keys (Key), and their tables. A hammer whose strings do not keep their touches, or belong to another
  /// one already, gets none that are built: it cannot strike in here (hammer_of).
  Status build_keys(Arena& arena) noexcept {
    int n = 0;
    each_hammer([&n](const Cluster<T>&, int, const Reading&) noexcept { ++n; });
    key_ = arena.alloc<Key>(at(n));
    spine_ = arena.alloc<int>(at(n));
    if (arena.failed()) return Status::out_of_memory;
    Status status = Status::ok;
    each_hammer([&](const Cluster<T>& home, int b, Reading& r) noexcept {
      if (status != Status::ok) return;
      Key& key = key_[at(keys_++)];
      key.group = r.group, key.bank = b;
      key.felt = r.felt, key.member = r.member;
      for (int c = 0; c < r.size.felts; ++c) felt_[at(r.felt[at(c)])].key = keys_ - 1;
      // Its rows, each once.
      for (int s = 0; s < r.size.felts * kDirections; ++s) {
        int q = 0;
        while (q < key.rows && key.row[at(q)] != member_[at(r.member[at(s)])].row) ++q;
        if (q == key.rows) key.row[at(key.rows++)] = member_[at(r.member[at(s)])].row;
        r.unison[at(s / kDirections)].row[at(s % kDirections)] = q;
      }
      if (status = key.spine.init(arena, r.size); status != Status::ok) return;
      for (int s = 0; s < r.size.felts * kDirections; ++s)
        if (string_of(key, s).key >= 0) return;
      const std::span<const typename BlockKey<B>::template Unison<T>> unison(r.unison.data(),
                                                                             at(r.size.felts));
      if (key.spine.build(unison, r.port, r.law, home.banks_[at(b)]->y0(0), T_) != Status::ok) return;
      for (int q = 0; q < key.rows; ++q) key.spine.follow(q, row_of(row_moves_, key.row[at(q)]));
      for (int s = 0; s < key.spine.strings(); ++s) {
        string_of(key, s).spine = &spine_of(key, s);
        string_of(key, s).key = keys_ - 1;
      }
    });
    return status;
  }
  /// The place in member_ of the string `own` (a sub-stepped key's: its fast one).
  [[nodiscard]] int member_with(const CBString<T>* own) const noexcept BDSM_NONBLOCKING {
    int k = 0;
    while (k + 1 < strings_ && member_[at(k)].own != own) ++k;
    return k;
  }

  // =========================================================================================================
  // Reading a cluster
  // =========================================================================================================

  /// Whatever moves in c, or will because a spring is drawn, can go on in here: the bridge, the strings, and
  /// the hammers that can strike here; and nothing waits for the next step: no effort, and no change of a
  /// string (a damper's).
  [[nodiscard]] bool can_take(const Cluster<T>& c) const noexcept BDSM_NONBLOCKING {
    const auto still = [this](const Cluster<T>& home, int group, int but) noexcept BDSM_NONBLOCKING {
      if (home.bank_ext_pending_ || home.string_ext_pending_) return false;
      for (int b = 0; b < home.n_banks_; ++b) {
        const ModalBank<T>& bank = *home.banks_[at(b)];
        bool moves = false;
        for (int n = 0; b != but && n < bank.modes(); ++n)
          moves = moves || bank.velocity(n) != 0.0 || bank.stiffness(n) * bank.position(n) != 0.0;
        for (int k = 0; moves && k < keys_; ++k)
          if (key_[at(k)].group == group && key_[at(k)].bank == b && key_[at(k)].spine.built())
            moves = !one_law(home, key_[at(k)]);
        if (moves) return false;
      }
      return true;
    };
    if (c.staged_strings() > 0 || !still(c, -1, cluster_->hosts_[0].bank)) return false;
    for (int g = 0; g < c.n_groups_; ++g)
      if (!still(*c.groups_[at(g)]->fast(), g, -1)) return false;
    return true;
  }
  /// All felts of a key's hammer have the same law in the cluster `home`, which holds them.
  [[nodiscard]] bool one_law(const Cluster<T>& home, const Key& key) const noexcept BDSM_NONBLOCKING {
    const ContactLaw& first = home.contact_law(felt_of(key, 0).contact);
    for (int c = 1; c < key.spine.felts(); ++c) {
      const ContactLaw& law = home.contact_law(felt_of(key, c).contact);
      if (law.k != first.k || law.alpha != first.alpha || law.c != first.c) return false;
    }
    return true;
  }
  /// The cluster that has the contacts of group g of c, or c's own for -1.
  template <class C>
  [[nodiscard]] static auto& holder_of(C& c, int g) noexcept BDSM_NONBLOCKING {
    if constexpr (std::is_const_v<C>)
      return g < 0 ? c : static_cast<const Cluster<T>&>(*c.groups_[at(g)]->fast());
    else
      return g < 0 ? c : *c.groups_[at(g)]->fast();
  }
  /// String i as cluster c holds it.
  [[nodiscard]] static Held held_by(const Cluster<T>& c, int i) noexcept BDSM_NONBLOCKING {
    const auto& slot = c.strings_[at(i)];
    Held h;
    h.end = slot.bd;
    if (slot.sub >= 0) {
      const SubstepGroup<T>& g = *c.groups_[at(slot.sub)];
      const SubstepString<T>& s = g.string(slot.sub_str);
      h.string = g.fast()->strings_[at(s.fast)].s;
      h.frame = s.vhat;
      h.strength = s.engaged ? s.dash.c : 0.0;
    } else {
      h.string = slot.s;
      h.frame = slot.bd->v_b;
      h.strength = slot.dash_port >= 0 ? slot.s->dashpot() : 0.0;
    }
    return h;
  }
  /// The bridge's matrix M Y and its strings' Z (cluster.hpp's step 2), with this object's rows.
  void take_matrix(const Cluster<T>& c) noexcept BDSM_NONBLOCKING {
    const int first = c.hosts_[0].first;
    for (int j = 0; j < rows_; ++j) {
      z_[at(j)] = c.ZH_[at(first + j)];
      for (int i = 0; i < rows_; ++i) my_[at(j * stride_ + i)] = c.MY_[c.hh(first + j, first + i)];
    }
  }
  /// The owner of cluster c holds felt f out of reach (init's out_of_reach_m). Of a hammer at rest that is
  /// plain to see: no true distance is as large. One in flight may have come as far by itself, if nobody
  /// catches it; of its felts those are held that are so much farther off than the nearest.
  [[nodiscard]] bool held_away(const Cluster<T>& c, const Felt& f) const noexcept BDSM_NONBLOCKING {
    if (f.key < 0) return false;
    const Key& key = key_[at(f.key)];
    const Cluster<T>& home = holder_of(c, f.group);
    const auto closed = [&](const Felt& g) noexcept BDSM_NONBLOCKING {
      return home.contact_state(g.contact).compression;
    };
    double nearest = 0.0;
    if (home.banks_[at(key.bank)]->velocity(0) != 0.0) {
      nearest = -std::numeric_limits<double>::infinity();
      for (int u = 0; u < key.spine.felts(); ++u) nearest = std::fmax(nearest, closed(felt_of(key, u)));
      nearest = std::fmin(nearest, 0.0);
    }
    return closed(f) < nearest - 0.5 * out_;
  }
  /// What the places of a felt's parts add up to [m]: the sum over its terms, in the cluster `own` that holds
  /// it, of the coefficient times the part's place at its port. bank(bank, port) says where a body is there,
  /// string(string, port) a string, both by their index in `own`.
  template <class BankPlace, class StringPlace>
  [[nodiscard]] static double closed(const Cluster<T>& own, const Felt& f, BankPlace&& bank,
                                     StringPlace&& string) noexcept BDSM_NONBLOCKING {
    const auto& contact = own.contacts_[at(f.contact)];
    double x = 0.0;
    for (int t = 0; t < contact.count; ++t) {
      const Term& term = own.terms_[at(contact.first + t)];
      const auto& p = own.ports_[at(term.port)];
      x = fmadd(term.coeff, p.kind == 0 ? bank(p.owner, p.port) : string(p.owner, p.port), x);
    }
    return x;
  }
  /// That for a cluster c that has the motion. A string's place at a port is its partials' plus psi times its
  /// end's; the place of a hammer that can strike in here is left out: its felts' distances say where it is.
  [[nodiscard]] static double closed_by(const Cluster<T>& c, const Felt& f) noexcept BDSM_NONBLOCKING {
    const Cluster<T>& own = holder_of(c, f.group);
    return closed(
        own, f,
        [&](int bank, int port) noexcept BDSM_NONBLOCKING {
          return f.key >= 0 ? 0.0 : static_cast<double>(own.banks_[at(bank)]->port_displacement(port));
        },
        [&](int string, int port) noexcept BDSM_NONBLOCKING {
          const CBString<T>& s = *own.strings_[at(string)].s;
          const double end = f.group < 0 ? s.u_b() : end_of(*c.groups_[at(f.group)], string);
          return fmadd(s.psi(port), end, s.bank().port_displacement(port));
        });
  }
  /// That for the motion in here, `own` the cluster that holds the felt: the strings from their walks, the
  /// host from its rows, the hammers where they rest.
  [[nodiscard]] double closed_now(const Cluster<T>& own, const Felt& f) noexcept BDSM_NONBLOCKING {
    return closed(
        own, f,
        [&](int bank, int port) noexcept BDSM_NONBLOCKING {
          if (f.key >= 0) return 0.0;
          if (own.banks_[at(bank)] != bank_)
            return static_cast<double>(own.banks_[at(bank)]->port_displacement(port));
          int r = 0;
          while (r + 1 < rows_ && port_[at(r)] != port) ++r;
          return place_[at(r)];
        },
        [&](int string, int port) noexcept BDSM_NONBLOCKING {
          const CBString<T>* const s = own.strings_[at(string)].s;
          Member& m = member_[at(member_with(s))];
          (void)walk_to(m, m_);
          const BlockPartials& partials = table_of(m);
          double x = s->psi(port) * m.u;
          for (int n = 0; n < partials.partials(); ++n)
            x = fmadd(s->bank().weight(port, n), partials.walk_position(n), x);
          return x;
        });
  }

  /// The place of the end of a sub-stepped key's string [m], `fast` its index in the key's fast cluster. The
  /// group lists its strings in the order of the host's rows, which is another one.
  [[nodiscard]] static double end_of(const SubstepGroup<T>& g, int fast) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < g.strings(); ++s)
      if (g.string(s).fast == fast) return g.string(s).slow.u_b;
    return 0.0;
  }

  // =========================================================================================================
  // The parts of a block
  // =========================================================================================================

  /// The answers h_l of piece p: its strings', those under a damper with the felt's in them.
  void answers_of(int p) noexcept BDSM_NONBLOCKING {
    double* const y = piece_answers_[at(p)].x;
    std::fill_n(y, kB, 0.0);
    for (const Member& m : in_piece(p)) {
      if (m.form == Form::struck) continue;  // its key says all that it pushes
      const auto& h = answers_of(m);
      for (std::size_t l = 0; l < kB; ++l) y[l] += h[l];
    }
  }
  /// The answers of string m, which is not struck.
  [[nodiscard]] const std::array<double, kB>& answers_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    return m.form == Form::own      ? own_[at(m.string)].answers()
           : m.form == Form::damped ? damped_[at(m.string)].answers()
                                    : free_[at(m.string)].answers();
  }
  /// Every string of visit v that is not struck: the last block's moves into its state; its damper as it now
  /// is; and its pushes in the coming block into its piece's. It writes nothing that belongs to another
  /// visit.
  void visit(int v) noexcept BDSM_NONBLOCKING {
    const Visit& mine = visit_[at(v)];
    begin_piece(mine.piece);
    if (mine.other != kNone) begin_piece(mine.other);
    Member& first = in_piece(mine.piece)[0];
    if (Member* const twin = mine.alike ? &in_piece(mine.other)[0] : nullptr;
        twin != nullptr && first.form != Form::struck && twin->form != Form::struck)
      visit_strings<2>({&first, twin});
    else
      each_in(mine, [this](Member& m) noexcept BDSM_NONBLOCKING {
        if (m.form != Form::struck) visit_strings<1>({&m});
      });
    end_piece(mine.piece);
    if (mine.other != kNone) end_piece(mine.other);
  }
  /// What visit v costs, in partials: a string costs some 20 of them besides its own. For whoever deals the
  /// visits out among threads. Plan time.
  [[nodiscard]] double cost_of_visit(int v) const noexcept {
    double c = 0.0;
    each_in(visit_[at(v)], [&c](const Member& m) noexcept { c += m.own->bank().modes() + 20.0; });
    return c;
  }
  /// Before a visit's strings: nothing in piece p's pushes yet.
  void begin_piece(int p) noexcept BDSM_NONBLOCKING { std::fill_n(piece_pushes_[at(p)].x, kB, 0.0); }
  /// After them: its answers, if one of its strings has other ones now.
  void end_piece(int p) noexcept BDSM_NONBLOCKING {
    Piece& piece = piece_[at(p)];
    piece.moved = piece.stale;
    if (piece.stale) answers_of(p);
    piece.stale = false;
  }
  /// A visit's work on D strings, none of them struck: on one, or on twins.
  template <std::size_t D>
  void visit_strings(const std::array<Member*, D>& m) noexcept BDSM_NONBLOCKING {
    for (Member* const x : m) take_tail(*x);
    const std::array<bool, D> moved = felts_move(m);
    for (std::size_t d = 0; d < D; ++d) {
      Member& x = *m[d];
      if (moved[d]) piece_[at(x.piece)].stale = true;
      head_of(x, speed_[at(x.row)], piece_pushes_[at(x.piece)].x);
      x.walked = kNotWalked;
      x.due = true;
    }
  }
  /// What string m, which is not struck, will push in the coming block if its row keeps the speed `speed`
  /// [m/s], added to `pushes`.
  void head_of(const Member& m, double speed, double* pushes) noexcept BDSM_NONBLOCKING {
    if (m.form == Form::own)
      own_[at(m.string)].head(speed, pushes);
    else if (m.form == Form::damped)
      damped_[at(m.string)].head(speed, pushes);
    else
      free_[at(m.string)].head(pushes);
  }
  /// The moves of the block that is over into string m's state, if that is still due.
  void take_tail(Member& m) noexcept BDSM_NONBLOCKING {
    if (!m.due) return;
    const double* const moves = row_of(row_moves_, m.row);
    if (m.form == Form::own)
      own_[at(m.string)].tail(moves);
    else if (m.form == Form::damped)
      damped_[at(m.string)].tail(moves);
    else
      free_[at(m.string)].tail(moves);
    m.due = false;
  }
  /// Between the tail of one block and the head of the next: each of the strings m, one or twins, takes its
  /// damper as set_damper() last said, and goes into another kind of table if that has just left the string,
  /// come down on it, or lain still for a while (the overview's "Dampers at rest"). Says for each string
  /// whether its answers are other ones now.
  template <std::size_t D>
  std::array<bool, D> felts_move(const std::array<Member*, D>& m) noexcept BDSM_NONBLOCKING {
    std::array<bool, D> moved{}, over{};
    // 1. From its own partials back to the free string's.
    for (std::size_t d = 0; d < D; ++d) moved[d] = comes_back(*m[d]);
    if (D == 2 && moved[0] && moved[D - 1])
      go_back(*m[0], *m[D - 1]);
    else
      for (std::size_t d = 0; d < D; ++d)
        if (moved[d]) go_back(*m[d]);
    // 2. Under a damper or without one, and how strong it is. (The second twin finds the first one ready.)
    for (std::size_t d = 0; d < D; ++d)
      if (m[d]->form != Form::own && takes_felt(*m[d], d > 0 ? m[0] : nullptr)) moved[d] = true;
    // 3. Over to its own partials.
    for (std::size_t d = 0; d < D; ++d) over[d] = is_due(*m[d], moved[d]);
    if (D == 2 && over[0] && over[D - 1])
      go_over(*m[0], *m[D - 1]);
    else
      for (std::size_t d = 0; d < D; ++d)
        if (over[d]) go_over(*m[d]);
    for (std::size_t d = 0; d < D; ++d) moved[d] = moved[d] || over[d];
    return moved;
  }
  /// String m's damper lies on it just as it does at rest.
  [[nodiscard]] static bool rests(const Member& m) noexcept BDSM_NONBLOCKING {
    return m.strength > 0.0 && m.strength == m.resting;
  }
  /// String m leaves its own partials with this block: its damper has moved, or will soon and it is the
  /// string's turn. (One in which nothing moves does not wait for its turn: there is nothing to change.)
  [[nodiscard]] bool comes_back(const Member& m) const noexcept BDSM_NONBLOCKING {
    if (m.form != Form::own) return false;
    return !rests(m) || (soon_ && (back_ > m.turn % kWayBack || own_[at(m.string)].at_rest()));
  }
  /// String m, which has its damper as it now is, is to go over to its own partials with this block: the
  /// damper lies as it does at rest and has done so for long enough, and nobody has expected it to move for
  /// calm_needed_ blocks; or nothing moves in the string. Counts the blocks that it lies. `moved`: it has
  /// moved with this one.
  [[nodiscard]] bool is_due(Member& m, bool moved) noexcept BDSM_NONBLOCKING {
    if (m.form != Form::damped) return false;
    if (moved || !rests(m) || soon_) m.lain = 0;
    if (!rests(m) || soon_) return false;
    const int turn = m.turn % kSpread;
    if (m.lain >= kWait + turn && calm_ >= calm_needed_ + turn) return true;
    if (damped_[at(m.string)].at_rest()) return true;
    ++m.lain;
    return false;
  }
  /// The second step of felts_move for string m, which goes by its free partials: the table without a damper
  /// or the one under it, as strong as it now is. `twin`: the other one of twins, if that has had this step
  /// already. True if the string's answers are other ones now.
  bool takes_felt(Member& m, const Member* twin) noexcept BDSM_NONBLOCKING {
    BlockString<B>& free = free_[at(m.string)];
    BlockDampedString<B>& damped = damped_[at(m.string)];
    const bool was_free = m.form == Form::free;
    if (!(m.strength > 0.0)) {
      if (!was_free) free.copy_state(damped);
      m.form = Form::free;
      return !was_free;
    }
    if (was_free) damped.abandon(), damped.copy_state(free);
    m.form = Form::damped;
    if (damped.strength() == m.strength) return was_free;
    if (twin != nullptr && damped_[at(twin->string)].strength() == m.strength)
      (void)damped.set_strength_as(damped_[at(twin->string)]);
    else
      (void)damped.set_strength(m.strength);
    return true;
  }
  /// String m, whose damper lies on it, changes over to its own partials, at a block's edge.
  void go_over(Member& m) noexcept BDSM_NONBLOCKING {
    own_[at(m.string)].take(damped_[at(m.string)], speed_[at(m.row)]);
    m.form = Form::own;
  }
  /// Twins do, in one pass over the table that they share.
  void go_over(Member& a, Member& b) noexcept BDSM_NONBLOCKING {
    BlockOwnString<B>::take_both({&own_[at(a.string)], &own_[at(b.string)]},
                                 {&damped_[at(a.string)], &damped_[at(b.string)]},
                                 {speed_[at(a.row)], speed_[at(b.row)]});
    a.form = b.form = Form::own;
  }
  /// String m changes back to its free partials: into the table under its damper, or into the one without if
  /// the damper has just been lifted.
  void go_back(Member& m) noexcept BDSM_NONBLOCKING {
    own_[at(m.string)].give(leave_own(m), speed_[at(m.row)]);
  }
  /// Twins do, in one pass.
  void go_back(Member& a, Member& b) noexcept BDSM_NONBLOCKING {
    BlockOwnString<B>::give_both({&own_[at(a.string)], &own_[at(b.string)]}, {&leave_own(a), &leave_own(b)},
                                 {speed_[at(a.row)], speed_[at(b.row)]});
  }
  /// String m does not go by its own partials any more. Returns the table that is to have its state.
  BlockPartials& leave_own(Member& m) noexcept BDSM_NONBLOCKING {
    m.form = m.strength > 0.0 ? Form::damped : Form::free;
    m.lain = 0;
    return table_of(m);
  }
  /// The strings' part of a block that begins: the keys' own, every visit, in any order and on any threads,
  /// then the rest.
  void next_block() noexcept BDSM_NONBLOCKING {
    change_places();
    for (int v = 0; v < visits_; ++v) visit(v);
    if constexpr (!kSolves) open_block();  // else each chunk opens its part with the first sample
  }
  /// Before the pieces' visits, on one thread: the struck keys take their last block into their strings; one
  /// whose hammer has been caught gives them back to their pieces; and the keys of the hammers that have been
  /// thrown since the last sample take theirs out.
  void change_places() noexcept BDSM_NONBLOCKING {
    int left = 0;
    for (int i = 0; i < spines_; ++i) {
      Key& key = key_[at(spine_[at(i)])];
      close_key(key);
      if (key.spine.thrown())
        spine_[at(left++)] = spine_[at(i)];
      else
        go_out(key);
    }
    spines_ = left;
    begin_walks();
    m_ = 0;
    back_ += soon_ && back_ < kWayBack ? 1 : 0;
    calm_ += !soon_ && calm_ < calm_needed_ + kSpread ? 1 : 0;
    for (int k = 0; starting_ > 0 && k < keys_; ++k) {
      Key& key = key_[at(k)];
      if (key.start == Key::Start::none) continue;
      for (int s = 0; s < key.spine.strings(); ++s) take_tail(string_of(key, s));
      go_in(key, 0);
      if (key.start == Key::Start::thrown) {
        set_off(key, key.speed, key.first, key.law);
      } else {
        (void)key.spine.set_felt(key.law);
        key.spine.fly(key.speed, key.pressed.data(), key.first);
      }
      key.start = Key::Start::none;
      --starting_;
    }
  }
  /// After the last piece's visit, on one thread: the rows' sums of what the pieces push and, if a damper has
  /// moved or a string has come or gone, of what they answer; and the struck keys' own beginning. The block's
  /// samples follow.
  void open_block() noexcept BDSM_NONBLOCKING {
    open_rows();
    for (int i = 0; i < spines_; ++i) open_key(key_[at(spine_[at(i)])]);
  }
  /// The rows' part of that.
  void open_rows() noexcept BDSM_NONBLOCKING {
    gather(piece_pushes_, pushes_);
    bool moved = answers_cut_;
    for (int p = 0; p < pieces_; ++p) moved = moved || piece_[at(p)].moved;
    if (moved) gather(piece_answers_, answers_);
    answers_cut_ = false;
  }
  /// The end of a block for a struck key: its pushes and the rows' moves into its strings, if that is due.
  void close_key(Key& key) noexcept BDSM_NONBLOCKING {
    if (key.due) key.spine.close();
    key.due = false;
  }
  /// And the beginning of one, with the dampers as they now are. Nothing for a key that has gone in with this
  /// block: it has opened it.
  void open_key(Key& key) noexcept BDSM_NONBLOCKING {
    if (key.due) return;
    std::array<double, Key::kStrings> speeds{};
    for (int q = 0; q < key.rows; ++q) speeds[at(q)] = speed_[at(key.row[at(q)])];
    for (int s = 0; s < key.spine.strings(); ++s) {
      Member& m = string_of(key, s);
      (void)key.spine.set_strength(s / kDirections, s % kDirections, m.strength);
      m.walked = kNotWalked;
      m.due = true;
    }
    key.spine.open(speeds.data());
    key.due = true;
  }

  /// Key `key` takes its strings into the spine, in the block under way, `passed` samples of which are done:
  /// from their states at the block's start, through these samples again (BlockKey::enter, catch_up). Its
  /// hammer is still at rest then, the dampers as they were in these samples; at a block's edge as they are
  /// from it on.
  void go_in(Key& key, int passed) noexcept BDSM_NONBLOCKING {
    // 1. The strings as they stood at the block's start.
    std::array<double, Key::kStrings> places{}, speeds{};
    for (int q = 0; q < key.rows; ++q)
      places[at(q)] = place0_[at(key.row[at(q)])], speeds[at(q)] = speed0_[at(key.row[at(q)])];
    static_assert(kDirections == 2);
    for (int s = 0; s < key.spine.strings(); s += 2) into_spine(key, s);
    for (int s = 0; s < key.spine.strings(); ++s) {
      const Member& m = string_of(key, s);
      const double was = m.form == Form::free ? 0.0 : damped_[at(m.string)].strength();
      spine_of(key, s).abandon();  // a block that drop() left open would refuse the damper
      (void)key.spine.set_strength(s / kDirections, s % kDirections, passed > 0 ? was : m.strength);
    }
    // 2. The key, which finds by how much the felts' distances from their strings differ; how far off the
    //    hammer is, a throw decides.
    std::array<double, Key::kFelts> gaps{};
    for (int c = 0; c < key.spine.felts(); ++c) gaps[at(c)] = felt_of(key, c).gap;
    key.spine.enter(places.data(), speeds.data(), gaps.data());
    if constexpr (kSolves)  // these moves are laid out by rows only at the block's end (ends_after)
      for (int q = 0; q < key.rows; ++q) by_row(key.row[at(q)], passed);
    key.spine.catch_up(passed);
    // 3. Out of their pieces: from the present sample on in this block, and in the next ones.
    for (int s = 0; s < key.spine.strings(); ++s) {
      Member& m = string_of(key, s);
      if (passed > 0) cut_out(m, passed);
      piece_[at(m.piece)].stale = true;
      m.form = Form::struck;
      m.walked = kNotWalked;
      m.due = true;
    }
    key.in = key.due = true;
    // 4. The keys in the spine stand in their order, whoever has struck first: so do the sums over them.
    const int k = static_cast<int>(&key - key_.data());
    int i = spines_++;
    for (; i > 0 && spine_[at(i - 1)] > k; --i) spine_[at(i)] = spine_[at(i - 1)];
    spine_[at(i)] = k;
  }
  /// Strings s and s + 1 of `key`, one unison string in its two directions: their states at the block's start
  /// into the spine's tables.
  void into_spine(Key& key, int s) noexcept BDSM_NONBLOCKING {
    const Member &a = string_of(key, s), &b = string_of(key, s + 1);
    const BlockOwnString<B>*const x = own_of(a), *const y = own_of(b);
    if (x != nullptr && y != nullptr && x->shape() == y->shape())
      return BlockOwnString<B>::give_both({x, y}, {&spine_of(key, s), &spine_of(key, s + 1)},
                                          {speed0_[at(a.row)], speed0_[at(b.row)]});
    for (const int i : {s, s + 1}) {
      const Member& m = string_of(key, i);
      if (const BlockOwnString<B>* const own = own_of(m); own != nullptr)
        own->give(spine_of(key, i), speed0_[at(m.row)]);
      else
        spine_of(key, i).copy_state(table_of(m));
    }
  }
  /// The table of string m by its own partials, if it goes by them now; else nullptr.
  [[nodiscard]] const BlockOwnString<B>* own_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    return m.form == Form::own ? &own_[at(m.string)] : nullptr;
  }
  /// The blow itself: the hammer under way through its felt.
  void set_off(Key& key, double speed, int missed, const ContactLaw& felt) noexcept BDSM_NONBLOCKING {
    key.spine.strike(speed, missed);
    (void)key.spine.set_felt(felt);
  }
  /// Between two blocks: a key whose hammer has been caught gives its strings back to their pieces, whose
  /// visits then find them without a damper; and says where the hammer is. One felt tells that (the last,
  /// which every throw brings to its string); for the others it is the same.
  void go_out(Key& key) noexcept BDSM_NONBLOCKING {
    std::array<double, Key::kStrings> places{};
    for (int q = 0; q < key.rows; ++q) places[at(q)] = place_[at(key.row[at(q)])];
    const int last = key.spine.felts() - 1;
    key.place = key.spine.gap(last, places.data()) - felt_of(key, last).gap;
    for (int s = 0; s < key.spine.strings(); ++s) {
      Member& m = string_of(key, s);
      free_[at(m.string)].copy_state(*m.spine);
      piece_[at(m.piece)].stale = true;
      m.form = Form::free;
      m.due = false;
    }
    key.in = false;
  }
  /// Takes string m out of its row's sums, which go on without it from sample `from` of the block under way
  /// on: what its head has put into the pushes, and its answers, which the earlier moves then reach through
  /// its key. A subtraction leaves a rounding of the sum, no more than the sum itself has.
  void cut_out(const Member& m, int from) noexcept BDSM_NONBLOCKING {
    double own[B] = {};
    if (m.form == Form::damped) damped_[at(m.string)].abandon();
    head_of(m, speed0_[at(m.row)], own);
    if (m.form == Form::damped) damped_[at(m.string)].abandon();
    const auto& h = answers_of(m);
    for (int n = from; n < B; ++n) sample_of(pushes_, n)[m.row] -= own[n];
    for (int l = 1; l < B; ++l) sample_of(answers_, l)[m.row] -= h[at(l)];
    answers_cut_ = true;
  }
  /// If cluster c has key's hammer in flight: how it goes on with the first block. (enter() has read the
  /// felts.)
  void take_hammer(const Cluster<T>& c, Key& key) noexcept BDSM_NONBLOCKING {
    const Cluster<T>& home = holder_of(c, key.group);
    bool near = home.banks_[at(key.bank)]->velocity(0) != 0.0;
    key.first = 0;
    for (int u = 0; u < key.spine.felts(); ++u) {
      const Felt& f = felt_of(key, u);
      const double d = home.contact_state(f.contact).compression;
      key.pressed[at(u)] = d + f.held;
      if (f.held > 0.0 && key.first == u) ++key.first;
      if (f.held == 0.0) key.law = home.contact_law(f.contact);
      near = near || d > 0.0;
    }
    if (!near || !key.spine.built()) return;
    key.speed = home.banks_[at(key.bank)]->velocity(0);
    key.start = Key::Start::flying;
    ++starting_;
  }

  /// Every string and the body stand in their tables at the present sample, and no block is under way.
  void at_an_edge() noexcept BDSM_NONBLOCKING {
    for (Member& m : member_) {
      m.walked = kNotWalked;
      m.due = false;
    }
    begin_walks();
    m_ = 0;
  }
  /// The strings' walks begin from here: with the rows where they are now.
  void begin_walks() noexcept BDSM_NONBLOCKING {
    std::copy_n(place_.data(), rows_, place0_.data());
    std::copy_n(speed_.data(), rows_, speed0_.data());
  }
  /// The tails of a complete block, strings and body. With Compare returns the largest distance of a string's
  /// tail from its walk, which must have taken the whole block (BlockPartials::walk_apart).
  template <bool Compare>
  double finish_block() noexcept BDSM_NONBLOCKING {
    double apart = 0.0;
    for (int i = 0; i < spines_; ++i) {
      Key& key = key_[at(spine_[at(i)])];
      if (key.due) key.spine.close();
      key.due = false;
    }
    for (Member& m : member_) {
      if (m.form != Form::struck) take_tail(m);
      if constexpr (Compare) {
        if (m.form == Form::own) own_[at(m.string)].give(damped_[at(m.string)], speed_[at(m.row)]);
        apart = std::fmax(apart, table_of(m).walk_apart());
      }
    }
    if constexpr (!kSolves) {  // one that solves finds its energies by walks, wherever its passes are
      for (int p = 0; p < body_->parts(); ++p) body_->finish(p);
      body_->settle();
    }
    at_an_edge();
    return apart;
  }
  /// The pieces' B numbers added up for each row, in the order of the pieces, and laid out by samples.
  void gather(std::span<const Sums> pieces, std::span<double> by_sample) noexcept BDSM_NONBLOCKING {
    for (double& x : by_sample) x = 0.0;
    for (int p = 0; p < pieces_; ++p) {
      const int r = piece_[at(p)].row;
      for (int m = 0; m < B; ++m) sample_of(by_sample, m)[r] += pieces[at(p)].x[m];
    }
  }
  /// The body's next block begins: its modes take in the forces of the one before and run ahead.
  void begin_body() noexcept BDSM_NONBLOCKING {
    if constexpr (!kSolves)
      for (int p = 0; p < body_->parts(); ++p) body_->part(p);
    body_->begin();
  }
  /// The same at its turn within a block (enter() has begun the very first one).
  void next_of_body() noexcept BDSM_NONBLOCKING {
    if (!begun_) begin_body();
    begun_ = false;
  }

  /// The short sums of I rows from r0 on in sample m: what the rows' moves of this block make their strings
  /// push now. Each row's is a chain, the earliest move first.
  template <int I>
  void short_sum(int m, int r0) noexcept BDSM_NONBLOCKING {
    constexpr int J = I / kW;
    Vec y[J];
    for (Vec& x : y) x = Vec::zero();
    for (int l = 0; l < m; ++l) {
      const double* h = sample_of(answers_, m - l) + r0;
      const double* d = sample_of(moves_, l) + r0;
      for (int j = 0; j < J; ++j) y[j] = simd::fmadd(Vec::load(h + j * kW), Vec::load(d + j * kW), y[j]);
    }
    for (int j = 0; j < J; ++j) simd::store(&later_[at(r0 + j * kW)], y[j]);
  }
  /// R of the rows from r on, a vector of them: K (u + h v) + p + the short sums + s, with what the ends
  /// stand off their rows. push: the pieces' p in this sample.
  [[nodiscard]] Vec pull_if_still(int r, const double* push) const noexcept BDSM_NONBLOCKING {
    const Vec there = simd::fmadd(Vec::broadcast(h_), Vec::load(&speed_[at(r)]), Vec::load(&place_[at(r)]));
    const Vec partials =
        simd::add(simd::add(Vec::load(push + r), Vec::load(&later_[at(r)])), Vec::load(&struck_[at(r)]));
    return simd::fmadd(Vec::load(&spring_[at(r)]), there, simd::add(Vec::load(&bias_[at(r)]), partials));
  }
  /// d = a - M Y (Z a + R) for I rows from r0 on: column by column, as the cluster does it
  /// (Cluster::host_free_phase), so that each row's sum is a chain over the columns in their order.
  template <int I>
  void solve(int r0) noexcept BDSM_NONBLOCKING {
    constexpr int J = I / kW;
    Vec d[J];
    for (int j = 0; j < J; ++j) d[j] = Vec::load(&alone_[at(r0 + j * kW)]);
    const double* k = my_.data() + r0;
    for (int c = 0; c < loaded_; ++c, k += stride_) {
      const Vec x = Vec::broadcast(-load_[at(c)]);
      for (int j = 0; j < J; ++j) d[j] = simd::fmadd(Vec::load(k + j * kW), x, d[j]);
    }
    for (int j = 0; j < J; ++j) simd::store(&delta_[at(r0 + j * kW)], d[j]);
  }
  /// f<I>(r0) for all rows, in strips of 32 (as many sums side by side as the registers hold) and of 4.
  template <class F>
  void in_strips(F&& f) noexcept BDSM_NONBLOCKING {
    int r = 0;
    for (; r + 32 <= stride_; r += 32) f.template operator()<32>(r);
    for (; r < stride_; r += kLane) f.template operator()<kLane>(r);
  }

  /// Sample m of the block: the overview's "One sample of the bridge".
  template <bool Audit>
  void sample(int m) noexcept BDSM_NONBLOCKING {
    if constexpr (kSolves) {
      const int chunks = body_->chunks(), pieces = body_->later_pieces();
      for (int c = 0; c < chunks; ++c) ends_before<Audit>(c, m);
      body_->offer();
      for (int p = 0; p < pieces; ++p) body_->later(p);
      body_->solve();
      for (int p = 0; p < pieces; ++p) body_->soon(p);
      for (int c = 0; c < chunks; ++c) ends_after(c, m);
      body_->heard();
    } else {
      for (int i = 0; i < spines_; ++i) step_key<Audit>(key_[at(spine_[at(i)])], m);
      bridge(m);
      for (int i = 0; i < spines_; ++i) move_key(key_[at(spine_[at(i)])], m);
    }
  }
  /// A struck key's part before the bridge: its small steps, and all that its strings push on their rows.
  template <bool Audit>
  void step_key(Key& key, int m) noexcept BDSM_NONBLOCKING {
    key.spine.template before<Audit>(m);
    for (int q = 0; q < key.rows; ++q) key.push[at(q)] = key.spine.push(q, m);
  }
  /// And its part after it: the rows' moves in sample m. They are read where they stand sample by sample, all
  /// rows on two or three lines of memory, because another thread has just written them.
  void move_key(Key& key, int m) noexcept BDSM_NONBLOCKING {
    const double* const moves = sample_of(moves_, m);
    std::array<double, Key::kStrings> own;
    for (int q = 0; q < key.rows; ++q) own[at(q)] = moves[key.row[at(q)]];
    key.spine.after(m, own.data());
  }
  /// The bridge's part, for which every struck key has made its own; they take the rows' moves after it.
  void bridge(int m) noexcept BDSM_NONBLOCKING {
    // 0. What the struck keys push, added up in their order.
    std::fill(struck_.begin(), struck_.end(), 0.0);
    for (int i = 0; i < spines_; ++i) {
      const Key& key = key_[at(spine_[at(i)])];
      for (int q = 0; q < key.rows; ++q) struck_[at(key.row[at(q)])] += key.push[at(q)];
    }
    // 1. a: how the rows' speeds change if no string pulls.
    body_->free_moves(body_free_.data());
    for (int r = 0; r < rows_; ++r) alone_[at(r)] = body_free_[at(port_[at(r)])];
    // 2. R (pull_) and Z a + R (load_). A row without strings has zeros for all of it.
    in_strips([&]<int I>(int r) noexcept BDSM_NONBLOCKING { short_sum<I>(m, r); });
    const double* const push = sample_of(pushes_, m);
    for (int r = 0; r < stride_; r += kW) {
      const Vec pull = pull_if_still(r, push);
      simd::store(&pull_[at(r)], pull);
      simd::store(&load_[at(r)], simd::fmadd(Vec::load(&z_[at(r)]), Vec::load(&alone_[at(r)]), pull));
    }
    // 3. d, and with it the strings' whole pull Z d + R; its opposite moves the body.
    in_strips([&]<int I>(int r) noexcept BDSM_NONBLOCKING { solve<I>(r); });
    for (int r = 0; r < rows_; ++r) {
      pull_[at(r)] = fmadd(z_[at(r)], delta_[at(r)], pull_[at(r)]);
      body_push_[at(port_[at(r)])] = -pull_[at(r)];
    }
    body_->push(body_push_.data());
    // 4. The rows as the body has moved them. The strings get these moves, not d, which has another rounding.
    double* const moved = sample_of(moves_, m);
    for (int r = 0; r < rows_; ++r) {
      const double v1 = body_->flow(port_[at(r)]);
      moved[r] = row_of(row_moves_, r)[m] = body_->move(port_[at(r)]);
      const double step = fmadd(h_, speed_[at(r)] + v1, rest_[at(r)]);
      const double u = place_[at(r)] + step;
      rest_[at(r)] = step - (u - place_[at(r)]);
      place_[at(r)] = u;
      speed_[at(r)] = v1;
    }
  }

  // -- A sample's rows on a body that solves, a chunk at a time ---------------------------------------------

  /// f(key) for every struck key that stands on chunk c, in their order: a key's rows are all in one chunk.
  template <class F>
  void each_struck(int c, F&& f) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < spines_; ++i) {
      Key& key = key_[at(spine_[at(i)])];
      if (key.row[0] / Body::kChunkSeats == c) f(key);
    }
  }
  /// Chunk c's part of sample m before the body's solution, with a block's beginning in its first one: the
  /// struck keys' small steps; R of the chunk's rows (pull_), as bridge() puts it together; and that to the
  /// body. It writes nothing that belongs to another chunk.
  template <bool Audit>
  void ends_before(int c, int m) noexcept BDSM_NONBLOCKING
    requires kSolves
  {
    constexpr int kRows = Body::kChunkSeats;
    static_assert(kRows % kStrip == 0);
    const int first = c * kRows, end = first + kRows;
    if (m == 0) open_rows_of(first, end);
    std::fill_n(&struck_[at(first)], kRows, 0.0);
    each_struck(c, [this, m](Key& key) noexcept BDSM_NONBLOCKING {
      if (m == 0) open_key(key);
      step_key<Audit>(key, m);
      for (int q = 0; q < key.rows; ++q) struck_[at(key.row[at(q)])] += key.push[at(q)];
    });
    for (int r = first; r < end; r += kStrip) short_sum<kStrip>(m, r);
    const double* const push = sample_of(pushes_, m);
    for (int r = first; r < end; r += kW) simd::store(&pull_[at(r)], pull_if_still(r, push));
    body_->gather(c, pull_.data());
  }
  /// ... and its part after it: the forces, how the rows have moved, and that to the struck keys. In a
  /// block's last sample the moves are laid out for the strings' tails.
  void ends_after(int c, int m) noexcept BDSM_NONBLOCKING
    requires kSolves
  {
    constexpr int kRows = Body::kChunkSeats;
    const int first = c * kRows, end = first + kRows;
    body_->spread(c);
    const double *const e = body_->forces(), *const v = body_->flows(), *const d = body_->moves();
    double* const moved = sample_of(moves_, m);
    const Vec half = Vec::broadcast(h_);
    for (int r = first; r < end; r += kW) {
      simd::store(&pull_[at(r)], simd::neg(Vec::load(e + r)));
      simd::store(moved + r, Vec::load(d + r));
      const Vec v1 = Vec::load(v + r), u0 = Vec::load(&place_[at(r)]);
      const Vec step = simd::fmadd(half, simd::add(Vec::load(&speed_[at(r)]), v1), Vec::load(&rest_[at(r)]));
      const Vec u = simd::add(u0, step);
      simd::store(&rest_[at(r)], simd::sub(step, simd::sub(u, u0)));
      simd::store(&place_[at(r)], u);
      simd::store(&speed_[at(r)], v1);
    }
    if (m == B - 1)
      for (int r = first; r < end; ++r) by_row(r, B);
    each_struck(c, [this, m](Key& key) noexcept BDSM_NONBLOCKING { move_key(key, m); });
  }
  /// open_rows() for the rows from `first` to `end`, on each of which stands one string at most, and so one
  /// piece.
  void open_rows_of(int first, int end) noexcept BDSM_NONBLOCKING {
    const auto rows = at(end - first);
    const std::span<const Piece> all = piece_.first(at(pieces_));
    const auto begins = std::lower_bound(all.begin(), all.end(), first,
                                         [](const Piece& a, int row) noexcept { return a.row < row; });
    const int p = static_cast<int>(begins - all.begin());
    int last = p;
    bool moved = answers_cut_;
    for (; last < pieces_ && piece_[at(last)].row < end; ++last) moved = moved || piece_[at(last)].moved;
    for (int n = 0; n < B; ++n) {
      double *const pushes = sample_of(pushes_, n), *const answers = sample_of(answers_, n);
      std::fill_n(pushes + first, rows, 0.0);
      for (int q = p; q < last; ++q) pushes[piece_[at(q)].row] += piece_pushes_[at(q)].x[n];
      if (!moved) continue;
      std::fill_n(answers + first, rows, 0.0);
      for (int q = p; q < last; ++q) answers[piece_[at(q)].row] += piece_answers_[at(q)].x[n];
    }
  }
  /// Row r's moves in the block's first `samples` samples, side by side for its strings' tables.
  void by_row(int r, int samples) noexcept BDSM_NONBLOCKING {
    double* const to = row_of(row_moves_, r);
    for (int n = 0; n < samples; ++n) to[n] = sample_of(moves_, n)[r];
  }

  // =========================================================================================================
  // The walk and the audit
  // =========================================================================================================

  /// Takes string m's walk to sample n of the block under way (n = 0: its start), if it is not there yet.
  /// What the last sample of the way did to the string; zeros where there was none to take.
  BlockWalk walk_to(Member& m, int n) noexcept BDSM_NONBLOCKING {
    if (m.walked == kNotWalked) {
      state_of(m).begin_walk();
      m.u = fmadd(m.weight, place0_[at(m.row)], m.offset);
      m.v = m.weight * speed0_[at(m.row)];
      m.walked = 0;
    }
    BlockWalk w;
    for (; m.walked < n; ++m.walked) {
      const double d = sample_of(moves_, m.walked)[m.row];
      if (m.form == Form::struck)
        w = m.spine->walk(m.walked, d, m.u, m.v);
      else if (m.form == Form::free)
        w = free_[at(m.string)].walk(d, m.u, m.v);
      else
        w = damped_[at(m.string)].walk(d, m.u, m.v);
    }
    return w;
  }
  /// What the hammer of a key and its felts hold now [J]; 0 for one at rest.
  [[nodiscard]] double energy_of(const Key& key) const noexcept BDSM_NONBLOCKING {
    if (key.in) return key.spine.stored();
    if (key.start == Key::Start::none) return 0.0;
    double e = key.spine.kinetic(key.speed);  // it goes in with the next block
    if (key.start == Key::Start::flying)      // the felts before the first pass their strings by
      for (int c = key.first; c < key.spine.felts(); ++c) e += key.law.potential(key.pressed[at(c)]);
    return e;
  }
  /// The energy of string m at the present sample [J].
  [[nodiscard]] double energy_of(Member& m) noexcept BDSM_NONBLOCKING {
    (void)walk_to(m, m_);
    return table_of(m).walk_energy(m.u, m.v);
  }
  /// The same, or between two blocks for a string by its own partials a number above it (energy_at_most()).
  [[nodiscard]] double at_most_of(Member& m) noexcept BDSM_NONBLOCKING {
    if (m.form != Form::own || m_ != 0) return energy_of(m);
    const double u_b = fmadd(m.weight, place_[at(m.row)], m.offset), speed = speed_[at(m.row)];
    const double end = damped_[at(m.string)].end_energy(u_b, m.weight * speed);
    return own_[at(m.string)].energy_at_most(end, speed);
  }
  /// The books of the sample just taken (ClusterBlocksAudit), before which the body had the energy
  /// `body_before` [J].
  void book_sample(double body_before) noexcept BDSM_NONBLOCKING {
    // 1. The body's.
    const auto body = body_->audit_sample();
    audit_ = ClusterBlocksAudit{};
    audit_.before = body_before, audit_.after = body.energy;
    audit_.step.dissipated = body.dissipated;
    audit_.step.high_band_dissipated = body.element_dissipated;
    audit_.step.gross_work = body.gross_work;
    // 2. The strings'. One that no hammer strikes balances by itself; a key does as a whole, hammer and felts
    //    included.
    for (double& y : walked_) y = 0.0;
    for (int i = 0; i < spines_; ++i) key_[at(spine_[at(i)])].books = {};
    const auto fails = [this](const Books& b) noexcept BDSM_NONBLOCKING {
      const double off = std::fabs(b.after - b.before - b.work + b.lost);
      const double scale = std::fmax(std::fmax(b.before, b.after), std::fabs(b.work) + b.lost);
      if (scale > 0.0) audit_.string_error = std::fmax(audit_.string_error, off / scale);
      audit_.before += b.before, audit_.after += b.after;
      audit_.step.dissipated += b.lost;
    };
    for (Member& m : member_) {
      (void)walk_to(m, m_ - 1);
      Books b;
      b.before = table_of(m).walk_energy(m.u, m.v);
      const double v0 = m.v;
      const BlockWalk w = walk_to(m, m_);
      b.after = table_of(m).walk_energy(m.u, m.v);
      b.work = T_ * w.reaction * w.end_speed, b.lost = w.dissipated + w.felt;
      audit_.step.damper_dissipated += w.felt;
      audit_.step.gross_work =
          fmadd(T_ * std::fabs(w.reaction), std::fmax(std::fabs(v0), std::fabs(m.v)), audit_.step.gross_work);
      walked_[at(m.row)] = fmadd(m.weight, w.reaction, walked_[at(m.row)]);
      if (m.form != Form::struck) {
        fails(b);
        continue;
      }
      Books& all = key_[at(m.key)].books;
      all.before += b.before, all.after += b.after, all.work += b.work, all.lost += b.lost;
    }
    for (int i = 0; i < spines_; ++i) {
      Key& key = key_[at(spine_[at(i)])];
      const double felts = key.spine.felts_took(m_ - 1);
      key.books.before += key.spine.held_before(m_ - 1), key.books.after += key.spine.held_after(m_ - 1);
      key.books.lost += felts;
      audit_.step.contact_dissipated += felts;
      audit_.step.contact_actual_dissipated += felts;
      audit_.step.contact_actual_dissipated_min = std::fmin(audit_.step.contact_actual_dissipated_min, felts);
      fails(key.books);
    }
    // 3. What the strings push, one by one and as the bridge was solved with it.
    double off = 0.0, most = 0.0;
    for (int r = 0; r < rows_; ++r) {
      off = std::fmax(off, std::fabs(walked_[at(r)] - pull_[at(r)]));
      most = std::fmax(most, std::fabs(pull_[at(r)]));
    }
    audit_.push_error = most > 0.0 ? off / most : off;
    // 4. Where a block is complete, its tails beside the walks.
    if (m_ == B) audit_.apart = finish_block<true>();
  }

  // =========================================================================================================
  // State: the data members
  // =========================================================================================================

  Cluster<T>* cluster_ = nullptr;  ///< the cluster (not owned)
  Body* body_ = nullptr;           ///< its host in blocks (not owned)
  ModalBank<T>* bank_ = nullptr;   ///< the host itself
  int strings_ = 0;                ///< the cluster's strings
  int rows_ = 0;                   ///< the bridge's rows: the cluster's host rows, or a solving body's seats
  int loaded_ = 0;                 ///< of them the first, on which strings stand (HostSlot::loaded)
  int stride_ = 0;                 ///< rows_, filled up to whole vectors
  int pieces_ = 0;                 ///< the pieces that the rows' strings are cut into
  int visits_ = 0;                 ///< the visits that take them, the first of visit_
  int keys_ = 0;                   ///< the hammers that can strike in here
  int spines_ = 0;                 ///< of them those whose strings are in the spine: the first of spine_
  int starting_ = 0;               ///< ... and those that go in with the next block (Key::start)
  int shapes_ = 0;                 ///< how many different own partials there are, the first of shape_
  int back_ = 0;                   ///< for how many blocks soon_ has held, up to kWayBack
  int calm_ = 0;                   ///< for how many it has not, up to calm_needed_ + kSpread
  int calm_needed_ = kCalm;        ///< how many it takes before strings go over; the tests take fewer
  bool soon_ = false;              ///< expect_dampers()'s
  double out_ = 0.0;               ///< how far the owner holds a felt that cannot touch (init's) [m]
  /// The samples of the block under way that are done. B: all, and its moves wait to be taken into the state
  /// (the tails). 0: strings and body stand in their tables at the present sample.
  int m_ = 0;
  double T_ = 0.0;            ///< the sample [s]
  double h_ = 0.0;            ///< half of it
  bool ready_ = false;        ///< ready()
  bool inside_ = false;       ///< inside()
  bool begun_ = false;        ///< the body's coming block has been begun (enter())
  bool answers_cut_ = false;  ///< a string has been taken out of answers_ inside the block under way

  std::span<BlockString<B>> free_;          ///< per string of the cluster its tables, no damper on it
  std::span<BlockDampedString<B>> damped_;  ///< ... and under its damper (uninitialized without one)
  std::span<BlockOwnString<B>> own_;        ///< ... and by its own partials (uninitialized without them)
  std::span<Shape> shape_;                  ///< the first shapes_: these own partials
  std::span<Member> member_;                ///< the strings, row by row
  std::span<Piece> piece_;                  ///< the first pieces_ of them: all pieces, row by row
  std::span<Visit> visit_;                  ///< the first visits_: what each visit takes
  std::span<Felt> felt_;                    ///< the hammers' felts
  std::span<Key> key_;                      ///< the hammers that can strike in here
  std::span<int> spine_;                    ///< the first spines_: those near their strings, in order
  std::span<int> where_;                    ///< per string of the cluster its place in member_
  std::span<int> port_;                     ///< per row its port of the host

  // One number for each row, zeros from rows_ to stride_.
  std::span<double> place_, rest_;     ///< its place u [m], and what the last addition's rounding left of it
  std::span<double> speed_;            ///< its speed v [m/s]
  std::span<double> spring_, bias_;    ///< K [N/m]; the pull of its strings' offsets [N]
  std::span<double> z_;                ///< Z [kg/s]
  std::span<double> alone_, delta_;    ///< a and d of the sample [m/s]
  std::span<double> pull_, load_;      ///< R, then Z d + R [N]; Z a + R [N]
  std::span<double> later_;            ///< the short sum [N]
  std::span<double> struck_;           ///< what the struck keys' strings push in the sample [N]
  std::span<double> place0_, speed0_;  ///< u and v at the block's start, where the walks begin
  std::span<double> walked_;           ///< an audit's: the strings' pulls one by one [N]

  std::span<double> my_;  ///< M Y, column by column with stride_ [m/(N s)]

  // B numbers for each row, laid out by samples (stride_ apart) for the bridge.
  std::span<double> answers_;                     ///< h_l, l = 0 .. B - 1 (h_0 = 0) [N s/m]
  std::span<double> pushes_;                      ///< the heads' pushes p [N]
  std::span<double> moves_;                       ///< the block's moves d [m/s]
  std::span<double> row_moves_;                   ///< the moves again, each row's one after the other
  std::span<Sums> piece_answers_, piece_pushes_;  ///< for each piece its share of h and of p

  std::span<double> body_free_, body_push_;  ///< a and e by the host's ports
  ClusterBlocksAudit audit_;                 ///< last_audit()
};

}  // namespace bdsm
