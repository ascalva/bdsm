// The generic range form (modal_bank.hpp, "The generic range form"): a board's step split into mode-range
// units and port-range units for its host cluster's job (ADR-0003 4.3's L0; the P3 plan, P3.4).
// - The property: a plain step made of the units gives every value free_pass and apply<false> give, bit for
//   bit (signed zeros included, a NaN as a NaN), in every partition of the modes and of the ports into
//   ranges (empty ranges included) and in any order of the units within a pass.
// - Why it matters: the parallel step must give the serial step's bits whatever the plan's cut of the board
//   and whoever runs which unit (Level 0, ADR-0003 2.1); the units are job-only code (the serial step keeps
//   free_pass and apply, the P3 plan's question 3), so only a test of their own shows them right below the
//   cluster.
// - How: a bank stepped whole is the reference; for each partition a bank built alike is stepped by the
//   units (a pass's mode-range units back to front, then its port-range units rotated by one), and after
//   every pass its whole state is compared with the reference's, value by value: every mode's q, v and dv,
//   the port rows (flow_now, flow_free, flow_end, the kept known and solved efforts), every element's q, v
//   and drive, and the last audit. No tolerance.
// - Configurations: 5, 9, 16 and 32 ports (the generic path: more than four), 7 to 227 modes; no element,
//   elements with two on one port, and three or four on every port (their scatter's order is the sum's); one
//   soft element at v = -0 whose spring increment underflows to -0, so that an effort term added there, even
//   of a zero effort, shows; designed resonant modes, rigid bodies and modes left at init's
//   zero coefficients (their increments of -0, the sign the source gives); weights with zeros of both
//   signs; states with -0 and subnormals. The scenario's steps take every decision a pass makes: no
//   effort; known efforts on some ports; a row of zero known efforts with -0s (no block gathered, the
//   elements' term skipped: an element's fmadd with a zero would turn an increment of -0 into +0); solved
//   efforts, and both; efforts that are not finite (NaN, infinite); 1e39 (infinite once rounded to float)
//   and 1e-50 (zero once rounded to float: the variant follows the doubles, as free_pass decides it); a
//   state set directly between steps; and a step whose apply is audited, whole on both banks as an audited
//   job runs it, whose audit the plain steps after it must keep. IEEE subnormals and flush-to-zero; float and
//   double.
// - The partitions: every partition of the modes and of the ports of a short bank (7 modes, 5 ports: 64 x
//   16), with empty ranges first, inside and last; on longer banks the whole range, one range per mode or
//   port where that is short, and random partitions.
// - And the quiet test, the apply's one statement outside the units (apply_ranges_begin): with sleep
//   enabled on an awake bank, the control tick after the units' steps puts the bank to sleep exactly when
//   it puts the reference to sleep.
// Mutants planted by hand (2026-12-21): a free port-range unit that sums each port over two halves of the
// modes (the P3 plan's M17 in kind) fails at once, at the first step of the first partition; so do units
// that do not keep the known efforts; a driver's part without the quiet test fails in the quiet test's own
// case. The adversarial round's (2026-12-21) showed what the first version missed: an element's effort term,
// the known effort's or the solved one's, decided from its own port's effort and not from the whole row,
// which changes one bit, the sign of an increment of -0, and is seen only on an element at v = -0 (the soft
// element); the elements of one port scattered in another order; and a driver's part that clears the last
// audit.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "range_partitions.hpp"

namespace {

// ---------------------------------------------------------------------------------------------------
// Values compared bit for bit
// ---------------------------------------------------------------------------------------------------

/// The same bits, or two NaNs (a NaN compares as a NaN, ADR-0003 2.1).
bool same(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) ||
         (std::isnan(a) && std::isnan(b));
}

/// A small subnormal of T: below its smallest normal, above zero.
template <class T>
double subnormal() {
  return static_cast<double>(std::numeric_limits<T>::denorm_min()) * 3.0;
}

// ---------------------------------------------------------------------------------------------------
// The banks
// ---------------------------------------------------------------------------------------------------

/// One bank's shape and seed.
struct Config {
  int ports = 5;
  int modes = 7;
  int elements = 0;
  std::uint64_t seed = 1;
};

/// A bank on its own arena (the generic path's: more than four ports, contiguous columns).
template <class T>
struct Bank {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> bank;
};

