#pragma once
// -- Resonators / BlockPartials: a string's partials in a block table, whatever acts on them ----------------
// OBJECT:    what every string that goes in blocks has in common: its own copy of the bank's numbers, the
//            place and speed of each partial inside a table of chunks, the way to and from the string's bank,
//            and the string's energy at a block's edge.
// INVARIANT: the state is physical, a partial's place and its speed as seen from the string's end; place and
//            speed are a chunk's first two columns in every kind of table, so a string can go from one kind
//            to another by copying them; the audio-path functions never allocate, lock or call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_strings.cpp and test_block_dampers.cpp (states to and from a bank, the
//            energy against the engine's); structural (a kind of string derives from this and adds its
//            table).
// SEE:       block_tables.hpp (BlockString, a free string); block_touch.hpp and junctions/block_damper.hpp (a
//            string that a damper rests on); block_kernels.hpp (chunks, and the columns kPlace and kSpeed);
//            cb_string.hpp (the string: fixed-end modes, the end's inertia and stiffness).
//
// The state's frame. The place q_n is the bank's. The speed v_n is counted from the end's speed at the
// block's edge, which is how CBString holds it. A sub-stepped key's fast string holds it relative to the mean
// speed vhat of the end in the last sample, so the two differ by c_n (v_b - vhat); load_state and store_state
// take that difference.
//
//   m_n, k_n   the partial's mass [kg] and stiffness [N/m]
//   M_n        its inertial coupling to the end (M_qb,n: the weight of the beta port) [kg];  c_n = M_n / m_n
//
// Energy. With u_b and v_b the end's place and speed, the string stores (ADR-0001 3.2)
//
//   H = sum_n (m_n v_n^2 + k_n q_n^2) / 2 + v_b sum_n M_n v_n + M_bb v_b^2 / 2 + K_bb u_b^2 / 2
//
// at a block's edges, the same as the engine's string there. Inside a block the state is not known, which is
// where the time goes that a block saves.
//
// Not here: the tables' coefficients, the passes over them, what acts on the string.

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

/// The angle per step below which a partial goes by differences (block_kernels.hpp) [rad]: 1.9 kHz for steps
/// of a sample at 48 kHz.
inline constexpr double kSlowAngle = 0.25;

/// A string's partials as its bank keeps them, one column each, and the string's place in the sample. The
/// columns are the block string's own copy: its table, its energy and its audit come from them.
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

