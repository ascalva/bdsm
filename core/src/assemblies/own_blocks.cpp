// -- Assemblies / OwnBlocks: the tables, a pass, and a sample's sums ----------------------------------------
// OBJECT:    how OwnBlocks lays the keys' own modes out in packs of four sets, the tables of what a push does
//            d samples later, the modes' step for four sets at a time, and the sums of a sample.
// INVARIANT: the tables hold what the step gives that the modes take, worked out here from a unit push and
//            from a unit place and speed; every sum has one fixed order.
// ENFORCED:  test: test_live_body.cpp (against the bank, in which none of these tables exist).
// SEE:       own_blocks.hpp (the overview, the names); live_blocks.cpp (the same for the modes below the
//            split); live_board.hpp (the weights).

#include "bdsm/assemblies/own_blocks.hpp"

#include <algorithm>

namespace bdsm {

// ===========================================================================================================
// Building
// ===========================================================================================================

/// Two sets for each key that has strings, in whole chunks.
OwnBlocks::Sizes OwnBlocks::sizes(const LiveBoard& b, int ahead) noexcept {
  Sizes z;
  if (!b.ready() || ahead < 0 || ahead > kMostAhead) return z;
  for (int k = 0; k < LiveBoard::kKeys; ++k) z.keys += b.strings_of_key(k) > 0 ? 1 : 0;
  z.packs = at((z.keys + kChunkKeys - 1) / kChunkKeys * kChunkPacks);
  z.modes = at(b.own_modes()), z.mics = at(b.mics());
  z.lags = kB * at(1 + ahead), z.ends = at(LiveBoard::kDirections * b.strings());
  return z;
}

/// What each_array() asks for, in bytes.
std::size_t OwnBlocks::required_bytes(const LiveBoard& b, int ahead) noexcept {
  const Sizes z = sizes(b, ahead);
  if (z.packs == 0) return 0;
  CountArrays count{Arena::kAlign};
  OwnBlocks none;  // only the types of its arrays are asked for
  none.each_array(z, count);
  return count.bytes;
}

/// Memory, the modes' step, set after set, then the tables.
Status OwnBlocks::init(Arena& arena, const LiveBoard& b, int ahead) noexcept {
  ready_ = false;
  const Sizes z = sizes(b, ahead);
  if (z.packs == 0) return Status::invalid_argument;
  each_array(z, TakeArrays{arena});
  if (arena.failed()) return Status::out_of_memory;
  packs_ = static_cast<int>(z.packs);
  modes_ = b.own_modes(), mics_ = b.mics(), ahead_ = ahead;
  h_ = 0.5 / b.fs();

  for (int m = 0; m < modes_; ++m) {
    const ModeCoeffs& c = b.own_mode(m);
    Mode& x = mode_[at(m)];
    x = {-c.c_q, -c.delta, c.y0, 2.0 * h_ * c.damping, 0.5 * c.mass, 0.5 * c.stiffness, {}};
    double q[2] = {1.0, 0.0}, v[2] = {0.0, 1.0};  // from a unit place, and from a unit speed
    for (std::size_t d = 0; d < at(1 + kMostAhead) * kB; ++d)
      for (std::size_t from = 0; from < 2; ++from) {
        live_blocks_detail::free_step(c, h_, q[from], v[from]);
        x.reach[d / kB][from][d % kB] = v[from];
      }
  }
  // Seats without a string weigh nothing, and nobody pushes them.
  for (std::span<double> x : {weight_, hear_, pushes_})
    for (double& y : x) y = 0.0;
  keys_ = 0;
  for (int key = 0; key < LiveBoard::kKeys; ++key) {
    if (b.strings_of_key(key) == 0) continue;
    for (int direction = 0; direction < LiveBoard::kDirections; ++direction)
      take_set(b, keys_, key, direction);
    ++keys_;
  }
  make_tables(static_cast<int>(z.lags));
  ready_ = true;
  clear();
  return Status::ok;
}

/// The strings of a key follow each other among the board's ends.
void OwnBlocks::take_set(const LiveBoard& b, int k, int key, int direction) noexcept {
  const int s = set_of(k, direction), lane = s % kLanes, p = s / kLanes;
  const int first = direction * b.strings() + b.string_of(kBoardDescriptionLowNote + key, 0);
  for (int i = 0; i < b.strings_of_key(key); ++i) {
    seat_[at(first + i)] = seat_of(s, i);
    for (int m = 0; m < modes_; ++m)
      weight_[at(((p * kStrings + i) * modes_ + m) * kLanes + lane)] = b.own_weight(first + i, m);
  }
  for (int j = 0; j < mics_; ++j)
    for (int m = 0; m < modes_; ++m)
      hear_[at(((p * mics_ + j) * modes_ + m) * kLanes + lane)] =
          b.own_mic_acceleration(j, direction, key, m) * b.fs();
}

/// Mode by mode: a push of 1 N, then the mode goes on by itself; what each string of its set, and each
/// microphone, has of its speed after every sample.
void OwnBlocks::make_tables(int lags) noexcept {
  for (double& x : answer_) x = 0.0;
  for (double& x : heard_lag_) x = 0.0;
  for (int m = 0; m < modes_; ++m) {
    const Mode& c = mode_[at(m)];
    double v = c.y0, q = h_ * v;
    for (int d = 0; d < lags; ++d) {
      if (d > 0) {
        const double v1 = v + fmadd(c.ncq, fmadd(h_, v, q), c.ndk * v);
        q = fmadd(h_, v + v1, q);
        v = v1;
      }
      for (int s = 0; s < sets(); ++s) {
        const int p = s / kLanes, lane = s % kLanes;
        double w[kStrings];
        for (int i = 0; i < kStrings; ++i) w[i] = weights(p, i)[m * kLanes + lane];
        double* const k = &answer_[at((d * packs_ + p) * kPairs * kLanes + lane)];
        for (int i = 0; i < kStrings; ++i)
          for (int j = i; j < kStrings; ++j) {
            double& x = k[pair(i, j) * kLanes];
            x = fmadd(w[i] * v, w[j], x);
          }
        for (int j = 0; j < mics_; ++j)
          for (int i = 0; i < kStrings; ++i) {
            double& x = heard_lag_[at((d * mics_ + j) * seats() + seat_of(s, i))];
            x = fmadd(hearing(p, j)[m * kLanes + lane] * v, w[i], x);
          }
      }
    }
  }
}

// ===========================================================================================================
// The modes
// ===========================================================================================================

/// One mode of a pack's four sets through the first `samples` samples of the pushes e[k], each at the pack's
/// seats: ModalBank's step. w: its strings' weights, `apart` numbers from string to string. Audit: lost has
/// what the last of these samples cost each set's mode.
template <bool Audit>
BDSM_ALWAYS_INLINE void OwnBlocks::go(const Mode& c, const double* w, int apart, const double* const* e,
                                      int samples, Vec (&q)[kJ], Vec (&v)[kJ],
                                      Vec (&lost)[kJ]) const noexcept BDSM_NONBLOCKING {
  const Vec ncq = Vec::broadcast(c.ncq), ndk = Vec::broadcast(c.ndk), y0 = Vec::broadcast(c.y0),
            half = Vec::broadcast(h_);
  Vec g[kStrings][kJ];
  for (int i = 0; i < kStrings; ++i)
    for (int j = 0; j < kJ; ++j) g[i][j] = Vec::load(w + i * apart + j * kW);
  for (int k = 0; k < samples; ++k) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kJ; ++j) {
      Vec phi = simd::mul(g[0][j], Vec::load(e[k] + j * kW));
      for (int i = 1; i < kStrings; ++i)
        phi = simd::fmadd(g[i][j], Vec::load(e[k] + i * kLanes + j * kW), phi);
      const Vec dv = simd::fmadd(ncq, simd::fmadd(half, v[j], q[j]), simd::mul(ndk, v[j]));
      const Vec v1 = simd::add(v[j], simd::fmadd(y0, phi, dv));
      const Vec twice = simd::add(v[j], v1);
      q[j] = simd::fmadd(half, twice, q[j]);
      v[j] = v1;
      if constexpr (Audit) {
        const Vec mean = simd::mul(Vec::broadcast(0.5), twice);
        lost[j] = simd::mul(simd::mul(Vec::broadcast(c.loss_t), mean), mean);
      }
    }
  }
}

