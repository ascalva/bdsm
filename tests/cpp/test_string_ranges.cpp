// The range form at the string level (string_layout.hpp's and modal_bank.hpp's "The range form"): one
// string's step split into mode-range units, port-range units and the string-wide work, each unit
// deciding its pass as the whole step decides it and writing its own rows.
//
// The property: a step made of the units gives every value the whole step gives, bit for bit, signed
// zeros included and a NaN as a NaN, whatever the partition of the string's slots into mode ranges and
// of its ports into port ranges, and whatever the order of the units within a phase. The whole step is
// StringLayout::free_run and apply_run for a layout string in a run, and ModalBank::free_pass with
// CBString::apply_modes for a string stepped per bank (an arena string, or a layout string off the
// runs). It matters for the reason the kernels' range form matters (test_mode_ranges.cpp): the parallel
// step must give the serial step's bits whatever the thread count and the plan's cut of a string (Level
// 0, ADR-0003 2.1). And the units decide more than the kernels: which kernel a pass runs (the variant,
// the precomputed free pass and its fresh byte, the whole-segment cases of an audited step and of an
// effort that is not finite) and which rows each writes.
//
// The method. A rig stepped whole is the reference: its state after every pass is kept. Then, for each
// partition, a rig built alike is stepped by the units: each pass's mode-range units back to front, its
// port-range units in a rotated order, the string-wide work once (the free terms after the free pass's
// port ranges; the efforts before the apply's mode ranges), and after every pass its whole state is
// compared with the reference's, value by value: every segment's block columns over every slot (the
// padding and the coefficients included), dv over every slot, the port rows, the solved efforts, the
// precomputed sums and the fresh byte, the boundary records, the interior rows, the dashpot's state and
// the bank's audit, and the caller's row. No tolerance.
//
// The rigs, for one to four ports:
//   - layout: a StringLayout of three P-port strings, the middle one split, its segment padded (8 chunks
//     of L = lanes_for<P>(), 3 inert slots); its neighbours are not stepped, so a unit that wrote outside
//     its segment would change them (the layout's capacity is P ports, so its port rows have stride P:
//     a row written past P lands in the next segment's);
//   - layout, rows wider than the ports (one to three ports; since the range form's third adversarial
//     round): the same split string in a layout of capacity kMaxPorts, so that its port rows have
//     stride 4 and its interior rows (psi, ftilde) stride 3, between a four-port string and a one-port
//     one, as real layouts have them (Capacity::ports defaults to kMaxPorts, and T21's damped strings
//     put two-port strings beside three-port ones). A unit that indexed the rows by P, not by their
//     stride, reads and writes the four-port neighbour's rows here; on the stride-P rig the two
//     coincide, so it passed there. With four ports the rows are as wide as a layout's can be;
//   - per bank, blocked: the same layout's middle string stepped per bank (ModalBank's units; the scalar
//     tail in its last chunk, the padding left alone);
//   - per bank, contiguous: an arena string of 7 chunks and a tail;
//   - and, for the constructed lanes below, the three forms on 8 whole chunks: a layout segment with no
//     padding and banks with no scalar tail, whose sums take the kernels' paths without a tail, with no
//     inert slot to turn a sum of -0 +0.
// The scenario, every rig and partition: 31 steps that take every decision a pass makes: no effort; a solved
// effort alone, then the precomputed free pass a fused apply leaves (fresh byte set); known and solved
// efforts; a row of known efforts that are all zero, two of them -0; audited steps (the free pass in full,
// the apply whole in its first unit); a change through the bank between steps (touch: the next free pass runs
// the kernel); a NaN known effort, an infinite solved one and an infinite boundary velocity change (beta's
// effort), not finite as doubles either, so the whole-segment bodies run; an audited step with a solved
// effort of 1e39 (infinite once rounded to float; its apply runs whole because it is audited, and its free
// pass has no such effort); then a reset of the bank, and a step whose known and solved efforts are 1e-50,
// nonzero as doubles and zero once rounded to float (the variant follows the doubles: in float the effort
// term runs with zero efforts, which turns the -0 increments of the modes at rest, and of the padding, +0);
// then steps again, bit for bit after the reset. Then (since the range form's third adversarial round)
// efforts of 1e39, finite as doubles and infinite once rounded to float, in steps that are not audited,
// each after a reset: a known effort, positive (step 23) and negative (24), a solved one, positive (25)
// and negative (26), and beta's through the boundary velocity change, negative (27) and positive (28). In
// float the run kernels take their whole-segment bodies there only because they test the efforts in T (a
// unit that tested the doubles would split the pass and leave a NaN in the padding, which the reset does
// not reach): the free pass with two to four ports (a known effort), the apply with one to four, and
// check_set requires both, per port count. In double the split kernels take the huge efforts. Then a
// reset and two steps, bit for bit after them.
// A per-bank free pass also finds a NaN in beta's slot of its row, which no unit may read
// (Cluster::free_phase zeroes it before free_pass; the unit that holds beta zeroes it here). The
// configurations: designed modes with states that include -0 and subnormals, a dashpot engaged from two ports
// on, and twice one step of the layout's run kernels before a step (a string that ran in a run before it was
// stepped per bank: the fresh byte its fused apply set must be cleared by the per-bank pass); constructed
// lanes of -0 (string_layout.hpp, "Zero signs"; test_mode_ranges.cpp's negative_zeros: every product of a
// weight and an increment or a velocity rounds to -0 where the multiply-add fuses), where only the padding's
// +0 makes the padded sums +0, and where, with no padding, the end flows are -0 (so a unit that turned a
// -0 sum into +0 differs); and three of lanes that flush-to-zero turns -0 from a sum of two products,
// whether the multiply-add fuses or not (test_mode_ranges.cpp's flushed_end and flushed_free), which under
// flush-to-zero give, on every target: end flows of -0 over the own modes and on 8 whole chunks, made +0
// by the padding (Config::flushed_lanes: two steps with no effort); next free sums of -0, padded or not
// (Config::flushed_next, one to three ports: the same steps); and, after a flow_now of -0, a free flow of
// beta of -0 from a free sum with a known effort over the own modes and on 8 whole chunks, made +0 by the
// padding (Config::flushed_known, two to four ports: one step). So every path the units' sums reach holds
// values of -0 that a unit could lose (check_set counts them).
//
// The partitions, on each rig: every partition of the 8 pieces (128), and every port partition (1, 2,
// 4 and 8 for one to four ports). Four mode partitions (the whole range, one range per piece, and the
// two that cut after every other piece) run with every port partition; each of the others with one
// port partition, in turn, so that every port partition runs with at least 19 mode partitions. The
// full cross would add nothing (test_mode_ranges.cpp's kernel tests run it): a mode-range unit's
// decisions read only whether its range holds slot 0 (m0 = 0 < m1) and a port-range unit's whether
// its ports hold port 0, and a pass's mode-range units leave one state whatever the partition, which
// the comparison after the pass would show otherwise; and it cost 213 s for this case under ASan and
// UBSan here, against 74 s for the file then (2026-12-20). And partitions with empty ranges (a range
// may be empty, and does nothing): an empty first range before the whole range and before one range
// per piece, and empty ranges inside and at the end, each with every port partition; empty port
// ranges first and last, with the whole mode range. An empty first range made two units "first"
// before round 1's fix (artifacts/m3/p3/p3-5k/notes-check-r1.md): the audited apply and the
// non-finite step ran twice.
// The constructed lanes on 8 whole chunks, and the lanes that flush to -0 on the stride-P layout and
// the two per-bank rigs and on the three forms on 8 whole chunks: the whole range and one range per
// piece with every port partition, 6 random partitions with one in turn (and on each the partitions
// with empty ranges). Random partitions of long strings (37 chunks): the whole range and one range per
// chunk with every port partition, 6 others in turn. IEEE subnormals and flush-to-zero; float and
// double.
//
// Mutants, planted by hand in string_layout.hpp and modal_bank.hpp and caught here
// (artifacts/m3/p3/p3-5k/mutants-b2/): a port-range unit that sums the segment's own modes and skips
// its padding (the P3 plan's M23: it differs only in a zero's sign, where a lane is -0). Where the
// multiply-add fuses the constructed lanes of -0 catch it in both passes; unfused, each of their
// products rounds to a zero on its own and no lane of -0 forms, with IEEE subnormals or under
// flush-to-zero. Under flush-to-zero the lanes that flush to -0 catch it on every target, x86-64's SSE2
// floor included, since a sum of two products flushes to -0 fused or not: in the apply's port-range
// units by the end flows (Config::flushed_lanes), in the free pass's by beta's free flow with a known
// effort (Config::flushed_known; since the range form's second adversarial round,
// artifacts/m3/p3/p3-5k/fix-r2/: unfused it had survived). With one port a string has no known effort,
// and a free unit that skipped the padding gives the run's bits (an inert slot adds +0 x -0 to the
// free sums without one). A fused apply's mode-range unit that reads dv (M24: dv is stale after a
// precomputed free pass, so the scenario's precomputed steps catch it); the decisions' own: the variant
// taken from the efforts rounded to T (in float, at the step of 1e-50), the fresh byte not set, the
// precomputed sums never taken or taken by an audited step, a non-finite or audited step split, beta's
// slot of the row read or left, a per-bank free pass that does not touch(), every unit running the
// audited apply; and, from the range form's adversarial rounds (artifacts/m3/p3/p3-5k/fix-r1/mutants/
// and fix-r2/mutants/), a port-range unit whose sums lose a -0 (+0.0 added: K4a on the next free sums,
// K4b on the fused end flows, K4c on the sums with no tail, K4d on those with the tail): K4b to K4d
// caught where the multiply-add fuses by the constructed lanes, and, since round 2, all four on every
// target under flush-to-zero by the lanes that flush to -0 (unfused, K4b and K4c had survived, and K4a
// was test_mode_ranges.cpp's alone). From round 3 (artifacts/m3/p3/p3-5k/check-r3/mutants/, rerun in
// fix-r3/mutants/): a unit that indexed the layout's rows by the segment's P, not by their stride
// (R1 segment_free_ports, R2 segment_apply_ports, R3 segment_apply_efforts, R4 segment_free_terms' port
// rows, R5 apply_whole's, R6 segment_free_terms' interior rows by P - 1), caught by the rig whose rows
// are wider than the ports (on the stride-P rigs all six had survived); and a decision that tested the
// efforts' finiteness on the doubles, not in T (F1 free_path, F2 the fused apply_whole, F3 the four-port
// one), caught in float by steps 23-28 (before them the one effort finite as a double and not in T was
// the audited step's, which runs whole because it is audited, and all three had survived).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/simd/simd.hpp"