/// Builds b for c: designed modes (every fifth a rigid body, every seventh left at init's zero
/// coefficients), weights with zeros of both signs, elements on ports round the bank (several on one port
/// when there are more elements than ports, and a second on port 0 whenever there are elements), then a
/// state (set_state) from seed `state_seed`: values of either sign, some -0, some subnormal. Two banks
/// built alike are bit for bit equal.
template <class T>
void build(Bank<T>& b, const Config& c, std::uint64_t state_seed) {
  const double fs = 48000.0;
  b.arena =
      std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<T>::required_bytes(c.modes, c.ports, c.elements));
  REQUIRE(b.bank.init(*b.arena, c.modes, c.ports, fs, c.elements) == bdsm::Status::ok);
  std::mt19937_64 rng(c.seed);
  const auto uni = [&rng](double lo, double hi) {
    return lo + (hi - lo) * (static_cast<double>(rng() >> 11U) * 0x1.0p-53);
  };
  for (int n = 0; n < c.modes; ++n) {
    bdsm::ModeCoeffs mc;
    if (n % 7 == 6) continue;  // left at init's zero coefficients: increments of -0
    if (n % 5 == 4) {
      REQUIRE(bdsm::design_rigid_body(uni(0.01, 1.0), fs, mc) == bdsm::Status::ok);
    } else {
      REQUIRE(bdsm::design_resonant_mode(uni(20.0, 20000.0), uni(0.5, 50.0), uni(0.01, 1.0), fs, mc) ==
              bdsm::Status::ok);
    }
    b.bank.set_mode(n, mc);
  }
  for (int p = 0; p < c.ports; ++p)
    for (int n = 0; n < c.modes; ++n) {
      const std::uint64_t r = rng() % 9;
      b.bank.set_weight(p, n, r == 0 ? 0.0 : r == 1 ? -0.0 : uni(-1.0, 1.0));
    }
  for (int i = 0; i < c.elements; ++i) {
    bdsm::ModeCoeffs ec;
    // Element 1 is soft (c_q far below 1/6 per second), so that its spring's increment underflows (its state
    // below).
    REQUIRE(bdsm::design_bilinear_mode(uni(1e-4, 1e-2), uni(0.0, 50.0), i == 1 ? 1e-3 : uni(0.0, 1e5), fs,
                                       ec) == bdsm::Status::ok);
    const int port = i == c.elements - 1 ? 0 : i % c.ports;  // the last on port 0 too: two elements share it
    REQUIRE(b.bank.set_element(i, port, ec) == bdsm::Status::ok);
  }
  b.bank.prepare();
  std::mt19937_64 st(state_seed);
  const auto value = [&st](int i) {
    const std::uint64_t r = st() % 13;
    if (i % 6 == 0 || r == 0) return -0.0;
    if (i % 4 == 3) return 0.0;
    if (r == 1) return subnormal<T>();
    if (r == 2) return -subnormal<T>();
    return (static_cast<double>(st() >> 11U) * 0x1.0p-53 - 0.5) * 2e-3;
  };
  // Every fourth mode at rest as q = -0, v = +0: its free increment is -0 where its coefficients are
  // designed (ndk v = -0, then fmadd(ncq, +0, -0) = -0), a zero's sign a unit could lose.
  for (int n = 0; n < c.modes; ++n) {
    if (n % 4 == 3)
      b.bank.set_state(n, -0.0, 0.0);
    else
      b.bank.set_state(n, value(n), value(n + 1));
  }
  for (int i = 0; i < c.elements; ++i) b.bank.set_element_state(i, value(i + 2), value(i + 3));
  // Element 1 (port 1) at v = -0 and a tiny q > 0: its increment -c_q q underflows to -0, so v+ keeps its -0
  // where no effort term is added and becomes +0 where one is, even a zero one: whether a unit adds the term
  // (from the whole row's efforts, as free_pass and apply do) shows in the element's velocity and drive.
  if (c.elements > 1) {
    volatile T half = std::numeric_limits<T>::min();
    half = half * T(0.5);  // +0 under flush-to-zero, where a subnormal q would be read as 0
    b.bank.set_element_state(
        1, half == T(0) ? static_cast<double>(std::numeric_limits<T>::min()) : subnormal<T>(), -0.0);
  }
}

