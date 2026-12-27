#pragma once
// -- Resonators / PairString: a string that nobody touches, both of its directions in one pass --------------
// OBJECT:    the loops that take a string through a block of B samples in which nothing acts on it but the
//            row that its end hangs on, up and down and across at once: tail (the row's moves taken into the
//            state), go (the same for a row that has kept its speed) and head (what the string will push in
//            the next block); the coefficients they read, of the free string's partials or of the own
//            partials of a string under a resting felt; and its answers to the row's moves inside a block.
// INVARIANT: each direction goes as in a table of its own (BlockString, BlockOwnString), to the last bit and
//            whatever the width of the vectors: the same operations in the same order. So a block is the
//            string's own step taken B times, exactly in exact arithmetic. The two directions never mix. The
//            audio path writes nothing but the arrays that it is given for it, and never allocates, locks or
//            calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_pair_string.cpp (blocks of 8 and 16 bit for bit against the two tables of one
//            direction; blocks of 32 against the step in 32 digits, and their rounding against that of the
//            engine's string; the bits of the scalar reference; refusals; nothing allocates); structural
//            (every coefficient comes from make_block_tables or make_own_table, and the audio path is const:
//            the motion belongs to the caller); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests wherever the compiler has it.
// SEE:       block_kernels.hpp (how a block runs: head, short sums and tail, the recursions and the columns);
//            block_tables.hpp and own_partials.hpp (the two kinds of partials and their numbers);
//            pair_state.hpp (where the state lies); pair_body.hpp (the string itself, its energy, its books);
//            junctions/pair_damper.hpp (the same string under a felt that moves); ADR-0017 3.1, A.1, A.3.
//
// A string of the piano moves up and down, and across. Both motions have the same partials: the same pitch,
// the same losses, the same weights at the bridge. Only the motion itself differs. block_kernels.hpp says how
// one direction goes through a block. This file does the same for both of them side by side, with one table:
//
//   a register     holds a partial's place (or speed, or push) in both directions
//   a coefficient  is fetched once and multiplies both numbers of such a register
//
// Why that is faster. A recursion through the block, s(m) = d(m) + t s(m-1) - p s(m-2), has to wait for its
// own last number before it can go on. A core of Apple silicon begins four multiply-adds of two numbers each
// in every cycle, and has the results four cycles later. So it is busy only if sixteen of them do not wait
// for each other. Eight partials in one direction are four registers; in both directions they are eight, with
// two multiply-adds in each. And the coefficients come from memory once instead of twice, which counts when
// hundreds of strings take turns in a core's nearest memory. Tail and head together take 1.03 cycles for each
// partial, direction and sample of a single string and 1.10 for all strings of the piano in turn, on an M2
// Pro; one direction after the other in blocks of 16 (BlockString) they take 1.24 and 1.33.
//
// Blocks of 32. The formulas hold for any number of samples. The fixed costs of a visit (the map over the
// block, two pushes from the state, fetching the table) are paid once a block, so a longer one is cheaper per
// sample, until the recursions make up nearly everything. 32 samples are a control tick, and what the full
// soundboard is solved in (junctions/loop_contract.hpp).
//
// Two samples a round. In the recursion the newest number takes the place of the oldest one,
//
//   b = t a + p b + d(m)          now b is the newest and a the one before it
//   a = t b + p a + d(m+1)        and now they are again as they were
//
// so nothing is moved from register to register. (kTrace and kDet hold t and -p; for slow partials, which go
// by differences, the place itself has to be added up in every sample, and one sample is a round.)
//
// The table. A chunk of eight partials has the columns of block_kernels.hpp without the first two: the state
// is not in the table but in an array of the caller's (pair_state.hpp). So one table serves whoever has such
// a string, the audio path only reads it, and a state can be tried out and thrown away.
//
// A block of one string, as its owner goes through it, the row's speed in each direction in `speed`:
//
//   head(state, speed, pushes)      what it pushes in each sample if the row keeps that speed
//   ... the bridge: its moves, from the pushes and answers() ...
//   tail(moves, state, state)       the state at the block's end; or go(state, state) where nothing moved
//
// Under a resting felt the string is pulled along by it as long as its row moves: push D v, with D = drag().
// That is the only thing in which the two kinds of partials differ here. For free ones D is 0.
//
// What it costs: bench/bench_loop.cpp, BM_PairStrings. A table takes 144 bytes a partial.
//
// Not here: the way from one kind of partials to the other (OwnPartials::to_own, to_free); the end's spring
// and mass, which belong to the string as a whole (pair_body.hpp); who shares a row with whom.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <type_traits>
#include <utility>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

