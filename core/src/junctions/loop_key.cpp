// -- Junctions / LoopKey: a struck key's block, and its strings' way in and out -----------------------------
// OBJECT:    the bodies of LoopKey: the block under given moves with the key's own answers in it, the
//            last moves taken in, the motion of the strings handed over and back.
// INVARIANT: that of loop_key.hpp. One order for every sum, so the same bits on every thread and at every
//            width of the vectors.
// ENFORCED:  test: test_loop_key.cpp.
// SEE:       loop_key.hpp (the model: read its overview first); block_key.hpp (what a sample of a struck
//            key is).

#include "bdsm/junctions/loop_key.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

namespace {

constexpr int kB = kLoopBlock;

/// y(m + l) += a(l) x for l = 0 .. 31 - m: what sample m still causes in the block. Eight results at a
/// time. The eight that m lies in begin before it, and there the row `a` has its zeros.
void add_from(double* BDSM_RESTRICT y, const double* BDSM_RESTRICT a, double x,
              int m) noexcept BDSM_NONBLOCKING {
  constexpr int kGroup = static_cast<int>(TimeRows::kLead);
  using V = simd::vec<double, simd::chunk_width<double, kGroup>()>;
  static_assert(kB % kGroup == 0);
  const V by = V::broadcast(x);
  for (int from = m / kGroup * kGroup; from < kB; from += kGroup) {
    BDSM_SIMD_UNROLL
    for (int v = 0; v < kGroup; v += V::width)
      simd::store(y + from + v, simd::fmadd(V::load(a + (from - m) + v), by, V::load(y + from + v)));
  }
}

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the header.
bool LoopKey::fits(const LoopKeySource& key) noexcept {
  if (key.hammer.port < 0 || key.unisons < 1 || key.unisons > kLoopUnison) return false;
  for (int i = 0; i < key.unisons; ++i)
    for (const CBString<double>* direction : key.string[at(i)].direction)
      if (direction == nullptr) return false;
  return true;
}

/// Declared in the header.
LoopKey::Spine::Size LoopKey::size_of(const LoopKeySource& key) noexcept {
  Spine::Size size;
  size.felts = key.unisons;
  size.steps = key.steps;
  size.points = key.string[0].direction[0]->dashpot_points();
  for (int q = 0; q < key.unisons * kD; ++q)
    size.partials[at(q)] = key.string[at(q / kD)].direction[at(q % kD)]->bank().modes();
  return size;
}

/// Declared in the header.
std::size_t LoopKey::required_bytes(const LoopKeySource& key) noexcept {
  if (!fits(key)) return 0;
  const std::size_t spine = Spine::required_bytes(size_of(key));
  return spine == 0 ? 0 : spine + Arena::bytes_for<double, Arena::kMaxAlign>(local_size(key.unisons * kD));
}

/// Declared in the header.
Status LoopKey::init(Arena& arena, const LoopKeySource& key) noexcept {
  strings_ = 0;
  if (required_bytes(key) == 0) return Status::invalid_argument;
  if (const Status s = spine_.init(arena, size_of(key)); s != Status::ok) return s;
  local_ = arena.alloc<double, Arena::kMaxAlign>(local_size(key.unisons * kD));
  if (arena.failed()) return Status::out_of_memory;
  strings_ = key.unisons;
  damped_ = key.string[0].direction[0]->dashpot_points() > 0;
  return Status::ok;
}

/// Declared in the header.
Status LoopKey::build(const LoopKeySource& key, const std::array<LoopString*, kLoopUnison>& string,
                      const std::array<int, kRows>& row, double sample_s) noexcept {
  const LoopHammerSource& hammer = key.hammer;
  if (strings_ == 0 || !fits(key) || key.unisons != strings_ || !hammer.felt.valid() ||
      !hammer.soft.valid() || !std::isfinite(hammer.catch_m))
    return Status::invalid_argument;
  std::array<Spine::Unison<double>, kLoopUnison> unison{};
  for (int i = 0; i < strings_; ++i) {
    if (string[at(i)] == nullptr || !std::isfinite(hammer.gap_m[at(i)])) return Status::invalid_argument;
    unison[at(i)] = {.string = key.string[at(i)].direction,
                     .weight = {1.0, 1.0},
                     .row = {kD * i, kD * i + 1},
                     .share = hammer.share[at(i)]};
  }
  const std::span<const Spine::Unison<double>> all(unison.data(), at(strings_));
  if (const Status s = spine_.build(all, hammer.port, hammer.felt, hammer.y0, sample_s); s != Status::ok)
    return s;
  // The strings take the moves of the last closing, which stand in last_.
  for (int q = 0; q < rows(); ++q) spine_.follow(q, last_[at(q)].data());
  for (const LoopDampers which : {LoopDampers::up, LoopDampers::down})
    for (int i = 0; i < strings_; ++i) {
      const std::array<double, kB>& h = string[at(i)]->loop_answers(which);
      std::copy(h.begin(), h.end(), pushed_[at(static_cast<int>(which))][at(i)].begin() + kLead);
    }
  string_ = string;
  row_ = row;
  felt_ = hammer.felt, soft_ = hammer.soft;
  gap_ = hammer.gap_m;
  catch_m_ = hammer.catch_m;
  has_local_ = {};
  clear();
  return Status::ok;
}

/// Declared in the header.
void LoopKey::set_local(LoopDampers which, const double* answers) noexcept {
  const int loop = static_cast<int>(which), n = rows();
  has_local_[at(loop)] = answers != nullptr;
  if (answers == nullptr) return;
  for (int pair = 0; pair < n * n; ++pair)
    std::copy_n(answers + pair * kB, kB, local_.begin() + (loop * n * n + pair) * kLed + kLead);
}

// ===========================================================================================================
// In and out
// ===========================================================================================================

/// Declared in the header.
void LoopKey::press(double share) noexcept BDSM_NONBLOCKING {
  if (!damped_) return;
  for (int q = 0; q < rows(); ++q)
    (void)spine_.set_strength(q / kD, q % kD, share * string_[at(q / kD)]->full());
}

/// Declared in the header.
void LoopKey::go_in(double share, double* r) noexcept BDSM_NONBLOCKING {
  std::array<double, static_cast<std::size_t>(pair_state_size(LoopString::kMostPartials))> state;
  RowNumbers places{}, speeds{};
  for (int i = 0; i < strings_; ++i) {
    LoopString& from = *string_[at(i)];
    if (!from.said()) from.pull({line(r, kD * i), line(r, kD * i + 1)});
    from.free_state(state.data());
    for (int t = 0; t < kD; ++t) {
      Spine::String& to = spine_.string(i, t);
      to.abandon();
      for (int n = 0; n < to.partials(); ++n)
        to.set_state(n, state[at(pair_place(n) + t)], state[at(pair_speed(n) + t)]);
      to.still_the_rest();
      places[at(kD * i + t)] = from.place(t);
      speeds[at(kD * i + t)] = from.speed(t);
    }
  }
  press(share);
  spine_.enter(places.data(), speeds.data(), gap_.data());
  spine_.mark();
  ran_ = false;
}

/// Declared in the header.
void LoopKey::open(double share, double* r) noexcept BDSM_NONBLOCKING {
  RowNumbers speeds{};
  for (int q = 0; q < rows(); ++q) {
    spine_.string(q / kD, q % kD).abandon();
    speeds[at(q)] = string_[at(q / kD)]->speed(q % kD);
  }
  press(share);
  spine_.open(speeds.data());
  spine_.mark();
  ran_ = false;
  // As LoopString has it: what the partials push, and the end's spring on top.
  for (int q = 0; q < rows(); ++q) {
    const LoopString& string = *string_[at(q / kD)];
    double* const pulled = line(r, q);
    for (int m = 0; m < kB; ++m)
      pulled[m] =
          fmadd(string.body().spring(), string.middle(q % kD, m), spine_.string(q / kD, q % kD).row_push(m));
  }
}

/// Declared in the header.
void LoopKey::leave() noexcept BDSM_NONBLOCKING {
  std::array<double, static_cast<std::size_t>(pair_state_size(LoopString::kMostPartials))> state;
  for (int i = 0; i < strings_; ++i) {
    LoopString& to = *string_[at(i)];
    free_state(i, state.data());
    to.set_state(state.data(), {to.place(0), to.place(1)}, {to.speed(0), to.speed(1)});
  }
}

/// Declared in the header.
void LoopKey::give(int i, const double* state) noexcept BDSM_NONBLOCKING {
  for (int t = 0; t < kD; ++t) {
    Spine::String& to = spine_.string(i, t);
    const double before = to.place(0.0);
    for (int n = 0; n < to.partials(); ++n)
      to.set_state(n, state[pair_place(n) + t], state[pair_speed(n) + t]);
    spine_.shift(i, t, to.place(0.0) - before);
  }
}

/// Declared in the header.
void LoopKey::clear() noexcept BDSM_NONBLOCKING {
  for (int q = 0; q < rows(); ++q) spine_.string(q / kD, q % kD).abandon();
  (void)spine_.stop();
  ran_ = false;
  catches_ = 0;
  brought_ = 0.0;
}

// ===========================================================================================================
// A block
// ===========================================================================================================

/// Declared in the header.
void LoopKey::strike(const Throw& blow) noexcept BDSM_NONBLOCKING {
  const double before = spine_.stored();
  press(0.0);
  spine_.strike(blow.speed, blow.una_corda && strings_ > 1 ? 1 : 0);
  (void)spine_.set_felt(blow.una_corda ? soft_ : felt_);  // never refused: no felt is compressed now
  brought_ += spine_.stored() - before;
}

/// Declared in the header; the overview's "A key feels itself".
void LoopKey::ask(LoopDampers loop, std::span<const Throw> throws, const double* d, const double* r,
                  double* dr) noexcept BDSM_NONBLOCKING {
  const int n = rows();
  const bool local = has_local_[at(static_cast<int>(loop))];
  // 1. The rows' moves without what the key itself has caused, as far as the board has been told of it.
  for (int q = 0; q < n; ++q) std::copy_n(line(d, q), kB, moves_[at(q)].begin());
  if (local && ran_)
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i)
        for (int m = 0; m < kB; ++m) add_from(moves_[at(i)].data(), answers(loop, i, j), -line(dr, j)[m], m);

