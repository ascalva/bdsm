#pragma once
// -- Junctions / ClusterBlocks: strings and bridge while nothing strikes, 16 samples at a time --------------
// OBJECT:    a second way through the samples of a cluster whose strings all hang on one body: each string is
//            visited once in a block of B samples, and in between only the bridge goes on sample by sample.
//            It takes the motion over from the cluster, carries it on for as long as every hammer rests,
//            under dampers that may move, and gives it back at any sample.
// INVARIANT: the step is the cluster's own, the same equations at every sample, rounded in another order: no
//            string is felt late by the bridge, and no move of the bridge by a string; a string's end moves
//            with its row of the bridge exactly (it is given the differences of the row's speeds); every sum
//            has one order, so the bits do not depend on the vector width, nor on how many samples a call
//            takes, nor on who asks or audits meanwhile; the audio path neither allocates nor locks nor calls
//            the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_cluster_blocks.cpp (the accuracy gate against the step with 32 digits, on pianos,
//            under dampers that rest and that move; the energy balance of every audited sample, and string by
//            string; the same bits for calls of any length, asked, audited or not; to and fro between both
//            forms, at any sample; what init refuses); structural (move() is the board's own difference of
//            speeds); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the
//            compiler has it.
// SEE:       ADR-0017 3 and Appendix A (why blocks, what may happen in one, the derivations); cluster.hpp
//            (the step; its overview's step 2 is the bridge's solution); resonators/block_tables.hpp and
//            junctions/block_damper.hpp (a string's tables); assemblies/board_blocks.hpp (the body's);
//            assemblies/piano.hpp (who goes in blocks, and when).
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
//   R = K (u + h v) + p + sum h_l d_l
//        K  their ends' stiffness, the sum over the row's strings of w^2 K_bb
//        p  what their partials push if the row keeps the speed that it had at the block's start
//        h_l d_l  what they push now because of the row's move l samples ago in this block
//
// That is the cluster's own system (cluster.hpp, "The host elimination"), with the free reaction R put
// together in another way, and the cluster's matrix M Y, M = (I + Y Z)^-1, solves it: d = a - M Y (Z a + R).
// The matrix belongs to the plan: since every damper keeps its touches (ADR-0016), none of them is in Z.
//
//   p(m), m = 0 .. B - 1    each string's head, added up over the row's strings
//   h_l, l = 1 .. B - 1     each string's answers, added up likewise: they change with the dampers only
//
// One block:
//
//   strings   every string: the last block's moves into its state (the tail), then what it will push in this
//             block (the head). One visit to its numbers. The strings of a row go in pieces, each with sums
//             of its own, which the row then adds up in their order: so any thread could take any piece.
//   bridge    B times: a from the body, R by the short sum, d by the matrix, e to the body, which moves; its
//             rows' moves are kept for the next visit. The body runs in blocks of its own length, a divisor
//             of B: for few modes shorter blocks cost less (board_blocks.hpp, "What it costs").
//   after     after every sample whatever listens: the microphones, the network behind the board.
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
// In and out. enter() reads every string's partials from its bank, as seen from its end, and the body's
// modes; leave() writes them back, has the strings' ends move with the bridge again (their speeds: that is
// Cluster::sync_boundaries; their places are the rows') and tells each hammer's felt how far from its string
// it now is. That distance changes with the string's motion, and nobody follows it in here: the distance less
// the parts' places is the same number at both ends of the stay.
//
// What must be at rest. Everything else that a cluster can hold: each hammer (its bank stands still), each
// felt (open), known efforts and staged changes of strings (none). Then nothing but the bridge touches a
// string, or a damper that lies on it. enter() asks for all of it but the felts: that they are open and stay
// open is the caller's to know. (The piano holds a caught hammer out of its strings' reach.) While the motion
// is in here, nobody may step the cluster.
//
// Dampers. A string under its damper has tables of its own (BlockDampedString), which hold the felt's answer
// as well; lifted, it goes as a free one. enter() reads which of the two it is and how hard the felt presses.
// A damper that moves is told by set_damper(), and counts from the next block's start: the block under way is
// finished with the strength it began with, then the state goes into the other table by a copy, or the felt's
// answers are made anew, and the row's answers are added up again. A piano moves its dampers at its control
// ticks, every kControlPeriod samples, and those are edges of blocks.
//
// Rounding. A row's speed comes from the body, which keeps the rounding of its sums and takes the speeds anew
// from the modes at every control tick (board_blocks.hpp); the strings are given its differences, so that
// their idea of the bridge never drifts from the bridge. A row's place is a sum over every sample since
// enter(); what each addition's rounding leaves is given back at the next one. Against the step with 32
// digits the bridge is 0.1 to 0.6 of the engine's distance away, the microphones 0.1, all states after 20 ms
// at most 0.4 (2026-12-25: the whole piano ringing, held, at rest and under a moving pedal, 40 starts each at
// 44.1, 48 and 96 kHz; ADR-0017 3.2 says why blocks round better).
//
// The audit, run<true>(). Every string walks, and after each sample the books say what the step's own would:
// the energy before and after against what partials, felts and body lost. Beside that every string must
// balance by itself; what the strings push one by one must be what the bridge was solved with; and where a
// block ends, the walks' state must be the tails' (ClusterBlocksAudit).
//
// What it costs (2026-12-25, Apple M2 Pro, one core, the whole piano at 48 kHz, us a sample): the strings 8.4
// with every damper up and 22.3 with every damper down, the bridge with the simplified board 1.0; sample by
// sample the step takes 41 and 51.
//
// Not here: a string that a hammer strikes (junctions/block_key.hpp, ADR-0017's step 6b); sleep (whoever
// plays decides it, at a tick, from energy()); the threads (its step 8); more than one host body, and linear
// junctions, which no cluster with strings in blocks has.

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// What the strings stand on, and the books of a block
// ===========================================================================================================

