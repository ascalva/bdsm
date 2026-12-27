// -- Resonators / PairBody: reading a string, and the walk through a block ----------------------------------
// OBJECT:    PairBody::init and build (a string's numbers from the engine's two strings, and the check that
//            the two are one), and the walk, the small steps of a sample with the felt's law in them.
// INVARIANT: build() writes nothing before every check has passed; the walk's small step is the engine's
//            (ADR-0001 2.1), with the felt's pulls found from the partials in that very step.
// ENFORCED:  test: test_pair_string.cpp ("one body for both directions", "the walk's books").
// SEE:       pair_body.hpp (what each number is, and the end's own equation); block_maps.hpp (a small step as
//            a map, in 32 digits); junctions/block_damper.hpp (the same walk for one direction).

#include "bdsm/resonators/pair_body.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "bdsm/la/dd.hpp"

#include "block_maps.hpp"

namespace bdsm {

namespace {

/// The same number, bit for bit (and so 0 and -0 are two).
bool same(double a, double b) noexcept {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

/// Whether two strings are one string in two directions: every number that a step of theirs reads is the
/// same, those of the damper's points included, but not how hard it presses.
bool same(const CBString<double>& a, const CBString<double>& b, int steps) noexcept {
  const ModalBank<double>& x = a.bank();
  const ModalBank<double>& y = b.bank();
  if (x.modes() != y.modes() || !same(x.step(), y.step()) || !same(a.boundary_mass(), b.boundary_mass()) ||
      !same(a.boundary_stiffness(), b.boundary_stiffness()) || !same(a.schur_mass(), b.schur_mass()) ||
      a.dashpot_points() != b.dashpot_points())
    return false;
  for (int n = 0; n < x.modes(); ++n) {
    if (!same(x.c_q(n), y.c_q(n)) || !same(x.delta(n), y.delta(n)) || !same(x.y0(n), y.y0(n)) ||
        !same(x.mass(n), y.mass(n)) || !same(x.weight(a.beta_port(), n), y.weight(b.beta_port(), n)))
      return false;
    for (int p = 0; p < a.dashpot_points(); ++p)
      if (!same(x.weight(a.dashpot_port() + p, n), y.weight(b.dashpot_port() + p, n))) return false;
  }
  for (int p = 0; p < a.dashpot_points(); ++p) {
    std::array<double, kMaxTouchSteps> of_a{}, of_b{};
    a.levers(a.dashpot_port() + p, steps, of_a.data());
    b.levers(b.dashpot_port() + p, steps, of_b.data());
    for (std::size_t j = 0; j < static_cast<std::size_t>(steps); ++j)
      if (!same(of_a[j], of_b[j])) return false;
  }
  return true;
}

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the header: the columns of BlockPartials without a table, and those of the felt's points.
Status PairBody::init(Arena& arena, int partials) noexcept {
  partials_ = 0;
  built_ = false;
  points_ = 0;
  first_answer_ = 0.0;
  if (partials < 1) return Status::invalid_argument;
  // No table: the chunks of none hold nothing.
  if (!carve(arena, partials, 0)) return Status::out_of_memory;
  partials_ = 0;  // until everything else fits as well
  for (std::span<double>& column : at_) column = arena.alloc<double>(static_cast<std::size_t>(partials));
  if (arena.failed()) return Status::out_of_memory;
  partials_ = partials;
  return Status::ok;
}

/// Declared in the header: what may be refused first, then the numbers, then the end's first answer.
Status PairBody::build(const CBString<double>& up, const CBString<double>& across, int steps,
                       double sample_s) noexcept {
  // 1. What may be refused.
  const int points = up.dashpot_points();
  const int most_steps = points > 0 ? kMaxTouchSteps : CBString<double>::kMaxSteps;
  if (partials_ == 0 || !up.prepared() || !across.prepared() || up.bank().modes() != partials_ || steps < 1 ||
      steps > most_steps || !(sample_s > 0.0) || !std::isfinite(sample_s) || !same(up, across, steps))
    return Status::invalid_argument;
  for (int p = 0; p < points; ++p)
    if (!up.keeps(up.dashpot_port() + p) || !across.keeps(across.dashpot_port() + p))
      return Status::invalid_argument;

  // 2. The numbers of the partials, the end and the felt's points.
  take(up, steps, sample_s, 1.0);
  points_ = points;
  for (int p = 0; p < points; ++p) {
    const auto i = static_cast<std::size_t>(p);
    const int port = up.dashpot_port() + p;
    for (int n = 0; n < partials_; ++n) at_[i][static_cast<std::size_t>(n)] = up.bank().weight(port, n);
    up.levers(port, steps, lever_[i].data());
    give_[i] = up.bank().Y0(port, port);
  }

  // 3. Z, the overview's formula: in 32 digits, for S and the sum over the partials nearly cancel.
  using la::Dd;
  const Dd one = 1.0;
  const Dd T = sample_s;
  Dd taken = 0.0;
  for (std::size_t i = 0; i < static_cast<std::size_t>(partials_); ++i) {
    const la::Dd2x2 sample =
        la::power(la::small_step(source_.c_q[i], source_.delta[i], source_.half), source_.steps);
    taken += Dd(source_.end[i]) * Dd(source_.end[i]) / Dd(source_.mass[i]) * (one - sample.vv);
  }
  first_answer_ = ((Dd(schur_) + Dd(0.5) * taken) / T + Dd(0.25) * Dd(k_bb_) * T).hi;
  built_ = true;
  return Status::ok;
}

// ===========================================================================================================
// The walk
// ===========================================================================================================

/// Declared in the header: a sample as the engine takes it, half of the end's change before its small steps
/// and half behind them, with the books of what is lost on the way.
BlockWalk PairBody::walk(double move, double strength, double& u_b, double& v_b) noexcept BDSM_NONBLOCKING {
  const double T = source_.sample;
  const double h = source_.half;
  const double mean = fmadd(0.5, move, v_b);  // the end's speed during the small steps
  const std::size_t partials = static_cast<std::size_t>(partials_);
  const std::size_t points = static_cast<std::size_t>(points_);
  std::array<double, kMostPoints> gain{};
  for (std::size_t p = 0; p < points; ++p) gain[p] = 0.5 * strength / fmadd(0.5 * strength, give_[p], 1.0);
  // The speed of partial i after a small step in which nothing pulls at it.
  const auto free_speed = [this, h](std::size_t i) noexcept BDSM_NONBLOCKING {
    const double v = walk_v_[i];
    return v - fmadd(source_.c_q[i], fmadd(h, v, walk_q_[i]), source_.delta[i] * v);
  };

  // 1. Half the end's change before the small steps.
  BlockWalk books;
  books.end_speed = mean;
  double before = 0.0, carried = 0.0;
  for (std::size_t i = 0; i < partials; ++i) {
    walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), move, walk_v_[i]);
    before = fmadd(source_.end[i], walk_v_[i], before);
  }