// ---------------------------------------------------------------------------------------------------
// The scenario
// ---------------------------------------------------------------------------------------------------

/// One step's effort rows (known: the free pass's; solved: the apply's; empty: none, a null row) and
/// whether a fresh state is set (set_state, on both banks alike) before it.
struct Step {
  std::vector<double> known;
  std::vector<double> solved;
  std::uint64_t reset = 0;  ///< nonzero: set the state from this seed first
  bool audited = false;     ///< the apply is apply<true>, whole, on both banks (an audited job's)
};

/// The scenario's steps for a bank of `ports` ports (the file comment lists what each takes).
std::vector<Step> scenario(int ports, std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  const auto row = [&](double scale, int every) {
    std::vector<double> r(static_cast<std::size_t>(ports), 0.0);
    for (int p = 0; p < ports; ++p)
      if (p % every == 0)
        r[static_cast<std::size_t>(p)] = (static_cast<double>(rng() >> 11U) * 0x1.0p-53 - 0.5) * scale;
    return r;
  };
  const auto one = [&](double v, int port) {
    std::vector<double> r(static_cast<std::size_t>(ports), 0.0);
    r[static_cast<std::size_t>(port % ports)] = v;
    return r;
  };
  std::vector<Step> s;
  s.push_back({{}, {}, 0});                          // 0: no effort
  s.push_back({row(2.0, 3), {}, 0});                 // 1: known efforts on some ports
  s.push_back({{}, row(2.0, 2), 0});                 // 2: solved efforts
  s.push_back({row(1.0, 1), row(1.0, 4), 0, true});  // 3: both, audited
  std::vector<double> zeros(static_cast<std::size_t>(ports), 0.0);
  for (int p = 0; p < ports; p += 2) zeros[static_cast<std::size_t>(p)] = -0.0;
  s.push_back({zeros, zeros, 0});            // 4: rows of zeros, some -0: no term anywhere
  std::vector<double> mixed = one(0.25, 1);  // (not a copy of zeros: GCC 14 takes its [1] for a null access)
  for (int p = 0; p < ports; p += 2) mixed[static_cast<std::size_t>(p)] = -0.0;
  s.push_back({mixed, mixed, 0});                   // 5: one nonzero among signed zeros
  s.push_back({one(1e-50, 2), one(-1e-50, 3), 0});  // 6: zero once rounded to float
  s.push_back({one(1e39, 1), one(-1e39, 4), 101});  // 7: infinite once rounded to float
  s.push_back({one(std::numeric_limits<double>::quiet_NaN(), 0), {}, 102});  // 8: a NaN known effort
  s.push_back({{}, one(std::numeric_limits<double>::infinity(), 3), 103});   // 9: an infinite solved one
  s.push_back({row(1.0, 2), row(1.0, 3), 104});  // 10: a state set directly, then both again
  s.push_back({{}, {}, 0});                      // 11: rest of the step after it
  return s;
}

// ---------------------------------------------------------------------------------------------------
// The comparison
// ---------------------------------------------------------------------------------------------------

/// The first difference between two banks' states (empty when none): every mode's q, v and dv, the port
/// rows and the elements' q, v and drive.
template <class T>
std::string differ(const bdsm::ModalBank<T>& a, const bdsm::ModalBank<T>& b) {
  for (int n = 0; n < a.modes(); ++n) {
    if (!same(a.position(n), b.position(n))) return "q of mode " + std::to_string(n);
    if (!same(a.velocity(n), b.velocity(n))) return "v of mode " + std::to_string(n);
    if (!same(a.free_increment(n), b.free_increment(n))) return "dv of mode " + std::to_string(n);
  }
  for (int p = 0; p < a.ports(); ++p) {
    if (!same(a.flow_now(p), b.flow_now(p))) return "flow_now of port " + std::to_string(p);
    if (!same(a.flow_free(p), b.flow_free(p))) return "flow_free of port " + std::to_string(p);
    if (!same(a.flow_end(p), b.flow_end(p))) return "flow_end of port " + std::to_string(p);
    if (!same(a.external_effort(p), b.external_effort(p)))
      return "the known effort of port " + std::to_string(p);
    if (!same(a.solved_effort(p), b.solved_effort(p)))
      return "the solved effort of port " + std::to_string(p);
  }
  for (int i = 0; i < a.elements(); ++i) {
    if (!same(a.element_position(i), b.element_position(i))) return "q of element " + std::to_string(i);
    if (!same(a.element_velocity(i), b.element_velocity(i))) return "v of element " + std::to_string(i);
    if (!same(a.element_drive(i), b.element_drive(i))) return "the drive of element " + std::to_string(i);
  }
  const bdsm::BankStepAudit& x = a.last_audit();  // the last audited step's, which plain ones leave
  const bdsm::BankStepAudit& y = b.last_audit();
  if (!same(x.dissipated, y.dissipated) || !same(x.port_work, y.port_work) || !same(x.ext_work, y.ext_work) ||
      !same(x.gross_work, y.gross_work) || !same(x.element_dissipated, y.element_dissipated))
    return "the last audit";
  return {};
}