#include "range_partitions.hpp"

namespace {

constexpr double kFs = 48000.0;
/// What a per-bank free pass finds in beta's slot of its known-effort row: a NaN, which would turn the
/// pass's variant and every flow it reached if a unit read it.
const double kBetaSlot = std::numeric_limits<double>::quiet_NaN();

/// The same bits, or both NaN (a NaN's sign and payload are outside the kernels' contract, simd.hpp).
bool same_bits(double a, double b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

/// A tiny normal number of T whose square, times four, is below half the smallest subnormal
/// (test_mode_ranges.cpp's range_tiny): products of two such round to a zero of their sign.
template <class T>
double tiny() {
  using L = std::numeric_limits<T>;
  return static_cast<double>(std::ldexp(T(1), (L::min_exponent - L::digits) / 2 - 3));
}

// -- The scenario -------------------------------------------------------------------------------------------

/// What is done to the split string's bank before a step.
enum class Before {
  nothing,  ///< nothing
  touch,    ///< a state set through the bank (ModalBank::set_state): it voids the precomputed free pass
  reset,    ///< the bank cleared (ModalBank::clear) and the boundary at rest
  /// one step of the layout's run kernels first, no effort (a layout string that ran in a run before it
  /// was stepped per bank): the fused apply sets the fresh byte, which a per-bank pass must clear
  run_step,
};

/// One step: the known efforts on the interior ports (x; passed as a row, or none), the solved ones (e),
/// the boundary velocity change (delta; beta's effort is -delta / T), whether it is audited.
struct Step {
  double x[3] = {0.0, 0.0, 0.0};
  bool x_row = false;  ///< pass x as the known-effort row (else nullptr: none, as a Cluster passes)
  double e[3] = {0.0, 0.0, 0.0};
  double delta = 0.0;
  bool audit = false;
  Before before = Before::nothing;
};

/// The configurations of the split string.
enum class Config {
  designed,        ///< designed modes, states with -0 and subnormals, a dashpot from two ports on
  negative_zeros,  ///< constructed lanes of -0: only the padding's +0 makes the padded sums +0
  /// lanes that flush-to-zero turns -0 from a sum of two products, fused or not (the file's comment),
  /// on the end flows: under flush-to-zero only the padding's +0 makes the padded end flows +0, on
  /// every target, and on 8 whole chunks they are -0 on every form
  flushed_lanes,
  /// the same on the next free sums (one to three ports): -0 under flush-to-zero, padded or not
  flushed_next,
  /// the same on the free sums with a known effort (two to four ports), with beta's flow_now -0: under
  /// flush-to-zero only the padding's +0 makes the padded segment's free flow of beta +0
  flushed_known,
};

/// Whether c is one of the configurations whose lanes flush-to-zero turns -0.
bool flushed_config(Config c) {
  return c == Config::flushed_lanes || c == Config::flushed_next || c == Config::flushed_known;
}

/// The steps of a configuration (the file's comment). For the designed modes the efforts are moderate
/// (known 0.3 N, solved 0.2 N, delta 1e-6 m/s), the non-finite ones in the middle, then a reset, then
/// efforts finite as doubles and infinite in float, each after a reset.
std::vector<Step> scenario(Config cfg) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  std::vector<Step> s;
  const auto add = [&](Step st) { s.push_back(st); };
  if (cfg == Config::flushed_lanes || cfg == Config::flushed_next) {
    // No effort: the first step's end flows (flushed_lanes) or next free sums (flushed_next) are the
    // witness (construct_flushed); the second's free pass takes the sums the fused apply precomputed
    // (one to three ports).
    add(Step{});
    add(Step{});
    return s;
  }
  if (cfg == Config::flushed_known) {
    // A known effort of 1 N on interior port 0 alone, no solved effort (construct_flushed_known).
    Step k;
    k.x_row = true;
    k.x[0] = 1.0;
    add(k);
    return s;
  }
  if (cfg == Config::negative_zeros) {
    // Known efforts -1 and solved +1 on every interior port, delta 0: the solved term cancels the known
    // one exactly, so v+ = v = -tiny and every product rounds to -0 (the file's comment).
    Step k;
    k.x_row = true;
    for (int a = 0; a < 3; ++a) {
      k.x[a] = -1.0;
      k.e[a] = 1.0;
    }
    add(k);
    add(k);
    add(Step{});  // no effort: precomputed with one to three ports
    Step e_only;
    for (double& v : e_only.e) v = 1.0;
    add(e_only);
    Step audited = k;
    audited.audit = true;
    add(audited);
    return s;
  }
  Step none;
  Step solved;
  solved.e[0] = 0.2;
  solved.e[1] = -0.15;
  solved.e[2] = 0.05;
  solved.delta = 1e-6;
  Step both = solved;
  both.x_row = true;
  both.x[0] = 0.3;
  both.x[1] = -0.1;
  both.x[2] = 0.07;
  Step known;
  known.x_row = true;
  known.x[0] = -0.25;
  known.x[1] = 0.12;
  known.x[2] = -0.04;
  Step zero_row;  // a row of known efforts, all zero: two -0, which the rows keep
  zero_row.x_row = true;
  zero_row.x[0] = -0.0;
  zero_row.x[2] = -0.0;
  Step beta_only;
  beta_only.delta = -2e-6;

  Step r0 = none;                // 0: after a run step: the precomputed sums (layout);
  r0.before = Before::run_step;  //    per bank, the first unit clears the fresh byte
  add(r0);
  add(solved);       // 1: precomputed free pass (1-3 ports); solved efforts
  add(both);         // 2: known and solved
  add(known);        // 3: known alone
  add(none);         // 4: precomputed
  Step a5 = solved;  // 5: audited: the free kernel in full, the apply whole
  a5.audit = true;
  add(a5);
  add(none);         // 6: the kernel again (the audited apply cleared the byte)
  Step t7 = solved;  // 7: a state set through the bank first: the kernel
  t7.before = Before::touch;
  add(t7);
  add(beta_only);  // 8: precomputed; beta's effort alone
  Step a9 = both;  // 9: audited, both efforts
  a9.audit = true;
  add(a9);
  add(zero_row);      // 10: a zero row: no known effort; -0 kept in the rows
  add(none);          // 11: precomputed
  Step r12 = solved;  // 12: a run step first; then precomputed, solved
  r12.before = Before::run_step;
  add(r12);
  Step t13 = none;  // 13: touch, then the kernel
  t13.before = Before::touch;
  add(t13);
  Step n14 = both;  // 14: a NaN known effort: the own modes, whole
  n14.x[0] = nan;
  add(n14);
  Step n15 = solved;  // 15: an infinite solved effort
  n15.e[1] = inf;
  add(n15);
  Step n16 = none;  // 16: an infinite delta: beta's effort -inf, every P
  n16.delta = inf;
  add(n16);
  Step n17 = both;  // 17: audited, a solved 1e39 (inf as float): the apply whole because audited
  n17.audit = true;
  n17.e[0] = 1e39;
  add(n17);
  Step r18 = none;  // 18: the bank reset, then efforts of 1e-50: nonzero doubles, zero as float
  r18.before = Before::reset;
  r18.x_row = true;
  r18.x[0] = 1e-50;
  r18.e[0] = 1e-50;
  add(r18);
  add(solved);       // 19
  add(both);         // 20
  add(none);         // 21: precomputed
  Step a22 = known;  // 22: audited, known alone
  a22.audit = true;
  add(a22);
  // 23-28: efforts finite as doubles and infinite once rounded to float (1e39), in steps that are not
  // audited, each after a reset of the bank. In float the run kernels take their whole-segment bodies
  // because they test the efforts in T, and so must the units (a unit that tested the doubles would
  // run the split kernels with an infinite effort over the padding, which keeps the NaN); in double
  // the split kernels take the huge efforts. The known and solved efforts are the interior ports' (two
  // to four ports), beta's every port count's.
  const double big = 1e39;
  Step o23;  // 23: a known 1e39 on interior port 0: the free pass's own modes; the fused apply whole
  o23.before = Before::reset;
  o23.x_row = true;
  o23.x[0] = big;
  add(o23);
  Step o24 = both;  // 24: known -1e39 on interior ports 0 and 2, -0.1 on 1, with finite solved efforts
  o24.before = Before::reset;
  o24.x[0] = -big;
  o24.x[2] = -big;
  add(o24);
  Step o25;  // 25: a solved 1e39 on interior port 0: the free pass split, the apply whole (fused or not)
  o25.before = Before::reset;
  o25.e[0] = big;
  add(o25);
  Step o26 = both;  // 26: solved -1e39 on interior ports 0 and 2, beside finite known and solved ones
  o26.before = Before::reset;
  o26.e[0] = -big;
  o26.e[2] = -big;
  add(o26);
  Step o27;  // 27: beta's effort -1e39 (delta 1e39 T), every port count
  o27.before = Before::reset;
  o27.delta = big / kFs;
  add(o27);
  Step o28 = solved;  // 28: beta's effort +1e39 (delta -1e39 T), beside finite solved efforts
  o28.before = Before::reset;
  o28.delta = -big / kFs;
  add(o28);
  Step r29 = both;  // 29: a reset, then both efforts: bit for bit after the overflow, the padding inert
  r29.before = Before::reset;
  add(r29);
  add(none);  // 30: precomputed
  return s;
}

// -- The rigs -----------------------------------------------------------------------------------------------

/// Where the split string lives and how it is stepped.
enum class Form {
  layout,  ///< a layout string in a run: StringLayout's segment units (the padded segment)
  /// the same in a layout whose rows are wider than the split string's ports: capacity kMaxPorts
  /// ports, so the port rows have stride 4 and the interior rows stride 3, with a four-port string
  /// before the split one and a one-port string after it (one to three ports; the file's comment)
  layout_wide,
  bank_blocked,  ///< a layout string stepped per bank: ModalBank's units on its blocks
  bank_contig,   ///< an arena string: ModalBank's units on contiguous columns
};

/// Whether form f steps the split string as a layout segment (StringLayout's run kernels and units).
bool run_form(Form f) { return f == Form::layout || f == Form::layout_wide; }

const char* form_name(Form f) {
  switch (f) {
    case Form::layout:
      return "layout segment";
    case Form::layout_wide:
      return "layout segment, rows wider than its ports";
    case Form::bank_blocked:
      return "per bank, blocked";
    case Form::bank_contig:
      return "per bank, contiguous";
  }
  return "";
}

/// Designed modes for string s of a rig (s picks the frequencies and weights), a valid Craig-Bampton
/// string: resonant modes 60 Hz to about 13 kHz, interior weights of a sine, beta's alternating and
/// small, M_bb above the coupled mass, psi on each interior port; prepared. Then its state: every mode
/// moving, every seventh at -0 or a subnormal (as decayed modes hold), the boundary moving.
template <class T>
void design_string(bdsm::CBString<T>& str, int s) {
  bdsm::ModalBank<T>& b = str.bank();
  const int pi = str.interior_ports();
  double coupled = 0.0;
  bool designed = true;  // one REQUIRE per string: the rigs are built thousands of times
  for (int n = 0; n < b.modes(); ++n) {
    bdsm::ModeCoeffs c;
    designed = designed && bdsm::design_resonant_mode(60.0 * (1.0 + 0.71 * n) + 3.0 * s, 2.0 + 0.3 * n,
                                                      0.002 * (1.0 + 0.01 * n), kFs, c) == bdsm::Status::ok;
    b.set_mode(n, c);
    for (int a = 0; a < pi; ++a) b.set_weight(a, n, std::sin((n + 1) * (0.37 + 0.11 * a + 0.05 * s)));
    const double wb = 0.003 * ((n % 2 == 0) ? 1.0 : -1.0) / (n + 1);
    b.set_weight(pi, n, wb);
    coupled += wb * wb / b.mass(n);
  }
  str.set_boundary(2.0 * coupled + 1e-3, 400.0);
  for (int i = 0; i < pi; ++i) str.set_psi(i, 0.1 * (i + 1));
  REQUIRE((designed && str.prepare() == bdsm::Status::ok));
  for (int n = 0; n < b.modes(); ++n) {
    double q = 1e-6 * std::cos(n + 0.7 * s);
    double v = 1e-3 * std::sin(2.0 * n + s);
    if (n % 7 == 3) {
      q = -0.0;
      v = (n % 2 == 0) ? -0.0 : 3.0 * static_cast<double>(std::numeric_limits<T>::denorm_min());
    }
    b.set_state(n, q, v);
  }
  str.set_boundary_state(2e-7 * (s + 1), -3e-5);
  // A dashpot on interior port 0 (two ports and more): its free terms run in the free pass's fold.
  if (pi >= 1) {
    REQUIRE(str.set_dashpot_port(0) == bdsm::Status::ok);
    REQUIRE(str.set_dashpot(4.0) == bdsm::Status::ok);
  }
}

/// The constructed lanes of -0 on string str (the file's comment): every mode with no decay and no
/// coupling (c_q = delta = 0, so the negated columns hold -0), y0 = 1, every weight tiny, q = +0, v =
/// -tiny. Its free increment is +0; with known efforts -1 it is -P_i tiny; the solved efforts +1 cancel
/// that exactly; every product w dv and w v+ then rounds to -0 where the multiply-add fuses.
template <class T>
void construct_negative_zeros(bdsm::CBString<T>& str) {
  bdsm::ModalBank<T>& b = str.bank();
  bdsm::ModeCoeffs c;
  c.y0 = 1.0;
  c.mass = 1.0;
  for (int n = 0; n < b.modes(); ++n) {
    b.set_mode(n, c);
    for (int a = 0; a < b.ports(); ++a) b.set_weight(a, n, tiny<T>());
    b.set_state(n, 0.0, -tiny<T>());
  }
}

/// The lanes that flush-to-zero turns -0 on string str (the file's comment; test_mode_ranges.cpp's
/// flushed_end and flushed_free, and check_flushed_lanes, work the same values through): every mode
/// with q = +0, no coupling, decay 1/2 (so its increment is -v / 2, and v+ = v / 2, exactly) and
/// y0 = 1; with L the kernels' chunk and min T's smallest normal number, the modes of chunk 0 and of
/// chunk 1 with every weight 1, the others with every weight +0, and v = v[0] min, v[1] min, then
/// v[2] min:
///   Config::flushed_lanes, v = 3, -3.5, -3: each lane of the end flows (no effort) adds 1.5 min,
///     then -1.75 min (both products exact and normal), and their sum, -0.25 min, is subnormal:
///     flush-to-zero flushes it to -0 whether the multiply-add fuses or not; the later modes add
///     +0 x (-1.5 min) = -0, and an inert slot +0 x +0 = +0. So the padded end flows are +0, those
///     of the own modes (per bank, or on 8 whole chunks) -0;
///   Config::flushed_next, v = -12, 12.5, 12 (one to three ports): the fused apply's v+ = v / 2 and
///     next increment -v+ / 2, 3 min, -3.125 min, -3 min, so each lane of the next free sums adds
///     3 min, then -3.125 min, a sum of -0.125 min flushed to -0 fused or not, then +0 x (-3 min) =
///     -0; an inert slot adds +0 x -0 = -0, so next_free is -0, padded or not.
template <class T>
void construct_flushed(bdsm::CBString<T>& str, const double (&v)[3]) {
  bdsm::ModalBank<T>& b = str.bank();
  const auto L = static_cast<int>(bdsm::ModalBank<T>::block_modes(b.ports()));
  const auto min = static_cast<double>(std::numeric_limits<T>::min());
  bdsm::ModeCoeffs c;
  c.delta = 0.5;
  c.y0 = 1.0;
  c.mass = 1.0;
  for (int n = 0; n < b.modes(); ++n) {
    const int chunk = std::min(n / L, 2);
    b.set_mode(n, c);
    for (int a = 0; a < b.ports(); ++a) b.set_weight(a, n, chunk < 2 ? 1.0 : 0.0);
    b.set_state(n, 0.0, v[chunk] * min);
  }
}

/// The lanes that flush-to-zero turns -0 on the free sums with a known effort, on string str of two to
/// four ports (Config::flushed_known: it needs an interior port to push). Every mode with q = +0, no
/// coupling, decay 1/2 and y0 = 1, as construct_flushed's, in groups of eight modes, A (modes 0-7), B
/// (8-15) and the rest R: v = 6 min, -6.25 min, -3 min; beta's weights 1, 1, +0; every interior
/// port's weights min, -1.5 min, -3 min. Groups of eight, not chunks, so that a lane of the flows
/// set_state computes (simd::dot: mode i on lane i % 8) and a lane of the kernels (mode i on lane
/// i % L, L = 8 or 4) both take as many modes of A as of B. Worked through, under flush-to-zero:
///   - beta's flow_now is -0: each lane of set_state's dot adds 6 min, then -6.25 min, a sum of
///     -0.25 min flushed to -0, then +0 x (-3 min) = -0. So the free flow, flow_now + the free sum,
///     shows the sum's sign;
///   - the step's known effort, 1 N on interior port 0 alone, makes each mode's effort sum its weight
///     on port 0, so the increments -v / 2 + w_0 are -2 min (A), 1.625 min (B) and -1.5 min (R), all
///     exact and normal; each lane of beta's free sum adds them, -2 + 1.625 = -0.375 min on lanes of
///     eight modes, or -2, -4, -2.375, -0.75 min on lanes of four (two modes of A, then two of B),
///     flushed to -0 fused or not, then +0 x (-1.5 min) = -0; an inert slot's increment with a known
///     effort is fmadd(+0, +0, -0) = +0 (mode_kernels.hpp, "Padding"), so it adds +0 x +0 and turns
///     its lane +0;
///   - so the padded segment's free flow of beta is -0 + (+0) = +0, and the own modes' (per bank, or
///     a free port-range unit that skipped the padding: M23 in the free pass) -0 + (-0) = -0; on 8
///     whole chunks the run path's is -0 too.
/// With IEEE subnormals each of these sums is a nonzero subnormal.
template <class T>
void construct_flushed_known(bdsm::CBString<T>& str) {
  bdsm::ModalBank<T>& b = str.bank();
  const auto min = static_cast<double>(std::numeric_limits<T>::min());
  const int beta = b.ports() - 1;
  bdsm::ModeCoeffs c;
  c.delta = 0.5;
  c.y0 = 1.0;
  c.mass = 1.0;
  const double v[3] = {6.0 * min, -6.25 * min, -3.0 * min};
  const double w_beta[3] = {1.0, 1.0, 0.0};
  const double w_interior[3] = {min, -1.5 * min, -3.0 * min};
  for (int n = 0; n < b.modes(); ++n) {
    const int group = std::min(n / 8, 2);
    b.set_mode(n, c);
    for (int a = 0; a < b.ports(); ++a) b.set_weight(a, n, a == beta ? w_beta[group] : w_interior[group]);
    b.set_state(n, 0.0, v[group]);
  }
}

/// One rig: the split string in its form, with what the whole step and the units need. Built alike
/// for the reference and for every partition.
template <class T, int P>
struct Rig {
  static constexpr int kL = bdsm::kernels::lanes_for<P>();  ///< the kernels' chunk
  static constexpr int kSplit = 1;                          ///< the split string's segment in a layout