/// The body under the strings in blocks, as BoardBlocks is one (board_blocks.hpp says what each function
/// does): its rows are the ports of the cluster's host bank, in the bank's order.
template <class B, class T>
concept BodyInBlocks = requires(B& b, const B& c, const ModalBank<T>& from, ModalBank<T>& to, const double* e,
                                double* a, int i) {
  { B::kSamples } -> std::convertible_to<int>;
  { c.ready() } -> std::same_as<bool>;
  { c.rows() } -> std::same_as<int>;
  { c.fits(from) } -> std::same_as<bool>;
  { c.parts() } -> std::same_as<int>;
  { c.flow(i) } -> std::same_as<double>;
  { c.move(i) } -> std::same_as<double>;
  { c.energy() } -> std::same_as<double>;
  b.load(from);
  c.store(to);
  b.part(i);
  b.begin();
  b.free_moves(a);
  b.push(e);
  b.finish(i);
  b.settle();
  b.stop();
  // What the last sample did with its energy (BoardSampleAudit).
  { c.audit_sample().energy } -> std::convertible_to<double>;
  { c.audit_sample().dissipated } -> std::convertible_to<double>;
  { c.audit_sample().element_dissipated } -> std::convertible_to<double>;
  { c.audit_sample().gross_work } -> std::convertible_to<double>;
};

/// The books of an audited sample (the overview's "The audit"). Energies in joules.
struct ClusterBlocksAudit {
  /// What was lost, and the scale that rounding follows, as the cluster's own step books them. Its contacts
  /// are open, and nothing is given from outside: those entries are 0.
  ClusterAudit step;
  double before = 0.0;  ///< the strings' and the body's energy before the sample
  double after = 0.0;   ///< and after it
  /// The worst string: by how much its own balance H+ - H = T Rbar vbar_b - losses fails, over the largest of
  /// its energy and the work in the sample.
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

/// The strings and the bridge of one cluster in blocks of B samples: the overview at the top of this file.
///
/// Life cycle: init at plan time, from a prepared cluster and its body in blocks; then enter(), any number of
/// run() with set_damper() and queries in between, leave(), and again. Both the cluster and the body must
/// outlive it, as must the arena: it owns no memory. After a change of the plan's constants (a string
/// retuned, a weight) init it again. One thread at a time; everything but init is real-time safe.
template <class T, class Body, int B>
class ClusterBlocks {
  static_assert(BodyInBlocks<Body, T>);
  static_assert(kControlPeriod % B == 0 && B % Body::kSamples == 0,
                "the body's blocks divide a block, and blocks divide a control tick");