  // 2. The block from its start, and what the board reckons that the partials push in it, which is known
  //    up to the moves so far.
  if (ran_) spine_.back();
  ran_ = true;
  brought_ = 0.0;
  catches_ = 0;
  alignas(kCacheLine) RowLines reckoned;
  for (int q = 0; q < n; ++q) {
    const LoopString& string = *string_[at(q / kD)];
    for (int m = 0; m < kB; ++m)
      reckoned[at(q)][at(m)] = fmadd(-string.body().spring(), string.middle(q % kD, m), line(r, q)[m]);
  }

  std::size_t thrown = 0;
  for (int m = 0; m < kB; ++m) {
    for (; thrown < throws.size() && throws[thrown].sample <= m; ++thrown) strike(throws[thrown]);
    // 3. The key's small steps, and with them what its strings push in this sample beyond that.
    spine_.before(m);
    for (int i = 0; i < strings_; ++i) force_[at(i)][at(m)] = spine_.force(i);
    for (int j = 0; j < n; ++j)
      line(dr, j)[m] = spine_.string(j / kD, j % kD).row_push(m) - reckoned[at(j)][at(m)];
    // 4. What that does to the key's rows, from this very sample on.
    if (local)
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) add_from(moves_[at(i)].data(), answers(loop, i, j), line(dr, j)[m], m);
    // 5. So this sample's moves are complete: the strings feel them from the next one on.
    RowNumbers now{};
    for (int q = 0; q < n; ++q) {
      now[at(q)] = moves_[at(q)][at(m)];
      add_from(reckoned[at(q)].data(), pushed_[at(static_cast<int>(loop))][at(q / kD)].data() + kLead,
               now[at(q)], m);
    }
    spine_.after(m, now.data());
    // 6. A hammer on its way back is caught when it is far enough off.
    if (spine_.clear(catch_m_)) {
      const double energy = spine_.stop();
      if (catches_ < kMostThrows) caught_[at(catches_++)] = {.sample = m, .energy = energy};
    }
  }
}