  Form form;
  Config cfg;
  int dash = -1;  ///< the split string's dashpot port, or -1
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str[3];  ///< the layout's three strings, or the arena string in str[0]
  double row[4] = {};        ///< the caller's known-effort row (per bank: beta's slot too)

  /// The split string of n modes in form f and configuration c; a layout's neighbours have 13 and 21
  /// modes, and P ports (the layout's capacity P: rows of stride P) or, in Form::layout_wide, four
  /// and one (the capacity kMaxPorts: rows of stride 4, interior rows of stride 3).
  Rig(Form f, Config c, int n) : form(f), cfg(c) {
    if (form == Form::bank_contig) {
      arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(n, P - 1));
      REQUIRE(str[0].init(*arena, n, P - 1, kFs) == bdsm::Status::ok);
      design_string(str[0], 1);
    } else {
      constexpr int kWide = bdsm::StringLayout<T>::kMaxPorts;
      const bool wide = form == Form::layout_wide;
      const int modes[3] = {13, n, 21};
      const int ports[3] = {wide ? kWide : P, P, wide ? 1 : P};
      typename bdsm::StringLayout<T>::Capacity cap{3, modes[0] + modes[1] + modes[2], wide ? kWide : P};
      arena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap));
      REQUIRE(layout.init(*arena, cap) == bdsm::Status::ok);
      for (int s = 0; s < 3; ++s) {
        REQUIRE(str[s].init(layout, modes[s], ports[s] - 1, kFs) == bdsm::Status::ok);
        REQUIRE(str[s].layout_segment() == s);
        design_string(str[s], s);
      }
    }
    // The constructed configurations: their values on the split string, its dashpot off.
    const double end_v[3] = {3.0, -3.5, -3.0};
    const double next_v[3] = {-12.0, 12.5, 12.0};
    if (cfg == Config::negative_zeros) construct_negative_zeros(split());
    if (cfg == Config::flushed_lanes) construct_flushed(split(), end_v);
    if (cfg == Config::flushed_next) construct_flushed(split(), next_v);
    if (cfg == Config::flushed_known) construct_flushed_known(split());
    if (cfg != Config::designed && P >= 2) REQUIRE(split().set_dashpot_port(-1) == bdsm::Status::ok);
    dash = split().dashpot_engaged() ? split().dashpot_port() : -1;
  }
  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  bdsm::CBString<T>& split() { return str[form == Form::bank_contig ? 0 : kSplit]; }
  const bdsm::CBString<T>& split() const { return str[form == Form::bank_contig ? 0 : kSplit]; }
  /// The slots a mode partition cuts: a layout segment's padded slots, or the bank's own modes.
  int slots() const { return run_form(form) ? layout.segment_slots(kSplit) : split().bank().modes(); }

  /// The change before a step, on the split string.
  void before(const Step& st) {
    if (st.before == Before::run_step && form != Form::bank_contig) {
      const auto at_rest = [](int) noexcept BDSM_NONBLOCKING { return 0.0; };
      layout.template free_run<P, false>(kSplit, 1, nullptr, 0, nullptr);
      layout.template apply_run<P, false>(kSplit, 1, nullptr, 0, at_rest, nullptr);
    }
    if (st.before == Before::touch) split().bank().set_state(3, 2e-7, -1e-4);
    if (st.before == Before::reset) {
      split().bank().clear();
      split().reset_boundary();
    }
  }
  /// The caller's known-effort row of a step: the interior ports' x, the rest +0; per bank, beta's slot
  /// holds kBetaSlot until the pass zeroes it.
  void fill_row(const Step& st) {
    for (double& r : row) r = 0.0;
    for (int a = 0; a < P - 1; ++a) row[a] = st.x[a];
    if (!run_form(form)) row[P - 1] = kBetaSlot;
  }

  // -- The whole step: the reference ------------------------------------------------------------------------

  void whole_free(const Step& st) {
    fill_row(st);
    if (run_form(form)) {
      const double* xr = st.x_row ? row : nullptr;
      if (st.audit)
        whole_free_run<true>(xr);
      else
        whole_free_run<false>(xr);
    } else {
      row[P - 1] = 0.0;  // as Cluster::free_phase, before the bank's free pass
      split().bank().free_pass(row);
      split().hybrid_free();
    }
  }
  template <bool Full>
  void whole_free_run(const double* xr) {
    if constexpr (P >= 2) {
      const int d = dash;
      const auto dash_of = [d](int) noexcept BDSM_NONBLOCKING { return d; };
      layout.template free_run<P, Full, true>(kSplit, 1, xr, 0, nullptr,
                                              typename bdsm::StringLayout<T>::NoCallback{}, dash_of);
    } else {
      layout.template free_run<P, Full>(kSplit, 1, xr, 0, nullptr);
    }
  }
  void whole_apply(const Step& st) {
    if (run_form(form)) {
      const double delta = st.delta;
      const auto delta_of = [delta](int) noexcept BDSM_NONBLOCKING { return delta; };
      if (st.audit)
        layout.template apply_run<P, true>(kSplit, 1, st.e, 0, delta_of, nullptr);
      else
        layout.template apply_run<P, false>(kSplit, 1, st.e, 0, delta_of, nullptr);
    } else {
      if (st.audit)
        split().template apply_modes<true>(st.e, st.delta);
      else
        split().template apply_modes<false>(st.e, st.delta);
    }
  }

  // -- The units --------------------------------------------------------------------------------------------

  /// The free pass by the units: mode ranges back to front, port ranges in a rotated order, then the
  /// string-wide terms.
  void split_free(const Step& st, const std::vector<Span>& modes, const std::vector<Span>& ports) {
    fill_row(st);
    if (run_form(form)) {
      const double* xr = st.x_row ? row : nullptr;
      if (st.audit)
        split_free_layout<true>(xr, modes, ports);
      else
        split_free_layout<false>(xr, modes, ports);
      layout.template segment_free_terms<P>(kSplit, dash);
    } else {
      bdsm::ModalBank<T>& b = split().bank();
      for (auto r = modes.rbegin(); r != modes.rend(); ++r)
        b.template free_modes_range<P>(static_cast<int>(r->begin), static_cast<int>(r->end), row, P - 1);
      for (std::size_t k = 0; k < ports.size(); ++k) {
        const Span& q = ports[(k + ports.size() / 2) % ports.size()];
        b.template free_ports_range<P>(static_cast<int>(q.begin), static_cast<int>(q.end), row, P - 1);
      }
      split().hybrid_free();
    }
  }
  template <bool Full>
  void split_free_layout(const double* xr, const std::vector<Span>& modes, const std::vector<Span>& ports) {
    for (auto r = modes.rbegin(); r != modes.rend(); ++r)
      layout.template segment_free_modes<P, Full>(kSplit, static_cast<int>(r->begin),
                                                  static_cast<int>(r->end), xr);
    for (std::size_t k = 0; k < ports.size(); ++k) {
      const Span& q = ports[(k + ports.size() / 2) % ports.size()];
      layout.template segment_free_ports<P, Full>(kSplit, static_cast<int>(q.begin), static_cast<int>(q.end),
                                                  xr);
    }
  }
  /// The apply by the units: the string-wide efforts, then mode ranges back to front, port ranges
  /// rotated.
  void split_apply(const Step& st, const std::vector<Span>& modes, const std::vector<Span>& ports) {
    if (run_form(form))
      layout.template segment_apply_efforts<P>(kSplit, st.e, st.delta);
    else
      split().keep_efforts(st.e, st.delta);
    if (st.audit)
      split_apply_units<true>(modes, ports);
    else
      split_apply_units<false>(modes, ports);
  }
  template <bool Audit>
  void split_apply_units(const std::vector<Span>& modes, const std::vector<Span>& ports) {
    bdsm::ModalBank<T>& b = split().bank();
    for (auto r = modes.rbegin(); r != modes.rend(); ++r) {
      const auto m0 = static_cast<int>(r->begin);
      const auto m1 = static_cast<int>(r->end);
      if (run_form(form))
        layout.template segment_apply_modes<P, Audit>(kSplit, m0, m1);
      else
        b.template apply_modes_range<P, Audit>(m0, m1);
    }
    for (std::size_t k = 0; k < ports.size(); ++k) {
      const Span& q = ports[(k + ports.size() / 2) % ports.size()];
      const auto a0 = static_cast<int>(q.begin);
      const auto a1 = static_cast<int>(q.end);
      if (run_form(form))
        layout.template segment_apply_ports<P, Audit>(kSplit, a0, a1);
      else
        b.template apply_ports_range<P, Audit>(a0, a1);
    }
  }

  // -- The state --------------------------------------------------------------------------------------------

  /// Every value of the rig a step may change, or must leave, in a fixed order, T's widened to double
  /// (exactly); with names, each value's name too. Each string's own ports (in Form::layout_wide the
  /// neighbours have four and one).
  void snapshot(std::vector<double>& out, std::vector<std::string>* names) const {
    out.clear();
    if (names != nullptr) names->clear();
    const auto put = [&](const char* what, int s, int k, double x) {
      out.push_back(x);
      if (names != nullptr)
        names->push_back(std::string(what) + " of string " + std::to_string(s) + " [" + std::to_string(k) +
                         "]");
    };
    const int strings = form == Form::bank_contig ? 1 : 3;
    for (int s = 0; s < strings; ++s) {
      const bdsm::CBString<T>& st = str[s];
      const bdsm::ModalBank<T>& b = st.bank();
      const int ps = b.ports();
      if (form == Form::bank_contig) {
        for (int n = 0; n < b.modes(); ++n) {
          put("q", s, n, b.position(n));
          put("v", s, n, b.velocity(n));
          put("dv", s, n, b.free_increment(n));
          put("c_q", s, n, b.c_q(n));
          put("delta", s, n, b.delta(n));
          put("y0", s, n, b.y0(n));
          for (int a = 0; a < ps; ++a) put("w", s, a * 1000 + n, b.weight(a, n));
        }
      } else {
        const char* const cols[] = {"q", "v", "ndk", "ncq", "y0", "w0", "w1", "w2", "w3"};
        for (int c = 0; c < 5 + ps; ++c) {
          const bdsm::ModeColumn<const T> col = layout.segment_column(s, c);
          for (int k = 0; k < layout.segment_slots(s); ++k)
            put(cols[c], s, k, static_cast<double>(col[static_cast<std::size_t>(k)]));
        }
        const std::span<const T> dv = layout.segment_dv(s);
        for (std::size_t k = 0; k < dv.size(); ++k)
          put("dv", s, static_cast<int>(k), static_cast<double>(dv[k]));
        for (int a = 0; a < ps; ++a) put("next_free", s, a, layout.segment_next_free(s, a));
        put("fresh", s, 0, layout.segment_fresh(s) ? 1.0 : 0.0);
      }
      for (int a = 0; a < ps; ++a) {
        put("flow_now", s, a, b.flow_now(a));
        put("flow_free", s, a, b.flow_free(a));
        put("flow_end", s, a, b.flow_end(a));
        put("ext", s, a, b.external_effort(a));
        put("eff", s, a, b.solved_effort(a));
      }
      for (int i = 0; i < st.interior_ports(); ++i) put("ftilde", s, i, st.ftilde(i));
      put("R0", s, 0, st.R0());
      put("v_b_now", s, 0, st.v_b_start());
      put("u_b", s, 0, st.u_b());
      put("v_b", s, 0, st.v_b());
      put("dashpot f0", s, 0, st.dashpot_state().f0);
      put("dashpot s", s, 0, st.dashpot_state().s);
      const bdsm::BankStepAudit& au = b.last_audit();
      put("audit dissipated", s, 0, au.dissipated);
      put("audit port_work", s, 0, au.port_work);
      put("audit ext_work", s, 0, au.ext_work);
      put("audit gross_work", s, 0, au.gross_work);
      put("audit discarded", s, 0, au.discarded);
      put("audit element_dissipated", s, 0, au.element_dissipated);
    }
    for (int a = 0; a < P; ++a) put("the caller's row", -1, a, row[a]);
  }
};