/// f(the pack, the mode, its four places, speeds and losses in the last sample) for every mode after the last
/// push, in copies that walk there from where the passes have brought the modes.
template <class F>
void OwnBlocks::each_now(F&& f) const noexcept BDSM_NONBLOCKING {
  const std::size_t seats = at(this->seats());
  for (int p = 0; p < packs_; ++p)
    for (int m = 0; m < modes_; ++m) {
      const double* const x = state_of(p * kLanes, m);
      Vec q[kJ], v[kJ], lost[kJ];
      for (int j = 0; j < kJ; ++j)
        q[j] = Vec::load(x + j * kW), v[j] = Vec::load(x + kLanes + j * kW), lost[j] = Vec::zero();
      for (std::int64_t t = done_ > ahead_ ? done_ - 1 - ahead_ : 0; t <= block_; ++t) {
        const double* e[kSamples];
        for (int k = 0; k < kSamples; ++k) e[k] = sample_of(pushes_, seats, t, k) + p * kSeats;
        go<true>(mode_[at(m)], weights(p, 0) + m * kLanes, modes_ * kLanes, e, t < block_ ? kSamples : m_, q,
                 v, lost);
      }
      f(p, m, q, v, lost);
    }
}

/// Every mode at rest, and nothing left of any push.
void OwnBlocks::clear() noexcept BDSM_NONBLOCKING {
  for (std::span<double> x : {state_, free_, heard_free_, now_, speed_, heard_, pressure_})
    for (double& y : x) y = 0.0;
  restart();
}

