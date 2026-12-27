// -- Junctions / LoopString: a string's block, and the making of its tables ---------------------------------
// OBJECT:    the bodies of LoopString: its tables and what is known by heart of a string that stands
//            still; its pulls, its answer to moves that somebody asks it about, the moves of a block
//            taken into its motion; the change from one form to another, sleep and waking.
// INVARIANT: that of loop_string.hpp. No branch depends on a number of the motion but those that ask
//            whether the string may sleep, so all threads and all widths of vectors have the same bits.
// ENFORCED:  test: test_loop_string.cpp, test_loop_strings.cpp.
// SEE:       loop_string.hpp (the model: read its overview first); loop_contract.hpp (the letters).

#include "bdsm/junctions/loop_string.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

#include "bdsm/fp.hpp"

namespace bdsm {

namespace {

constexpr int kB = kLoopBlock;
constexpr int kD = kPairDirections;

/// Where sample m of direction d stands in an array [sample][direction].
constexpr std::size_t at(int m, int d) noexcept { return static_cast<std::size_t>(kD * m + d); }

/// y(m) += sum over l = 1 .. m of a(l) x(m - l): what earlier samples still cause. a(0) is not read.
void add_later(const std::array<double, kB>& a, const double* x, double* y) noexcept BDSM_NONBLOCKING {
  // By the sample that causes it, so that no sum waits for its own last number.
  for (int k = 0; k + 1 < kB; ++k)
    for (int l = 1; l < kB - k; ++l) y[k + l] = fmadd(a[static_cast<std::size_t>(l)], x[k], y[k + l]);
}

/// Has the cache lines of n numbers fetched.
void fetch_line_by_line(const double* from, std::size_t n) noexcept BDSM_NONBLOCKING {
  constexpr std::size_t kLine = rt::kSharingGranule / sizeof(double);
#if defined(__GNUC__) || defined(__clang__)
  for (std::size_t i = 0; i < n; i += kLine) __builtin_prefetch(from + i);
#else
  (void)from, (void)n, (void)kLine;
#endif
}

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the header. A string without a damper has neither own partials nor a use for next_.
std::size_t LoopString::required_bytes(int partials, int steps, bool damped) noexcept {
  if (partials < 1 || partials > kMostPartials || steps < 1 || steps > kMaxTouchSteps) return 0;
  const std::size_t state = Arena::bytes_for<double>(static_cast<std::size_t>(pair_state_size(partials)));
  std::size_t bytes =
      PairBody::required_bytes(partials) + PairString<kB>::required_bytes(partials) + 2 * state;
  if (damped)
    bytes += PairString<kB>::required_bytes(partials) + PairDamper<kB>::required_bytes(partials, steps) +
             OwnPartials::required_bytes(partials) + 2 * state;
  return bytes;
}

/// Declared in the header.
Status LoopString::init(Arena& arena, int partials, int steps, bool damped) noexcept {
  partials_ = 0;
  if (required_bytes(partials, steps, damped) == 0) return Status::invalid_argument;
  if (const Status s = body_.init(arena, partials); s != Status::ok) return s;
  if (const Status s = free_.init(arena, partials); s != Status::ok) return s;
  const auto state = static_cast<std::size_t>(pair_state_size(partials));
  state_ = arena.alloc<double>(state);
  still_[0] = arena.alloc<double>(state);
  next_ = still_[1] = {};
  if (damped) {
    if (const Status s = own_.init(arena, partials); s != Status::ok) return s;
    if (const Status s = felt_.init(arena, partials, steps); s != Status::ok) return s;
    if (const Status s = shape_.init(arena, partials); s != Status::ok) return s;
    next_ = arena.alloc<double>(state);
    still_[1] = arena.alloc<double>(state);
  }
  if (arena.failed()) return Status::out_of_memory;
  steps_ = steps;
  damped_ = damped;
  partials_ = partials;
  return Status::ok;
}

/// Declared in the header: the tables, then what is known by heart.
Status LoopString::build(const CBString<double>& up, const CBString<double>& across, double sample_s,
                         double full, std::span<la::Dd> scratch) noexcept {
  if (partials_ == 0 || (damped_ && !(full > 0.0 && std::isfinite(full)))) return Status::invalid_argument;
  if (const Status s = body_.build(up, across, steps_, sample_s); s != Status::ok) return s;
  if ((body_.points() > 0) != damped_) return Status::invalid_argument;
  if (const Status s = free_.build(body_.source()); s != Status::ok) return s;
  sample_ = sample_s;
  full_ = damped_ ? full : 0.0;
  reached_ = 0.0;

  // 1. Standing still in the room while the end goes up at 1 m/s: seen from the end every partial goes
  //    down by its share of that. Both directions are the same, so one of the two could be spared; but
  //    the state is then one like any other.
  moving_ = 0.0;
  std::fill(still_[0].begin(), still_[0].end(), 0.0);
  for (int n = 0; n < partials_; ++n) {
    const auto i = static_cast<std::size_t>(n);
    for (int d = 0; d < kD; ++d) still_[0][static_cast<std::size_t>(pair_speed(n) + d)] = -body_.share(n);
    moving_ += body_.source().end[i] * body_.share(n);
  }
  still_push_[0] = still_push(free_, still_[0].data());

  // 2. The felt: its small steps, and the partials that the string has with it at rest.
  if (damped_) {
    if (const Status s = felt_.build(body_.felt(), full); s != Status::ok) return s;
    if (const Status s = shape_.build(body_.felt(), full, scratch); s != Status::ok) return s;
    if (const Status s = own_.build(shape_, 1.0); s != Status::ok) return s;
    std::copy(still_[0].begin(), still_[0].end(), state_.begin());
    speed_ = {1.0, 1.0};
    enter_own();
    std::copy(state_.begin(), state_.end(), still_[1].begin());
    still_push_[1] = still_push(own_, still_[1].data());

    // 3. How much of a move its felt pulls against before the block is over: a unit move in the first
    //    sample.
    Block moves{};
    moves[at(0, 0)] = 1.0;
    Pulls room{};
    const PairPulls pulls{room.data(), felt_.small_steps()};
    felt_.answer_moves(moves.data(), pulls);
    for (int p = 0; p < felt_.points(); ++p)
      for (int i = 0; i < felt_.small_steps(); ++i)
        reached_ = std::fmax(reached_, std::fabs(pulls.at(p, i)[0]) / full);
  }
  strength_ = full_;
  clear();
  return Status::ok;
}

/// Declared in the header.
LoopString::Lines LoopString::still_push(const PairString<kB>& table, const double* state) noexcept {
  Block pushes{};
  table.head(state, {1.0, 1.0}, pushes.data());
  Lines one{};
  for (int m = 0; m < kB; ++m) one[static_cast<std::size_t>(m)] = pushes[at(m, 0)];
  return one;
}

/// Declared in the header; the overview's "What it pulls".
void LoopString::answers(LoopDampers which, double* z) const noexcept {
  const Lines& h = loop_answers(which);
  z[0] = body_.first_answer();
  for (int l = 1; l < kB; ++l) z[l] = fmadd(body_.spring(), sample_ * l, h[static_cast<std::size_t>(l)]);
}

// ===========================================================================================================
// A block: what it will pull
// ===========================================================================================================

/// Declared in the header.
void LoopString::pull(const LoopLines& r) noexcept BDSM_NONBLOCKING {
  Block pushes{};
  through_ = asked_ = false;
  said_ = true;
  if (steps_through()) {
    Pulls room;
    PairDamper<kB>::press(through(pushes, room));
  } else if (asleep_) {
    const Lines& heart = still_push_[form_ == Form::own ? 1 : 0];
    for (int m = 0; m < kB; ++m)
      for (int d = 0; d < kD; ++d)
        pushes[at(m, d)] = heart[static_cast<std::size_t>(m)] * speed_[static_cast<std::size_t>(d)];
  } else {
    (form_ == Form::own ? own_ : free_).head(state_.data(), speed_, pushes.data());
  }
  say(pushes, r);
}

/// Declared in the header.
void LoopString::pull(LoopString& a, const LoopLines& r_a, LoopString& b,
                      const LoopLines& r_b) noexcept BDSM_NONBLOCKING {
  Block of_a{}, of_b{};
  Pulls room_a, room_b;
  a.asked_ = b.asked_ = false;
  a.said_ = b.said_ = true;
  PairDamper<kB>::press(a.through(of_a, room_a), b.through(of_b, room_b));
  a.say(of_a, r_a);
  b.say(of_b, r_b);
}

/// Declared in the header. Whoever calls it runs the steps.
PairDamper<kLoopBlock>::Block LoopString::through(Block& pushes, Pulls& room) noexcept BDSM_NONBLOCKING {
  through_ = true;
  return {.felt = &felt_,
          .strength = strength_,
          .speed = speed_,
          .from = state_.data(),
          .to = next_.data(),
          .pulls = {room.data(), felt_.small_steps()},
          .pushes = pushes.data()};
}

/// Declared in the header.
void LoopString::say(const Block& pushes, const LoopLines& r) const noexcept BDSM_NONBLOCKING {
  for (int d = 0; d < kD; ++d) {
    const auto i = static_cast<std::size_t>(d);
    for (int m = 0; m < kB; ++m) {
      r[i][m] = fmadd(body_.spring(), middle(d, m), pushes[at(m, d)]);
    }
  }
}

// ===========================================================================================================
// A block: what it pulls under moves that somebody asks about
// ===========================================================================================================

/// Declared in the header.
void LoopString::ask(LoopDampers loop, const LoopLinesIn& d, const LoopLinesIn& r,
                     const LoopLines& dr) noexcept BDSM_NONBLOCKING {
  asked_ = true;
  for (int m = 0; m < kB; ++m)
    for (int t = 0; t < kD; ++t) asked_with_[at(m, t)] = d[static_cast<std::size_t>(t)][m];
  const Lines& reckoned = loop_answers(loop);

  // 1. On its free or its own partials both answers are known, and dr is a short sum.
  if (form_ != Form::pressed) {
    const Lines& own = form_ == Form::own ? own_.answers() : free_.answers();
    Lines apart;
    for (std::size_t l = 0; l < apart.size(); ++l) apart[l] = own[l] - reckoned[l];
    for (std::size_t t = 0; t < dr.size(); ++t) {
      std::fill_n(dr[t], kB, 0.0);
      add_later(apart, d[t], dr[t]);
    }
    return;
  }

  // 2. Under a felt that presses with any strength nobody knows the answer beforehand: through the block
  //    once more, now with the moves. The state at the block's end stays in next_, where take() goes on
  //    from it.
  if (asleep_) stand_still(speed_);
  Block pushes{};
  Pulls room;
  PairDamper<kB>::Block steps = through(pushes, room);
  steps.moves = asked_with_.data();
  PairDamper<kB>::press(steps);

  // 3. What it pulls now, less r + z * d, is dr. Its end's mass and spring answer a move whatever the
  //    felt does, here as in z, so that they need not be reckoned at all: of z only h is left, what the
  //    partials send back from the sample after the move on.
  Lines less;
  for (std::size_t l = 0; l < less.size(); ++l) less[l] = -reckoned[l];
  for (int t = 0; t < kD; ++t) {
    const auto i = static_cast<std::size_t>(t);
    for (int m = 0; m < kB; ++m) dr[i][m] = fmadd(body_.spring(), middle(t, m), pushes[at(m, t)]) - r[i][m];
    add_later(less, d[i], dr[i]);
  }
}

// ===========================================================================================================
// A block: its moves
// ===========================================================================================================

/// Declared in the header.
void LoopString::take(LoopDampers loop, const LoopLinesIn& d) noexcept BDSM_NONBLOCKING {
  Block moves;
  for (int m = 0; m < kB; ++m)
    for (int t = 0; t < kD; ++t) moves[at(m, t)] = d[static_cast<std::size_t>(t)][m];
  const Ends before = speed_;
  said_ = false;
  move_ends(moves);
  const bool asked = std::exchange(asked_, false), through = std::exchange(through_, false);

  // 1. One that sleeps sleeps on, unless enough may have reached it. Then it goes from standing still,
  //    like any other. (One that was asked under its felt stands there already.)
  if (asleep_) {
    if (!reaches(before, moves)) return;
    if (!through) stand_still(before);
  }

  if (form_ == Form::own) {
    own_.tail(moves.data(), state_.data(), state_.data());
  } else if (!damped_ || (loop == LoopDampers::up && !through)) {
    // 2. A free string whose answer the loop has, so that it is the same whether somebody asked: its
    //    moves and the block in one pass. (With it goes one that stood still under its felt until now: a
    //    felt does not pull at a string that does not move.)
    free_.tail(moves.data(), state_.data(), state_.data());
  } else {
    // 3. S(d') + A(d - d'), the overview's "It pulls what the board was told". First as it goes by
    //    itself, under the moves that it was asked with, or none ...
    if (!through) {
      if (asked)
        free_.tail(asked_with_.data(), state_.data(), next_.data());
      else
        free_.go(state_.data(), next_.data());
    }
    if (asked)
      for (std::size_t i = 0; i < moves.size(); ++i) moves[i] -= asked_with_[i];
    // ... then under the others as the loop reckons: with its felt on it at full strength, or with none.
    if (loop == LoopDampers::down)
      felt_.take_rested(moves.data(), next_.data(), state_.data());
    else
      felt_.take_answer(moves.data(), next_.data(), state_.data());
  }

  // What reached a sleeping string may be too little to stay awake for.
  if (asleep_) asleep_ = beyond_rest() <= kSilent;
}

/// Declared in the header.
void LoopString::follow(const LoopLinesIn& d) noexcept BDSM_NONBLOCKING {
  Block moves;
  for (int m = 0; m < kB; ++m)
    for (int t = 0; t < kD; ++t) moves[at(m, t)] = d[static_cast<std::size_t>(t)][m];
  move_ends(moves);
}

/// Declared in the header. A move in sample m adds to the way of that sample half, for it comes in two
/// halves at its beginning and its end, and to the way of every later sample all of it.
void LoopString::move_ends(const Block& moves) noexcept BDSM_NONBLOCKING {
  for (int t = 0; t < kD; ++t) {
    const auto i = static_cast<std::size_t>(t);
    double moved = 0.0, way = 0.0;  // the way in samples times m/s
    for (int m = 0; m < kB; ++m) {
      moved += moves[at(m, t)];
      way = fmadd(moves[at(m, t)], kB - 0.5 - m, way);
    }
    // What the rounding of an addition to the place leaves is given back at the next one.
    const double step = fmadd(sample_, fmadd<double>(speed_[i], kB, way), place_rest_[i]);
    const double old = place_[i];
    place_[i] = old + step;
    place_rest_[i] = step - (place_[i] - old);
    speed_[i] += moved;
  }
}

/// Declared in the header. A change of the end's speed by x gives the partials sum M^2 / m x^2 / 2 as
/// seen from the end, and no part of it grows afterwards. Seen from the room it is at most twice as fast.
bool LoopString::reaches(const Ends& speed, const Block& moves) const noexcept BDSM_NONBLOCKING {
  double squares = 0.0;
  for (int t = 0; t < kD; ++t) {
    double most = std::fabs(speed[static_cast<std::size_t>(t)]);
    for (int m = 0; m < kB; ++m) most += std::fabs(moves[at(m, t)]);
    squares = fmadd(most, most, squares);
  }
  return !(2.0 * moving_ * squares <= kSilent);  // (moves that are no numbers do reach it)
}

// ===========================================================================================================
// Between two blocks
// ===========================================================================================================

/// Declared in the header.
void LoopString::turn(double strength, const LoopOutlook& next) noexcept BDSM_NONBLOCKING {
  strength_ = strength;
  said_for_ = next.loop;
  const bool rests = damped_ && strength == full_ && !next.lifting;
  resting_ = rests ? std::min(resting_ + 1, kWait + kSpread) : 0;
  if (!asleep_) {
    // 1. By which partials it goes on.
    const bool down = next.loop == LoopDampers::down;
    if (form_ == Form::own) {
      if (strength != full_ || !down || comes_back_ < next.warned) leave_own();
    } else if (down && resting_ > kWait + goes_over_) {
      enter_own();
    }
    if (form_ != Form::own) form_ = strength > 0.0 ? Form::pressed : Form::free;
    // 2. Whether it may sleep. What its ends alone could have brought it is asked first: that is cheap.
    if (!next.look || reaches(speed_, Block{}) || beyond_rest() > kSilent) return;
    asleep_ = true;
  }
  form_ = asleep_form(next.loop, next.lifting);
}

/// Declared in the header.
void LoopString::change(double strength, LoopDampers loop, bool lifting) noexcept BDSM_NONBLOCKING {
  strength_ = strength;
  said_for_ = loop;
  if (strength != full_) resting_ = 0;
  if (asleep_) {
    form_ = asleep_form(loop, lifting);
    return;
  }
  if (form_ == Form::own && (strength != full_ || loop != LoopDampers::down)) leave_own();
  if (form_ != Form::own) form_ = strength > 0.0 ? Form::pressed : Form::free;
}

/// Declared in the header. All numbers of both states are written, those that fill up the last chunk too:
/// so it ends a motion that is no number any more.
void LoopString::clear() noexcept BDSM_NONBLOCKING {
  std::fill(state_.begin(), state_.end(), 0.0);
  std::fill(next_.begin(), next_.end(), 0.0);
  place_ = place_rest_ = speed_ = {};
  resting_ = 0;
  through_ = asked_ = said_ = false;
  asleep_ = true;
  form_ = asleep_form(said_for_, false);
}

/// Declared in the header.
void LoopString::enter_own() noexcept BDSM_NONBLOCKING {
  const double* const from = state_.data();
  double* const to = next_.data();
  const auto place = [from](std::size_t d, int n) noexcept BDSM_NONBLOCKING {
    return from[pair_place(n) + static_cast<int>(d)];
  };
  const auto speed = [from](std::size_t d, int n) noexcept BDSM_NONBLOCKING {
    return from[pair_speed(n) + static_cast<int>(d)];
  };
  const auto put = [to](std::size_t d, int k, double one, double two) noexcept BDSM_NONBLOCKING {
    to[pair_place(k) + static_cast<int>(d)] = one;
    to[pair_speed(k) + static_cast<int>(d)] = two;
  };
  alignas(rt::kSharingGranule) std::array<std::array<double, 8 * kMostPartials>, kD> sums;
  shape_.to_own(place, speed, speed_, std::array<double*, kD>{sums[0].data(), sums[1].data()}, put);
  std::swap(state_, next_);
  form_ = Form::own;
}

/// Declared in the header.
void LoopString::leave_own() noexcept BDSM_NONBLOCKING {
  free_state(next_.data());
  std::swap(state_, next_);
  form_ = Form::pressed;
  resting_ = 0;
}

/// Declared in the header.
void LoopString::stand_still(const Ends& speed) noexcept BDSM_NONBLOCKING {
  const double* const still = still_[form_ == Form::own ? 1 : 0].data();
  for (int i = 0; i < pair_state_size(partials_); i += kD)
    for (int t = 0; t < kD; ++t)
      state_[static_cast<std::size_t>(i + t)] = still[i + t] * speed[static_cast<std::size_t>(t)];
}

/// Declared in the header. Own partials count with the most that they can hold (own_partials.hpp,
/// "Energy").
double LoopString::beyond_rest() const noexcept BDSM_NONBLOCKING {
  const bool own = form_ == Form::own;
  const double* const still = still_[own ? 1 : 0].data();
  double twice = 0.0;
  for (int n = 0; n < partials_ && twice <= 2.0 * kSilent; ++n) {
    double places = 0.0, speeds = 0.0;  // the squares, both directions together
    for (int t = 0; t < kD; ++t) {
      const double v = speed_[static_cast<std::size_t>(t)];
      const double place =
          fmadd(-still[pair_place(n)], v, state_[static_cast<std::size_t>(pair_place(n) + t)]);
      const double speed =
          fmadd(-still[pair_speed(n)], v, state_[static_cast<std::size_t>(pair_speed(n) + t)]);
      places = fmadd(place, place, places);
      speeds = fmadd(speed, speed, speeds);
    }
    twice += own ? shape_.most(n) * (places + speeds)
                 : body_.stiffness(n) * places + body_.source().mass[static_cast<std::size_t>(n)] * speeds;
  }
  // (A motion that is no number is not a small one.)
  return twice >= 0.0 ? 0.5 * twice : std::numeric_limits<double>::infinity();
}

/// Declared in the header.
void LoopString::fetch() const noexcept BDSM_NONBLOCKING {
  if (asleep_) return;
  fetch_line_by_line(state_.data(), state_.size());
  if (form_ == Form::pressed) {
    fetch_line_by_line(next_.data(), next_.size());
  } else {
    const std::span<const double> table = (form_ == Form::own ? own_ : free_).table();
    fetch_line_by_line(table.data(), table.size());
  }
}

// ===========================================================================================================
// Queries
// ===========================================================================================================

/// Declared in the header.
void LoopString::free_state(double* state) const noexcept BDSM_NONBLOCKING {
  const auto numbers = static_cast<std::size_t>(pair_state_size(partials_));
  if (asleep_) {
    for (std::size_t i = 0; i < numbers; ++i)
      state[i] = still_[0][i] * speed_[i % static_cast<std::size_t>(kD)];
    return;
  }
  if (form_ != Form::own) {
    std::copy_n(state_.data(), numbers, state);
    return;
  }
  const double* const from = state_.data();
  const auto place = [from](std::size_t d, int k) noexcept BDSM_NONBLOCKING {
    return from[pair_place(k) + static_cast<int>(d)];
  };
  const auto speed = [from](std::size_t d, int k) noexcept BDSM_NONBLOCKING {
    return from[pair_speed(k) + static_cast<int>(d)];
  };
  const auto put = [state](std::size_t d, int n, double q, double v) noexcept BDSM_NONBLOCKING {
    state[pair_place(n) + static_cast<int>(d)] = q;
    state[pair_speed(n) + static_cast<int>(d)] = v;
  };
  shape_.to_free(place, speed, speed_, put);
  // The places that fill up the last chunk are nobody's: 0, as in every state.
  for (int n = partials_; n % kBlockLanes != 0; ++n)
    for (int d = 0; d < kD; ++d) state[pair_place(n) + d] = state[pair_speed(n) + d] = 0.0;
}

/// Declared in the header.
void LoopString::set_state(const double* state, const std::array<double, kPairDirections>& place,
                           const std::array<double, kPairDirections>& speed) noexcept BDSM_NONBLOCKING {
  std::copy_n(state, pair_state_size(partials_), state_.data());
  place_ = place;
  place_rest_ = {};
  speed_ = speed;
  resting_ = 0;
  asleep_ = through_ = asked_ = said_ = false;
  form_ = strength_ > 0.0 ? Form::pressed : Form::free;
}

/// Declared in the header. A sleeping string stands still in the room: seen from its end, whose speed is
/// v, the partials have the speeds -(M_n / m_n) v, and with the end they hold sum M_n^2 / m_n v^2 / 2
/// less than the end would by itself. By own partials it is BlockOwnString::energy_at_most()'s bound: of
/// the partials, of the bend that the felt gives them while the end moves, and of the end, the roots add
/// up at most.
double LoopString::energy_at_most() const noexcept BDSM_NONBLOCKING {
  double all = 0.0;
  for (int d = 0; d < kD; ++d) {
    const double v = speed(d), end = body_.end_energy(place(d), v);
    if (asleep_) {
      all += fmadd(-0.5 * moving_ * v, v, end);
    } else if (form_ != Form::own) {
      all += body_.energy(state_.data(), d, place(d), v);
    } else {
      double twice = 0.0;
      for (int k = 0; k < partials_; ++k) {
        const double one = state_[static_cast<std::size_t>(pair_place(k) + d)];
        const double two = state_[static_cast<std::size_t>(pair_speed(k) + d)];
        twice = fmadd(shape_.most(k), fmadd(one, one, two * two), twice);
      }
      const double root =
          std::sqrt(0.5 * twice) + std::fabs(v) * std::sqrt(shape_.bend_energy()) + std::sqrt(end);
      all = fmadd(root, root, all);
    }
  }
  return all;
}

/// Declared in the header.
double LoopString::energy(int direction) const noexcept {
  const auto d = static_cast<std::size_t>(direction);
  std::array<double, static_cast<std::size_t>(pair_state_size(kMostPartials))> state;
  free_state(state.data());
  return body_.energy(state.data(), direction, place_[d], speed_[d]);
}

}  // namespace bdsm