// -- The comparison -----------------------------------------------------------------------------------------

/// What a failing check names.
struct Where {
  const char* type = "";
  int ports = 0;
  Form form = Form::layout;
  Config cfg = Config::designed;
  int n = 0;
  const std::vector<Span>* modes = nullptr;
  const std::vector<Span>* ports_ranges = nullptr;
  int step = 0;
  const char* pass = "";
};

std::string ranges_text(const std::vector<Span>* r) {
  std::string out;
  if (r != nullptr)
    for (const Span& x : *r) out += "[" + std::to_string(x.begin) + "," + std::to_string(x.end) + ")";
  return out;
}

std::string describe(const Where& w) {
  return std::string(w.type) + " P=" + std::to_string(w.ports) + " " + form_name(w.form) +
         (w.cfg == Config::negative_zeros  ? " (lanes of -0)"
          : w.cfg == Config::flushed_lanes ? " (end lanes that flush to -0)"
          : w.cfg == Config::flushed_next  ? " (next lanes that flush to -0)"
          : w.cfg == Config::flushed_known ? " (free lanes that flush to -0, a known effort)"
                                           : "") +
         " n=" + std::to_string(w.n) + " modes " + ranges_text(w.modes) + " ports " +
         ranges_text(w.ports_ranges) + " step " + std::to_string(w.step) + " " + w.pass;
}