/// A string on which nothing acts but its row, in blocks of B samples, in both directions: the overview at
/// the top of this file.
///
/// Life cycle: init from an arena, then either build(); again after every change of the string's numbers. It
/// holds coefficients only, views of the arena, which must outlive it. The audio path is const, so any number
/// of threads may use one table at once, each with states of its own.
///
/// V: a register that holds both directions; a test gives simd::ref<double, 2>.
template <int B, class V = simd::vec<double, kPairDirections>>
class PairString {
  static_assert(B >= 4 && B % 2 == 0, "the recursions take two samples a round");
  static_assert(V::width == kPairDirections, "a register holds a partial's motion in both directions");

 public:
  /// The samples in a block.
  static constexpr int kBlock = B;

  /// An uninitialized table (partials() 0) until init.
  PairString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  PairString(const PairString&) = delete;
  PairString& operator=(const PairString&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials; 0 for none.
  static std::size_t required_bytes(int partials) noexcept {
    return partials < 1 ? 0 : Arena::bytes_for<double>(chunks_for(partials) * kBlockChunk);
  }
  /// Carves the table from the arena, every coefficient zero. invalid_argument for partials < 1 (the arena
  /// untouched), out_of_memory if it does not fit; after a failure it is uninitialized. Plan time.
  Status init(Arena& arena, int partials) noexcept {
    partials_ = chunks_ = slow_ = 0;
    built_ = false;
    if (partials < 1) return Status::invalid_argument;
    table_ = arena.alloc<double>(chunks_for(partials) * kBlockChunk);
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    chunks_ = static_cast<int>(chunks_for(partials));
    answers_ = {};
    drag_ = 0.0;
    return Status::ok;
  }

  /// Makes the table of a free string, by its own bank's numbers (PairBody::source()).
  ///
  /// invalid_argument, changing nothing, unless every column has partials() finite numbers, the masses above
  /// 0, and steps, half, sample and weight are what a step can have (1 to 16; positive; finite). Plan time.
  Status build(const BlockSource& source) noexcept {
    if (!can_take(source)) return Status::invalid_argument;
    std::fill(table_.begin(), table_.end(), 0.0);
    slow_ = make_block_tables<B>(source, table_, std::span<double, B>(answers_));
    drag_ = 0.0;
    close_up();
    return Status::ok;
  }
  /// Makes the table of a string under a resting felt, by the partials that it has together with the felt.
  /// `weight` is the string's share of its row's speed.
  ///
  /// invalid_argument, changing nothing, unless the shape is built() and has partials() partials and the
  /// weight is finite. Plan time.
  Status build(const OwnPartials& shape, double weight) noexcept {
    if (partials_ == 0 || !shape.built() || shape.partials() != partials_ || !std::isfinite(weight))
      return Status::invalid_argument;
    std::fill(table_.begin(), table_.end(), 0.0);
    slow_ = make_own_table<B>(shape, weight, table_, std::span<double, B>(answers_));
    drag_ = weight * weight * shape.drag().hi;
    close_up();
    return Status::ok;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ---------------------------------------------------------------------------------------------------------
  // A state is an array of pair_state_size(partials()) doubles (pair_state.hpp). moves and pushes are [2 B]:
  // sample after sample, in each the number for up and down and the one for across.

  /// Adds what the string will push on its row in each of the next B samples to pushes [N], if the row keeps
  /// the speed `speed` [m/s] that it has now.
  BDSM_NOINLINE void head(const double* state, const std::array<double, kPairDirections>& speed,
                          double* pushes) const noexcept BDSM_NONBLOCKING {
    // The partials' sum first, by itself: as in block_head, for the same bits.
    V sums[B];
    for (int m = 0; m < B; ++m) sums[m] = V::zero();
    for (int c = 0; c < slow_; ++c) head_chunk<true>(chunk(c), state + c * kPairChunk, sums);
    for (int c = slow_; c < chunks_; ++c) head_chunk<false>(chunk(c), state + c * kPairChunk, sums);
    for (int m = 0; m < B; ++m) {
      double* const to = pushes + kPairDirections * m;
      simd::store(to, simd::add(V::load(to), sums[m]));
    }
    if (drag_ == 0.0) return;
    const V steady = simd::mul(V::broadcast(drag_), V::load(speed.data()));
    for (int m = 0; m < B; ++m) {
      double* const to = pushes + kPairDirections * m;
      simd::store(to, simd::add(V::load(to), steady));
    }
  }

  /// Takes the row's B moves, the changes of its speed [m/s], into the state `from`, and leaves the state at
  /// the block's end in `to`, which may be the same array.
  BDSM_NOINLINE void tail(const double* moves, const double* from,
                          double* to) const noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < slow_; ++c)
      tail_chunk<true>(chunk(c), moves, from + c * kPairChunk, to + c * kPairChunk);
    for (int c = slow_; c < chunks_; ++c)
      tail_chunk<false>(chunk(c), moves, from + c * kPairChunk, to + c * kPairChunk);
  }
  /// tail() for a row that has kept its speed: a fifth of the time or less, and the same numbers.
  BDSM_NOINLINE void go(const double* from, double* to) const noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < chunks_; ++c) go_chunk(chunk(c), from + c * kPairChunk, to + c * kPairChunk);
  }

  /// The string's answers h(r), r = 1 .. B - 1 [N s/m], at index r (index 0 holds 0): what it pushes r
  /// samples after the row's speed has changed by one, in the direction of the change.
  [[nodiscard]] const std::array<double, B>& answers() const noexcept BDSM_NONBLOCKING { return answers_; }
  /// D [N s/m]: what a resting felt pushes on the row through the string for each m/s of the row's speed. 0
  /// for a free string.
  [[nodiscard]] double drag() const noexcept BDSM_NONBLOCKING { return drag_; }

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The number of partials (0 until init).
  [[nodiscard]] int partials() const noexcept BDSM_NONBLOCKING { return partials_; }
  /// The chunks of the table.
  [[nodiscard]] int chunks() const noexcept BDSM_NONBLOCKING { return chunks_; }
  /// How many of them, the first, go by differences.
  [[nodiscard]] int slow_chunks() const noexcept { return slow_; }
  /// A build() has succeeded since the last init().
  [[nodiscard]] bool built() const noexcept { return built_; }
  /// The coefficients that the loops read, chunk after chunk: for whoever has them fetched ahead of time.
  [[nodiscard]] std::span<const double> table() const noexcept BDSM_NONBLOCKING {
    return std::span<const double>(table_).first(static_cast<std::size_t>(chunks_ * kChunk));
  }

 private:
  // ---------------------------------------------------------------------------------------------------------
  // The table
  // ---------------------------------------------------------------------------------------------------------

  /// The first column that a chunk has here; the makers' tables have the state before it.
  static constexpr int kFirst = static_cast<int>(kTrace);
  /// Doubles in a chunk.
  static constexpr int kChunk = (static_cast<int>(kBlockColumns) - kFirst) * kBlockLanes;

  /// The chunks that hold `partials` partials, the last one filled up with inert places.
  static constexpr std::size_t chunks_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes);
  }
  /// Chunk c.
  [[nodiscard]] const double* chunk(int c) const noexcept BDSM_NONBLOCKING {
    return table_.data() + c * kChunk;
  }
  /// The makers leave room for a state in every chunk. Without it the loops read memory in a straight line:
  /// every chunk moves down behind the one before it.
  void close_up() noexcept {
    for (int c = 0; c < chunks_; ++c)
      std::copy_n(table_.data() + c * kBlockChunk + kFirst * kBlockLanes, kChunk, table_.data() + c * kChunk);
    built_ = true;
  }
  /// Whether build() can make a table of `source`; its doc says what it asks for.
  [[nodiscard]] bool can_take(const BlockSource& source) const noexcept {
    const auto positive = [](double x) noexcept { return x > 0.0 && std::isfinite(x); };
    if (partials_ == 0 || source.steps < 1 || source.steps > CBString<double>::kMaxSteps ||
        !positive(source.half) || !positive(source.sample) || !std::isfinite(source.weight))
      return false;
    for (const std::span<const double> column :
         {source.c_q, source.delta, source.y0, source.mass, source.end})
      if (column.size() != static_cast<std::size_t>(partials_) ||
          !std::all_of(column.begin(), column.end(), [](double x) noexcept { return std::isfinite(x); }))
        return false;
    return std::all_of(source.mass.begin(), source.mass.end(), positive);
  }

  // ---------------------------------------------------------------------------------------------------------
  // Eight partials in registers
  // ---------------------------------------------------------------------------------------------------------

  /// Coefficients of neighboring partials, as many as one load brings.
  using Factors = simd::factors<V>;
  static constexpr int kCount = Factors::count;        ///< how many that are: 2 on NEON, else 1
  static constexpr int kLoads = kBlockLanes / kCount;  ///< the loads of a chunk's column
  static constexpr int kSpeeds = kPairChunk / 2;       ///< where a chunk of a state has its speeds
  static_assert(kBlockLanes % kCount == 0);

  /// Calls f(n) for the partials n = 0 .. 7 of a chunk, n a constant of its own type each time. So every
  /// index is known when this is compiled, and arrays of registers stay in registers.
  template <class F>
  BDSM_ALWAYS_INLINE static void each(F&& f) noexcept BDSM_NONBLOCKING {
    [&]<int... N>(std::integer_sequence<int, N...>) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      (f(std::integral_constant<int, N>{}), ...);
    }(std::make_integer_sequence<int, kBlockLanes>{});
  }

  /// A column of a chunk: the coefficients of its eight partials.
  struct Column {
    Factors of[kLoads];  ///< partial n is number n mod kCount of load n / kCount
    /// Column `which` of the chunk at c.
    BDSM_ALWAYS_INLINE Column(const double* c, BlockColumn which) noexcept BDSM_NONBLOCKING {
      const double* const from = c + (static_cast<int>(which) - kFirst) * kBlockLanes;
      BDSM_SIMD_UNROLL
      for (int i = 0; i < kLoads; ++i) of[i] = Factors::load(from + i * kCount);
    }
    /// The coefficient of partial N times a.
    template <int N>
    BDSM_ALWAYS_INLINE V mul(V a) const noexcept BDSM_NONBLOCKING {
      return of[N / kCount].template mul<N % kCount>(a);
    }
    /// The same, plus c.
    template <int N>
    BDSM_ALWAYS_INLINE V fmadd(V a, V c) const noexcept BDSM_NONBLOCKING {
      return of[N / kCount].template fmadd<N % kCount>(a, c);
    }
  };

  /// The sum over eight partials, neighbours first: simd::reduce_tree's order in each direction.
  BDSM_ALWAYS_INLINE static V sum(const V (&x)[kBlockLanes]) noexcept BDSM_NONBLOCKING {
    const V low = simd::add(simd::add(x[0], x[1]), simd::add(x[2], x[3]));
    const V high = simd::add(simd::add(x[4], x[5]), simd::add(x[6], x[7]));
    return simd::add(low, high);
  }

  // ---------------------------------------------------------------------------------------------------------
  // The passes, chunk by chunk
  // ---------------------------------------------------------------------------------------------------------

  /// The tail's running number: a = s(B-1), and b = s(B-2) or, for slow partials, s(B-1) - s(B-2).
  template <bool Slow>
  BDSM_ALWAYS_INLINE static void run_moves(const Column& t, const Column& p, const double* moves,
                                           V (&a)[kBlockLanes],
                                           V (&b)[kBlockLanes]) noexcept BDSM_NONBLOCKING {
    // s(0) = d(0); before it there was nothing.
    const V first = V::load(moves);
    each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      constexpr int n = decltype(lane)::value;
      a[n] = first;
      b[n] = Slow ? first : V::zero();
    });
    if constexpr (Slow) {
      for (int m = 1; m < B; ++m) {
        const V d = V::load(moves + kPairDirections * m);
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          b[n] = t.template fmadd<n>(a[n], p.template fmadd<n>(b[n], d));
          a[n] = simd::add(a[n], b[n]);
        });
      }
    } else {
      for (int m = 1; m + 1 < B; m += 2) {
        const V d = V::load(moves + kPairDirections * m);
        const V e = V::load(moves + kPairDirections * (m + 1));
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          b[n] = t.template fmadd<n>(a[n], p.template fmadd<n>(b[n], d));
        });
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          a[n] = t.template fmadd<n>(b[n], p.template fmadd<n>(a[n], e));
        });
      }
      // B is even, so of the samples after the first an odd number has to be taken: the last one alone.
      const V d = V::load(moves + kPairDirections * (B - 1));
      each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
        constexpr int n = decltype(lane)::value;
        const V last = t.template fmadd<n>(a[n], p.template fmadd<n>(b[n], d));
        b[n] = a[n];
        a[n] = last;
      });
    }
  }

  /// Rows of the map over a block, m q + k v + x for eight partials, m and k as sums of two doubles (`low`:
  /// what their rounding lost). detail::map_row, whose comment says why the small parts go first.
  BDSM_ALWAYS_INLINE static void add_map(const double* c, BlockColumn map_q, BlockColumn map_v,
                                         BlockColumn low_q, BlockColumn low_v, const V (&q)[kBlockLanes],
                                         const V (&v)[kBlockLanes],
                                         V (&x)[kBlockLanes]) noexcept BDSM_NONBLOCKING {
    const Column dm(c, low_q);
    const Column dk(c, low_v);
    const Column m(c, map_q);
    const Column k(c, map_v);
    if constexpr (kFastFma<double>) {
      each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
        constexpr int n = decltype(lane)::value;
        const V small = dk.template fmadd<n>(v[n], dm.template fmadd<n>(q[n], x[n]));
        x[n] = m.template fmadd<n>(q[n], k.template fmadd<n>(v[n], small));
      });
    } else {
      // Without a fused multiply-add the products' own rests are wanted, and so the coefficients as vectors.
      static_assert(kCount == 1, "one coefficient in all lanes of each load");
      each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
        constexpr int n = decltype(lane)::value;
        x[n] = detail::map_row(m.of[n].x, dm.of[n].x, q[n], k.of[n].x, dk.of[n].x, v[n], x[n]);
      });
    }
  }

  /// The state of a chunk through the block: `x_q` and `x_v` hold what the moves leave in it, or zeros. All
  /// of it is read before anything is written, so `from` and `to` may be the same.
  BDSM_ALWAYS_INLINE static void take_map(const double* c, const double* from, double* to,
                                          V (&x_q)[kBlockLanes],
                                          V (&x_v)[kBlockLanes]) noexcept BDSM_NONBLOCKING {
    V q[kBlockLanes], v[kBlockLanes];
    each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      constexpr int n = decltype(lane)::value;
      q[n] = V::load(from + kPairDirections * n);
      v[n] = V::load(from + kSpeeds + kPairDirections * n);
    });
    add_map(c, kMapQQ, kMapQV, kRestQQ, kRestQV, q, v, x_q);
    add_map(c, kMapVQ, kMapVV, kRestVQ, kRestVV, q, v, x_v);
    each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      constexpr int n = decltype(lane)::value;
      simd::store(to + kPairDirections * n, x_q[n]);
      simd::store(to + kSpeeds + kPairDirections * n, x_v[n]);
    });
  }

  /// tail() for a chunk.
  template <bool Slow>
  BDSM_ALWAYS_INLINE static void tail_chunk(const double* c, const double* moves, const double* from,
                                            double* to) noexcept BDSM_NONBLOCKING {
    V a[kBlockLanes], b[kBlockLanes];
    run_moves<Slow>(Column(c, kTrace), Column(c, kDet), moves, a, b);
    V x_q[kBlockLanes], x_v[kBlockLanes];
    const Column last_q(c, kLastQ), last_v(c, kLastV), before_q(c, kBeforeQ), before_v(c, kBeforeV);
    each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      constexpr int n = decltype(lane)::value;
      x_q[n] = before_q.template fmadd<n>(b[n], last_q.template mul<n>(a[n]));
      x_v[n] = before_v.template fmadd<n>(b[n], last_v.template mul<n>(a[n]));
    });
    take_map(c, from, to, x_q, x_v);
  }
  /// go() for a chunk: no move has left anything.
  BDSM_ALWAYS_INLINE static void go_chunk(const double* c, const double* from,
                                          double* to) noexcept BDSM_NONBLOCKING {
    V x_q[kBlockLanes], x_v[kBlockLanes];
    each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
      constexpr int n = decltype(lane)::value;
      x_q[n] = x_v[n] = V::zero();
    });
    take_map(c, from, to, x_q, x_v);
  }

  /// head() for a chunk whose state begins at `from`, added to sums.
  template <bool Slow>
  BDSM_ALWAYS_INLINE static void head_chunk(const double* c, const double* from,
                                            V (&sums)[B]) noexcept BDSM_NONBLOCKING {
    // 1. The first two pushes come from the state: b is the first, a the second or by how much it differs.
    V a[kBlockLanes], b[kBlockLanes];
    {
      const Column push_q(c, kPushQ), push_v(c, kPushV), next_q(c, kNextQ), next_v(c, kNextV);
      each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
        constexpr int n = decltype(lane)::value;
        const V q = V::load(from + kPairDirections * n);
        const V v = V::load(from + kSpeeds + kPairDirections * n);
        b[n] = push_v.template fmadd<n>(v, push_q.template mul<n>(q));
        a[n] = next_v.template fmadd<n>(v, next_q.template mul<n>(q));
      });
    }
    sums[0] = simd::add(sums[0], sum(b));
    // 2. From then on each from the two before it.
    const Column t(c, kTrace), p(c, kDet);
    if constexpr (Slow) {
      // a: the push itself; b: by how much it differs from the one before.
      each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
        constexpr int n = decltype(lane)::value;
        const V more = a[n];
        a[n] = simd::add(b[n], more);
        b[n] = more;
      });
      sums[1] = simd::add(sums[1], sum(a));
      for (int m = 2; m < B; ++m) {
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          b[n] = t.template fmadd<n>(a[n], p.template mul<n>(b[n]));
          a[n] = simd::add(a[n], b[n]);
        });
        sums[m] = simd::add(sums[m], sum(a));
      }
    } else {
      sums[1] = simd::add(sums[1], sum(a));
      for (int m = 2; m < B; m += 2) {
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          b[n] = t.template fmadd<n>(a[n], p.template mul<n>(b[n]));
        });
        sums[m] = simd::add(sums[m], sum(b));
        each([&](auto lane) BDSM_NOEXCEPT_INLINE BDSM_NONBLOCKING {
          constexpr int n = decltype(lane)::value;
          a[n] = t.template fmadd<n>(b[n], p.template mul<n>(a[n]));
        });
        sums[m + 1] = simd::add(sums[m + 1], sum(a));
      }
    }
  }

  std::span<double> table_;          ///< the chunks of columns, and behind them what close_up() has left
  std::array<double, B> answers_{};  ///< h(r) at r [N s/m]
  double drag_ = 0.0;                ///< drag()
  int partials_ = 0;                 ///< partials()
  int chunks_ = 0;                   ///< chunks()
  int slow_ = 0;                     ///< slow_chunks()
  bool built_ = false;               ///< built()
};

}  // namespace bdsm