/// No block before the next one: no pushes to take in, no sums from earlier ones.
void OwnBlocks::restart() noexcept BDSM_NONBLOCKING {
  done_ = 0, block_ = -1;
  m_ = 0;
  due_block_ = last_block_ = offered_block_ = 0;
  due_ = last_ = offered_ = last_direct();  // no push yet: this one reaches nothing
  for (std::span<double> x : {soon_, later_, heard_soon_, heard_later_})
    for (double& y : x) y = 0.0;
}

/// As at the end of a pass, with the present speeds in the place of the free ones.
void OwnBlocks::start_here() noexcept BDSM_NONBLOCKING {
  for (double& y : heard_) y = 0.0;
  for (int p = 0; p < packs_; ++p) {
    for (int i = 0; i < kStrings; ++i)
      for (int l = 0; l < kLanes; ++l) {
        double s = 0.0;
        for (int m = 0; m < modes_; ++m)
          s = fmadd(weights(p, i)[m * kLanes + l], state_of(p * kLanes, m)[kLanes + l], s);
        speed_[at(p * kSeats + i * kLanes + l)] = s;
      }
    for (int j = 0; j < mics_; ++j)
      for (int m = 0; m < modes_; ++m)
        for (int l = 0; l < kLanes; ++l)
          heard_[at(j)] =
              fmadd(hearing(p, j)[m * kLanes + l], state_of(p * kLanes, m)[kLanes + l], heard_[at(j)]);
  }
}