/// The tallies of a set of runs: the checks and the differences (the first named), the partitions and
/// port partitions run, and the reference's decisions (so that a scenario that took none fails).
struct Tally {
  long checks = 0;
  long differences = 0;
  long sign_only = 0;
  std::string first;
  long runs = 0;         ///< (mode partition, port partition) pairs stepped through the scenario
  long precomputed = 0;  ///< reference free passes that took the precomputed sums (layout forms)
  long stale_dv = 0;     ///< of them, those whose dv was not the state's increment (M24's witness)
  long whole_free = 0;   ///< reference free passes run whole by the first unit (a non-finite effort)
  long whole_apply = 0;  ///< reference applies run whole by the first unit (audited, or non-finite)
  /// of them, per port count, those that only the test in T runs whole: every effort finite as a
  /// double, one infinite once rounded to T (1e39 in float), and not audited (an apply); a unit that
  /// tested the doubles would split them (free passes: a known effort, two to four ports)
  long whole_free_T[5] = {};
  long whole_apply_T[5] = {};  ///< the same for the applies (one to four ports)
  /// reference end flows of -0 on the layout forms (constructed lanes on a segment with no padding):
  /// a port-range unit that turned a -0 sum into +0 differs from the run there
  long negative_end = 0;
  // The reference's values of -0 on the lanes that flush to -0 (the Config::flushed_ configurations),
  // under flush-to-zero whether the multiply-add fuses or not: where a value is -0, a unit that lost
  // the -0 (a sum plus +0.0) differs; with IEEE subnormals these values are subnormal, not zero.
  long flushed_end_run = 0;   ///< end flows of -0 on the layout forms (the run path's sums)
  long flushed_end_bank = 0;  ///< end flows of -0 per bank (the bank's sums, with or without the tail)
  long flushed_next = 0;      ///< next free sums of -0 (next_free; the layout forms, one to three ports)
  long flushed_free = 0;      ///< free flows of -0 (a free sum of -0 after a flow_now of -0)
  /// free passes on a padded segment whose free flow of beta the padding's +0 made +0 after a
  /// flow_now of -0 (Config::flushed_known): a free port-range unit that skipped the padding (M23 in
  /// the free pass) gives -0 there
  long flushed_padded = 0;
};

/// Compares a snapshot with the reference's; on a difference, names its first value (a second
/// snapshot with names) and whether only a zero's sign differs.
template <class T, int P>
void compare(const Rig<T, P>& rig, const std::vector<double>& ref, const std::vector<double>& got,
             const Where& where, Tally& t) {
  ++t.checks;
  if (ref.size() != got.size()) {
    ++t.differences;
    if (t.first.empty()) t.first = describe(where) + ": snapshot sizes differ";
    return;
  }
  for (std::size_t i = 0; i < ref.size(); ++i) {
    if (same_bits(ref[i], got[i])) continue;
    const bool sign = ref[i] == 0.0 && got[i] == 0.0;
    if (sign)
      ++t.sign_only;
    else
      ++t.differences;
    if (t.first.empty()) {
      std::vector<double> again;
      std::vector<std::string> names;
      rig.snapshot(again, &names);
      t.first = describe(where) + ": " + names[i] + " is " + std::to_string(got[i]) +
                (std::signbit(got[i]) ? " (-)" : "") + ", the whole step's " + std::to_string(ref[i]) +
                (std::signbit(ref[i]) ? " (-)" : "");
    }
    return;
  }
}

// -- The runs -----------------------------------------------------------------------------------------------

/// The reference's snapshots after every pass of the scenario, with its decisions counted.
struct Trace {
  std::vector<std::vector<double>> after_free;
  std::vector<std::vector<double>> after_apply;
};

/// M24's witness, before a free pass of a layout form that takes the precomputed sums: whether the
/// split segment's dv differs from this state's free increment in some mode (the expression the free
/// kernel stores, fmadd(ncq, fmadd(h, v, q), ndk v) in T, evaluated here on the columns), so that an
/// apply that read dv would go wrong.
template <class T, int P>
bool dv_is_stale(const Rig<T, P>& r) {
  constexpr int g = Rig<T, P>::kSplit;
  const bdsm::ModeColumn<const T> q = r.layout.segment_column(g, 0);
  const bdsm::ModeColumn<const T> v = r.layout.segment_column(g, 1);
  const bdsm::ModeColumn<const T> ndk = r.layout.segment_column(g, 2);
  const bdsm::ModeColumn<const T> ncq = r.layout.segment_column(g, 3);
  const std::span<const T> dv = r.layout.segment_dv(g);
  const auto h = static_cast<T>(0.5 * r.split().bank().step());
  for (std::size_t n = 0; n < static_cast<std::size_t>(r.layout.segment_modes(g)); ++n) {
    const T d = bdsm::fmadd(ncq[n], bdsm::fmadd(h, v[n], q[n]), ndk[n] * v[n]);
    if (!same_bits(static_cast<double>(d), static_cast<double>(dv[n]))) return true;
  }
  return false;
}

