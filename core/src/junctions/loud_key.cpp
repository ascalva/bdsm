// -- Junctions / LoudKey: a key's loud strings before, in and after a block ---------------------------------
// OBJECT:    the bodies of LoudKey: the moves that a pass is given, the passes of a calm key and of a struck
//            one, the ledgers, who becomes loud and who falls quiet, and how a quiet one glides.
// INVARIANT: that of loud_key.hpp. One order for every sum, so the same bits on every thread and at every
//            width of the vectors.
// ENFORCED:  test: test_loud_key.cpp.
// SEE:       loud_key.hpp (the model: read its overview first); loud_string.cpp (a pass).

#include "bdsm/junctions/loud_key.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/fp.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

namespace {

constexpr int kB = kLoopBlock;  ///< samples in a block

/// y(m) += sum_j sum_{l <= m} a_j(l) x_j(m - l) for m = 0 .. 31, over `count` rows j; eight results at a
/// time. The rows a_j have their zeros in front, which are read for what comes before a sample. nullptr for a
/// row that answers nothing.
void add_answers(double* BDSM_RESTRICT y, const double* const* a, const double* const* x,
                 int count) noexcept BDSM_NONBLOCKING {
  constexpr int kGroup = LoudString::kLead;
  using V = simd::vec<double, simd::chunk_width<double, kGroup>()>;
  constexpr int kOf = kGroup / V::width;
  static_assert(kB % kGroup == 0);
  for (int from = 0; from < kB; from += kGroup) {
    V sum[kOf];
    BDSM_SIMD_UNROLL
    for (int v = 0; v < kOf; ++v) sum[v] = V::load(y + from + v * V::width);
    for (int j = 0; j < count; ++j) {
      if (a[j] == nullptr) continue;
      for (int m = 0; m < from + kGroup; ++m) {
        const V by = V::broadcast(x[j][m]);
        BDSM_SIMD_UNROLL
        for (int v = 0; v < kOf; ++v)
          sum[v] = simd::fmadd(V::load(a[j] + (from - m) + v * V::width), by, sum[v]);
      }
    }
    BDSM_SIMD_UNROLL
    for (int v = 0; v < kOf; ++v) simd::store(y + from + v * V::width, sum[v]);
  }
}

/// T sum_m f(m) (v(m) + d(m) / 2): the work of the force f on an end that has the speed `speed` at the
/// block's start and whose speed changes by d(m) in sample m [J].
double work_of(const double* f, const double* d, double speed, double sample) noexcept BDSM_NONBLOCKING {
  double sum = 0.0;
  for (int m = 0; m < kB; ++m) {
    sum = fmadd(f[m], fmadd(0.5, d[m], speed), sum);
    speed += d[m];
  }
  return sample * sum;
}

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the header. Something that is no number is not 0, either.
bool LoudKey::wanted(const LoopKeySource& key) noexcept {
  for (int i = 0; i < std::min(key.unisons, kLoopUnison); ++i)
    if (key.string[at(i)].stretch_n != 0.0) return true;
  return false;
}

/// Declared in the header.
int LoudKey::rods_of(const LoopKeySource& key) noexcept {
  int rods = 0;
  for (int i = 0; i < std::min(key.unisons, kLoopUnison); ++i) rods += key.string[at(i)].along != nullptr;
  return rods;
}

/// Declared in the header.
bool LoudKey::fits(const LoopKeySource& key) noexcept {
  if (!wanted(key) || key.unisons > kLoopUnison) return false;
  for (int i = 0; i < key.unisons; ++i) {
    const LoopStringSource& s = key.string[at(i)];
    if (s.direction[0] == nullptr || !(s.stretch_n > 0.0)) return false;
    if (s.direction[0]->bank().modes() > LoopString::kMostPartials) return false;
    if (s.along != nullptr && s.along->bank().modes() > kMostAlong) return false;
  }
  return rods_of(key) == key.unisons || rods_of(key) == 1;
}

/// Declared in the header.
std::size_t LoudKey::required_bytes(const LoopKeySource& key) noexcept {
  if (!fits(key)) return 0;
  const int rods = rods_of(key), rows = key.unisons * kD + rods;
  std::size_t bytes = Arena::bytes_for<One>(at(key.unisons)) +
                      Arena::bytes_for<double, Arena::kMaxAlign>(local_size(rows)) +
                      Arena::bytes_for<double, Arena::kMaxAlign>(own_size(rows));
  for (int i = 0; i < key.unisons; ++i) {
    const LoopStringSource& s = key.string[at(i)];
    bytes += LoudString::required_bytes(s.direction[0]->bank().modes(),
                                        rods == key.unisons ? s.along->bank().modes() : 0);
  }
  return bytes;
}

/// Declared in the header.
Status LoudKey::init(Arena& arena, const LoopKeySource& key) noexcept {
  strings_ = rods_ = 0;
  if (required_bytes(key) == 0) return Status::invalid_argument;
  const int rods = rods_of(key), rows = key.unisons * kD + rods;
  one_ = arena.alloc<One>(at(key.unisons));
  local_ = arena.alloc<double, Arena::kMaxAlign>(local_size(rows));
  answers_ = arena.alloc<double, Arena::kMaxAlign>(own_size(rows));
  if (arena.failed()) return Status::out_of_memory;
  own_ = rods == key.unisons;
  for (int i = 0; i < key.unisons; ++i) {
    const LoopStringSource& s = key.string[at(i)];
    if (const Status status = one_[at(i)].string.init(arena, s.direction[0]->bank().modes(),
                                                      own_ ? s.along->bank().modes() : 0);
        status != Status::ok)
      return status;
  }
  strings_ = key.unisons, rods_ = rods;
  return Status::ok;
}

/// Declared in the header.
Status LoudKey::build(const LoopKeySource& key, const Strings& strings, LoopKey* hammer,
                      const std::array<int, kLoopKeyRows>& row, double sample_s) noexcept {
  if (strings_ == 0 || !fits(key) || key.unisons != strings_ || rods_of(key) != rods_)
    return Status::invalid_argument;
  std::array<double, static_cast<std::size_t>(LoopString::kMostPartials)> strike;
  for (int i = 0; i < strings_; ++i) {
    const LoopStringSource& s = key.string[at(i)];
    One& x = one_[at(i)];
    x.calm = strings.across[at(i)], x.rod = strings.along[at(i)];
    if (x.calm == nullptr || x.rod == nullptr || !(s.tension_n > 0.0) || !std::isfinite(s.tension_n))
      return Status::invalid_argument;
    // The rods' rows stand behind all others.
    x.row = {kD * i, kD * i + 1, kD * strings_ + (own_ ? i : 0)};
    const auto& bank = s.direction[0]->bank();
    const int partials = bank.modes();
    for (int n = 0; n < partials; ++n)
      strike[at(n)] = key.hammer.port >= 0 ? bank.weight(key.hammer.port, n) : 0.0;
    x.share = key.hammer.share[at(i)];
    if (const Status status = x.string.build({.across = &x.calm->body(),
                                              .along = own_ ? &x.rod->body() : nullptr,
                                              .strike = std::span<const double>(strike).first(at(partials)),
                                              .stretch_n = s.stretch_n,
                                              .length_m = s.length_m});
        status != Status::ok)
      return status;
    const double pull = kQuiet * s.tension_n;
    x.quiet = 0.25 * pull * pull;
    x.still = kStill * s.tension_n;
    // How the string and its rod answer the bridge: three lines for each loop.
    for (const LoopDampers which : {LoopDampers::up, LoopDampers::down})
      for (int axis = 0; axis < kLoopAxes; ++axis) {
        double* const to =
            answers_.data() + (static_cast<int>(which) * rows() + x.row[at(axis)]) * kLed + kLead;
        (axis < kD ? x.calm : x.rod)->answers(which, to);
      }
  }
  hammer_ = hammer;
  row_ = row;
  sample_ = sample_s;
  has_local_ = {};
  clear();
  return Status::ok;
}

/// Declared in the header. LoopKey has the rows across in the same order.
void LoudKey::set_local(LoopDampers which, const double* answers) noexcept {
  const int loop = static_cast<int>(which), n = rows(), across = strings_ * kD;
  has_local_[at(loop)] = answers != nullptr;
  if (answers != nullptr)
    for (int pair = 0; pair < n * n; ++pair)
      std::copy_n(answers + pair * kB, kB, local_.begin() + (loop * n * n + pair) * kLed + kLead);
  if (hammer_ == nullptr) return;
  if (answers == nullptr) return hammer_->set_local(which, nullptr);
  std::array<double, static_cast<std::size_t>(LoopKey::kRows * LoopKey::kRows * kB)> part;
  for (int i = 0; i < across; ++i)
    for (int j = 0; j < across; ++j)
      std::copy_n(answers + (i * n + j) * kB, kB, part.begin() + (i * across + j) * kB);
  hammer_->set_local(which, part.data());
}

// ===========================================================================================================
// A pass
// ===========================================================================================================

/// Declared in the header.
LoudString::Motion LoudKey::motion(const One& x, const double* state, const double* along, double along_place,
                                   double along_speed) noexcept BDSM_NONBLOCKING {
  return {.state = state,
          .place = places(x),
          .speed = speeds(x),
          .along = along,
          .along_place = along_place,
          .along_speed = along_speed};
}

/// Declared in the header.
void LoudKey::run(One& x, const double* state, LoopDampers loop, const std::array<Lines, kLoopAxes>& moves,
                  const double* felt) noexcept BDSM_NONBLOCKING {
  AlongState along;
  if (own_) x.rod->free_state(along.data());
  x.along_speed = x.rod->speed(0);
  LoudString::Block block;
  for (std::size_t t = 0; t < moves.size(); ++t) {
    block.moves[t] = moves[t].data();
    block.pulls[t] = x.pulls[t].data();
    for (std::size_t j = 0; j < moves.size(); ++j) block.answers[t][j] = answers(loop, x.row[t], x.row[j]);
  }
  block.felt = felt;
  block.share = x.share;
  block.kept = x.stretch;
  block.starts = x.way == Way::comes ? 0.0 : 1.0;
  block.ends = x.way == Way::goes ? 0.0 : 1.0;
  block.mean = x.mean;
  x.string.pass(motion(x, state, along.data(), x.rod->place(0), x.along_speed), block);
  x.passed = true;
}

/// Declared in the header.
void LoudKey::push(LoopDampers loop, const double* a, const double* steady, const double* swinging,
                   const double* r, RowLines& pushed) const noexcept BDSM_NONBLOCKING {
  for (int q = 0; q < rows(); ++q) {
    const double even = steady[row_[at(q)]] + swinging[row_[at(q)]];
    const double odd = steady[row_[at(q)]] - swinging[row_[at(q)]];
    for (int m = 0; m < kB; ++m) pushed[at(q)][at(m)] = line(r, q)[m] + (m % 2 == 0 ? even : odd);
    const double* const own = own_answers(loop, q);
    const double* const free = line(a, q);
    add_answers(pushed[at(q)].data(), &own, &free, 1);
  }
}

/// Declared in the header.
void LoudKey::reckon(LoopDampers loop, int q, const double* a, const RowLines& pushed,
                     double* moves) const noexcept BDSM_NONBLOCKING {
  std::array<const double*, kRows> by{}, from{};
  for (int j = 0; j < rows(); ++j) by[at(j)] = answers(loop, q, j), from[at(j)] = pushed[at(j)].data();
  std::copy_n(line(a, q), kB, moves);
  add_answers(moves, by.data(), from.data(), rows());
}

/// Declared in the header; the overview's "When it knows enough".
void LoudKey::pass(LoopDampers loop, const double* a, const double* steady, const double* swinging,
                   double* r) noexcept BDSM_NONBLOCKING {
  // 1. The moves of the loud ones' rows without a stretch, and with them the passes.
  RowLines pushed;
  push(loop, a, steady, swinging, r, pushed);
  State state;
  for (One& x : one_) {
    if (!(x.level > 0.0)) continue;
    std::array<Lines, kLoopAxes> moves;
    for (std::size_t t = 0; t < moves.size(); ++t) reckon(loop, x.row[t], a, pushed, moves[t].data());
    x.calm->free_state(state.data());
    run(x, state.data(), loop, moves, nullptr);
  }

  // 2. Only now into r, for all of them have read it.
  for (const One& x : one_)
    for (std::size_t t = 0; t < x.pulls.size() && x.passed; ++t) {
      double* const to = line(r, x.row[t]);
      for (int m = 0; m < kB; ++m) to[m] += x.pulls[t][at(m)];
    }
}

// ===========================================================================================================
// The ledger
// ===========================================================================================================

/// Declared in the header. The board has the forces with the other sign. Where the strings share a rod, a
/// string only has the work of what its own stretch pulls along.
double LoudKey::work(const One& x, const double* d, const double* e) const noexcept BDSM_NONBLOCKING {
  double done = 0.0;
  for (int t = 0; t < kD; ++t) {
    const int q = x.row[at(t)];
    done -= work_of(line(e, q), line(d, q), x.calm->speed(t), sample_);
  }
  const int q = x.row[kD];
  return own_ ? done - work_of(line(e, q), line(d, q), x.along_speed, sample_)
              : done + work_of(x.pulls[kD].data(), line(d, q), x.along_speed, sample_);
}

/// Declared in the header.
double LoudKey::holds(const One& x, const double* state, const double* along,
                      double along_place) const noexcept BDSM_NONBLOCKING {
  double all = 0.0;
  for (int t = 0; t < kD; ++t) all += x.calm->body().energy(state, t, x.calm->place(t), x.calm->speed(t));
  if (own_) all += x.rod->body().energy(along, 0, along_place, x.rod->speed(0));
  return all;
}

/// Declared in the header.
double LoudKey::stretch(const One& x, const double* state, const double* along,
                        double along_place) noexcept BDSM_NONBLOCKING {
  return x.string.energy(motion(x, state, along, along_place, 0.0));
}

/// Declared in the header.
void LoudKey::book(One& x) noexcept BDSM_NONBLOCKING {
  State state;
  AlongState along;
  x.calm->free_state(state.data());
  if (own_) x.rod->free_state(along.data());
  x.have =
      holds(x, state.data(), along.data(), x.rod->place(0)) + x.string.energy_of(x.mean, x.rod->place(0));
}

/// Declared in the header.
void LoudKey::add_speeds(const One& x, const double* state, Speeds& all) noexcept BDSM_NONBLOCKING {
  const BlockSource& body = x.calm->body().source();
  Ends handed{};
  double squares = 0.0;
  for (int n = 0; n < x.calm->partials(); ++n)
    for (int t = 0; t < kD; ++t) {
      const double v = state[pair_speed(n) + t];
      squares = fmadd(body.mass[at(n)] * v, v, squares);
      handed[at(t)] = fmadd(body.end[at(n)], v, handed[at(t)]);
    }
  all.square += 0.5 * squares;
  all.mixed += handed[0] * x.calm->speed(0) + handed[1] * x.calm->speed(1);
}

/// Declared in the header.
double LoudKey::lost(const Speeds& of, double by) noexcept BDSM_NONBLOCKING {
  return fmadd(2.0 * of.square + of.mixed, by, -of.square * by * by);
}

/// Declared in the header. With all speeds (1 - x) of what they are, the energy becomes less by lost(x). If
/// that is never enough, the speeds take as much as they can, at the x where it is largest, and the rest is
/// owed.
LoudKey::Settled LoudKey::settle(double over, const Speeds& of) noexcept BDSM_NONBLOCKING {
  if (!(over > 0.0)) return {};
  const double b = 2.0 * of.square + of.mixed, inside = b * b - 4.0 * of.square * over;
  if (!(b > 0.0)) return {.keep = 1.0, .took = 0.0, .done = false};
  const bool enough = inside >= 0.0;
  const double x = std::fmin(1.0, enough ? 2.0 * over / (b + std::sqrt(inside)) : 0.5 * b / of.square);
  return {.keep = 1.0 - x, .took = lost(of, x), .done = enough && x < 1.0};
}

/// Declared in the header.
void LoudKey::slow(const One& x, double keep, double* state) noexcept BDSM_NONBLOCKING {
  for (int n = 0; n < x.calm->partials(); ++n)
    for (int t = 0; t < kD; ++t) state[pair_speed(n) + t] *= keep;
}

/// Declared in the header.
void LoudKey::take_rod(One& x, const double* d, AlongState& along) noexcept BDSM_NONBLOCKING {
  if (!own_) return;
  const double* const moves = line(d, x.row[kD]);
  x.rod->take({moves, moves});
  x.rod->free_state(along.data());
  x.string.give_along(along.data());
  const Ends place = {x.rod->place(0), x.rod->place(1)}, speed = {x.rod->speed(0), x.rod->speed(1)};
  x.rod->set_state(along.data(), place, speed);
}

/// Declared in the header.
void LoudKey::finish(int i, const double* d, const double* e, double floor) noexcept BDSM_NONBLOCKING {
  One& x = one_[at(i)];
  State state;
  AlongState along;
  const double came = work(x, d, e);

  // 1. The block into the motions: the string as if it had not been stretched, and what the pass has found.
  const double *const up = line(d, x.row[0]), *const across = line(d, x.row[1]);
  x.calm->take({up, across});
  x.calm->free_state(state.data());
  x.string.give(state.data());
  take_rod(x, d, along);
  x.passed = false;

  // 2. The books. Who has gone over to the mean has no stretch any more. What that held beyond the mean is
  //    gone; if it held less, the rest has to be paid for.
  const double end = x.rod->place(0);
  const bool gone = x.way == Way::goes;
  const double may = x.have + came,
               now = holds(x, state.data(), along.data(), end) +
                     (gone ? x.string.energy_of(x.mean, end) : stretch(x, state.data(), along.data(), end));
  Settled how;
  if (const double over = now - may; over > 0.0) {
    Speeds of;
    add_speeds(x, state.data(), of);
    how = settle(over, of);
    slow(x, how.keep, state.data());
    x.paid += how.took;
  }
  x.calm->set_state(state.data(), places(x), speeds(x));
  x.have = how.done ? std::fmin(now, may) : may;

  // 3. How it goes on. Who falls quiet has a last block of passes before it. What a string cannot pay at once
  //    it owes: then it is not gone, but comes back.
  x.level = std::fmax(x.string.level(), kFades * x.level);
  if (gone) {
    x.way = how.done ? Way::mean : Way::comes;
    if (how.done) x.level = 0.0;
    return;
  }
  x.way = x.level >= x.quiet && x.level >= floor ? Way::loud : Way::goes;
  x.mean = x.way == Way::goes ? x.string.mean(state.data(), speeds(x)) : 0.0;
}

/// Declared in the header; the overview's "What a quiet string keeps".
void LoudKey::glide(int i, bool anew, bool rests, double* state) noexcept BDSM_NONBLOCKING {
  One& x = one_[at(i)];
  const double end = x.rod->place(0);
  // 1. By what has pulled in the block that is over. That its end stands elsewhere than in the middle counts,
  //    too, and here where it stands now does for the whole block.
  if (x.mean > 0.0) x.string.glide(state, speeds(x), x.mean + x.string.pull_of(end));
  if (!anew && !rests) return;

  // 2. What it leans with from now on, and the books: if that holds more than before, the speeds pay for it.
  double next = rests ? kLetsGo * x.mean : x.string.mean(state, speeds(x));
  if (next < x.still) next = 0.0;
  if (const double over = x.string.energy_of(next, end) - x.string.energy_of(x.mean, end); over > 0.0) {
    Speeds of;
    add_speeds(x, state, of);
    const Settled how = settle(over, of);
    if (!how.done) return;
    slow(x, how.keep, state);
    x.paid += how.took;
  }
  x.mean = next;
}

/// Declared in the header.
void LoudKey::steady(const One& x, double by, double* r) const noexcept BDSM_NONBLOCKING {
  double* const to = line(r, x.row[kD]);
  for (int m = 0; m < kB; ++m) to[m] += by;
}

/// Declared in the header.
void LoudKey::lean(int i, double* r) const noexcept BDSM_NONBLOCKING {
  if (leans(i) > 0.0) steady(one_[at(i)], leans(i), r);
}

/// Declared in the header.
void LoudKey::look(int i, double floor) noexcept BDSM_NONBLOCKING {
  One& x = one_[at(i)];
  State state;
  AlongState along;
  x.calm->free_state(state.data());
  if (own_) x.rod->free_state(along.data());
  const double level = x.string.level(motion(x, state.data(), along.data(), 0.0, 0.0));
  if (!(level >= kLouder * x.quiet && level >= kLouder * floor)) return;
  x.level = level;
  book(x);
  x.way = Way::comes;
}

// ===========================================================================================================
// A struck key
// ===========================================================================================================

/// Declared in the header.
void LoudKey::go_in(double* r) noexcept BDSM_NONBLOCKING {
  have_ = 0.0;
  State state;
  AlongState along;
  for (int i = 0; i < strings_; ++i) {
    One& x = one_[at(i)];
    if (x.way == Way::loud || x.way == Way::goes) {
      // Its stretch is there and in its ledger, and it stays.
      x.calm->free_state(state.data());
      if (own_) x.rod->free_state(along.data());
      x.stretch = stretch(x, state.data(), along.data(), x.rod->place(0));
      x.way = Way::loud, x.mean = 0.0;
    } else {
      // It has its mean, and the stretch comes in this block. Where there is no mean there is nothing to
      // take over from, and the stretch of a string that hardly swings may be there at once.
      if (x.way == Way::mean) book(x);
      if (leans(i) > 0.0) steady(x, -x.mean, r);
      x.stretch = x.string.energy_of(x.mean, x.rod->place(0));
      x.way = x.mean > 0.0 ? Way::comes : Way::loud;
    }
    have_ += x.have;
  }
  asked_ = false;
  struck_ = true;
}

/// Declared in the header.
void LoudKey::ask(LoopDampers loop, std::span<const LoopKey::Throw> throws, const double* d, const double* r,
                  double* dr) noexcept BDSM_NONBLOCKING {
  const int across = strings_ * kD;
  // 1. The key without its stretches. When it is asked again it wants to find what it has said itself.
  std::array<Lines, kLoopUnison * kD> before{};
  if (asked_) {
    before = said_;
    for (int q = 0; q < across; ++q) std::copy_n(said_[at(q)].begin(), kB, line(dr, q));
  }
  hammer_->ask(loop, throws, d, r, dr);
  for (int q = 0; q < across; ++q) std::copy_n(line(dr, q), kB, said_[at(q)].begin());

  // 2. The moves of the rows along: the board's, and what the key now says otherwise than before.
  std::array<Lines, kLoopUnison> moves_along;
  std::array<Lines, kLoopUnison * kD> news;
  std::array<const double*, kLoopUnison * kD> from{};
  for (int q = 0; q < across; ++q) {
    for (std::size_t m = 0; m < news[0].size(); ++m) news[at(q)][m] = said_[at(q)][m] - before[at(q)][m];
    from[at(q)] = news[at(q)].data();
  }
  for (int i = 0; i < rods_; ++i) {
    std::copy_n(line(d, across + i), kB, moves_along[at(i)].begin());
    std::array<const double*, kLoopUnison * kD> by{};
    for (int j = 0; j < across; ++j) by[at(j)] = answers(loop, across + i, j);
    add_answers(moves_along[at(i)].data(), by.data(), from.data(), across);
  }

  // 3. The passes. The moves that the key has gone by contain what the stretches have pulled when it was
  //    asked before. A string takes its own part out: it finds that anew.
  State state;
  for (int i = 0; i < strings_; ++i) {
    One& x = one_[at(i)];
    std::array<Lines, kLoopAxes> moves;
    std::copy_n(hammer_->moves(x.row[0]), kB, moves[0].begin());
    std::copy_n(hammer_->moves(x.row[1]), kB, moves[1].begin());
    moves[2] = moves_along[at(x.row[kD] - across)];
    if (asked_) {
      std::array<Lines, kLoopAxes> less;
      std::array<const double*, kLoopAxes> of{};
      for (std::size_t t = 0; t < less.size(); ++t) {
        for (std::size_t m = 0; m < less[t].size(); ++m) less[t][m] = -x.pulls[t][m];
        of[t] = less[t].data();
      }
      for (std::size_t t = 0; t < moves.size(); ++t) {
        std::array<const double*, kLoopAxes> by{};
        for (std::size_t j = 0; j < by.size(); ++j) by[j] = answers(loop, x.row[t], x.row[j]);
        add_answers(moves[t].data(), by.data(), of.data(), kLoopAxes);
      }
    }
    hammer_->free_state(i, state.data());
    run(x, state.data(), loop, moves, hammer_->felt_force(i));
  }
  asked_ = true;

  // 4. What they pull beyond the rest.
  for (int q = across; q < rows(); ++q) std::fill_n(line(dr, q), kB, 0.0);
  for (const One& x : one_)
    for (std::size_t t = 0; t < x.pulls.size(); ++t) {
      double* const to = line(dr, x.row[t]);
      for (int m = 0; m < kB; ++m) to[m] += x.pulls[t][at(m)];
    }
}

/// Declared in the header. Nobody has told the board yet what the key pulls beyond r + z * d. So it is with
/// every key that is asked for the first time in a block, whoever worked out the moves: ask() does the rest.
void LoudKey::ask_ahead(LoopDampers loop, std::span<const LoopKey::Throw> throws, const double* a,
                        const double* steady, const double* swinging, double* r, double* moves,
                        double* dr) noexcept BDSM_NONBLOCKING {
  RowLines pushed;
  push(loop, a, steady, swinging, r, pushed);
  for (int q = 0; q < rows(); ++q) reckon(loop, q, a, pushed, line(moves, q));
  ask(loop, throws, moves, r, dr);
  for (int q = 0; q < rows(); ++q)
    for (int m = 0; m < kB; ++m) line(r, q)[m] += line(dr, q)[m];
}

/// Declared in the header.
void LoudKey::take(LoopDampers loop, const double* d, const double* e) noexcept BDSM_NONBLOCKING {
  // 1. What came from outside.
  double may = have_ + hammer_->brought();
  for (const LoopKey::Catch& c : hammer_->catches()) may -= c.energy;
  for (const One& x : one_) may += work(x, d, e);

  // 2. The block into the motions: the key as if there were no stretches, then what the passes have found. It
  //    moves the strike points, too, and the felts go along.
  hammer_->take(loop, d);
  std::array<State, kLoopUnison> state;
  std::array<double, kLoopUnison> held{};
  Speeds of;
  double now = 0.0;
  for (int i = 0; i < strings_; ++i) {
    One& x = one_[at(i)];
    double* const at_end = state[at(i)].data();
    hammer_->free_state(i, at_end);
    x.string.give(at_end);
    hammer_->give(i, at_end);
    AlongState along;
    take_rod(x, d, along);
    // Without kicks a string does not pay for its stretch as that comes, nor get it back as it goes: the most
    // that it has been under the felt stays in the books until the kicks go on.
    x.stretch = x.string.waiting() ? x.string.kept() : stretch(x, at_end, along.data(), x.rod->place(0));
    held[at(i)] = holds(x, at_end, along.data(), x.rod->place(0)) + x.stretch;
    now += held[at(i)];
    add_speeds(x, at_end, of);
    x.level = std::fmax(x.string.level(), kFades * x.level);
    x.way = Way::loud, x.mean = 0.0;
    x.passed = false;
  }
  now += hammer_->spine().stored();

  // 3. One ledger for all of it.
  const double over = now - may;
  const Settled how = settle(over, of);
  have_ = how.done ? std::fmin(now, may) : may;
  for (int i = 0; i < strings_ && how.keep != 1.0; ++i) {
    One& x = one_[at(i)];
    Speeds own;
    add_speeds(x, state[at(i)].data(), own);
    held[at(i)] -= lost(own, 1.0 - how.keep);
    slow(x, how.keep, state[at(i)].data());
    hammer_->give(i, state[at(i)].data());
  }
  one_[0].paid += how.took;

  // 4. Each string's own, for when the hammer is gone. What they still owe is the first one's.
  double all = hammer_->spine().stored();
  for (int i = 0; i < strings_; ++i) all += one_[at(i)].have = held[at(i)];
  if (!how.done) one_[0].have -= all - have_;
  asked_ = false;
  if (hammer_->near()) return;
  struck_ = false;
  // A string that did not move at all has nothing in its books, either.
  for (One& x : one_)
    if (!(x.level > 0.0)) x.way = Way::mean;
}

// ===========================================================================================================
// Queries
// ===========================================================================================================

/// Declared in the header.
void LoudKey::clear() noexcept BDSM_NONBLOCKING {
  for (One& x : one_) {
    reset(x);
    x.paid = 0.0;
  }
  have_ = 0.0;
  asked_ = struck_ = false;
}

/// Declared in the header.
void LoudKey::reset(One& x) noexcept BDSM_NONBLOCKING {
  x.level = x.mean = x.have = x.stretch = 0.0;
  x.way = Way::mean;
  x.passed = false;
}

/// Declared in the header.
void LoudKey::forget(int i, double* r) noexcept BDSM_NONBLOCKING {
  if (leans(i) > 0.0) steady(one_[at(i)], -leans(i), r);
  reset(one_[at(i)]);
}

/// Declared in the header.
double LoudKey::energy() const noexcept BDSM_NONBLOCKING {
  double all = 0.0;
  State state;
  AlongState along;
  for (int i = 0; i < strings_; ++i) {
    const One& x = one_[at(i)];
    if (struck_) {
      all += x.stretch;
      continue;
    }
    if (x.way == Way::mean || x.way == Way::comes) {
      all += x.string.energy_of(x.mean, x.rod->place(0));
      continue;
    }
    x.calm->free_state(state.data());
    if (own_) x.rod->free_state(along.data());
    all += stretch(x, state.data(), along.data(), x.rod->place(0));
  }
  return all;
}

/// Declared in the header.
double LoudKey::paid() const noexcept {
  double all = 0.0;
  for (const One& x : one_) all += x.paid;
  return all;
}

}  // namespace bdsm