/// The partials of one string polarization in a block table: the overview at the top of this file.
///
/// A base for the kinds of block strings, which carve their storage with carve() and take a string's numbers
/// with take(). It owns no memory. One thread at a time.
class BlockPartials {
 public:
  /// Not copyable: a copy would be a second view of the same storage.
  BlockPartials(const BlockPartials&) = delete;
  BlockPartials& operator=(const BlockPartials&) = delete;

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
  /// Takes the state of `other`, which has as many partials: the same string in another kind of table.
  void copy_state(const BlockPartials& other) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n) set_state(n, other.position(n), other.velocity(n));
    still_the_rest();
  }

  /// Takes the state of the string's bank. `held` is by how much the end's speed now is above the one that
  /// the bank's speeds are counted from [m/s]: 0 for a string at the host's rate, v_b - vhat for a
  /// sub-stepped key's (SubstepString: slow.v_b - vhat). The string must be the one it was built from.
  template <class T>
  void load_state(const CBString<T>& string, double held) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n)
      set_state(n, string.bank().position(n), fmadd(-share(n), held, string.bank().velocity(n)));
    still_the_rest();
  }
  /// Gives the state back to the string's bank, whose speeds count from `held` below the end's speed now.
  template <class T>
  void store_state(CBString<T>& string, double held) const noexcept BDSM_NONBLOCKING {
    string.bank().set_states(
        [this](int n) noexcept BDSM_NONBLOCKING { return position(n); },
        [this, held](int n) noexcept BDSM_NONBLOCKING { return fmadd(share(n), held, velocity(n)); });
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

  // ---------------------------------------------------------------------------------------------------------
  // The walk: the state inside a block, when somebody asks for it
  // ---------------------------------------------------------------------------------------------------------
  // A copy of the state that goes through the open block sample by sample beside the table (the kinds of
  // string have the step, walk()). It costs what a string costs that is stepped, and the table does not
  // notice.

  /// The walk begins at the table's state.
  void begin_walk() noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      walk_q_[i] = position(n);
      walk_v_[i] = velocity(n);
    }
  }
  /// Partial n's place [m], and its speed as seen from the string's end [m/s], where the walk is.
  [[nodiscard]] double walk_position(int n) const noexcept BDSM_NONBLOCKING {
    return walk_q_[static_cast<std::size_t>(n)];
  }
  [[nodiscard]] double walk_velocity(int n) const noexcept BDSM_NONBLOCKING {
    return walk_v_[static_cast<std::size_t>(n)];
  }
  /// energy() where the walk is, with the end there at place u_b [m] and speed v_b [m/s].
  [[nodiscard]] double walk_energy(double u_b, double v_b) const noexcept BDSM_NONBLOCKING {
    return stored([this](int n) noexcept BDSM_NONBLOCKING { return walk_position(n); },
                  [this](int n) noexcept BDSM_NONBLOCKING { return walk_velocity(n); }, u_b, v_b);
  }
  /// How far the walk's state lies from the table's: the square root of the energy of the difference over the
  /// energy of the partials (0 if they are at rest).
  [[nodiscard]] double walk_apart() const noexcept BDSM_NONBLOCKING {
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
    return all > 0.0 ? std::sqrt(off / all) : 0.0;
  }
  /// The table's state is from now on the walk's: for a string that leaves its block before the block's end.
  void take_walk() noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n) set_state(n, walk_position(n), walk_velocity(n));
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
  /// The table, for the kernels at another width.
  [[nodiscard]] std::span<double> table() noexcept { return table_; }
  /// What the table was made from.
  [[nodiscard]] const BlockSource& source() const noexcept { return source_; }

 protected:
  /// Uninitialized (partials() 0) until carve().
  BlockPartials() noexcept = default;
  /// Nobody holds a kind of block string by its base.
  ~BlockPartials() = default;

  // ---------------------------------------------------------------------------------------------------------
  // For the kinds of block strings
  // ---------------------------------------------------------------------------------------------------------

  /// The columns of one double a partial beside the table: the five of BlockSource, and an audit's state.
  static constexpr std::size_t kOwnColumns = 7;
  /// Most places at which something may push in an audit's walk.
  static constexpr std::size_t kWalkPlaces = 4;

  /// The chunks that hold `partials` partials, the last one filled up with inert places.
  static constexpr std::size_t chunks_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes);
  }
  /// Arena bytes that carve() uses, for chunks of `chunk` doubles.
  static std::size_t carved_bytes(int partials, int chunk) noexcept {
    return Arena::bytes_for<double>(chunks_for(partials) * static_cast<std::size_t>(chunk)) +
           kOwnColumns * Arena::bytes_for<double>(static_cast<std::size_t>(partials));
  }
  /// Carves the table (chunks of `chunk` doubles) and the columns beside it for partials >= 1, all zero.
  /// False if they do not fit; the string is then uninitialized.
  bool carve(Arena& arena, int partials, int chunk) noexcept {
    partials_ = chunks_ = slow_ = 0;
    built_ = false;
    const auto n = static_cast<std::size_t>(partials);
    table_ = arena.alloc<double>(chunks_for(partials) * static_cast<std::size_t>(chunk));
    for (std::span<double>* column :
         {&source_.c_q, &source_.delta, &source_.y0, &source_.mass, &source_.end, &walk_q_, &walk_v_})
      *column = arena.alloc<double>(n);
    if (arena.failed()) return false;
    partials_ = partials;
    chunk_ = chunk;
    chunks_ = static_cast<int>(chunks_for(partials));
    return true;
  }
  /// Copies the numbers of `string`, which has partials() modes, and its place in the sample.
  template <class T>
  void take(const CBString<T>& string, int steps, double sample_s, double weight) noexcept {
    const ModalBank<T>& bank = string.bank();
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
  }

  /// The places that fill up the last chunk, at rest. They are inert: every coefficient of theirs is 0, and
  /// so is all that they push. But 0 times a move that is no number is none either. Whoever gives the string
  /// a new state heals it of an old one like that (Piano::clear), these places included.
  void still_the_rest() noexcept BDSM_NONBLOCKING {
    for (int n = partials_; n < chunks_ * kBlockLanes; ++n) set_state(n, 0.0, 0.0);
  }
  /// Where partial n's number in a column of the table is.
  [[nodiscard]] double* cell(int column, int n) const noexcept BDSM_NONBLOCKING {
    return table_.data() + n / kBlockLanes * chunk_ + column * kBlockLanes + n % kBlockLanes;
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

  /// What a sample of the walk gives.
  struct Walked {
    double loss = 0.0;      ///< the partials' dissipation [J]
    double momentum = 0.0;  ///< what sum M_n v_n gained in the small steps [kg m/s]
  };
  /// Moves the walk's state on by a sample in which the end's speed changes by d [m/s], while something
  /// pushes at places whose weights for each partial are at[p] (at most kWalkPlaces). acts(j, heard, e) is
  /// asked in every small step j: heard[p] is twice the mean speed that the place would have in it without a
  /// push, as seen from the string's end [m/s]; it writes the pushes e[p] [N]. Partial by partial, in double.
  template <class Acts>
  Walked walk_sample(double d, std::span<const std::span<double>> at, Acts&& acts) noexcept BDSM_NONBLOCKING {
    Walked w;
    const double h = source_.half;
    const auto count = static_cast<std::size_t>(partials_);
    // Half the end's change before the small steps, half after them.
    double before = 0.0, after = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
      walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), d, walk_v_[i]);
      before = fmadd(source_.end[i], walk_v_[i], before);
    }
    for (int j = 0; j < source_.steps; ++j) {
      // 1. What the places hear, and what pushes there.
      double heard[kWalkPlaces] = {}, e[kWalkPlaces] = {};
      for (std::size_t p = 0; p < at.size(); ++p)
        for (std::size_t i = 0; i < count; ++i)
          heard[p] = fmadd(at[p][i], walk_v_[i] + walk_free_speed(i), heard[p]);
      acts(j, static_cast<const double*>(heard), static_cast<double*>(e));
      // 2. The partials with it.
      for (std::size_t i = 0; i < count; ++i) {
        double push = 0.0;
        for (std::size_t p = 0; p < at.size(); ++p) push = fmadd(at[p][i], e[p], push);
        const double v = walk_v_[i];
        const double v1 = fmadd(source_.y0[i], push, walk_free_speed(i));
        const double mean = 0.5 * (v + v1);
        w.loss += 2.0 * h * source_.delta[i] / source_.y0[i] * mean * mean;
        walk_q_[i] = fmadd(h, v + v1, walk_q_[i]);
        walk_v_[i] = v1;
      }
    }
    for (std::size_t i = 0; i < count; ++i) {
      after = fmadd(source_.end[i], walk_v_[i], after);
      walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), d, walk_v_[i]);
    }
    w.momentum = after - before;
    return w;
  }
  /// The speed of walking partial i after a small step in which nothing acts on it.
  [[nodiscard]] double walk_free_speed(std::size_t i) const noexcept BDSM_NONBLOCKING {
    const double v = walk_v_[i];
    return v - fmadd(source_.c_q[i], fmadd(source_.half, v, walk_q_[i]), source_.delta[i] * v);
  }

  std::span<double> table_;   ///< the chunks of columns, the state among them
  BlockSource source_;        ///< the bank's numbers, and the string's place in the sample
  std::span<double> walk_q_;  ///< the walk's state: places [m]
  std::span<double> walk_v_;  ///< and speeds [m/s]
  double m_bb_ = 0.0;         ///< the end's mass M_bb [kg]
  double k_bb_ = 0.0;         ///< the end's stiffness K_bb [N/m]
  double schur_ = 0.0;        ///< S, the mass that the partials leave at the end [kg]
  int partials_ = 0;          ///< how many
  int chunk_ = 0;             ///< doubles in a chunk of the table
  int chunks_ = 0;            ///< of the table
  int slow_ = 0;              ///< the first of them, by differences
  bool built_ = false;        ///< build() has succeeded
};