/// The reference's free pass as free_run decides it, counted before it runs (layout forms): the
/// precomputed sums, with whether dv is stale then; or the whole segment for a known effort that is
/// not finite in T, and whether only the test in T takes it (every known effort finite as a double).
template <class T, int P>
void note_free(const Rig<T, P>& r, const Step& st, Tally& t) {
  bool has_ext = false;
  bool finite = true;
  bool finite_double = true;
  for (int a = 0; a < P - 1; ++a) {
    const double x = st.x_row ? st.x[a] : 0.0;
    has_ext = has_ext || x != 0.0;
    finite = finite && std::isfinite(static_cast<T>(x));
    finite_double = finite_double && std::isfinite(x);
  }
  if (P <= 3 && !st.audit && !has_ext && r.layout.segment_fresh(Rig<T, P>::kSplit)) {
    ++t.precomputed;
    if (dv_is_stale(r)) ++t.stale_dv;
  }
  if (has_ext && !finite) {
    ++t.whole_free;
    if (finite_double) ++t.whole_free_T[P];
  }
}

/// The reference's apply as apply_run decides it, counted after it ran (layout forms, from the rows it
/// kept): whole in the first unit when audited, or with an effort not finite in T (x or e fused, e
/// with four ports), and whether only the test in T takes it (not audited, and the same test on the
/// doubles would split it).
template <class T, int P>
void note_apply(const Rig<T, P>& r, const Step& st, Tally& t) {
  const bdsm::ModalBank<T>& b = r.split().bank();
  bool has_e = false;
  bool finite_e = true;
  bool finite_x = true;
  bool finite_e_double = true;
  bool finite_x_double = true;
  for (int a = 0; a < P; ++a) {
    has_e = has_e || b.solved_effort(a) != 0.0;
    finite_e = finite_e && std::isfinite(static_cast<T>(b.solved_effort(a)));
    finite_x = finite_x && std::isfinite(static_cast<T>(b.external_effort(a)));
    finite_e_double = finite_e_double && std::isfinite(b.solved_effort(a));
    finite_x_double = finite_x_double && std::isfinite(b.external_effort(a));
  }
  const bool whole_T = P <= 3 ? (!finite_x || !finite_e) : (has_e && !finite_e);
  const bool whole_double = P <= 3 ? (!finite_x_double || !finite_e_double) : (has_e && !finite_e_double);
  if (st.audit || whole_T) ++t.whole_apply;
  if (!st.audit && whole_T && !whole_double) ++t.whole_apply_T[P];
}

/// Whether x is -0.
bool negative_zero(double x) { return x == 0.0 && std::signbit(x); }

/// The reference's values of -0 on the lanes that flush to -0 (Tally::flushed_end_run and the
/// others), after the free pass (free) or after the apply: every port's, or with
/// Config::flushed_known beta's alone (its interior ports' weights are tiny, and their products
/// underflow: with a fused multiply-add those sums are -0 with IEEE subnormals too, as the
/// constructed lanes of -0 are).
template <class T, int P>
void note_flushed(const Rig<T, P>& r, bool free, Tally& t) {
  const bdsm::ModalBank<T>& b = r.split().bank();
  const bool run = run_form(r.form);
  for (int a = r.cfg == Config::flushed_known ? P - 1 : 0; a < P; ++a) {
    if (free) {
      t.flushed_free += negative_zero(b.flow_free(a)) ? 1 : 0;
      // The padded segment's free flow of beta with a known effort: +0 after a flow_now of -0, where
      // the own modes' sum is -0 (Config::flushed_known; check_flushed_witness shows that sum).
      const bool padded = run && r.layout.segment_slots(Rig<T, P>::kSplit) > b.modes();
      if (r.cfg == Config::flushed_known && padded && a == P - 1 && negative_zero(b.flow_now(a)) &&
          b.flow_free(a) == 0.0 && !std::signbit(b.flow_free(a)))
        ++t.flushed_padded;
    } else {
      (run ? t.flushed_end_run : t.flushed_end_bank) += negative_zero(b.flow_end(a)) ? 1 : 0;
      if (run) t.flushed_next += negative_zero(r.layout.segment_next_free(Rig<T, P>::kSplit, a)) ? 1 : 0;
    }
  }
}

/// The whole step through the scenario: the reference trace, and in the tally the decisions it took
/// (counted on the layout forms, where the precomputed pass and the whole segments exist) and its
/// values of -0 on the constructed lanes.
template <class T, int P>
Trace reference(Form form, Config cfg, int n, const std::vector<Step>& steps, Tally& t) {
  Trace tr;
  Rig<T, P> r(form, cfg, n);
  std::vector<double> snap;
  for (const Step& st : steps) {
    r.before(st);
    if (run_form(form)) note_free(r, st, t);
    r.whole_free(st);
    if (flushed_config(cfg)) note_flushed(r, true, t);
    r.snapshot(snap, nullptr);
    tr.after_free.push_back(snap);
    r.whole_apply(st);
    if (run_form(form)) note_apply(r, st, t);
    if (run_form(form) && cfg == Config::negative_zeros)
      for (int a = 0; a < P; ++a) t.negative_end += negative_zero(r.split().bank().flow_end(a)) ? 1 : 0;
    if (flushed_config(cfg)) note_flushed(r, false, t);
    r.snapshot(snap, nullptr);
    tr.after_apply.push_back(snap);
  }
  return tr;
}

/// One (mode partition, port partition): a fresh rig stepped by the units through the scenario,
/// against the trace after every pass.
template <class T, int P>
void run_partition(Form form, Config cfg, int n, const std::vector<Step>& steps, const Trace& tr,
                   const std::vector<Span>& modes, const std::vector<Span>& ports, Where where, Tally& t) {
  Rig<T, P> r(form, cfg, n);
  ++t.runs;
  where.modes = &modes;
  where.ports_ranges = &ports;
  std::vector<double> snap;
  for (std::size_t s = 0; s < steps.size(); ++s) {
    const Step& st = steps[s];
    where.step = static_cast<int>(s);
    r.before(st);
    r.split_free(st, modes, ports);
    r.snapshot(snap, nullptr);
    where.pass = "after the free pass";
    compare(r, tr.after_free[s], snap, where, t);
    r.split_apply(st, modes, ports);
    r.snapshot(snap, nullptr);
    where.pass = "after the apply";
    compare(r, tr.after_apply[s], snap, where, t);
  }
}

/// Every port partition of P ports.
std::vector<std::vector<Span>> port_partitions(int P) {
  std::vector<std::vector<Span>> out;
  for (std::uint64_t m = 0; m < (std::uint64_t{1} << (P - 1)); ++m)
    out.push_back(partition(static_cast<std::size_t>(P), 1, m));
  return out;
}

/// One rig form and configuration: the reference, then every mode partition in masks crossed with
/// every port partition.
template <class T, int P>
void check_form(Form form, Config cfg, int n, const std::vector<std::uint64_t>& masks, Tally& t) {
  const std::vector<Step> steps = scenario(cfg);
  const Trace tr = reference<T, P>(form, cfg, n, steps, t);
  Where where;
  where.type = sizeof(T) == 8 ? "double" : "float";
  where.ports = P;
  where.form = form;
  where.cfg = cfg;
  where.n = n;
  const Rig<T, P> shape(form, cfg, n);
  const auto slots = static_cast<std::size_t>(shape.slots());
  const auto L = static_cast<std::size_t>(Rig<T, P>::kL);
  const std::vector<std::vector<Span>> port_parts = port_partitions(P);
  const std::uint64_t all = (std::uint64_t{1} << (pieces_of(slots, L) - 1)) - 1;  // one range per piece
  std::size_t turn = 0;  // the next port partition of the rotation
  for (const std::uint64_t mask : masks) {
    const std::vector<Span> modes = partition(slots, L, mask);
    // The crossed mode partitions (the file's comment): the whole range, one range per piece, and the
    // two alternating cuts, 0b...0101 and 0b...1010, each with every port partition.
    const std::uint64_t odd = 0x5555555555555555ull & all;
    const std::uint64_t even = 0xAAAAAAAAAAAAAAAAull & all;
    if (mask == 0 || mask == all || mask == odd || mask == even) {
      for (const std::vector<Span>& ports : port_parts)
        run_partition<T, P>(form, cfg, n, steps, tr, modes, ports, where, t);
    } else {
      run_partition<T, P>(form, cfg, n, steps, tr, modes, port_parts[turn++ % port_parts.size()], where, t);
    }
  }
  // Partitions with empty ranges (the file's comment): an empty range first, before the whole range and
  // before one range per piece, and empty ranges inside and at the end, each with every port
  // partition; then empty port ranges first and last, with the whole mode range.
  std::vector<Span> per_piece = partition(slots, L, all);
  per_piece.insert(per_piece.begin(), Span{0, 0});
  const std::vector<std::vector<Span>> empty_modes = {
      {{0, 0}, {0, slots}}, per_piece, {{0, L}, {L, L}, {L, slots}, {slots, slots}}};
  for (const std::vector<Span>& modes : empty_modes)
    for (const std::vector<Span>& ports : port_parts)
      run_partition<T, P>(form, cfg, n, steps, tr, modes, ports, where, t);
  const auto p = static_cast<std::size_t>(P);
  const std::vector<std::vector<Span>> empty_ports = {{{0, 0}, {0, p}}, {{0, p}, {p, p}}};
  for (const std::vector<Span>& ports : empty_ports)
    run_partition<T, P>(form, cfg, n, steps, tr, {{0, slots}}, ports, where, t);
}