/// The walk's end into the state.
void OwnBlocks::stop() noexcept BDSM_NONBLOCKING {
  each_now([this](int p, int m, const Vec* q, const Vec* v, const Vec*) noexcept BDSM_NONBLOCKING {
    double* const x = state_of(p * kLanes, m);
    for (int j = 0; j < kJ; ++j) simd::store(x + j * kW, q[j]), simd::store(x + kLanes + j * kW, v[j]);
  });
  restart();
}

/// Added up pack by pack, mode by mode.
ModesNow OwnBlocks::now() const noexcept BDSM_NONBLOCKING {
  ModesNow y;
  each_now([this, &y](int, int m, const Vec* q, const Vec* v, const Vec* lost) noexcept BDSM_NONBLOCKING {
    const Vec half_m = Vec::broadcast(mode_[at(m)].half_m), half_k = Vec::broadcast(mode_[at(m)].half_k);
    Vec e[kJ], l[kJ];
    for (int j = 0; j < kJ; ++j) {
      e[j] = simd::fmadd(simd::mul(half_k, q[j]), q[j], simd::mul(simd::mul(half_m, v[j]), v[j]));
      l[j] = lost[j];
    }
    y.energy += simd::reduce_tree(e);
    y.lost += simd::reduce_tree(l);
  });
  return y;
}

// ===========================================================================================================
// A pass
// ===========================================================================================================

/// The speeds nu of a pack's modes at its seats and at the microphones.
void OwnBlocks::share(int p, const double* nu, double* const* x,
                      double* heard) const noexcept BDSM_NONBLOCKING {
  // One row's four samples: the sum over the modes, w times their speeds, for each of the four sets.
  const auto sum = [nu, this](const double* w, Vec(&s)[kSamples][kJ]) noexcept BDSM_NONBLOCKING {
    for (auto& y : s)
      for (Vec& z : y) z = Vec::zero();
    for (int m = 0; m < modes_; ++m) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < kJ; ++j) {
        const Vec g = Vec::load(w + m * kLanes + j * kW);
        BDSM_SIMD_UNROLL
        for (int k = 0; k < kSamples; ++k)
          s[k][j] = simd::fmadd(g, Vec::load(nu + (m * kSamples + k) * kLanes + j * kW), s[k][j]);
      }
    }
  };
  Vec s[kSamples][kJ];
  for (int i = 0; i < kStrings; ++i) {
    sum(weights(p, i), s);
    for (int k = 0; k < kSamples; ++k)
      for (int j = 0; j < kJ; ++j) simd::store(x[k] + i * kLanes + j * kW, s[k][j]);
  }
  for (int j = 0; j < mics_; ++j) {
    sum(hearing(p, j), s);
    for (int k = 0; k < kSamples; ++k) heard[k * mics_ + j] += simd::reduce_tree(s[k]);
  }
}

/// Pack after pack: the pushes that are due into the modes, then their free speeds.
void OwnBlocks::unit(int p) noexcept BDSM_NONBLOCKING {
  const std::size_t seats = at(this->seats());
  const bool due = done_ > ahead_;
  const std::int64_t blocks = done_ < ahead_ ? done_ : ahead_;
  double* const nu = &speeds_[at(p * modes_) * kB * kLanes];
  double* const heard = heard_share_.data() + at(p * mics_) * kB;
  for (std::size_t i = 0; i < kB * at(mics_); ++i) heard[i] = 0.0;
  for (int a = p * kUnitPacks; a < end_of(p); ++a) {
    const double* e[kSamples];
    double* x[kSamples];
    for (int k = 0; k < kSamples; ++k) {
      e[k] = sample_of(pushes_, seats, due ? done_ - 1 - ahead_ : 0, k) + a * kSeats;
      x[k] = sample_of(free_, seats, done_, k) + a * kSeats;
    }
    for (int m = 0; m < modes_; ++m) {
      const Mode& c = mode_[at(m)];
      double* const state = state_of(a * kLanes, m);
      Vec q[kJ], v[kJ], lost[kJ];
      for (int j = 0; j < kJ; ++j)
        q[j] = Vec::load(state + j * kW), v[j] = Vec::load(state + kLanes + j * kW);
      if (due) {
        go<false>(c, weights(a, 0) + m * kLanes, modes_ * kLanes, e, kSamples, q, v, lost);
        for (int j = 0; j < kJ; ++j)
          simd::store(state + j * kW, q[j]), simd::store(state + kLanes + j * kW, v[j]);
      }
      const auto& f = c.reach[blocks];
      BDSM_SIMD_UNROLL
      for (int k = 0; k < kSamples; ++k)
        for (int j = 0; j < kJ; ++j)
          simd::store(nu + (m * kSamples + k) * kLanes + j * kW,
                      simd::fmadd(Vec::broadcast(f[0][k]), q[j], simd::mul(Vec::broadcast(f[1][k]), v[j])));
    }
    share(a, nu, x, heard);
  }
}