/// Declared in the header; the overview's "After the last closing".
void LoopKey::take(LoopDampers loop, const double* d) noexcept BDSM_NONBLOCKING {
  RowLines apart;
  std::array<const double*, kRows> off{};
  for (int q = 0; q < rows(); ++q) {
    const std::size_t i = at(q);
    for (int m = 0; m < kB; ++m) {
      last_[i][at(m)] = line(d, q)[m];
      apart[i][at(m)] = last_[i][at(m)] - moves_[i][at(m)];
    }
    off[i] = apart[i].data();
  }
  if (loop == LoopDampers::down && damped_) rest_against(apart);
  spine_.realign(off.data());
  spine_.close();
  for (int i = 0; i < strings_; ++i)
    string_[at(i)]->follow({last_[at(kD * i)].data(), last_[at(kD * i + 1)].data()});
  ran_ = false;
}

/// Declared in the header.
void LoopKey::rest_against(const RowLines& apart) noexcept BDSM_NONBLOCKING {
  constexpr int kMostSteps = kMaxTouchSteps * kB;
  std::array<double, static_cast<std::size_t>(PairPulls::size(kMostSteps))> room;
  std::array<double, static_cast<std::size_t>(kD * kB)> both;  // the moves of a string's two rows in turn
  for (int i = 0; i < strings_; ++i) {
    for (int m = 0; m < kB; ++m)
      for (int t = 0; t < kD; ++t) both[at(kD * m + t)] = apart[at(kD * i + t)][at(m)];
    const PairDamper<kB>& felt = string_[at(i)]->felt();
    const PairPulls found{room.data(), felt.small_steps()};
    felt.answer_moves(both.data(), found);
    for (int t = 0; t < kD; ++t)
      for (int p = 0; p < felt.points(); ++p) spine_.string(i, t).pull_more(p, found.at(p, 0) + t, kD);
  }
}

// ===========================================================================================================
// Queries
// ===========================================================================================================

/// Declared in the header.
double LoopKey::energy() const noexcept {
  double all = spine_.stored();
  for (int q = 0; q < rows(); ++q) {
    const LoopString& string = *string_[at(q / kD)];
    all += spine_.string(q / kD, q % kD).energy(string.place(q % kD), string.speed(q % kD));
  }
  return all;
}

/// Declared in the header. The places that fill up the last chunk are nobody's: 0, as in every state.
void LoopKey::free_state(int i, double* state) const noexcept BDSM_NONBLOCKING {
  const int partials = spine_.string(i, 0).partials();
  std::fill_n(state, pair_state_size(partials), 0.0);
  for (int t = 0; t < kD; ++t) {
    const Spine::String& from = spine_.string(i, t);
    for (int n = 0; n < partials; ++n) {
      state[pair_place(n) + t] = from.position(n);
      state[pair_speed(n) + t] = from.velocity(n);
    }
  }
}

}  // namespace bdsm