/// The sets of a test case.
enum class Set {
  every,   ///< every partition of 8 pieces, every form and configuration
  random,  ///< random partitions of long strings (37 chunks)
};

template <class T, int P>
void check_ports(Set set, Tally& t) {
  constexpr int L = Rig<T, P>::kL;
  if (set == Set::every) {
    // The padded segment: 8 chunks, 3 inert slots; per bank: 7 chunks and a tail of L - 3 (blocked: the
    // same string) or of 3 (contiguous).
    const int padded = 8 * L - 3;
    const std::vector<std::uint64_t> every = every_mask(8);
    for (const Config cfg : {Config::designed, Config::negative_zeros}) {
      check_form<T, P>(Form::layout, cfg, padded, every, t);
      // The rows wider than the segment's ports (one to three ports; four fill the widest row): a unit
      // that indexed the layout's rows by P, not by their stride, reads and writes the four-port
      // neighbour's rows there, where the stride-P rig's rows coincide.
      if constexpr (P < bdsm::StringLayout<T>::kMaxPorts)
        check_form<T, P>(Form::layout_wide, cfg, padded, every, t);
      check_form<T, P>(Form::bank_blocked, cfg, padded, every, t);
      check_form<T, P>(Form::bank_contig, cfg, 7 * L + 3, every, t);
    }
    // The constructed lanes of -0 on 8 whole chunks: no padding on the layout segment and no scalar
    // tail per bank, so the end flows are -0 on every form (where the multiply-add fuses) and a unit
    // that turned a -0 sum into +0 differs. The whole range and one range per piece with every port
    // partition, 6 random partitions with one in turn.
    const std::vector<std::uint64_t> some = random_masks(8, 6, 7300 + 10 * static_cast<std::uint64_t>(P));
    check_form<T, P>(Form::layout, Config::negative_zeros, 8 * L, some, t);
    check_form<T, P>(Form::bank_blocked, Config::negative_zeros, 8 * L, some, t);
    check_form<T, P>(Form::bank_contig, Config::negative_zeros, 8 * L, some, t);
    // The lanes that flush-to-zero forms, fused or not (Config::flushed_lanes, flushed_next,
    // flushed_known), the same partitions: on the end flows, on the padded rigs (+0 on the run path,
    // -0 per bank) and on 8 whole chunks (-0 on every form); on the next free sums (one to three
    // ports), on the padded segment and on 8 whole chunks (-0 on both); on the free sums with a known
    // effort (two to four ports), on the padded rigs (+0 on the run path, -0 per bank) and on 8 whole
    // chunks (-0 on every form).
    for (const bool whole : {false, true}) {
      const int n = whole ? 8 * L : padded;          // the layout's split string, and per bank, blocked
      const int contig = whole ? 8 * L : 7 * L + 3;  // the arena string
      check_form<T, P>(Form::layout, Config::flushed_lanes, n, some, t);
      check_form<T, P>(Form::bank_blocked, Config::flushed_lanes, n, some, t);
      check_form<T, P>(Form::bank_contig, Config::flushed_lanes, contig, some, t);
      if constexpr (P <= 3) check_form<T, P>(Form::layout, Config::flushed_next, n, some, t);
      if constexpr (P >= 2) {
        check_form<T, P>(Form::layout, Config::flushed_known, n, some, t);
        check_form<T, P>(Form::bank_blocked, Config::flushed_known, n, some, t);
        check_form<T, P>(Form::bank_contig, Config::flushed_known, contig, some, t);
      }
    }
  } else {
    const int padded = 37 * L - 3;
    const int bank = 37 * L + 5 % L;
    const std::uint64_t seed = 7100 + 10 * static_cast<std::uint64_t>(P);
    check_form<T, P>(Form::layout, Config::designed, padded,
                     random_masks(pieces_of(static_cast<std::size_t>(padded), L), 6, seed), t);
    check_form<T, P>(Form::bank_blocked, Config::designed, padded,
                     random_masks(pieces_of(static_cast<std::size_t>(padded), L), 6, seed + 1), t);
    check_form<T, P>(Form::bank_contig, Config::designed, bank,
                     random_masks(pieces_of(static_cast<std::size_t>(bank), L), 6, seed + 2), t);
  }
}

template <class T>
void check_set(Set set, const char* section) {
  Tally t;
  check_ports<T, 1>(set, t);
  check_ports<T, 2>(set, t);
  check_ports<T, 3>(set, t);
  check_ports<T, 4>(set, t);
  const auto per_port = [](const long (&c)[5]) {
    return std::to_string(c[1]) + "/" + std::to_string(c[2]) + "/" + std::to_string(c[3]) + "/" +
           std::to_string(c[4]);
  };
  INFO((sizeof(T) == 8 ? "double" : "float")
       << ", " << section << ": " << t.runs << " (mode partition, port partition) runs, " << t.checks
       << " checks; " << t.differences << " differ in value, " << t.sign_only << " only in a zero's sign"
       << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << "; the reference took "
       << t.precomputed << " precomputed free passes (" << t.stale_dv << " with a stale dv), " << t.whole_free
       << " whole free passes, " << t.whole_apply << " whole applies (of them, only by the test in T, "
       << "with one/two/three/four ports: free " << per_port(t.whole_free_T) << ", apply "
       << per_port(t.whole_apply_T) << "), " << t.negative_end
       << " end flows of -0 on the run path; on the lanes that flush to -0, " << t.flushed_end_run
       << " end flows of -0 on the run path and " << t.flushed_end_bank << " per bank, " << t.flushed_next
       << " next free sums of -0, " << t.flushed_free << " free flows of -0, " << t.flushed_padded
       << " padded free flows of beta made +0");
  CHECK(t.checks > 0);
  CHECK(t.differences == 0);
  CHECK(t.sign_only == 0);
  // Coverage, so that a loop or a scenario that ran nothing cannot pass, per form and configuration.
  // A rig run with every mode partition runs 4 of them with every port partition and 124 with one, a
  // rig run with some 2 and 6; and every rig the partitions with empty ranges, 3 with every port
  // partition and 2 with the whole range. Summed over one to four ports (1, 2, 4 and 8 port
  // partitions: 15), a rig of every port count runs 4 x 15 + 124 x 4 + 3 x 15 + 2 x 4 with every mode
  // partition and 5 x 15 + 8 x 4 with some. every: 6 rigs with every mode partition (the designed
  // modes and the constructed lanes of -0, on 3 forms), and 2 of one to three ports (the same two on
  // the layout whose rows are wider: 4 x 7 + 124 x 3 + 3 x 7 + 2 x 3), and, with some, 9 of every
  // port count (the constructed lanes on 8 whole chunks, the end lanes that flush to -0 on 6 rigs), 2
  // of one to three ports (the next lanes: 5 x 7 + 8 x 3) and 6 of two to four (the free lanes with a
  // known effort: 5 x 14 + 8 x 3); random: 3 rigs with some.
  if (set == Set::every)
    CHECK(t.runs == (4L * 15 + 124 * 4 + 3 * 15 + 2 * 4) * 6 + (4L * 7 + 124 * 3 + 3 * 7 + 2 * 3) * 2 +
                        (5L * 15 + 8 * 4) * 9 + (5L * 7 + 8 * 3) * 2 + (5L * 14 + 8 * 3) * 6);
  if (set == Set::random) CHECK(t.runs == (5L * 15 + 8 * 4) * 3);
  CHECK(t.precomputed > 0);
  CHECK(t.stale_dv > 0);
  CHECK(t.whole_free > 0);
  CHECK(t.whole_apply > 0);
  // The whole passes only the test in T takes (steps 23-28: efforts finite as doubles, infinite in
  // float), with every port count they reach: in float the free pass's with two to four ports (a known
  // effort) and the apply's with one to four (beta's effort reaches every port count); in double none.
  for (int p = 1; p <= 4; ++p) {
    const bool in_float = sizeof(T) == 4;
    CHECK((in_float && p >= 2 ? t.whole_free_T[p] > 0 : t.whole_free_T[p] == 0));
    CHECK((in_float ? t.whole_apply_T[p] > 0 : t.whole_apply_T[p] == 0));
  }
  // The run path's end flows of -0 (the segment with no padding) exist where the multiply-add fuses,
  // and only there (the constructed lanes: test_mode_ranges.cpp's RangeValues).
  if (set == Set::every) CHECK((bdsm::kFastFma<T> ? t.negative_end > 0 : t.negative_end == 0));
  // The lanes that flush to -0 give the reference -0 on every path the units' sums reach, under
  // flush-to-zero on every target, fused or not (Tally), and none with IEEE subnormals.
  if (set == Set::every) {
    const bool flush = bdsm::DenormalGuard::active();
    for (const long count :
         {t.flushed_end_run, t.flushed_end_bank, t.flushed_next, t.flushed_free, t.flushed_padded})
      CHECK((flush ? count > 0 : count == 0));
  }
}

}  // namespace