/// One sample of a string's walk: the terms of its balance H+ - H = T reaction end_speed - dissipated - felt.
struct BlockWalk {
  double dissipated = 0.0;  ///< the partials' loss, >= 0 [J]
  double felt = 0.0;        ///< what a damper on the string took, >= 0 [J]
  double reaction = 0.0;    ///< Rbar, the force of the bridge on the string's end [N]
  double end_speed = 0.0;   ///< vbar_b, the mean speed of the string's end [m/s]
};

/// One block of a string taken sample by sample: what the balance needs, per sample
/// (BlockString::audited_tail, BlockDampedString::audited_tail, SpineString::audited_close).
template <int B>
struct BlockAudit {
  std::array<double, B + 1> energy{};  ///< H at the block's start and after each sample [J]
  std::array<double, B> dissipated{};  ///< D, the partials' loss in each sample, >= 0 [J]
  std::array<double, B> felt{};        ///< what a damper on the string took in each sample, >= 0 [J]
  std::array<double, B> reaction{};    ///< Rbar, the force of the bridge on the string's end [N]
  std::array<double, B> end_speed{};   ///< vbar_b, the mean speed of the string's end [m/s]
  /// How far the state taken sample by sample lies from the tail's at the block's end: the square root of the
  /// energy of the difference over the energy of the partials (0 if they are at rest).
  double apart = 0.0;
};

}  // namespace bdsm
