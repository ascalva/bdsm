#pragma once
// -- Resonators / BlockString: a free string that takes B samples at a time ---------------------------------
// OBJECT:    one polarization of a string on which nothing acts but its bridge end, for blocks of B samples:
//            the table of its partials (the numbers of the map over a block and the state), its answers to
//            the bridge's moves inside a block, its energy, and an audit that takes a block sample by sample
//            beside.
// INVARIANT: the same step as the engine's own string (CBString at the host's rate, or in K small steps a
//            sample as a sub-stepped key's), exactly in exact arithmetic; every number of the table is worked
//            out with 32 digits from the bank's coefficients and rounded once; the state is physical, a
//            partial's place and speed, at a block's edges; the audio-path functions never allocate, lock or
//            call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_strings.cpp (against the step in 32 digits, at every sample and block's edge;
//            against CBString and against a sub-stepped key; the engine's energy; the audit's balance);
//            structural (one builder makes every table: make_block_tables); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0017 3.1, 3.2, A.1, A.3 (blocks, what they may change, the formulas, the rounding);
//            block_kernels.hpp (the passes over the table, and how a block runs); cb_string.hpp (the string:
//            fixed-end modes, the end's inertia and stiffness); junctions/substep.hpp (small steps inside a
//            sample); la/dd.hpp (32 digits).
//
// What a block needs to know of a string. The string is the engine's: partials between fixed ends, carried
// along by a bridge end that moves (cb_string.hpp). In a sample in which nothing else touches it, partial n
// is a 2 x 2 map of its place and speed, plus what the end's move does to it. This file turns the bank's
// numbers into that map and its companions; block_kernels.hpp runs them.
//
// The state's frame. The place q_n is the bank's. The speed v_n is counted from the end's speed at the
// block's edge, which is how CBString holds it. A sub-stepped key's fast string holds it relative to the mean
// speed vhat of the end in the last sample, so the two differ by c_n (v_b - vhat); load_state and store_state
// take that difference.
//
//   m_n, k_n   the partial's mass [kg] and stiffness [N/m]
//   M_n        its inertial coupling to the end (M_qb,n: the weight of the beta port) [kg];  c_n = M_n / m_n
//   w          the string's share of its row's speed: the end moves with w f, f the row's speed
//   d          the change of the row's speed in the sample [m/s]
//
// One sample. In K small steps of tau = T / K (K = 1 for a string at the host's rate) the end keeps its mean
// speed, v_b + w d / 2. Half the change of the end's speed comes before the small steps and half after them,
// and each half takes c_n w d / 2 off the partial's speed (substep.hpp, "The held flow and the node jump"):
//
//   A   = (one small step)^K                          the map of (q, v) over the sample
//   b   = -(w / 2) c_n (A_qv, 1 + A_vv)               what the end's move leaves in (q, v)
//   g   = (w M_n / T) (A_vq, A_vv - 1)                the push on the row [N] per place and speed
//
// The push is the change of the partial's part of the string's momentum, M_n v_n, over the sample, the end's
// speed standing still (hybrid_terms in cb_string.hpp: (P_free - P_now) / T). The rest of what the row feels
// belongs to the string as a whole and stays with whoever solves the bridge: the end's spring K_bb and the
// immediate answer Z d. At K = 1 the engine writes b through the bank's y0, b = -(w M_n y0 / T) (h, 1) with
// h = T / 2; it is the same number but for its last digit, and the table takes the engine's.
//
// The answers. h(r) = sum_n g A^(r-1) b is the string's push r samples after a unit move of the row: r = 1 to
// B - 1 are needed in a block. Strings on the same row share the row's moves, so their answers can be added.
//
// Why 32 digits, and rounded once. A^16 formed in double carries the rounding of four products, and it would
// be applied in every block. With tables in plain double, and no differences for slow partials, the error
// over the first millisecond was 1.8 times the engine's own; as it is here, a third of it (ADR-0017 A.3).
//
// Slow partials. Those that turn by less than kSlowAngle in a sample go by differences (block_kernels.hpp).
// At 48 kHz that is below 1.9 kHz, a quarter of the piano's partials. Whole chunks are of one kind, so every
// chunk up to the last one with a slow partial goes that way. Strings have their partials in rising order,
// which keeps that at the least; in another order nothing would be wrong, only slower.
//
// Energy. With u_b and v_b the end's place and speed, the string stores (ADR-0001 3.2)
//
//   H = sum_n (m_n v_n^2 + k_n q_n^2) / 2 + v_b sum_n M_n v_n + M_bb v_b^2 / 2 + K_bb u_b^2 / 2
//
// at a block's edges, the same as the engine's string there. Inside a block the state is not known, which is
// where the time goes that a block saves. The audit fills that in when asked: it takes the block's samples
// one by one, small step by small step, beside the tail. Per sample it gives the energy, the loss and the
// force on the end, which must balance, H+ - H = T Rbar vbar_b - D, and it says how far its last state lies
// from the tail's.
//
// Cost and memory. A table takes 160 bytes a partial, and 56 more for the energy and the audit, which the
// audio path does not read otherwise. Making it takes about 0.6 us a partial.
//
// Not here: strings with a damper or a hammer on them (ADR-0017 A.2 and 3.3); the bridge, and which strings
// share a row; the choice which strings go in blocks and when; the bank's own coefficients (mode_design.hpp).