// Claim: a string's step made of the units (a layout segment's, or a string bank's per bank) leaves
// every value the whole step leaves, bit for bit, in every partition of a short string, in a layout
// whose rows are as wide as the string's ports and in one whose rows are wider, and the scenarios take
// every decision a pass makes (the whole-segment bodies that only the test of the efforts in T takes
// included) and give values of -0 on every path the units' sums reach: on the constructed lanes where
// the multiply-add fuses, on the lanes that flush to -0 under flush-to-zero on every target. Method:
// check_set's every set (the file's comment): a rig stepped whole, then a rig per partition stepped by
// the units, their whole states compared after every pass (the neighbours' included), and the
// reference's decisions and values of -0 counted. Bit for bit: no tolerance.
TEST_CASE("a string's step in units gives the whole step's bits in every partition of a short string",
          "[ranges][layout][bank]") {
  INFO("backend " << bdsm::simd::to_string(bdsm::simd::kBackend));
#if defined(BDSM_TEST_SIMD_EXPECT_AVX2)
  // test_string_ranges_avx2: the units at AVX2's widths (four doubles, eight floats).
  STATIC_REQUIRE(bdsm::simd::kBackend == bdsm::simd::Backend::avx2);
#endif
  SECTION("IEEE subnormals") {
    check_set<double>(Set::every, "IEEE subnormals");
    check_set<float>(Set::every, "IEEE subnormals");
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_set<double>(Set::every, "flush-to-zero");
    check_set<float>(Set::every, "flush-to-zero");
  }
}

// Claim: the same on long strings (37 chunks), whose partitions are too many to run them all. Method:
// check_set's random set, on the designed modes: the whole range and one range per chunk with every
// port partition, 6 random partitions with one in turn. Bit for bit: no tolerance.
TEST_CASE("a string's step in units gives the whole step's bits in random partitions of long strings",
          "[ranges][layout][bank]") {
  INFO("backend " << bdsm::simd::to_string(bdsm::simd::kBackend));
  SECTION("IEEE subnormals") {
    check_set<double>(Set::random, "IEEE subnormals");
    check_set<float>(Set::random, "IEEE subnormals");
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_set<double>(Set::random, "flush-to-zero");
    check_set<float>(Set::random, "flush-to-zero");
  }
}

namespace {

/// M23's witness on the constructed lanes of -0, one step with both effort kinds (the scenario's first):
/// the run's end flows, summed over the padded segment, are +0 on every port, while the same string
/// stepped per bank, its sums over its own modes (what a port-range unit that skipped the padding would
/// sum), gives -0 wherever the multiply-add fuses (+0 unfused: each of these products rounds to a zero on
/// its own, and no lane of -0 forms, with IEEE subnormals or under flush-to-zero). The units' end flows
/// equal the run's in every partition (the cases above), so a unit that skipped the padding differs.
template <class T, int P>
void check_padding_witness(long& sums, long& shown) {
  const int n = 8 * Rig<T, P>::kL - 3;
  const Step st = scenario(Config::negative_zeros)[0];
  Rig<T, P> run(Form::layout, Config::negative_zeros, n);
  Rig<T, P> bank(Form::bank_blocked, Config::negative_zeros, n);
  for (Rig<T, P>* r : {&run, &bank}) {
    r->before(st);
    r->whole_free(st);
    r->whole_apply(st);
  }
  for (int a = 0; a < P; ++a) {
    const double padded = run.split().bank().flow_end(a);
    const double own = bank.split().bank().flow_end(a);
    INFO((sizeof(T) == 8 ? "double" : "float")
         << " P=" << P << " port " << a << ": padded " << padded << (std::signbit(padded) ? " (-)" : "")
         << ", own modes " << own << (std::signbit(own) ? " (-)" : ""));
    CHECK((padded == 0.0 && !std::signbit(padded)));
    CHECK((own == 0.0 && std::signbit(own) == bdsm::kFastFma<T>));
    ++sums;
    if (std::signbit(own) && !std::signbit(padded)) ++shown;
  }
}

/// M23's witness on the lanes that flush-to-zero forms, fused or not, in both halves (the apply's
/// port-range units, the free pass's), on the padded segment against the same string per bank:
///   - the end flows (Config::flushed_lanes), one step with no effort: under flush-to-zero the run's,
///     over the padded segment, are +0 on every port and the per-bank ones, over the own modes, -0;
///   - the free flow of beta (Config::flushed_known; two to four ports), the free pass with a known
///     effort: under flush-to-zero the run's is +0 (beta's flow_now -0 plus the padded sum, +0) and
///     the per-bank one -0 (plus the own modes' sum, -0).
/// The cases above compare the units with the run in every partition, so they catch a port-range unit
/// that skipped the padding, in the apply and in the free pass, on every target under flush-to-zero.
/// With IEEE subnormals each pair is the same nonzero value. With one port there is no known effort
/// (no interior port), and a free port-range unit that skipped the padding gives the run's bits: an
/// inert slot adds +0 x -0 to the free sums without one.
template <class T, int P>
void check_flushed_witness(bool flush, long& sums, long& shown) {
  const int n = 8 * Rig<T, P>::kL - 3;
  // Each pair: flushing, the padded value +0 and the own modes' -0; else the same nonzero value.
  const auto judge = [&](const char* what, int a, double padded, double own) {
    INFO((sizeof(T) == 8 ? "double" : "float")
         << " P=" << P << " " << what << " of port " << a << (flush ? " flushing" : " IEEE") << ": padded "
         << padded << (std::signbit(padded) ? " (-)" : "") << ", own modes " << own
         << (std::signbit(own) ? " (-)" : ""));
    if (flush) {
      CHECK((padded == 0.0 && !std::signbit(padded)));
      CHECK(negative_zero(own));
    } else {
      CHECK((padded != 0.0 && same_bits(padded, own)));
    }
    ++sums;
    if (negative_zero(own) && padded == 0.0 && !std::signbit(padded)) ++shown;
  };
  {  // The end flows.
    Rig<T, P> run(Form::layout, Config::flushed_lanes, n);
    Rig<T, P> bank(Form::bank_blocked, Config::flushed_lanes, n);
    for (Rig<T, P>* r : {&run, &bank}) {
      r->whole_free(Step{});
      r->whole_apply(Step{});
    }
    for (int a = 0; a < P; ++a)
      judge("end flow", a, run.split().bank().flow_end(a), bank.split().bank().flow_end(a));
  }
  if constexpr (P >= 2) {  // The free flow of beta, with a known effort.
    const Step st = scenario(Config::flushed_known)[0];
    Rig<T, P> run(Form::layout, Config::flushed_known, n);
    Rig<T, P> bank(Form::bank_blocked, Config::flushed_known, n);
    for (Rig<T, P>* r : {&run, &bank}) r->whole_free(st);
    judge("free flow", P - 1, run.split().bank().flow_free(P - 1), bank.split().bank().flow_free(P - 1));
  }
}

template <class T>
void check_flushed_witness_all() {
  const bool flush = bdsm::DenormalGuard::active();
  long sums = 0;
  long shown = 0;
  check_flushed_witness<T, 1>(flush, sums, shown);
  check_flushed_witness<T, 2>(flush, sums, shown);
  check_flushed_witness<T, 3>(flush, sums, shown);
  check_flushed_witness<T, 4>(flush, sums, shown);
  INFO((sizeof(T) == 8 ? "double" : "float")
       << (flush ? ", flushing: " : ", IEEE subnormals: ") << sums << " end flows and free flows, " << shown
       << " of them +0 padded and -0 on the own modes");
  // The end flows of every port (1 + 2 + 3 + 4) and beta's free flow (two to four ports).
  CHECK(sums == 13);
  CHECK(shown == (flush ? 13 : 0));
}

template <class T>
void check_padding_witness_all() {
  long sums = 0;
  long shown = 0;
  check_padding_witness<T, 1>(sums, shown);
  check_padding_witness<T, 2>(sums, shown);
  check_padding_witness<T, 3>(sums, shown);
  check_padding_witness<T, 4>(sums, shown);
  INFO((sizeof(T) == 8 ? "double" : "float")
       << ": " << sums << " end flows of +0 padded, " << shown << " of them -0 on the own modes");
  CHECK(sums == 10);
  CHECK(shown == (bdsm::kFastFma<T> ? 10 : 0));
}

}  // namespace

// Claim: on the constructed lanes the run path's padded sums differ from the own modes' in a zero's
// sign, so the cases above, which compare the units with the run, would catch a port-range unit that
// skipped the padding (the P3 plan's M23): where the multiply-add fuses on the constructed lanes of
// -0, and under flush-to-zero on every target on the lanes that flush to -0, in the apply (the end
// flows) and in the free pass (beta's free flow with a known effort). Method: check_padding_witness
// and check_flushed_witness step the same string whole on the run path and per bank and compare the
// two. Bit for bit: no tolerance.
TEST_CASE(
    "a split segment's port-range units must sum its padding: constructed lanes of -0 show the inert "
    "slots' +0",
    "[ranges][layout][padding]") {
  INFO("backend " << bdsm::simd::to_string(bdsm::simd::kBackend) << "; fast FMA: float "
                  << bdsm::kFastFma<float> << ", double " << bdsm::kFastFma<double>);
  SECTION("IEEE subnormals") {
    check_padding_witness_all<double>();
    check_padding_witness_all<float>();
    check_flushed_witness_all<double>();
    check_flushed_witness_all<float>();
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_padding_witness_all<double>();
    check_padding_witness_all<float>();
    check_flushed_witness_all<double>();
    check_flushed_witness_all<float>();
  }
}