  // 2. The small steps: what the felt's points hear, its pulls, the partials with them.
  for (std::size_t j = 0; j < static_cast<std::size_t>(source_.steps); ++j) {
    std::array<double, kMostPoints> pull{};
    for (std::size_t p = 0; p < points; ++p) {
      double hears = 2.0 * lever_[p][j] * mean;
      for (std::size_t i = 0; i < partials; ++i) hears = fmadd(at_[p][i], walk_v_[i] + free_speed(i), hears);
      pull[p] = -(gain[p] * hears);
      carried += lever_[p][j] * pull[p] / source_.steps;
      if (strength > 0.0) books.felt += 2.0 * h * pull[p] * pull[p] / strength;
    }
    for (std::size_t i = 0; i < partials; ++i) {
      double push = 0.0;
      for (std::size_t p = 0; p < points; ++p) push = fmadd(at_[p][i], pull[p], push);
      const double v = walk_v_[i];
      const double next = fmadd(source_.y0[i], push, free_speed(i));
      const double speed = 0.5 * (v + next);
      books.dissipated += 2.0 * h * source_.delta[i] / source_.y0[i] * speed * speed;
      walk_q_[i] = fmadd(h, v + next, walk_q_[i]);
      walk_v_[i] = next;
    }
  }

  // 3. The other half of the end's change, and the end's own equation (substep.hpp, "The slow equation"): its
  //    bare mass, its spring, the momentum that the partials took up, less what it carries of the pulls.
  double after = 0.0;
  for (std::size_t i = 0; i < partials; ++i) {
    after = fmadd(source_.end[i], walk_v_[i], after);
    walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), move, walk_v_[i]);
  }
  books.reaction = schur_ * move / T + k_bb_ * fmadd(0.5 * T, mean, u_b) + (after - before) / T - carried;
  u_b = fmadd(T, mean, u_b);
  v_b += move;
  return books;
}

/// Declared in the header: the root of the energy of the difference over the state's own.
double PairBody::walk_apart(const double* state, int direction) const noexcept BDSM_NONBLOCKING {
  double off = 0.0;
  double all = 0.0;
  for (int n = 0; n < partials_; ++n) {
    const double q = state[pair_place(n) + direction];
    const double v = state[pair_speed(n) + direction];
    const double dq = walk_position(n) - q;
    const double dv = walk_velocity(n) - v;
    const double m = source_.mass[static_cast<std::size_t>(n)];
    const double k = stiffness(n);
    off += m * dv * dv + k * dq * dq;
    all += m * v * v + k * q * q;
  }
  return all > 0.0 ? std::sqrt(off / all) : 0.0;
}

}  // namespace bdsm