 public:
  static constexpr int kBlock = B;  ///< the samples in a block

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Arena bytes for the tables of one string: `partials` partials at `steps` small steps a sample, with a
  /// damper of `points` points (0: it has none).
  static std::size_t string_bytes(int partials, int steps, int points) noexcept {
    return BlockString<B>::required_bytes(partials) +
           (points > 0 ? BlockDampedString<B>::required_bytes(partials, steps, points) : 0);
  }
  /// Arena bytes for everything else: `strings` strings, `felts` contacts of hammers (the sub-stepped keys'
  /// included), on `rows` rows of a body with `ports` ports. init() takes these and string_bytes() of every
  /// string, exactly.
  static std::size_t fixed_bytes(int strings, int felts, int rows, int ports) noexcept {
    const std::size_t n = at(strings), r = at(padded(rows));
    return Arena::bytes_for<BlockString<B>>(n) + Arena::bytes_for<BlockDampedString<B>>(n) +
           Arena::bytes_for<Member>(n) + Arena::bytes_for<Piece>(n) + Arena::bytes_for<Felt>(at(felts)) +
           Arena::bytes_for<int>(n) + Arena::bytes_for<int>(at(rows)) +
           kRowColumns * Arena::bytes_for<double>(r) + Arena::bytes_for<double>(r * r) +
           kBlockColumns * Arena::bytes_for<double>(kB * r) + 2 * Arena::bytes_for<Sums>(n) +
           2 * Arena::bytes_for<double>(at(ports));
  }

  /// Makes the tables of every string of `cluster`, which is prepared, and of its bridge on `body`, which has
  /// been built from the cluster's one host bank. No motion is read (enter() does that).
  ///
  /// invalid_argument for a cluster that blocks cannot take (the overview's "Not here"; a string on no row; a
  /// damper that does not keep its touches, which is solved together with the bridge, or one on a string of
  /// more than block_touch.hpp's kMaxTouchSteps small steps a sample) or a body of another size;
  /// out_of_memory for an arena too small. Then it is not ready(), and the cluster goes on sample by sample.
  /// Plan time: some 2 us a partial.
  Status init(Arena& arena, Cluster<T>& cluster, Body& body) noexcept {
    ready_ = false;
    drop();
    if (!cluster.prepared_ || cluster.n_hosts_ != 1 || cluster.n_junctions_ != 0 || !body.ready())
      return Status::invalid_argument;
    const auto& host = cluster.hosts_[0];
    ModalBank<T>& bank = *cluster.banks_[at(host.bank)];
    if (!body.fits(bank)) return Status::invalid_argument;
    for (int i = 0; i < cluster.n_strings_; ++i)
      if (cluster.strings_[at(i)].hidx < 0) return Status::invalid_argument;
    cluster_ = &cluster, body_ = &body, bank_ = &bank;
    strings_ = cluster.n_strings_, rows_ = host.count, loaded_ = host.loaded;
    stride_ = padded(rows_);
    T_ = cluster.T_, h_ = 0.5 * cluster.T_;
    if (const Status s = carve(arena); s != Status::ok) return s;
    // 1. The rows, and on each its strings in the cluster's order, cut into pieces.
    int k = 0;
    pieces_ = 0;
    for (int r = 0; r < rows_; ++r) {
      port_[at(r)] = cluster.host_port_list_[at(host.first + r)];
      const int first = k;
      for (int i = 0; i < strings_; ++i)
        if (cluster.strings_[at(i)].hidx == host.first + r) {
          where_[at(i)] = k;
          member_[at(k++)] = member_of(i, r);
        }
      cut(r, first, k - first);
    }
    // 2. Their tables, in the order in which a block visits them: first the free ones, which a piano with its
    //    pedal down goes through one after the other, then the damped ones.
    for (const Member& m : member_)
      if (const Status s = build_free(arena, m); s != Status::ok) return s;
    for (const Member& m : member_)
      if (const Status s = build_damped(arena, m); s != Status::ok) return s;
    // 3. The hammers' felts, the cluster's own and each sub-stepped key's.
    k = 0;
    for (int j = 0; j < cluster.n_contacts_; ++j) felt_[at(k++)] = Felt{-1, j, 0.0};
    for (int g = 0; g < cluster.n_groups_; ++g)
      for (int j = 0; j < cluster.groups_[at(g)]->fast()->n_contacts_; ++j) felt_[at(k++)] = Felt{g, j, 0.0};
    ready_ = true;
    return Status::ok;
  }