/// The microphones' shares added up in the units' order; the seats' numbers stand where they are wanted.
void OwnBlocks::join() noexcept BDSM_NONBLOCKING {
  double* const to = sample_of(heard_free_, at(mics_), done_, 0);
  for (std::size_t i = 0; i < kB * at(mics_); ++i) {
    to[i] = 0.0;
    for (int p = 0; p < units(); ++p) to[i] += heard_share_[at(p * mics_) * kB + i];
  }
  ++done_;
}

// ===========================================================================================================
// A sample
// ===========================================================================================================

/// Only the count: a sample's sums are cleared where they are read.
void OwnBlocks::begin() noexcept BDSM_NONBLOCKING {
  ++block_;
  m_ = 0;
}

/// Free speeds and what earlier pushes add to them, less the present speeds. The sums have done their duty
/// then: a later block's sample begins them at zero.
void OwnBlocks::free_moves(int c, double* a) noexcept BDSM_NONBLOCKING {
  const std::size_t seats = at(this->seats()), first = at(c * kChunkSeats);
  const double* const f = sample_of(free_, seats, block_, m_);
  double* const s = sample_of(soon_, seats, block_, m_);
  double* const l = sample_of(later_, seats, block_, m_);
  for (std::size_t i = first; i < first + kChunkSeats; i += at(kW)) {
    const Vec x = simd::add(simd::add(Vec::load(f + i), Vec::load(s + i)), Vec::load(l + i));
    simd::store(&now_[i], x);
    simd::store(a + i, simd::sub(x, Vec::load(&speed_[i])));
    simd::store(s + i, Vec::zero());
    simd::store(l + i, Vec::zero());
  }
}

/// The chunk's seats now and in the next samples; and its own sums for the microphones.
void OwnBlocks::push_now(int c, const double* e) noexcept BDSM_NONBLOCKING {
  const std::size_t seats = at(this->seats()), begins = at(c * kChunkSeats);
  const int first = c * kChunkPacks, end = first + kChunkPacks;
  std::copy_n(e + begins, kChunkSeats, sample_of(pushes_, seats, due_block_, due_) + begins);
  answer(0, e, first, end, now_.data());
  std::copy_n(&now_[begins], kChunkSeats, &speed_[begins]);
  Heard& heard = heard_part_[at(c)];
  heard = {};
  hear(0, e, first, end, heard.x[0]);
  for (int d = 1; d <= kSoon && due_ + d <= last_direct(); ++d) {
    answer(d, e, first, end, sample_of(soon_, seats, due_block_, due_ + d));
    if (d < kSoon) hear(d, e, first, end, heard.x[d]);
  }
}