/// What a set of runs covered: the partitions run, and how many free increments of -0 the reference held
/// after its free passes (so that a unit that lost a zero's sign had one to lose). (In IEEE arithmetic the
/// flows are never -0 on the generic path: every sum starts from +0, and -0 + +0 is +0. Under flush-to-zero
/// one is where a sum underflows from below.)
struct Tally {
  long runs = 0;
  long negative_zero_increments = 0;
};

/// One partition: a reference stepped whole and a bank stepped by units over `modes` x `ports`, compared
/// after every pass of the scenario; the first difference fails the test, named with the configuration,
/// the partition, the step and the pass.
template <class T>
void check_partition(const Config& c, const std::vector<Span>& modes, const std::vector<Span>& ports,
                     Tally& tally) {
  Bank<T> ref;
  Bank<T> cut;
  build(ref, c, c.seed + 1000);
  build(cut, c, c.seed + 1000);
  const std::vector<Step> steps = scenario(c.ports, c.seed + 7);
  const auto name = [&](std::size_t k, const char* pass) {
    std::string s = "ports " + std::to_string(c.ports) + ", modes " + std::to_string(c.modes) +
                    ", elements " + std::to_string(c.elements) + ", " + std::to_string(modes.size()) +
                    " mode ranges [";
    for (const Span& m : modes) s += std::to_string(m.begin) + "," + std::to_string(m.end) + " ";
    s += "], " + std::to_string(ports.size()) + " port ranges [";
    for (const Span& p : ports) s += std::to_string(p.begin) + "," + std::to_string(p.end) + " ";
    return s + "], step " + std::to_string(k) + ", " + pass;
  };
  for (std::size_t k = 0; k < steps.size(); ++k) {
    const Step& st = steps[k];
    if (st.reset != 0) {
      // A state set directly, the same on both (set_state recomputes the cached flows).
      Bank<T> fresh;
      build(fresh, c, st.reset);
      for (int n = 0; n < c.modes; ++n) {
        ref.bank.set_state(n, fresh.bank.position(n), fresh.bank.velocity(n));
        cut.bank.set_state(n, fresh.bank.position(n), fresh.bank.velocity(n));
      }
      for (int i = 0; i < c.elements; ++i) {
        ref.bank.set_element_state(i, fresh.bank.element_position(i), fresh.bank.element_velocity(i));
        cut.bank.set_element_state(i, fresh.bank.element_position(i), fresh.bank.element_velocity(i));
      }
    }
    const double* known = st.known.empty() ? nullptr : st.known.data();
    const double* solved = st.solved.empty() ? nullptr : st.solved.data();
    // The free pass: whole, then the units (the modes back to front, the ports rotated by one).
    ref.bank.free_pass(known);
    for (std::size_t i = modes.size(); i-- > 0;)
      cut.bank.free_modes_generic(static_cast<int>(modes[i].begin), static_cast<int>(modes[i].end), known);
    for (std::size_t i = 0; i < ports.size(); ++i) {
      const Span& p = ports[(i + 1) % ports.size()];
      cut.bank.free_ports_generic(static_cast<int>(p.begin), static_cast<int>(p.end), known);
    }
    if (const std::string d = differ(ref.bank, cut.bank); !d.empty())
      FAIL(name(k, "after the free pass") + ": " + d);
    for (int n = 0; n < c.modes; ++n)
      if (std::bit_cast<std::uint64_t>(ref.bank.free_increment(n)) == std::bit_cast<std::uint64_t>(-0.0))
        ++tally.negative_zero_increments;
    // The apply: whole, then the driver's part and the units.
    if (st.audited) {
      ref.bank.template apply<true>(solved);
      cut.bank.template apply<true>(solved);
    } else {
      ref.bank.template apply<false>(solved);
      cut.bank.apply_ranges_begin(solved);
      for (std::size_t i = modes.size(); i-- > 0;)
        cut.bank.apply_modes_generic(static_cast<int>(modes[i].begin), static_cast<int>(modes[i].end));
      for (std::size_t i = 0; i < ports.size(); ++i) {
        const Span& p = ports[(i + 1) % ports.size()];
        cut.bank.apply_ports_generic(static_cast<int>(p.begin), static_cast<int>(p.end));
      }
    }
    if (const std::string d = differ(ref.bank, cut.bank); !d.empty())
      FAIL(name(k, "after the apply") + ": " + d);
  }
  ++tally.runs;
}