#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// What a table is made from
// ===========================================================================================================

/// The angle per sample below which a partial goes by differences [rad]: 1.9 kHz at 48 kHz.
inline constexpr double kSlowAngle = 0.25;

/// A free string's partials as its bank keeps them, one column each, and the string's place in the sample.
/// The columns are the BlockString's own copy: the table, the energy and the audit come from them.
struct BlockSource {
  std::span<double> c_q;    ///< -(new speed) per (q + h v) in a small step [1/s] (ModalBank::c_q)
  std::span<double> delta;  ///< the share of the speed that a small step takes off (ModalBank::delta)
  std::span<double> y0;     ///< speed per newton in a small step [s/kg] (ModalBank::y0)
  std::span<double> mass;   ///< m_n [kg]
  std::span<double> end;    ///< M_n [kg]: the weight of the beta port
  int steps = 1;            ///< K, the small steps in a sample
  double half = 0.0;        ///< h, half a small step [s]
  double sample = 0.0;      ///< T, the sample [s]
  double weight = 1.0;      ///< w, the string's share of its row's speed
};

/// Fills a table's coefficient columns (all but place and speed) and the answers h(1) .. h(B - 1) (answers[0]
/// is 0) from `source`, in 32 digits, each rounded once (the overview's formulas). Returns how many of the
/// chunks go by differences. Plan time; allocates nothing.
template <int B>
int make_block_tables(const BlockSource& source, std::span<double> table,
                      std::span<double, B> answers) noexcept;

// ===========================================================================================================
// The audit's record
// ===========================================================================================================

/// One block of a string taken sample by sample: what the balance needs, per sample
/// (BlockString::audited_tail).
template <int B>
struct BlockAudit {
  std::array<double, B + 1> energy{};  ///< H at the block's start and after each sample [J]
  std::array<double, B> dissipated{};  ///< D, the partials' loss in each sample, >= 0 [J]
  std::array<double, B> reaction{};    ///< Rbar, the force of the bridge on the string's end [N]
  std::array<double, B> end_speed{};   ///< vbar_b, the mean speed of the string's end [m/s]
  /// How far the state taken sample by sample lies from the tail's at the block's end: the square root of the
  /// energy of the difference over the energy of the partials (0 if they are at rest).
  double apart = 0.0;
};

// ===========================================================================================================
// BlockString
// ===========================================================================================================

/// One free string polarization in blocks of B samples: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from a prepared CBString, load_state; then per block tail_head (or
/// head for the first and tail for the last); energy and store_state at a block's edge. It owns no memory:
/// its columns are views of the arena, which must outlive it. One thread at a time; build and init at plan
/// time.
template <int B>
class BlockString {
 public:
  /// The samples in a block.
  static constexpr int kBlock = B;

