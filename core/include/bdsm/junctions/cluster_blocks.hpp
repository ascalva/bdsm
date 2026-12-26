#pragma once
// -- Junctions / ClusterBlocks: strings and bridge while nothing strikes, 16 samples at a time --------------
// OBJECT:    a second way through the samples of a cluster whose strings all hang on one body: each string is
//            visited once in a block of B samples, and in between only the bridge goes on sample by sample.
//            It takes the motion over from the cluster at a block's edge, carries it on for as long as every
//            hammer rests, and gives it back.
// INVARIANT: the step is the cluster's own, the same equations at every sample, rounded in another order: no
//            string is felt late by the bridge, and no move of the bridge by a string; a string's end moves
//            with its row of the bridge exactly (it is given the differences of the row's speeds); every sum
//            has one order, so the bits do not depend on the vector width; a block neither allocates nor
//            locks nor calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_cluster_blocks.cpp (the accuracy gate against the step with 32 digits, on pianos; the
//            energy balance of audited blocks, and string by string of their samples; to and fro between both
//            forms; what init refuses); structural (move() is the board's own difference of speeds); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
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
// One block, run():
//
//   strings   every string: the last block's moves into its state (the tail), then what it will push in this
//             block (the head). One visit to its numbers. The strings of a row go in pieces, each with sums
//             of its own, which the row then adds up in their order: so any thread could take any piece.
//   bridge    B times: a from the body, R by the short sum, d by the matrix, e to the body, which moves; its
//             rows' moves are kept for the next visit. The body runs in blocks of its own length, a divisor
//             of B: for few modes shorter blocks cost less (board_blocks.hpp, "What it costs").
//   after     after every sample whatever listens: the microphones, the network behind the board.
//
// The state. Between two blocks the strings and the body stand at the last block's start, and its moves are
// still to be taken in: that saves a visit, since the next one does it along with its own work. settle() does
// it when somebody asks for the state itself.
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
// as well; lifted, it goes as a free one. Which of the two, and how hard the felt presses, is read at enter()
// and stays until the next one.
//
// Rounding. A row's speed comes from the body, which keeps the rounding of its sums and takes the speeds anew
// from the modes at every control tick (board_blocks.hpp); the strings are given its differences, so that
// their idea of the bridge never drifts from the bridge. A row's place is a sum over every sample since
// enter(); what each addition's rounding leaves is given back at the next one. Against the step with 32
// digits the bridge is 0.4 to 0.6 of the engine's distance away, the microphones 0.1 (2026-12-25, 40 starts;
// ADR-0017 3.2 says why blocks round better).
//
// The audit, run<true>(). Inside a block a string's state is not known, so the books are kept block by block:
// the energy at both edges against what partials, felts and body lost. Beside that every string takes the
// block's samples one by one and must balance in each; what the strings then push must be what the bridge was
// solved with; and the state so found must be the tail's (ClusterBlockAudit).
//
// What it costs (2026-12-25, Apple M2 Pro, one core, the whole piano at 48 kHz, us a sample): the strings 8.4
// with every damper up and 22.3 with every damper down, the bridge with the simplified board 1.0; sample by
// sample the step takes 41 and 51.
//
// Not here: a string that a hammer strikes (junctions/block_key.hpp, ADR-0017's step 6b); dampers that move,
// buffers that end inside a block, sleep (its step 6a); the threads (its step 8); more than one host body,
// and linear junctions, which no cluster with strings in blocks has.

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
  // With the books of an audited block (BoardBlockAudit).
  b.template part<true>(i);
  b.template push<true>(e);
  b.template finish<true>(i);
  { c.audit().dissipated } -> std::convertible_to<double>;
  { c.audit().element_dissipated } -> std::convertible_to<double>;
  { c.audit().gross_work } -> std::convertible_to<double>;
};