  /// Not ready() any more, until the next init(): the cluster or the arena is about to go.
  void release() noexcept {
    ready_ = false;
    drop();
  }
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }

  // =========================================================================================================
  // In and out
  // =========================================================================================================

  /// Takes the motion over from the cluster as it stands between two steps. False, changing nothing, if a
  /// hammer moves (or will, from a spring that is drawn), or a known effort or a change of a string waits for
  /// the next step (Cluster::apply_host_updates makes the change at once).
  /// O(partials), and for a damper whose strength has changed since it was last in here its answers
  /// (BlockDampedString::set_strength). Audio thread.
  bool enter() noexcept BDSM_NONBLOCKING { return enter(*cluster_); }
  /// The same from another cluster of the same plan, whose motion this one then carries on (leave() writes
  /// into its own). For tests that compare two forms of the step from one state.
  bool enter(const Cluster<T>& from) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !only_strings_move(from)) return false;
    // 1. The body. Its rows' speeds are known once its first block has begun.
    body_->load(*from.banks_[at(cluster_->hosts_[0].bank)]);
    begin_body();
    begun_ = true;
    for (int r = 0; r < rows_; ++r) speed_[at(r)] = body_->flow(port_[at(r)]);
    take_matrix(from);
    // 2. The strings, and with the first one of each row the row's place. (Strings of weight 1 on one row
    //    have the same place to the last bit. Others may differ by a rounding: that stays theirs. Where no
    //    string stands the body knows it.)
    for (int r = 0; r < rows_; ++r) {
      place_[at(r)] = from.banks_[at(cluster_->hosts_[0].bank)]->port_displacement(port_[at(r)]);
      rest_[at(r)] = bias_[at(r)] = 0.0;
    }
    for (int i = strings_ - 1; i >= 0; --i)
      if (const Member& m = member_[at(i)]; m.weight != 0.0)
        place_[at(m.row)] = held_by(from, m.string).end->u_b / m.weight;
    for (Member& m : member_) {
      const Held s = held_by(from, m.string);
      m.offset = s.end->u_b - m.weight * place_[at(m.row)];
      bias_[at(m.row)] = fmadd(m.weight * m.own->boundary_stiffness(), m.offset, bias_[at(m.row)]);
      m.strength = s.strength;
      m.damped = s.strength > 0.0;
      if (m.damped) {
        BlockDampedString<B>& table = damped_[at(m.string)];
        table.abandon();  // a block that drop() left open would refuse the new strength
        if (table.strength() != s.strength) (void)table.set_strength(s.strength);
      }
      table_of(m).load_state(*s.string, m.weight * speed_[at(m.row)] - s.frame);
    }
    for (int p = 0; p < pieces_; ++p) answers_of(p);
    gather(piece_answers_, answers_);
    // 3. The felts' distances, less what the parts' places make of them.
    for (Felt& f : felt_) {
      const Cluster<T>& c = f.group < 0 ? from : *from.groups_[at(f.group)]->fast();
      f.gap = c.contact_state(f.contact).compression - closed_by(from, f);
    }
    at_an_edge();
    inside_ = true;
    return true;
  }

  /// Ends the block under way where it stands: strings and body are then at the present sample, and the next
  /// run() begins a block there. Its bits are no longer those of a run without a stop. Where a block is
  /// complete that is settle(). Inside one every string walks: O(partials) for each sample since its start.
  void stop() noexcept BDSM_NONBLOCKING {
    if (m_ == B) return settle();
    if (m_ == 0) return;
    for (Member& m : member_) {
      (void)walk_to(m, m_);
      table_of(m).take_walk();
      if (m.damped) damped_[at(m.string)].abandon();
    }
    body_->stop();
    at_an_edge();
  }

  /// Gives the motion back to the cluster, which goes on from here by itself. Nothing if it is not in here.
  /// The strength of a damper that moved meanwhile is not the cluster's to learn here: whoever moved it
  /// commits it there as well. O(partials), inside a block stop()'s work more. Audio thread.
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
    for (const Member& m : member_) {
      table_of(m).store_state(*m.own, m.weight * speed_[at(m.row)] - held_by(*cluster_, m.string).frame);
    }
    // 3. The felts, now that every place is known.
    for (const Felt& f : felt_) {
      Cluster<T>& c = f.group < 0 ? *cluster_ : *cluster_->groups_[at(f.group)]->fast();
      c.set_contact_compression(f.contact, f.gap + closed_by(*cluster_, f));
    }
    inside_ = false;
  }
  /// Forgets the motion: the cluster's parts have been given another one, or are about to be.
  void drop() noexcept BDSM_NONBLOCKING {
    inside_ = begun_ = false;
    m_ = 0;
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
      sample(m_);
      ++m_;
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
  /// The energy of the strings and the body [J], which is the cluster's: its hammers rest. O(partials), and
  /// inside a block for each sample since the last question, or since the block's start.
  [[nodiscard]] double energy() noexcept BDSM_NONBLOCKING {
    settle();
    double e = body_->energy();
    for (Member& m : member_) e += energy_of(m);
    return e;
  }
  /// The energy of string s of the cluster [J], at the same price for one string.
  [[nodiscard]] double string_energy(int s) noexcept BDSM_NONBLOCKING {
    return energy_of(member_[at(where_[at(s)])]);
  }
  /// How fast string s moves at its interior port `port` [m/s] (CBString::flow_end). O(the string's partials)
  /// as string_energy().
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
    for (const Felt& f : felt_) {
      const Cluster<T>& own = f.group < 0 ? *cluster_ : *cluster_->groups_[at(f.group)]->fast();
      if (f.contact != contact || &own != &holder) continue;
      return f.gap + closed_now(own, f);
    }
    return 0.0;
  }
  /// String s's partials: their places, and their speeds as seen from the string's end, at the start of the
  /// block under way; after settle(), where a block is complete, now.
  [[nodiscard]] const BlockPartials& string(int s) const noexcept {
    if (member_[at(where_[at(s)])].damped) return damped_[at(s)];
    return free_[at(s)];
  }
  /// Row r's speed after the last sample [m/s]. Rows as the cluster numbers them (Cluster::host_bank_port).
  [[nodiscard]] double row_speed(int r) const noexcept BDSM_NONBLOCKING { return speed_[at(r)]; }
  /// Its place then [m].
  [[nodiscard]] double row_place(int r) const noexcept BDSM_NONBLOCKING { return place_[at(r)]; }
  /// The strings' force on it in that sample [N].
  [[nodiscard]] double row_force(int r) const noexcept BDSM_NONBLOCKING { return -pull_[at(r)]; }
  /// The bridge's rows.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// The cluster's strings.
  [[nodiscard]] int strings() const noexcept { return strings_; }
  /// The body under the strings.
  [[nodiscard]] const Body& body() const noexcept { return *body_; }
  /// The books of the last audited sample.
  [[nodiscard]] const ClusterBlocksAudit& last_audit() const noexcept BDSM_NONBLOCKING { return audit_; }

 private:
  // =========================================================================================================
  // Types and sizes
  // =========================================================================================================

  static constexpr auto kB = static_cast<std::size_t>(B);
  static constexpr int kLane = 4;  ///< rows are filled up to a multiple of this, so that vectors fit
  using Vec = simd::vec<double, simd::chunk_width<double, kLane>()>;
  static constexpr int kW = Vec::width;

  /// One string in here.
  struct Member {
    CBString<T>* own = nullptr;  ///< the cluster's string (a sub-stepped key's: of its fast cluster)
    int string = 0;              ///< its index in the cluster, and of its tables
    int row = 0;                 ///< the row it stands on
    int steps = 1;               ///< the small steps it takes in a sample
    int walked = kNotWalked;     ///< how many samples of the block under way its walk has taken
    double weight = 1.0;         ///< w: its end moves with w times the row
    double offset = 0.0;         ///< its end's place less w times the row's [m]: a rounding, or 0
    double strength = 0.0;       ///< c of its damper from the next block on [kg/s]; 0: off it, or none
    double u = 0.0;              ///< its end's place where its walk is [m]
    double v = 0.0;              ///< ... and speed [m/s]
    bool damped = false;         ///< its damper lies on it in this block: it goes by its damped tables
  };
  static constexpr int kNotWalked = -1;  ///< Member::walked: the walk has not begun
  /// Some strings of one row, neighbours in member_, that are visited one after the other and have sums of
  /// their own.
  struct Piece {
    int row = 0;         ///< their row
    int first = 0;       ///< the first of them in member_
    int count = 0;       ///< how many
    bool moved = false;  ///< a damper of theirs has moved: their answers are other ones since the last block
  };
  /// The B numbers that a piece adds to its row, on cache lines of their own: several threads may write
  /// their pieces' at the same time.
  struct alignas(rt::kSharingGranule) Sums {
    double x[B];  ///< by samples
  };
  /// A hammer's felt on a string or two, open.
  struct Felt {
    int group = -1;    ///< its sub-stepped key's group in the cluster, or -1: the cluster's own contact
    int contact = 0;   ///< its index there
    double gap = 0.0;  ///< its compression less what the places of its parts add up to [m]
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
  /// The table that string m goes by in this block: what both kinds have in common.
  [[nodiscard]] BlockPartials& table_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    if (m.damped) return damped_[at(m.string)];
    return free_[at(m.string)];
  }

  // =========================================================================================================
  // Building
  // =========================================================================================================

  static constexpr std::size_t kRowColumns = 14;   ///< arrays of a number for each row
  static constexpr std::size_t kBlockColumns = 4;  ///< arrays of B numbers for each row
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
    where_ = arena.alloc<int>(n);
    port_ = arena.alloc<int>(at(rows_));
    std::span<double>* const by_row[] = {&place_, &rest_, &speed_, &spring_, &bias_,   &z_,      &alone_,
                                         &pull_,  &load_, &delta_, &later_,  &place0_, &speed0_, &walked_};
    static_assert(std::size(by_row) == kRowColumns);
    for (std::span<double>* x : by_row) *x = arena.alloc<double>(r);
    my_ = arena.alloc<double>(r * r);
    std::span<double>* const by_block[] = {&answers_, &moves_, &pushes_, &row_moves_};
    static_assert(std::size(by_block) == kBlockColumns);
    for (std::span<double>* x : by_block) *x = arena.alloc<double>(kB * r);
    piece_answers_ = arena.alloc<Sums>(n);
    piece_pushes_ = arena.alloc<Sums>(n);
    body_free_ = arena.alloc<double>(at(body_->rows()));
    body_push_ = arena.alloc<double>(at(body_->rows()));
    return arena.failed() ? Status::out_of_memory : Status::ok;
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
        done += partials(i++), ++p.count;
      } while (i < first + count && (j == pieces || done * pieces < j * all));
    }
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

  // =========================================================================================================
  // Reading a cluster
  // =========================================================================================================

  /// Every bank of c but the bridge's is at rest and stays so if nothing pushes on it, its sub-stepped keys'
  /// hammers too, and nothing waits for the next step: no effort, and no change of a string (a damper's).
  [[nodiscard]] bool only_strings_move(const Cluster<T>& c) const noexcept BDSM_NONBLOCKING {
    const auto still = [](const Cluster<T>& k, int but) noexcept BDSM_NONBLOCKING {
      if (k.bank_ext_pending_ || k.string_ext_pending_) return false;
      for (int b = 0; b < k.n_banks_; ++b) {
        const ModalBank<T>& bank = *k.banks_[at(b)];
        for (int n = 0; b != but && n < bank.modes(); ++n)
          if (bank.velocity(n) != 0.0 || bank.stiffness(n) * bank.position(n) != 0.0) return false;
      }
      return true;
    };
    if (c.staged_strings() > 0 || !still(c, cluster_->hosts_[0].bank)) return false;
    for (int g = 0; g < c.n_groups_; ++g)
      if (!still(*c.groups_[at(g)]->fast(), -1)) return false;
    return true;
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
  /// end's.
  [[nodiscard]] static double closed_by(const Cluster<T>& c, const Felt& f) noexcept BDSM_NONBLOCKING {
    const Cluster<T>& own = f.group < 0 ? c : *c.groups_[at(f.group)]->fast();
    return closed(
        own, f,
        [&](int bank, int port) noexcept BDSM_NONBLOCKING {
          return own.banks_[at(bank)]->port_displacement(port);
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
          if (own.banks_[at(bank)] != bank_) return own.banks_[at(bank)]->port_displacement(port);
          int r = 0;
          while (r + 1 < rows_ && port_[at(r)] != port) ++r;
          return place_[at(r)];
        },
        [&](int string, int port) noexcept BDSM_NONBLOCKING {
          const CBString<T>* const s = own.strings_[at(string)].s;
          int k = 0;  // the same string among the members, a sub-stepped key's by its fast one
          while (k + 1 < strings_ && member_[at(k)].own != s) ++k;
          Member& m = member_[at(k)];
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
      const auto& h = m.damped ? damped_[at(m.string)].answers() : free_[at(m.string)].answers();
      for (std::size_t l = 0; l < kB; ++l) y[l] += h[l];
    }
  }
  /// Every string of piece p: the last block's moves into its state; its damper as it now is; and its pushes
  /// in the coming block into the piece's. It writes nothing that belongs to another piece.
  void visit(int p) noexcept BDSM_NONBLOCKING {
    Piece& piece = piece_[at(p)];
    const double* const moves = row_of(row_moves_, piece.row);
    double* const pushes = piece_pushes_[at(p)].x;
    std::fill_n(pushes, kB, 0.0);
    piece.moved = false;
    for (Member& m : in_piece(p)) {
      if (m_ == B) m.damped ? damped_[at(m.string)].tail(moves) : free_[at(m.string)].tail(moves);
      if (felt_moves(m)) piece.moved = true;
      m.damped ? damped_[at(m.string)].head(speed_[at(piece.row)], pushes) : free_[at(m.string)].head(pushes);
      m.walked = kNotWalked;
    }
    if (piece.moved) answers_of(p);
  }
  /// Between the tail of one block and the head of the next: string m takes its damper as set_damper() last
  /// said, into the other kind of table if it has just left the string or come down on it. True if the
  /// string's answers are other ones now.
  bool felt_moves(Member& m) noexcept BDSM_NONBLOCKING {
    const bool on = m.strength > 0.0;
    if (!on && !m.damped) return false;
    BlockString<B>& free = free_[at(m.string)];
    BlockDampedString<B>& damped = damped_[at(m.string)];
    if (on && m.damped && damped.strength() == m.strength) return false;
    if (!on) free.copy_state(damped);
    if (on && !m.damped) damped.abandon(), damped.copy_state(free);
    if (on && damped.strength() != m.strength) (void)damped.set_strength(m.strength);
    m.damped = on;
    return true;
  }
  /// The strings' part of a block that begins: every piece, in any order and on any threads, then the rest.
  void next_block() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < pieces_; ++p) visit(p);
    open_block();
  }
  /// After the last piece's visit, on one thread: the rows' sums of what the pieces push and, if a damper has
  /// moved, of what they answer. The block's samples follow.
  void open_block() noexcept BDSM_NONBLOCKING {
    gather(piece_pushes_, pushes_);
    bool moved = false;
    for (int p = 0; p < pieces_; ++p) moved = moved || piece_[at(p)].moved;
    if (moved) gather(piece_answers_, answers_);
    begin_walks();
    m_ = 0;
  }
  /// Every string and the body stand in their tables at the present sample, and no block is under way.
  void at_an_edge() noexcept BDSM_NONBLOCKING {
    for (Member& m : member_) m.walked = kNotWalked;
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
    for (const Member& m : member_) {
      const double* const moves = row_of(row_moves_, m.row);
      m.damped ? damped_[at(m.string)].tail(moves) : free_[at(m.string)].tail(moves);
      if constexpr (Compare) apart = std::fmax(apart, table_of(m).walk_apart());
    }
    for (int p = 0; p < body_->parts(); ++p) body_->finish(p);
    body_->settle();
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
  void sample(int m) noexcept BDSM_NONBLOCKING {
    // 1. a: how the rows' speeds change if no string pulls.
    body_->free_moves(body_free_.data());
    for (int r = 0; r < rows_; ++r) alone_[at(r)] = body_free_[at(port_[at(r)])];
    // 2. R (pull_) and Z a + R (load_). A row without strings has zeros for all of it.
    in_strips([&]<int I>(int r) noexcept BDSM_NONBLOCKING { short_sum<I>(m, r); });
    const double* const push = sample_of(pushes_, m);
    const Vec half = Vec::broadcast(h_);
    for (int r = 0; r < stride_; r += kW) {
      const Vec there = simd::fmadd(half, Vec::load(&speed_[at(r)]), Vec::load(&place_[at(r)]));
      const Vec partials = simd::add(Vec::load(push + r), Vec::load(&later_[at(r)]));
      const Vec pull =
          simd::fmadd(Vec::load(&spring_[at(r)]), there, simd::add(Vec::load(&bias_[at(r)]), partials));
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

  // =========================================================================================================
  // The walk and the audit
  // =========================================================================================================

  /// Takes string m's walk to sample n of the block under way (n = 0: its start), if it is not there yet.
  /// What the last sample of the way did to the string; zeros where there was none to take.
  BlockWalk walk_to(Member& m, int n) noexcept BDSM_NONBLOCKING {
    if (m.walked == kNotWalked) {
      table_of(m).begin_walk();
      m.u = fmadd(m.weight, place0_[at(m.row)], m.offset);
      m.v = m.weight * speed0_[at(m.row)];
      m.walked = 0;
    }
    BlockWalk w;
    const double* const moves = row_of(row_moves_, m.row);
    for (; m.walked < n; ++m.walked)
      w = m.damped ? damped_[at(m.string)].walk(moves[m.walked], m.u, m.v)
                   : free_[at(m.string)].walk(moves[m.walked], m.u, m.v);
    return w;
  }
  /// The energy of string m at the present sample [J].
  [[nodiscard]] double energy_of(Member& m) noexcept BDSM_NONBLOCKING {
    (void)walk_to(m, m_);
    return table_of(m).walk_energy(m.u, m.v);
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
    // 2. Every string's, which balances by itself.
    for (double& y : walked_) y = 0.0;
    for (Member& m : member_) {
      (void)walk_to(m, m_ - 1);
      const double e0 = table_of(m).walk_energy(m.u, m.v), v0 = m.v;
      const BlockWalk w = walk_to(m, m_);
      const double e1 = table_of(m).walk_energy(m.u, m.v);
      const double work = T_ * w.reaction * w.end_speed, lost = w.dissipated + w.felt;
      const double off = std::fabs(e1 - e0 - work + lost);
      const double scale = std::fmax(std::fmax(e0, e1), std::fabs(work) + lost);
      if (scale > 0.0) audit_.string_error = std::fmax(audit_.string_error, off / scale);
      audit_.before += e0, audit_.after += e1;
      audit_.step.dissipated += lost;
      audit_.step.damper_dissipated += w.felt;
      audit_.step.gross_work =
          fmadd(T_ * std::fabs(w.reaction), std::fmax(std::fabs(v0), std::fabs(m.v)), audit_.step.gross_work);
      walked_[at(m.row)] = fmadd(m.weight, w.reaction, walked_[at(m.row)]);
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
  int rows_ = 0;                   ///< the bridge's rows: the cluster's host rows
  int loaded_ = 0;                 ///< of them the first, on which strings stand (HostSlot::loaded)
  int stride_ = 0;                 ///< rows_, filled up to whole vectors
  int pieces_ = 0;                 ///< the pieces that the rows' strings are cut into
  /// The samples of the block under way that are done. B: all, and its moves wait to be taken into the state
  /// (the tails). 0: strings and body stand in their tables at the present sample.
  int m_ = 0;
  double T_ = 0.0;       ///< the sample [s]
  double h_ = 0.0;       ///< half of it
  bool ready_ = false;   ///< ready()
  bool inside_ = false;  ///< inside()
  bool begun_ = false;   ///< the body's coming block has been begun (enter())

  std::span<BlockString<B>> free_;          ///< per string of the cluster its tables, no damper on it
  std::span<BlockDampedString<B>> damped_;  ///< ... and under its damper (uninitialized without one)
  std::span<Member> member_;                ///< the strings, row by row
  std::span<Piece> piece_;                  ///< the first pieces_ of them: all pieces, row by row
  std::span<Felt> felt_;                    ///< the hammers' felts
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