  /// An uninitialized string (partials() 0) until init.
  BlockString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  BlockString(const BlockString&) = delete;
  BlockString& operator=(const BlockString&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials.
  static std::size_t required_bytes(int partials) noexcept {
    if (partials < 1) return 0;
    const auto n = static_cast<std::size_t>(partials);
    return Arena::bytes_for<double>(chunks_for(partials) * static_cast<std::size_t>(kBlockChunk)) +
           kOwnColumns * Arena::bytes_for<double>(n);
  }

  /// Carves the table and the columns behind it from the arena, for `partials` partials, all at rest and all
  /// coefficients zero. invalid_argument for partials < 1 (the arena untouched), out_of_memory if they do not
  /// fit; after a failure the string is uninitialized. Plan time.
  Status init(Arena& arena, int partials) noexcept {
    partials_ = 0;
    built_ = false;
    if (partials < 1) return Status::invalid_argument;
    const auto n = static_cast<std::size_t>(partials);
    table_ = arena.alloc<double>(chunks_for(partials) * static_cast<std::size_t>(kBlockChunk));
    for (std::span<double>* column :
         {&source_.c_q, &source_.delta, &source_.y0, &source_.mass, &source_.end, &walk_q_, &walk_v_})
      *column = arena.alloc<double>(n);
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    chunks_ = static_cast<int>(chunks_for(partials));
    slow_ = 0;
    answers_ = {};
    return Status::ok;
  }

  /// Makes the table of the free string `string`, which takes `steps` small steps in a sample of `sample_s`
  /// seconds (1 for a string at the host's rate; K for a sub-stepped key's fast string) and hangs on its row
  /// with weight `weight`. The state is left alone.
  ///
  /// invalid_argument, changing nothing, unless the string is prepared, has partials() modes and no dashpot
  /// engaged, and steps, sample_s and weight are what a step can have (1 to CBString::kMaxSteps; positive;
  /// finite). Again after every change of the string's coefficients. Plan time.
  template <class T>
  Status build(const CBString<T>& string, int steps, double sample_s, double weight) noexcept {
    const ModalBank<T>& bank = string.bank();
    if (partials_ == 0 || !string.prepared() || string.dashpot_engaged() || bank.modes() != partials_ ||
        steps < 1 || steps > CBString<T>::kMaxSteps || !(sample_s > 0.0) || !std::isfinite(sample_s) ||
        !std::isfinite(weight))
      return Status::invalid_argument;
    const int beta = string.beta_port();
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      source_.c_q[i] = bank.c_q(n);
      source_.delta[i] = bank.delta(n);
      source_.y0[i] = bank.y0(n);
      source_.mass[i] = bank.mass(n);
      source_.end[i] = bank.weight(beta, n);
    }
    source_.steps = steps;
    source_.half = 0.5 * bank.step();
    source_.sample = sample_s;
    source_.weight = weight;
    m_bb_ = string.boundary_mass();
    k_bb_ = string.boundary_stiffness();
    schur_ = string.schur_mass();
    slow_ = make_block_tables<B>(source_, table_, std::span<double, B>(answers_));
    built_ = true;
    return Status::ok;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ---------------------------------------------------------------------------------------------------------

  /// Adds what the string will push on its row in each of the next B samples, if the row's speed stays as it
  /// is, to pushes [N] (w (P_free - P_now) / T). For a string's first block; later tail_head does it.
  void head(double* pushes) noexcept BDSM_NONBLOCKING {
    block_pass<B, false, true>(table_.data(), chunks_, slow_, nullptr, pushes);
  }
  /// Takes the row's B moves of the block that ends, the changes of its speed [m/s], into the state. For a
  /// string's last block.
  void tail(const double* moves) noexcept BDSM_NONBLOCKING {
    block_pass<B, true, false>(table_.data(), chunks_, slow_, moves, nullptr);
  }
  /// tail(moves), then head(pushes), in one visit.
  void tail_head(const double* moves, double* pushes) noexcept BDSM_NONBLOCKING {
    block_pass<B, true, true>(table_.data(), chunks_, slow_, moves, pushes);
  }
  /// The string's answers h(r), r = 1 .. B - 1 [N s/m], at index r (index 0 holds 0): what it pushes r
  /// samples after the row's speed has changed by one. block_answer sums them against a block's moves.
  [[nodiscard]] const std::array<double, B>& answers() const noexcept { return answers_; }

  // ---------------------------------------------------------------------------------------------------------
  // The state, at a block's edge
  // ---------------------------------------------------------------------------------------------------------

  /// Partial n's place [m].
  [[nodiscard]] double position(int n) const noexcept BDSM_NONBLOCKING { return *cell(kPlace, n); }
  /// Partial n's speed as seen from the string's end [m/s].
  [[nodiscard]] double velocity(int n) const noexcept BDSM_NONBLOCKING { return *cell(kSpeed, n); }
  /// Sets partial n's place [m] and speed [m/s] as seen from the string's end.
  void set_state(int n, double q, double v) noexcept BDSM_NONBLOCKING {
    *cell(kPlace, n) = q;
    *cell(kSpeed, n) = v;
  }

  /// Takes the state of the string's bank. `held` is by how much the end's speed now is above the one that
  /// the bank's speeds are counted from [m/s]: 0 for a string at the host's rate, v_b - vhat for a
  /// sub-stepped key's (SubstepString: slow.v_b - vhat). The string must be the one it was built from.
  template <class T>
  void load_state(const CBString<T>& string, double held) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n)
      set_state(n, string.bank().position(n), fmadd(-share(n), held, string.bank().velocity(n)));
  }
  /// Gives the state back to the string's bank, whose speeds count from `held` below the end's speed now.
  template <class T>
  void store_state(CBString<T>& string, double held) const noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n)
      string.bank().set_state(n, position(n), fmadd(share(n), held, velocity(n)));
  }

  // ---------------------------------------------------------------------------------------------------------
  // Energy
  // ---------------------------------------------------------------------------------------------------------

  /// The string's energy [J] at a block's edge, with its end at place u_b [m] and speed v_b [m/s] (w times
  /// the row's): the overview's H, the engine's CBString::energy there. O(partials); not for every sample.
  [[nodiscard]] double energy(double u_b, double v_b) const noexcept BDSM_NONBLOCKING {
    return stored([this](int n) noexcept BDSM_NONBLOCKING { return position(n); },
                  [this](int n) noexcept BDSM_NONBLOCKING { return velocity(n); }, u_b, v_b);
  }

  /// tail(moves), and beside it the same block sample by sample into `audit`; u_b [m] and v_b [m/s] are the
  /// end's place and speed at the block's start. The state is the tail's, bit for bit, whether audited or
  /// not.
  ///
  /// In double and small step by small step, as the engine's string goes: some B times a tail's work. Audio
  /// thread, when asked for.
  void audited_tail(const double* moves, double u_b, double v_b,
                    BlockAudit<B>& audit) noexcept BDSM_NONBLOCKING {
    // 1. A copy of the state walks through the block.
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      walk_q_[i] = position(n);
      walk_v_[i] = velocity(n);
    }
    audit = {};
    audit.energy[0] = walk_energy(u_b, v_b);
    const double T = source_.sample;
    for (int m = 0; m < B; ++m) {
      const auto i = static_cast<std::size_t>(m);
      const double d = source_.weight * moves[m];  // the change of the end's speed
      const Walked w = walk_sample(d);
      const double mean = fmadd(0.5, d, v_b);
      // The end's own equation (substep.hpp, "The slow equation"): its bare mass, its spring, the momentum
      // that the partials took up.
      audit.reaction[i] = schur_ * d / T + k_bb_ * fmadd(0.5 * T, mean, u_b) + w.momentum / T;
      audit.dissipated[i] = w.loss;
      audit.end_speed[i] = mean;
      u_b = fmadd(T, mean, u_b);
      v_b += d;
      audit.energy[i + 1] = walk_energy(u_b, v_b);
    }
    // 2. The tail itself, and how far apart the two states are.
    tail(moves);
    double off = 0.0;
    double all = 0.0;
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      const double dq = walk_q_[i] - position(n);
      const double dv = walk_v_[i] - velocity(n);
      const double k = stiffness(n);
      off += source_.mass[i] * dv * dv + k * dq * dq;
      all += source_.mass[i] * velocity(n) * velocity(n) + k * position(n) * position(n);
    }
    audit.apart = all > 0.0 ? std::sqrt(off / all) : 0.0;
  }

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The number of partials (0 until init).
  [[nodiscard]] int partials() const noexcept { return partials_; }
  /// build() has succeeded since the last init().
  [[nodiscard]] bool built() const noexcept { return built_; }
  /// The chunks of the table, and how many of them, the first, go by differences.
  [[nodiscard]] int chunks() const noexcept { return chunks_; }
  [[nodiscard]] int slow_chunks() const noexcept { return slow_; }
  /// The table (block_kernels.hpp's columns), for block_pass at another width.
  [[nodiscard]] std::span<double> table() noexcept { return table_; }
  /// What the table was made from.
  [[nodiscard]] const BlockSource& source() const noexcept { return source_; }

 private:
  // ---------------------------------------------------------------------------------------------------------
  // Internals
  // ---------------------------------------------------------------------------------------------------------

  /// The columns of one double a partial beside the table: the five of BlockSource, and the audit's state.
  static constexpr std::size_t kOwnColumns = 7;

  /// The chunks that hold `partials` partials, the last one filled up with inert places.
  static constexpr std::size_t chunks_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes);
  }
  /// Where partial n's number in a column of the table is.
  [[nodiscard]] double* cell(int column, int n) const noexcept BDSM_NONBLOCKING {
    return table_.data() + n / kBlockLanes * kBlockChunk + column * kBlockLanes + n % kBlockLanes;
  }
  /// c_n = M_n / m_n: what of the end's speed partial n takes.
  [[nodiscard]] double share(int n) const noexcept BDSM_NONBLOCKING {
    const auto i = static_cast<std::size_t>(n);
    return source_.end[i] / source_.mass[i];
  }
  /// k_n [N/m], from the step's own numbers: c_q = tau k_n / (m_n D) and y0 = tau / (m_n D), with the same D.
  [[nodiscard]] double stiffness(int n) const noexcept BDSM_NONBLOCKING {
    const auto i = static_cast<std::size_t>(n);
    return source_.c_q[i] / source_.y0[i];
  }

  /// H of the state whose partial n is at place q(n) with speed v(n).
  template <class Q, class V>
  [[nodiscard]] double stored(Q&& q, V&& v, double u_b, double v_b) const noexcept BDSM_NONBLOCKING {
    double own = 0.0;
    double momentum = 0.0;
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      const double qn = q(n);
      const double vn = v(n);
      own = fmadd(source_.mass[i] * vn, vn, fmadd(stiffness(n) * qn, qn, own));
      momentum = fmadd(source_.end[i], vn, momentum);
    }
    return 0.5 * (own + m_bb_ * v_b * v_b + k_bb_ * u_b * u_b) + v_b * momentum;
  }
  /// H of the audit's walking state.
  [[nodiscard]] double walk_energy(double u_b, double v_b) const noexcept BDSM_NONBLOCKING {
    return stored([this](int n) noexcept BDSM_NONBLOCKING { return walk_q_[static_cast<std::size_t>(n)]; },
                  [this](int n) noexcept BDSM_NONBLOCKING { return walk_v_[static_cast<std::size_t>(n)]; },
                  u_b, v_b);
  }

  /// What a sample of the audit's walk gives.
  struct Walked {
    double loss = 0.0;      ///< the partials' dissipation [J]
    double momentum = 0.0;  ///< what sum M_n v_n gained in the small steps [kg m/s]
  };
  /// Moves the walking state on by a sample in which the end's speed changes by d [m/s].
  Walked walk_sample(double d) noexcept BDSM_NONBLOCKING {
    Walked w;
    const double h = source_.half;
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      const double kick =
          -0.5 * share(n) * d;  // half the end's change before the small steps, half after them
      const double loss = 2.0 * h * source_.delta[i] / source_.y0[i];  // tau times the damping [kg]
      double q = walk_q_[i];
      double v = walk_v_[i] + kick;
      const double before = v;
      for (int j = 0; j < source_.steps; ++j) {
        const double v1 = v - fmadd(source_.c_q[i], fmadd(h, v, q), source_.delta[i] * v);
        q = fmadd(h, v + v1, q);
        const double mean = 0.5 * (v + v1);
        w.loss = fmadd(loss * mean, mean, w.loss);
        v = v1;
      }
      w.momentum = fmadd(source_.end[i], v - before, w.momentum);
      walk_q_[i] = q;
      walk_v_[i] = v + kick;
    }
    return w;
  }

  std::span<double> table_;          ///< the chunks of columns, the state among them
  BlockSource source_;               ///< the bank's numbers, and the string's place in the sample
  std::span<double> walk_q_;         ///< the audit's walking state: places [m]
  std::span<double> walk_v_;         ///< and speeds [m/s]
  std::array<double, B> answers_{};  ///< h(r) at r [N s/m]
  double m_bb_ = 0.0;                ///< the end's mass M_bb [kg]
  double k_bb_ = 0.0;                ///< the end's stiffness K_bb [N/m]
  double schur_ = 0.0;               ///< S, the mass that the partials leave at the end [kg]
  int partials_ = 0;                 ///< how many
  int chunks_ = 0;                   ///< of the table
  int slow_ = 0;                     ///< the first of them, by differences
  bool built_ = false;               ///< build() has succeeded
};

}  // namespace bdsm