/// A partition with an empty range added: first (at 0), inside (after the first range) or last (at n).
std::vector<Span> with_empty(std::vector<Span> s, std::size_t n, int where) {
  if (where == 0) s.insert(s.begin(), Span{0, 0});
  if (where == 1 && !s.empty()) s.insert(s.begin() + 1, Span{s.front().end, s.front().end});
  if (where == 2) s.push_back(Span{n, n});
  return s;
}

/// Every partition of a short bank's modes with every partition of its ports, and each of the empty-range
/// variants with the whole and the finest partitions of the other kind.
template <class T>
void check_every(const Config& c, Tally& tally) {
  const auto M = static_cast<std::size_t>(c.modes);
  const auto P = static_cast<std::size_t>(c.ports);
  for (const std::uint64_t mm : every_mask(M))
    for (const std::uint64_t bdsm_ : every_mask(P))
      check_partition<T>(c, partition(M, 1, mm), partition(P, 1, bdsm_), tally);
  const std::uint64_t all_m = (std::uint64_t{1} << (M - 1)) - 1;
  const std::uint64_t all_p = (std::uint64_t{1} << (P - 1)) - 1;
  for (int where = 0; where < 3; ++where)
    for (const std::uint64_t mm : {std::uint64_t{0}, all_m})
      for (const std::uint64_t bdsm_ : {std::uint64_t{0}, all_p}) {
        check_partition<T>(c, with_empty(partition(M, 1, mm), M, where), partition(P, 1, bdsm_), tally);
        check_partition<T>(c, partition(M, 1, mm), with_empty(partition(P, 1, bdsm_), P, where), tally);
      }
}

/// Partitions of a long bank: the whole and the finest (of the ports always; of the modes when at most
/// 64) with each other, and `count` random ones of each kind paired in turn.
template <class T>
void check_random(const Config& c, int count, Tally& tally) {
  const auto M = static_cast<std::size_t>(c.modes);
  const auto P = static_cast<std::size_t>(c.ports);
  // A piece of the modes per range: at most 64 pieces, so that a mask holds them (a long bank's random
  // partitions cut between pieces of several modes).
  const std::size_t L = (M + 63) / 64;
  const std::vector<std::uint64_t> mm = random_masks(pieces_of(M, L), count, c.seed * 31 + 1);
  const std::vector<std::uint64_t> pp = random_masks(P, count, c.seed * 37 + 2);
  for (std::size_t i = 0; i < 2; ++i)
    for (std::size_t j = 0; j < 2; ++j)
      check_partition<T>(c, partition(M, L, mm[i]), partition(P, 1, pp[j]), tally);
  for (std::size_t i = 2; i < mm.size(); ++i)
    check_partition<T>(c, partition(M, L, mm[i]), partition(P, 1, pp[2 + (i - 2) % (pp.size() - 2)]), tally);
  check_partition<T>(c, with_empty(partition(M, L, mm[2]), M, 1), with_empty(partition(P, 1, pp[3]), P, 2),
                     tally);
}

/// The partitions check_all runs per precision: two short banks of 64 x 16 + 24 each, four long ones of
/// count + 5 each (check_random).
constexpr long kRuns = 2 * (64 * 16 + 24) + (8 + 5) + (8 + 5) + (6 + 5) + (6 + 5);