/// What an audited block did with the energy (the overview's "The audit"). Energies in joules.
struct ClusterBlockAudit {
  double before = 0.0;                ///< the strings' and the body's energy at the block's start
  double after = 0.0;                 ///< and at its end
  double dissipated = 0.0;            ///< lost in between: by the partials, the felts and the body
  double damper_dissipated = 0.0;     ///< of it, in the felts of the dampers
  double high_band_dissipated = 0.0;  ///< of it, in the body's high-band elements
  /// What passed between strings and body, each sample's work taken positive: rounding follows it.
  double gross_work = 0.0;
  /// The worst sample of any string: by how much its own balance H+ - H = T Rbar vbar_b - losses fails, over
  /// the largest of the string's energy and the work in that sample.
  double sample_error = 0.0;
  /// The largest difference between a row's force as the bridge was solved with it and as the row's strings
  /// push it sample by sample, over the largest force on any row in the block.
  double push_error = 0.0;
  /// The largest distance of a string's state taken sample by sample from the tail's (BlockAudit::apart).
  double apart = 0.0;

  /// By how much the block's balance fails, over the largest of the energies and the work in it.
  [[nodiscard]] double error() const noexcept BDSM_NONBLOCKING {
    const double scale = std::fmax(std::fmax(before, after), gross_work + dissipated);
    const double off = std::fabs(after - before + dissipated);
    return scale > 0.0 ? off / scale : off;
  }
};

// ===========================================================================================================
// ClusterBlocks
// ===========================================================================================================