/// The microphones' sums, the chunks' parts in the chunks' order.
void OwnBlocks::heard() noexcept BDSM_NONBLOCKING {
  const std::size_t mics = at(mics_), pieces = at(later_pieces());
  const double* const free = sample_of(heard_free_, mics, due_block_, due_);
  double* const soon = sample_of(heard_soon_, mics, due_block_, due_);
  double* const later = sample_of(heard_later_, pieces * mics, due_block_, due_);
  for (std::size_t j = 0; j < mics; ++j) {
    double x = free[j] + soon[j];
    soon[j] = 0.0;
    for (std::size_t p = 0; p < pieces; ++p) x += later[p * mics + j], later[p * mics + j] = 0.0;
    for (const Heard& part : heard_part_) x += part.x[0][j];
    pressure_[j] = x - heard_[j];
    heard_[j] = x;
  }
  for (int d = 1; d < kSoon && due_ + d <= last_direct(); ++d) {
    double* const to = sample_of(heard_soon_, mics, due_block_, due_ + d);
    for (std::size_t j = 0; j < mics; ++j)
      for (const Heard& part : heard_part_) to[j] += part.x[d][j];
  }
  last_block_ = due_block_, last_ = due_;
}

/// Into the piece's own seats, and into its own sum for each microphone.
void OwnBlocks::later(int p) noexcept BDSM_NONBLOCKING {
  const std::size_t seats = at(this->seats()), heard = at(later_pieces() * mics_);
  const int first = p * kPiecePacks, end = first + kPiecePacks < packs_ ? first + kPiecePacks : packs_;
  const double* const e = sample_of(pushes_, seats, offered_block_, offered_);
  for (int d = kSoon; offered_ + d <= last_direct(); ++d) {
    if (d > kSoon) answer(d, e, first, end, sample_of(later_, seats, offered_block_, offered_ + d));
    hear(d, e, first, end, sample_of(heard_later_, heard, offered_block_, offered_ + d) + p * mics_);
  }
}

/// Four symmetric 3 x 3 matrices at a time, each string's sum over the strings in their order.
void OwnBlocks::answer(int d, const double* e, int first, int end,
                       double* y) const noexcept BDSM_NONBLOCKING {
  static_assert(kStrings == 3);
  const double* k = table(d) + first * kPairs * kLanes;
  e += first * kSeats, y += first * kSeats;
  for (int p = first; p < end; ++p, k += kPairs * kLanes, e += kSeats, y += kSeats) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kJ; ++j) {
      const auto number = [k, j](int a, int b) noexcept BDSM_NONBLOCKING {
        return Vec::load(k + pair(a, b) * kLanes + j * kW);
      };
      const Vec e0 = Vec::load(e + j * kW), e1 = Vec::load(e + kLanes + j * kW),
                e2 = Vec::load(e + 2 * kLanes + j * kW);
      BDSM_SIMD_UNROLL
      for (int i = 0; i < kStrings; ++i) {
        double* const to = y + i * kLanes + j * kW;
        const Vec one = simd::fmadd(number(i, 0), e0, Vec::load(to));
        simd::store(to, simd::fmadd(number(i, 2), e2, simd::fmadd(number(i, 1), e1, one)));
      }
    }
  }
}

/// For each microphone a sum for every string's place in the sets, joined at the end.
void OwnBlocks::hear(int d, const double* e, int first, int end, double* y) const noexcept BDSM_NONBLOCKING {
  for (int mic = 0; mic < mics_; ++mic) {
    const double* const k = &heard_lag_[at((d * mics_ + mic) * seats())];
    Vec s[kStrings][kJ];
    for (auto& x : s)
      for (Vec& z : x) z = Vec::zero();
    for (int p = first; p < end; ++p) {
      BDSM_SIMD_UNROLL
      for (int i = 0; i < kStrings; ++i)
        for (int j = 0; j < kJ; ++j) {
          const int n = p * kSeats + i * kLanes + j * kW;
          s[i][j] = simd::fmadd(Vec::load(k + n), Vec::load(e + n), s[i][j]);
        }
    }
    double sum = simd::reduce_tree(s[0]);
    for (int i = 1; i < kStrings; ++i) sum += simd::reduce_tree(s[i]);
    y[mic] += sum;
  }
}

}  // namespace bdsm