/// Every configuration of the file comment in T, under the caller's floating-point mode.
template <class T>
void check_all(Tally& tally) {
  check_every<T>(Config{5, 7, 0, 11}, tally);
  check_every<T>(Config{5, 7, 3, 12}, tally);
  check_random<T>(Config{9, 13, 28, 13}, 8, tally);  // three or four elements on a port
  check_random<T>(Config{16, 37, 16, 14}, 8, tally);
  check_random<T>(Config{32, 227, 0, 15}, 6, tally);
  check_random<T>(Config{32, 227, 97, 16}, 6, tally);  // three or four
}

}  // namespace

// Claim: a plain step made of the generic range form's units gives every value free_pass and apply<false>
// give, bit for bit, whatever the partition and the order of the units within a pass. Method: the file
// comment's: a bank stepped whole against one stepped by units, compared after every pass of the
// scenario, every partition of a short bank and random ones of long banks (the counts asserted, so that
// a loop that ran nothing fails), float and double, IEEE subnormals and flush-to-zero. Bit for bit: no
// tolerance.
TEST_CASE("a board's step in units gives the whole step's bits in every partition", "[ranges][board]") {
  SECTION("IEEE subnormals") {
    Tally td;
    Tally tf;
    check_all<double>(td);
    check_all<float>(tf);
    // Two short banks, each 64 x 16 partitions and 24 with an empty range; four long ones, 13, 13, 11 and
    // 11 partitions (check_random: count + 5).
    CHECK(td.runs == kRuns);
    CHECK(tf.runs == td.runs);
    CHECK(td.negative_zero_increments > 0);
    CHECK(tf.negative_zero_increments > 0);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    Tally td;
    Tally tf;
    check_all<double>(td);
    check_all<float>(tf);
    CHECK(td.runs == kRuns);
    CHECK(tf.runs == td.runs);
  }
}

// Claim: the quiet test, the apply's one statement the units do not make, is made by apply_ranges_begin
// as apply makes it: with sleep enabled on an awake bank, 32 steps of the units leave the bank active
// exactly when the whole steps leave the reference active, so the control tick that follows puts both to
// sleep or neither. Method: a quiet threshold of 1e-3 on port 2, solved efforts of 1e-4 there (quiet: both
// sleep at the tick) or one of 0.5 at step 5 (active: neither sleeps); the states compared after the tick.
TEST_CASE("a board's step in units makes the quiet test as apply makes it", "[ranges][board]") {
  for (const bool loud : {false, true}) {
    const Config c{9, 13, 2, 21};
    Bank<double> ref;
    Bank<double> cut;
    build(ref, c, 3);
    build(cut, c, 3);
    for (Bank<double>* b : {&ref, &cut}) {
      REQUIRE(b->bank.set_sleep(1e12, 0.0) ==
              bdsm::Status::ok);  // every energy below: quiet unless an effort is
      REQUIRE(b->bank.set_quiet_effort(2, 1e-3) == bdsm::Status::ok);
    }
    std::vector<double> e(static_cast<std::size_t>(c.ports), 0.0);
    for (int k = 0; k < bdsm::kControlPeriod; ++k) {
      e[2] = loud && k == 5 ? 0.5 : 1e-4;
      ref.bank.free_pass(nullptr);
      ref.bank.apply<false>(e.data());
      cut.bank.free_modes_generic(0, c.modes, nullptr);
      cut.bank.free_ports_generic(0, c.ports, nullptr);
      cut.bank.apply_ranges_begin(e.data());
      cut.bank.apply_modes_generic(0, 6);
      cut.bank.apply_modes_generic(6, c.modes);
      cut.bank.apply_ports_generic(0, 4);
      cut.bank.apply_ports_generic(4, c.ports);
      REQUIRE(differ(ref.bank, cut.bank).empty());
    }
    INFO((loud ? "an effort above the threshold" : "every effort below the threshold"));
    const double dr = ref.bank.control_tick();
    const double dc = cut.bank.control_tick();
    CHECK(ref.bank.asleep() == !loud);
    CHECK(cut.bank.asleep() == ref.bank.asleep());
    CHECK(same(dr, dc));
  }
}