/// The strings and the bridge of one cluster in blocks of B samples: the overview at the top of this file.
///
/// Life cycle: init at plan time, from a prepared cluster and its body in blocks; then enter(), any number of
/// run(), leave(), and again. Both the cluster and the body must outlive it, as must the arena: it owns no
/// memory. After a change of the plan's constants (a string retuned, a weight) init it again. One thread at a
/// time; everything but init is real-time safe.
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
           Arena::bytes_for<int>(at(rows)) + kRowColumns * Arena::bytes_for<double>(r) +
           Arena::bytes_for<double>(r * r) + kBlockColumns * Arena::bytes_for<double>(kB * r) +
           2 * Arena::bytes_for<double>(kB * n) + 2 * Arena::bytes_for<double>(at(ports));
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
    ready_ = inside_ = pending_ = begun_ = false;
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
        if (cluster.strings_[at(i)].hidx == host.first + r) member_[at(k++)] = member_of(i, r);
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
  // In and out: at a block's edge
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
      const double held = m.weight * speed_[at(m.row)] - s.frame;
      m.damped = s.strength > 0.0;
      if (m.damped) {
        BlockDampedString<B>& table = damped_[at(m.string)];
        table.abandon();  // a block that drop() left open would refuse the new strength
        if (table.strength() != s.strength) (void)table.set_strength(s.strength);
        table.load_state(*s.string, held);
      } else {
        free_[at(m.string)].load_state(*s.string, held);
      }
    }
    for (int p = 0; p < pieces_; ++p) answers_of(p);
    gather(piece_answers_, answers_);
    // 3. The felts' distances, less what the parts' places make of them.
    for (Felt& f : felt_) {
      const Cluster<T>& c = f.group < 0 ? from : *from.groups_[at(f.group)]->fast();
      f.gap = c.contact_state(f.contact).compression - closed_by(from, f);
    }
    pending_ = false;
    inside_ = true;
    return true;
  }

  /// Gives the motion back to the cluster, which goes on from here by itself. Nothing if it is not in here.
  /// O(partials). Audio thread, between two blocks.
  void leave() noexcept BDSM_NONBLOCKING {
    if (!inside_) return;
    settle();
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
      const double held = m.weight * speed_[at(m.row)] - held_by(*cluster_, m.string).frame;
      m.damped ? damped_[at(m.string)].store_state(*m.own, held)
               : free_[at(m.string)].store_state(*m.own, held);
    }
    // 3. The felts, now that every place is known.
    for (const Felt& f : felt_) {
      Cluster<T>& c = f.group < 0 ? *cluster_ : *cluster_->groups_[at(f.group)]->fast();
      c.set_contact_compression(f.contact, f.gap + closed_by(*cluster_, f));
    }
    inside_ = false;
  }
  /// Forgets the motion: the cluster's parts have been given another one, or are about to be.
  void drop() noexcept BDSM_NONBLOCKING { inside_ = pending_ = begun_ = false; }

  /// The motion is in here, and what the cluster's parts hold is an earlier one.
  [[nodiscard]] bool inside() const noexcept BDSM_NONBLOCKING { return inside_; }

  // =========================================================================================================
  // The audio path: a block
  // =========================================================================================================

  /// The next B samples, after(m) called after each of them, m = 0 .. B - 1: then the body's readers
  /// (pressure, element drives) and row_speed() are that sample's. Only while inside(). With Audit also
  /// last_audit(), 10 to 15 times the work.
  template <bool Audit = false, class After>
  void run(After&& after) noexcept BDSM_NONBLOCKING {
    if constexpr (Audit) open_books();
    // 1. Every string once: the last block's moves, and what it pushes in this one.
    for (int p = 0; p < pieces_; ++p) visit(p);
    pending_ = false;
    gather(piece_pushes_, pushes_);
    // 2. The bridge, sample by sample.
    for (int m = 0; m < B; ++m) {
      if (m % Body::kSamples == 0) next_of_body<Audit>();
      sample<Audit>(m);
      after(m);
    }
    pending_ = true;
    if constexpr (Audit) close_books();
  }

  /// Takes the last block's moves into the state, where they wait for the next one: then strings and body
  /// stand at the block's end. Somebody who asks for the state calls it; the next block costs one visit more,
  /// and its bits are the same. Nothing to do twice.
  void settle() noexcept BDSM_NONBLOCKING {
    if (!pending_) return;
    for (const Member& m : member_) {
      const double* d = row_of(row_moves_, m.row);
      m.damped ? damped_[at(m.string)].tail(d) : free_[at(m.string)].tail(d);
    }
    for (int p = 0; p < body_->parts(); ++p) body_->finish(p);
    body_->settle();
    pending_ = false;
  }

  // =========================================================================================================
  // Queries
  // =========================================================================================================

  /// The energy of the strings and the body [J], which is the cluster's: its hammers rest. Settles first.
  /// O(partials).
  [[nodiscard]] double energy() noexcept BDSM_NONBLOCKING {
    settle();
    double e = body_->energy();
    for (const Member& m : member_) e += energy_of(m);
    return e;
  }
  /// The energy of string s of the cluster [J]. Settles first.
  [[nodiscard]] double string_energy(int s) noexcept BDSM_NONBLOCKING {
    settle();
    for (const Member& m : member_)
      if (m.string == s) return energy_of(m);
    return 0.0;
  }
  /// String s's partials: their places, and their speeds as seen from the string's end. At the last block's
  /// start until settle().
  [[nodiscard]] const BlockPartials& string(int s) const noexcept {
    for (const Member& m : member_)
      if (m.string == s && m.damped) return damped_[at(s)];
    return free_[at(s)];
  }
  /// Row r's speed [m/s] and place [m] after the last sample; the strings' force on it in that sample [N].
  /// Rows as the cluster numbers them (Cluster::host_bank_port).
  [[nodiscard]] double row_speed(int r) const noexcept BDSM_NONBLOCKING { return speed_[at(r)]; }
  [[nodiscard]] double row_place(int r) const noexcept BDSM_NONBLOCKING { return place_[at(r)]; }
  [[nodiscard]] double row_force(int r) const noexcept BDSM_NONBLOCKING { return -pull_[at(r)]; }
  [[nodiscard]] int rows() const noexcept { return rows_; }
  [[nodiscard]] int strings() const noexcept { return strings_; }
  /// The body under the strings.
  [[nodiscard]] const Body& body() const noexcept { return *body_; }
  /// The books of the last audited block.
  [[nodiscard]] const ClusterBlockAudit& last_audit() const noexcept { return audit_; }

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
    double weight = 1.0;         ///< w: its end moves with w times the row
    double offset = 0.0;         ///< its end's place less w times the row's [m]: a rounding, or 0
    bool damped = false;         ///< its damper lies on it: it goes by its damped tables
  };
  /// Some strings of one row, neighbours in member_, that are visited one after the other and have sums of
  /// their own.
  struct Piece {
    int row = 0;    ///< their row
    int first = 0;  ///< the first of them in member_
    int count = 0;  ///< how many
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

  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  static constexpr int padded(int rows) noexcept { return (rows + kLane - 1) / kLane * kLane; }
  /// Row r's B numbers, and sample m's stride_ ones, of an array that goes by the one or the other.
  [[nodiscard]] static double* row_of(std::span<double> x, int r) noexcept BDSM_NONBLOCKING {
    return x.data() + at(r) * kB;
  }
  [[nodiscard]] double* sample_of(std::span<double> x, int m) const noexcept BDSM_NONBLOCKING {
    return x.data() + at(m) * at(stride_);
  }
  /// The strings of piece p.
  [[nodiscard]] std::span<const Member> in_piece(int p) const noexcept BDSM_NONBLOCKING {
    return member_.subspan(at(piece_[at(p)].first), at(piece_[at(p)].count));
  }

  // =========================================================================================================
  // Building
  // =========================================================================================================

  static constexpr std::size_t kRowColumns = 13;   ///< arrays of a number for each row
  static constexpr std::size_t kBlockColumns = 5;  ///< arrays of B numbers for each row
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
    port_ = arena.alloc<int>(at(rows_));
    std::span<double>* const by_row[] = {&place_, &rest_, &speed_, &spring_, &bias_,   &z_,     &alone_,
                                         &pull_,  &load_, &delta_, &later_,  &place0_, &speed0_};
    static_assert(std::size(by_row) == kRowColumns);
    for (std::span<double>* x : by_row) *x = arena.alloc<double>(r);
    my_ = arena.alloc<double>(r * r);
    std::span<double>* const by_block[] = {&answers_, &moves_, &pushes_, &row_moves_, &walked_};
    static_assert(std::size(by_block) == kBlockColumns);
    for (std::span<double>* x : by_block) *x = arena.alloc<double>(kB * r);
    piece_answers_ = arena.alloc<double>(kB * n);
    piece_pushes_ = arena.alloc<double>(kB * n);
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
  /// What the places of a felt's parts add up to in cluster c [m]: sum over its terms of the coefficient
  /// times the part's place at its port. A string's place at a port is its partials' plus psi times its
  /// end's.
  [[nodiscard]] static double closed_by(const Cluster<T>& c, const Felt& f) noexcept BDSM_NONBLOCKING {
    const Cluster<T>& own = f.group < 0 ? c : *c.groups_[at(f.group)]->fast();
    const auto& contact = own.contacts_[at(f.contact)];
    double x = 0.0;
    for (int t = 0; t < contact.count; ++t) {
      const Term& term = own.terms_[at(contact.first + t)];
      const auto& p = own.ports_[at(term.port)];
      if (p.kind == 0) {
        x = fmadd(term.coeff, own.banks_[static_cast<std::size_t>(p.owner)]->port_displacement(p.port), x);
        continue;
      }
      const CBString<T>& s = *own.strings_[static_cast<std::size_t>(p.owner)].s;
      const double end = f.group < 0 ? s.u_b() : end_of(*c.groups_[at(f.group)], p.owner);
      x = fmadd(term.coeff, fmadd(s.psi(p.port), end, s.bank().port_displacement(p.port)), x);
    }
    return x;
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
    double* const y = row_of(piece_answers_, p);
    std::fill_n(y, kB, 0.0);
    for (const Member& m : in_piece(p)) {
      const auto& h = m.damped ? damped_[at(m.string)].answers() : free_[at(m.string)].answers();
      for (std::size_t l = 0; l < kB; ++l) y[l] += h[l];
    }
  }
  /// Every string of piece p: the last block's moves into its state, and its pushes in the coming block into
  /// the piece's. It writes nothing that belongs to another piece.
  void visit(int p) noexcept BDSM_NONBLOCKING {
    const int r = piece_[at(p)].row;
    const double* const moves = row_of(row_moves_, r);
    double* const pushes = row_of(piece_pushes_, p);
    std::fill_n(pushes, kB, 0.0);
    for (const Member& m : in_piece(p)) {
      if (m.damped) {
        BlockDampedString<B>& s = damped_[at(m.string)];
        if (pending_) s.tail(moves);
        s.head(speed_[at(r)], pushes);
      } else {
        BlockString<B>& s = free_[at(m.string)];
        if (pending_) s.tail(moves);
        s.head(pushes);
      }
    }
  }
  /// The pieces' B numbers added up for each row, in the order of the pieces, and laid out by samples.
  void gather(std::span<const double> pieces, std::span<double> by_sample) noexcept BDSM_NONBLOCKING {
    for (double& x : by_sample) x = 0.0;
    for (int p = 0; p < pieces_; ++p) {
      const double* const x = pieces.data() + at(p) * kB;
      const int r = piece_[at(p)].row;
      for (int m = 0; m < B; ++m) sample_of(by_sample, m)[r] += x[m];
    }
  }
  /// The body's next block begins: its modes take in the forces of the one before and run ahead.
  void begin_body() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < body_->parts(); ++p) body_->part(p);
    body_->begin();
  }
  /// The same at its turn within a block (enter() has begun the very first one). Audit: with its books.
  template <bool Audit>
  void next_of_body() noexcept BDSM_NONBLOCKING {
    if (begun_) {
      begun_ = false;
      return;
    }
    if constexpr (Audit) {
      for (int p = 0; p < body_->parts(); ++p) body_->template part<true>(p);
      body_->begin();
      book_body();
    } else {
      begin_body();
    }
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
  template <bool Audit>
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
    body_->template push<Audit>(body_push_.data());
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
    if constexpr (Audit) std::copy_n(pull_.data(), rows_, sample_of(pushes_, m));  // for close_books()
  }

  // =========================================================================================================
  // The audit
  // =========================================================================================================

  /// The energy of string m [J], strings and body settled.
  [[nodiscard]] double energy_of(const Member& m) const noexcept BDSM_NONBLOCKING {
    const double u = fmadd(m.weight, place_[at(m.row)], m.offset);
    const double v = m.weight * speed_[at(m.row)];
    return m.damped ? damped_[at(m.string)].energy(u, v) : free_[at(m.string)].energy(u, v);
  }
  /// Before an audited block: the energy, and where the rows are.
  void open_books() noexcept BDSM_NONBLOCKING {
    audit_ = ClusterBlockAudit{};
    audit_.before = energy();
    std::copy_n(place_.data(), rows_, place0_.data());
    std::copy_n(speed_.data(), rows_, speed0_.data());
  }
  /// The body's last block into the books.
  void book_body() noexcept BDSM_NONBLOCKING {
    const auto& a = body_->audit();
    audit_.dissipated += a.dissipated;
    audit_.high_band_dissipated += a.element_dissipated;
    audit_.gross_work += a.gross_work;
  }
  /// After it: every string once more, sample by sample, and its tail with that; the body's; the energy.
  void close_books() noexcept BDSM_NONBLOCKING {
    for (double& x : walked_) x = 0.0;
    for (const Member& m : member_) {
      BlockAudit<B> a;
      const double* const moves = row_of(row_moves_, m.row);
      const double u = fmadd(m.weight, place0_[at(m.row)], m.offset), v = m.weight * speed0_[at(m.row)];
      m.damped ? damped_[at(m.string)].audited_tail(moves, u, v, a)
               : free_[at(m.string)].audited_tail(moves, u, v, a);
      for (std::size_t i = 0; i < kB; ++i) {
        const double work = T_ * a.reaction[i] * a.end_speed[i], lost = a.dissipated[i] + a.felt[i];
        const double off = std::fabs(a.energy[i + 1] - a.energy[i] - work + lost);
        const double scale = std::fmax(std::fmax(a.energy[i], a.energy[i + 1]), std::fabs(work) + lost);
        if (scale > 0.0) audit_.sample_error = std::fmax(audit_.sample_error, off / scale);
        audit_.dissipated += lost;
        audit_.damper_dissipated += a.felt[i];
        audit_.gross_work += std::fabs(work);
        double& y = walked_[i * at(stride_) + at(m.row)];
        y = fmadd(m.weight, a.reaction[i], y);
      }
      audit_.apart = std::fmax(audit_.apart, a.apart);
    }
    // What the strings push, one by one and as the bridge was solved with it (sample() left that in pushes_).
    double off = 0.0, most = 0.0;
    for (int m = 0; m < B; ++m)
      for (int r = 0; r < rows_; ++r) {
        const double pull = sample_of(pushes_, m)[r];
        off = std::fmax(off, std::fabs(sample_of(walked_, m)[r] - pull));
        most = std::fmax(most, std::fabs(pull));
      }
    audit_.push_error = most > 0.0 ? off / most : off;
    for (int p = 0; p < body_->parts(); ++p) body_->template finish<true>(p);
    body_->settle();
    book_body();
    pending_ = false;
    audit_.after = energy();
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
  double T_ = 0.0;                 ///< the sample [s]
  double h_ = 0.0;                 ///< half of it
  bool ready_ = false;             ///< ready()
  bool inside_ = false;            ///< inside()
  bool pending_ = false;           ///< the last block's moves wait to be taken into the state
  bool begun_ = false;             ///< the body's coming block has been begun (enter())

  std::span<BlockString<B>> free_;          ///< per string of the cluster its tables, no damper on it
  std::span<BlockDampedString<B>> damped_;  ///< ... and under its damper (uninitialized without one)
  std::span<Member> member_;                ///< the strings, row by row
  std::span<Piece> piece_;                  ///< the first pieces_ of them: all pieces, row by row
  std::span<Felt> felt_;                    ///< the hammers' felts
  std::span<int> port_;                     ///< per row its port of the host

  // One number for each row, zeros from rows_ to stride_.
  std::span<double> place_, rest_;     ///< its place u [m], and what the last addition's rounding left of it
  std::span<double> speed_;            ///< its speed v [m/s]
  std::span<double> spring_, bias_;    ///< K [N/m]; the pull of its strings' offsets [N]
  std::span<double> z_;                ///< Z [kg/s]
  std::span<double> alone_, delta_;    ///< a and d of the sample [m/s]
  std::span<double> pull_, load_;      ///< R, then Z d + R [N]; Z a + R [N]
  std::span<double> later_;            ///< the short sum [N]
  std::span<double> place0_, speed0_;  ///< an audit's: u and v at the block's start

  std::span<double> my_;  ///< M Y, column by column with stride_ [m/(N s)]

  // B numbers for each row, laid out by samples (stride_ apart) for the bridge.
  std::span<double> answers_;                       ///< h_l, l = 0 .. B - 1 (h_0 = 0) [N s/m]
  std::span<double> pushes_;                        ///< the heads' pushes p [N]
  std::span<double> moves_;                         ///< the block's moves d [m/s]
  std::span<double> walked_;                        ///< an audit's: the strings' pulls sample by sample [N]
  std::span<double> row_moves_;                     ///< the moves again, each row's one after the other
  std::span<double> piece_answers_, piece_pushes_;  ///< B numbers for each piece: its share of h and p

  std::span<double> body_free_, body_push_;  ///< a and e by the host's ports
  ClusterBlockAudit audit_;                  ///< last_audit()
};

}  // namespace bdsm
