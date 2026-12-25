// -- Tests / treble gate: how long a treble string rings on the full board, and at what pitch ---------------
// OBJECT:    the treble gate of ADR-0004 (its question 6): one string on its place of the full board, and for
//            its first three partials the pitch and the loss to the board that the engine gives them, against
//            those of the continuous equations.
// INVARIANT: the comparison solves the string's and the board's equations as they stand, at complex
//            frequencies, with every mode the board has; the engine's side is read from the motion of the
//            string while it rings. Both have the string's own frequencies, losses and mass from
//            string_modes.hpp: whether those are right is not asked here.
// ENFORCED:  by construction (the tolerances are ADR-0004's; what is measured is written beside them).
// SEE:       ADR-0004 4.2, 4.6 and its questions 5, 6, 9 and 10; bdsm/assemblies/full_board.hpp (the board);
//            bdsm/resonators/cb_string.hpp (the string); test_full_board.cpp (the board alone);
//            tools/bdsmtools/fem/board_table.py (the tables that BDSM_BOARD_TABLE names).
//
// Why it matters. A treble note dies away mostly by what its strings lose to the board, and how much that is
// depends on everything between them: the level of the board's modes at the string's frequency, the string's
// own coupling to its end, the modes above the sample rate's reach. An error in any of them is a factor on
// the decay time that nobody would notice as an error, only as a duller or a more metallic piano. Here the
// whole chain is one number for each partial, and the right number is known.
//
// The right number
// ----------------
// The string's end stands on the bridge and moves with it, y = (y_v, y_h): along the board's normal, and
// across the strings. Seen from the string's modes with both ends held, q_n in either direction, that motion
// is a force (the Craig-Bampton string of cb_string.hpp, in continuous time):
//
//   m (q_n'' + 2 sigma_n q_n' + (omega_n^2 + sigma_n^2) q_n) = -M_n y''
//
// and the string pushes the bridge with -(K_bb y + M_bb y'' + sum_n M_n q_n''). With everything moving as
// exp(s t), s a complex number, the push is -D(s) y with
//
//   D(s) = K_bb + s^2 M_bb - s^4 sum_n M_n^2 / (m ((s + sigma_n)^2 + omega_n^2)),
//
// the same in both directions, and the board answers a push f with y = H(s) f,
//
//   H_ab(s) = sum_m w_am w_bm / (m_m (s^2 + 2 sigma_m s + omega_m^2)) + C_ab,
//
// omega_m a mode's frequency without its loss, as the tables have it, and C the give of any modes that are
// known only by it. A free vibration is an s at which f = -D H f has a solution f other than zero:
//
//   det(H(s) + 1 / D(s)) = 0,
//
// and close to each partial of the string there are two, one for each direction in which the board lets the
// string's end move more or less easily: s = -(decay rate) + i (angular frequency). Newton's method finds
// them from the estimate for a weakly coupled string: its own partial, s = -sigma_k + i omega_k, less T/L
// times an eigenvalue of the board's mobility i omega H(i omega).
//
// What the engine does
// --------------------
// One partial of the engine's string is read from two runs, one pushed along the board's normal and one
// across. After a while only the string's own vibrations are left (the board's modes near the partial die
// away many times faster), so near the partial's frequency the string's motion z = (z_v, z_h) is a sum of
// the two vibrations, whatever pushed it, and it moves on by one and the same matrix:
//
//   z(t + tau) = A z(t),    A's eigenvalues exp(s tau).
//
// z is taken out of the string's k-th mode by a window of 50 ms: a filter 80 Hz to either side of the
// partial. A filter multiplies each vibration by a number of its own and changes neither its frequency nor
// its decay, so nothing has to be corrected afterwards. A comes from both runs at many times by least
// squares. There is no noise but rounding.
//
// Nearly half of the piano's keys step their strings several times a sample, for the hammer's sake, while the
// strings' ends still move with the bridge once a sample (cluster_substep.hpp). Both ways are held against
// the same numbers here. The engine's strings also have the piano's added partial (cb_string.hpp), which the
// equations above do not have: it lies above all that is judged and dies within 2 ms, and that it changes
// neither a loss nor a pitch is part of what the gate shows. The level of the string's end (bridge_end_level)
// goes by the bridge's rate in both: the error it takes back comes from the end's motion being known once a
// sample, and at K times the rate it would be all but 1 and leave a loss that is 6% short at 6.6 kHz and 23%
// at 13.5 kHz (at 48 kHz).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "test_util.hpp"

namespace {

using bdsm::Status;
using bdsmtest::Known;
using Complex = std::complex<double>;
constexpr double kPi = bdsmtest::kPi;
constexpr int kPartials = 3;                              ///< of each string
constexpr std::array<int, 5> kKeys{72, 78, 84, 96, 108};  ///< C5, F#5, C6, C7, C8

/// One of the two free vibrations at a partial: its pole, and how much of the string's motion is along the
/// board's normal (0 to 1).
struct Vibration {
  Complex s;
  double vertical = 0.0;
};
using Pair = std::array<Vibration, 2>;

/// The two vibrations whose string ends push the board as f with M f = 0, or that move on by M f = lambda f:
/// the share of the first entry in the null vector of the 2 x 2 matrix ((a, b), (c, d)).
double share_of_null_vector(Complex a, Complex b, Complex c, Complex d) {
  // Either row gives it, at right angles to itself; the larger one gives it better.
  const bool first = std::norm(a) + std::norm(b) > std::norm(c) + std::norm(d);
  const double v = first ? std::norm(b) : std::norm(d), h = first ? std::norm(a) : std::norm(c);
  return v / (v + h);
}

/// The eigenvalues of ((a, b), (c, d)).
std::array<Complex, 2> eigenvalues(Complex a, Complex b, Complex c, Complex d) {
  const Complex half = 0.5 * (a + d), root = std::sqrt(0.25 * (a - d) * (a - d) + b * c);
  return {half + root, half - root};
}

// ===========================================================================================================
// The continuous equations
// ===========================================================================================================

/// A string on one place of a board, in continuous time (the overview's D and H).
class Continuous {
 public:
  Continuous(const Known& board, std::size_t place, const bdsm::StringPhysics& p, int modes)
      : board_(board), row_{place, board.strings() + place}, p_(p) {
    const double mu = bdsm::string_mu(p);
    m_ = 0.5 * mu * p.length_m;
    mbb_ = mu * p.length_m / 3.0;
    kbb_ = p.tension_n / p.length_m;
    for (int n = 1; n <= modes; ++n) {
      omega_.push_back(2.0 * kPi * bdsm::string_mode_freq(p, n));
      sigma_.push_back(bdsm::string_mode_decay(p, n));
      coupling_.push_back((n % 2 == 1 ? 1.0 : -1.0) * mu * p.length_m / (n * kPi));
    }
  }

  /// The two vibrations near partial k.
  [[nodiscard]] Pair vibrations(int k) const {
    const auto i = static_cast<std::size_t>(k - 1);
    const Complex own(-sigma_[i], omega_[i]), at(0.0, omega_[i]);
    const auto h = give(at);
    const auto y = eigenvalues(at * h[0], at * h[1], at * h[1], at * h[2]);
    Pair out;
    for (std::size_t j = 0; j < 2; ++j) {
      Complex s = own - kbb_ * y[j];
      for (int turn = 0; turn < 60; ++turn) {
        const double step = 1e-3 * (1.0 + std::fabs(s.real()));
        const Complex slope = (determinant(s + step) - determinant(s - step)) / (2.0 * step);
        const Complex by = determinant(s) / slope;
        s -= by;
        if (std::abs(by) < 1e-13 * std::abs(s)) break;
      }
      const auto g = give(s);
      const Complex one = 1.0 / push(s);
      out[j] = {s, share_of_null_vector(g[0] + one, g[1], g[1], g[2] + one)};
    }
    return out;
  }

 private:
  /// D(s).
  [[nodiscard]] Complex push(Complex s) const {
    Complex sum = 0.0;
    for (std::size_t n = 0; n < omega_.size(); ++n)
      sum += coupling_[n] * coupling_[n] / (m_ * ((s + sigma_[n]) * (s + sigma_[n]) + omega_[n] * omega_[n]));
    return kbb_ + s * s * mbb_ - s * s * s * s * sum;
  }
  /// H(s): along the normal, between the two, across.
  [[nodiscard]] std::array<Complex, 3> give(Complex s) const {
    std::array<Complex, 3> h{};
    if (!board_.beyond.empty()) {
      const auto more = [&](std::size_t a, std::size_t b) {
        return board_.beyond[row_[a] * board_.ports() + row_[b]];
      };
      h = {more(0, 0), more(0, 1), more(1, 1)};
    }
    for (std::size_t n = 0; n < board_.freq_hz.size(); ++n) {
      const double w = 2.0 * kPi * board_.freq_hz[n];
      const Complex mode = 1.0 / (board_.mass_kg[n] * (s * (s + 2.0 * board_.decay_per_s[n]) + w * w));
      const double v = board_.weight[row_[0]][n], a = board_.weight[row_[1]][n];
      h[0] += v * v * mode;
      h[1] += v * a * mode;
      h[2] += a * a * mode;
    }
    return h;
  }
  /// det(H + 1 / D).
  [[nodiscard]] Complex determinant(Complex s) const {
    const auto h = give(s);
    const Complex one = 1.0 / push(s);
    return (h[0] + one) * (h[2] + one) - h[1] * h[1];
  }

  const Known& board_;
  std::size_t row_[2];  ///< the place's rows in the board: along the normal, across
  bdsm::StringPhysics p_;
  double m_ = 0.0, mbb_ = 0.0, kbb_ = 0.0;
  std::vector<double> omega_, sigma_, coupling_;
};

// ===========================================================================================================
// The engine's string on the engine's board
// ===========================================================================================================

/// The full board that the engine makes of a table at one sample rate, with every place it has.
struct Board {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::FullBoard full;
  Board(std::vector<std::byte> bytes, double fs, double level_to_hz) : file(std::move(bytes)) {
    REQUIRE(table.open(file) == Status::ok);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(table, fs));
    REQUIRE(full.init(*arena, table, fs, level_to_hz) == Status::ok);
  }
};

/// One string in both directions on one place of a board, stepped by the engine: with the bridge (substeps
/// 0), or so many times a sample. The bank is the whole board's, all of its modes and all of its spring, but
/// with the two ports of this place alone: a port that nobody pushes and nobody reads changes nothing.
class Engine {
 public:
  Engine(const bdsm::BoardDescription& board, int place, const bdsm::StringPhysics& p, double fs,
         int substeps) {
    bdsm::BoardDescription d = board;
    const auto n = static_cast<std::size_t>(d.modes), at_place = static_cast<std::size_t>(place) * n;
    d.segments = 1;
    d.note_segment = {};
    d.w_vertical = board.w_vertical.subspan(at_place, n);
    d.w_horizontal = board.w_horizontal.subspan(at_place, n);
    arenas_.push_back(std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d)));
    REQUIRE(bridge_.init(*arenas_.back(), d, fs) == Status::ok);
    const double at[1] = {0.12};  // where it is pushed: no node of the first three partials
    const int modes = bdsm::string_bank_modes(p, fs);  // with the added partial, as a piano's string
    const double fs_string = substeps > 0 ? substeps * fs : fs;
    for (bdsm::CBString<double>& s : string_) {
      arenas_.push_back(std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, 1)));
      REQUIRE(s.init(*arenas_.back(), modes, 1, fs_string) == Status::ok);
      REQUIRE(bdsm::configure_cb_string(s, p, at, fs) == Status::ok);  // its end at the bridge's rate
    }
    bdsm::Cluster<double>::Capacity c;
    c.banks = 1;
    c.strings = 2;
    c.ports = c.junctions = c.contacts = c.terms = 0;
    c.host_ports = 2;
    c.substep_groups = substeps > 0 ? 1 : 0;
    cluster_ = std::make_unique<bdsmtest::OwnedCluster<double>>(c, fs);
    bdsm::Cluster<double>& host = cluster_->cluster;
    REQUIRE(host.add_bank(&bridge_.board()) == 0);
    int v = -1, h = -1;
    if (substeps > 0) {  // the strings in small steps, their end on the bridge at the host's rate
      c.banks = c.host_ports = c.substep_groups = 0;
      fast_ = std::make_unique<bdsmtest::OwnedCluster<double>>(c, fs_string);
      arenas_.push_back(
          std::make_unique<bdsm::HeapArena>(bdsm::SubstepGroup<double>::required_bytes(2 * modes, substeps)));
      REQUIRE(group_.init(*arenas_.back(), &fast_->cluster, substeps, 2 * modes) == Status::ok);
      const int g = host.add_substep_group(&group_);
      v = fast_->cluster.add_string(&string_[0]);
      h = fast_->cluster.add_string(&string_[1]);
      REQUIRE(host.add_substep_string(g, v, 0, bridge_.vertical_port(0), 1.0) >= 0);
      REQUIRE(host.add_substep_string(g, h, 0, bridge_.horizontal_port(0), 1.0) >= 0);
    } else {
      REQUIRE(bridge_.attach(host, 0, 0, &string_[0], &string_[1], v, h));
    }
    REQUIRE((v == 0 && h == 1));
    REQUIRE(host.prepare() == Status::ok);
  }

  /// Push the string for one sample in a direction (0 along the board's normal, 1 across) and let it ring for
  /// `samples` samples: (q, v) of the first partials' modes in both directions, sample by sample.
  [[nodiscard]] std::vector<std::array<Complex, 2 * kPartials>> ring(int direction, int samples) {
    std::vector<std::array<Complex, 2 * kPartials>> out(static_cast<std::size_t>(samples));
    (fast_ ? fast_ : cluster_)->cluster.external_string_effort(direction, 0, 1.0);
    for (auto& at : out) {
      cluster_->cluster.step();
      for (std::size_t d = 0; d < 2; ++d)
        for (std::size_t k = 0; k < kPartials; ++k) {
          const bdsm::ModalBank<double>& bank = string_[d].bank();
          const int n = static_cast<int>(k);
          if (n < bank.modes()) at[d * kPartials + k] = {bank.position(n), bank.velocity(n)};
        }
    }
    return out;
  }

 private:
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas_;
  bdsm::TwoAxisBridge<double> bridge_;
  bdsm::CBString<double> string_[2];
  bdsm::SubstepGroup<double> group_;  ///< a string in small steps
  std::unique_ptr<bdsmtest::OwnedCluster<double>> cluster_,
      fast_;  ///< the bridge's cluster; the small steps'
};

/// The two vibrations near `near` (a partial's pole, to a few Hz) in a string that has been pushed in either
/// direction, from its k-th mode's motion (the overview, "What the engine does").
Pair measured(const std::array<std::vector<std::array<Complex, 2 * kPartials>>, 2>& ring, int k, Complex near,
              double board_loss, double fs) {
  const double T = 1.0 / fs;
  // The window: 50 ms, four cosines, side lobes 92 dB down (Blackman and Harris).
  const auto width = static_cast<std::size_t>(0.050 * fs), hop = static_cast<std::size_t>(0.005 * fs);
  std::vector<double> window(width);
  for (std::size_t i = 0; i < width; ++i) {
    const double x = 2.0 * kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(width);
    window[i] = 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x);
  }
  // Until the board's modes near the partial have fallen by exp(-16), a ten-millionth; then 0.2 s.
  const auto start = static_cast<std::size_t>(16.0 / board_loss * fs);
  constexpr std::size_t kTimes = 41;
  const std::size_t length = width + (kTimes - 1) * hop;
  REQUIRE(ring[0].size() >= start + length);
  // v - conj(r) q holds none of the vibration at the opposite frequency; r = v / q as the engine steps it.
  const Complex turn = std::exp(near * T), r = 2.0 * fs * (turn - 1.0) / (turn + 1.0);
  std::vector<Complex> back(length);  // turns the partial's frequency back to 0
  for (std::size_t i = 0; i < length; ++i)
    back[i] = std::polar(1.0, -std::fmod(near.imag() * static_cast<double>(start + i) * T, 2.0 * kPi));
  std::vector<std::array<Complex, 4>> z(kTimes);  // [time]: (normal, across) of run 1, then of run 2
  std::vector<Complex> slow(length);
  for (std::size_t run = 0; run < 2; ++run)
    for (std::size_t d = 0; d < 2; ++d) {
      const std::size_t mode = d * kPartials + static_cast<std::size_t>(k - 1);
      for (std::size_t i = 0; i < length; ++i) {
        const Complex qv = ring[run][start + i][mode];
        slow[i] = (qv.imag() - std::conj(r) * qv.real()) * back[i];
      }
      for (std::size_t t = 0; t < kTimes; ++t) {
        Complex sum = 0.0;
        for (std::size_t i = 0; i < width; ++i) sum += window[i] * slow[t * hop + i];
        z[t][2 * run + d] = sum;
      }
    }
  // A = (sum of z(t + tau) z(t)^H) (sum of z(t) z(t)^H)^-1 over both runs and all times.
  Complex g[4] = {}, n[4] = {};
  for (std::size_t j = 0; j + 1 < z.size(); ++j)
    for (std::size_t run = 0; run < 2; ++run)
      for (std::size_t a = 0; a < 2; ++a)
        for (std::size_t b = 0; b < 2; ++b) {
          g[2 * a + b] += z[j + 1][2 * run + a] * std::conj(z[j][2 * run + b]);
          n[2 * a + b] += z[j][2 * run + a] * std::conj(z[j][2 * run + b]);
        }
  const Complex det = n[0] * n[3] - n[1] * n[2];
  const Complex inv[4] = {n[3] / det, -n[1] / det, -n[2] / det, n[0] / det};
  Complex A[4] = {};
  for (std::size_t a = 0; a < 2; ++a)
    for (std::size_t b = 0; b < 2; ++b) A[2 * a + b] = g[2 * a] * inv[b] + g[2 * a + 1] * inv[2 + b];
  const auto value = eigenvalues(A[0], A[1], A[2], A[3]);
  Pair out;
  for (std::size_t j = 0; j < 2; ++j)
    out[j] = {std::log(value[j]) * fs / static_cast<double>(hop) + Complex(0.0, near.imag()),
              share_of_null_vector(A[0] - value[j], A[1], A[2], A[3] - value[j])};
  return out;
}

// ===========================================================================================================
// The gate
// ===========================================================================================================

/// What the gate found over some strings and partials.
struct Verdict {
  int vertical = 0, across = 0, other = 0, failed = 0;
  double least = 1e9, most = 0.0, cents = 0.0;  ///< board loss over the right one, and pitch error: vertical
  double turned = 0.0;                          ///< largest error of a vibration's share along the normal
  std::string lines;                            ///< a line for each vibration
};

/// Put one string on a place of the engine's board and compare its partials below 16 kHz with the continuous
/// equations' on that place of the board as it is, `truth`.
/// ADR-0004's tolerances: a vibration mostly along the normal (at least 0.7 of it) that takes at least 0.1 s
/// for 60 dB loses the right amount to the board within 5% and is at the right pitch within 0.1 cent; one
/// mostly across (at most 0.3; 0.15 s) has a decay time between 0.75 and 1.3 of the right one. The others are
/// written down only. Every one moves in the right direction: its share along the normal is right within
/// 0.05.
void gate(const Known& truth, std::size_t true_place, const bdsm::BoardDescription& board, int place,
          int note, double fs, int substeps, Verdict& out) {
  const bdsm::StringPhysics p = bdsm::default_piano_key(note, fs).strings[0];
  const int modes = bdsm::string_mode_count(p, fs);
  const Continuous right(truth, true_place, p, modes);
  std::array<std::vector<std::array<Complex, 2 * kPartials>>, 2> ring;
  // Long enough for the first partial, whose neighbours on the board take the longest to die away.
  const double slowest = 0.02 * kPi * bdsm::string_mode_freq(p, 1);
  const auto samples = static_cast<int>((16.0 / slowest + 0.26) * fs);
  for (int d = 0; d < 2; ++d)
    ring[static_cast<std::size_t>(d)] = Engine(board, place, p, fs, substeps).ring(d, samples);
  for (int k = 1; k <= std::min(modes, kPartials); ++k) {
    const double own = bdsm::string_mode_decay(p, k), f = bdsm::string_mode_freq(p, k);
    const Pair want = right.vibrations(k);
    Pair got = measured(ring, k, 0.5 * (want[0].s + want[1].s), 0.02 * kPi * f, fs);
    // Which is which: the assignment with the smaller distances.
    if (std::abs(got[0].s - want[0].s) + std::abs(got[1].s - want[1].s) >
        std::abs(got[1].s - want[0].s) + std::abs(got[0].s - want[1].s))
      std::swap(got[0], got[1]);
    for (std::size_t j = 0; j < 2; ++j) {
      const double loss = -want[j].s.real() - own, found = -got[j].s.real() - own, ratio = found / loss;
      const double cents = bdsmtest::cents(got[j].s.imag(), want[j].s.imag());
      const double t60 = 3.0 * std::log(10.0) / -want[j].s.real();
      const double longer = want[j].s.real() / got[j].s.real();
      const double turned = std::fabs(got[j].vertical - want[j].vertical);
      out.turned = std::fmax(out.turned, turned);
      const char* kind = "not judged";
      bool ok = turned <= 0.05;
      if (want[j].vertical >= 0.7 && t60 >= 0.1) {
        kind = "normal";
        ok = ok && std::fabs(ratio - 1.0) <= 0.05 && std::fabs(cents) <= 0.1;
        ++out.vertical;
        out.least = std::fmin(out.least, ratio);
        out.most = std::fmax(out.most, ratio);
        out.cents = std::fmax(out.cents, std::fabs(cents));
      } else if (want[j].vertical <= 0.3 && t60 >= 0.15) {
        kind = "across";
        ok = ok && longer >= 0.75 && longer <= 1.3;
        ++out.across;
      } else {
        ++out.other;
      }
      out.failed += ok ? 0 : 1;
      char line[240];
      std::snprintf(
          line, sizeof line,
          "%6.0f Hz x %d, key %3d, partial %d at %8.2f Hz: %s (%.2f, engine %.2f), T60 %6.3f s, loss to "
          "the board %8.4f 1/s, engine / right %.4f, %+.4f cent%s\n",
          fs, substeps, note, k, want[j].s.imag() / (2.0 * kPi), kind, want[j].vertical, got[j].vertical, t60,
          loss, ratio, cents, ok ? "" : "  <-- outside");
      out.lines += line;
    }
  }
}

/// A made-up board with a place for every string of the keys, three each, 4 mm apart, the keys 14 mm. A mode
/// every 20 Hz or so up to 160 kHz, loss factor 0.02; along the bridge each is a wave in a direction of its
/// own, 5 cm long at 20 kHz and in proportion to 1 / sqrt(f), as on a thin plate. The sizes give a treble
/// string about the losses of a piano's; across the strings a third of them, partly in step with the others.
/// With top_hz the modes end there.
Known gate_board(unsigned seed, double top_hz = 160000.0) {
  std::mt19937_64 rng(seed);
  std::exponential_distribution<double> apart(1.0 / 20.0);
  std::uniform_real_distribution<double> angle(0.0, 2.0 * kPi);
  Known b;
  b.note.clear();
  b.unison.clear();
  std::vector<double> at;  // [m] along the bridge
  for (std::size_t key = 0; key < kKeys.size(); ++key)
    for (int i = 0; i < 3; ++i) {
      b.note.push_back(static_cast<std::uint8_t>(kKeys[key]));
      b.unison.push_back(static_cast<std::uint8_t>(i));
      at.push_back(0.014 * static_cast<double>(key) + 0.004 * i);
    }
  b.complete_to_hz = 43200.0;  // for 96 kHz; at lower rates the engine leaves the upper ones to the spring
  b.weight.assign(b.ports(), {});
  b.mic_accel.assign(1, {});
  b.mic_vel.assign(1, {});
  for (double f = 60.0; f < top_hz; f += apart(rng)) {
    b.freq_hz.push_back(f);
    b.decay_per_s.push_back(0.02 * kPi * f);
    b.mass_kg.push_back(1.0);
    const double k = 2.0 * kPi / 0.05 * std::sqrt(f / 20000.0);
    const double kv = k * std::cos(angle(rng)), pv = angle(rng), kh = k * std::cos(angle(rng)),
                 ph = angle(rng);
    for (std::size_t s = 0; s < at.size(); ++s) {
      const double v = 0.4 * std::cos(kv * at[s] + pv);
      b.weight[s].push_back(v);
      b.weight[at.size() + s].push_back(0.2 * v + 0.11 * std::cos(kh * at[s] + ph));
    }
    b.mic_accel[0].push_back(0.0);
    b.mic_vel[0].push_back(0.0);
  }
  return b;
}

/// The bytes of a file; empty if there is none.
std::vector<std::byte> read_file(const char* path) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::vector<std::byte> out(raw.size());
  std::transform(raw.begin(), raw.end(), out.begin(), [](char c) { return static_cast<std::byte>(c); });
  return out;
}

/// The board of a computed table as the place of its string s sees it: the table's modes there, and what the
/// others give at rest.
Known one_place(const bdsm::ModeTable& t, std::size_t s) {
  const bdsm::TableArray f = t.find("mode.freq_hz"), d = t.find("mode.decay_per_s"),
                         m = t.find("mode.mass_kg");
  const bdsm::TableArray w = t.find("port.weight"), c = t.find("port.compliance");
  const std::size_t strings = t.find("string.note").rows, row[2] = {s, strings + s};
  Known b;
  b.note = {t.find("string.note").byte(s)};
  b.unison = {0};
  b.complete_to_hz = t.find("mode.complete_to_hz").number(0);
  b.weight.assign(2, {});
  b.mic_accel.assign(1, std::vector<double>(f.rows));
  b.mic_vel = b.mic_accel;
  for (std::size_t n = 0; n < f.rows; ++n) {
    b.freq_hz.push_back(f.number(n));
    b.decay_per_s.push_back(d.number(n));
    b.mass_kg.push_back(m.number(n));
    for (std::size_t p = 0; p < 2; ++p) b.weight[p].push_back(w.number(row[p], n));
  }
  const std::vector<double> held = b.compliance();
  b.beyond.resize(4);
  for (std::size_t p = 0; p < 2; ++p)
    for (std::size_t q = 0; q < 2; ++q) b.beyond[2 * p + q] = c.number(row[p], row[q]) - held[2 * p + q];
  return b;
}

}  // namespace

// Claim: on the full board every string of the treble rings as long and at the pitch that the continuous
// equations give it, at 44.1, 48 and 96 kHz, whether it is stepped with the bridge or four times as often.
// Method: made-up boards whose modes are all known, up to 160 kHz, with 15 places as close together as a
// piano's, so that the spring has directions that it must leave out (full_board.hpp, step 3); the engine gets
// the modes below 43.2 kHz and the give at rest of all (gate). With the modes above 16 kHz exact at rest the
// losses found are 1.000 to 1.005 of the right ones and the pitches right to 0.012 cent; with every mode at
// its level at resonance 1.000 to 1.010 and 0.030 cent (2026-12-24). The bounds are closer than the gate's.
TEST_CASE("treble gate: loss to the board and pitch, on made-up boards", "[treble_gate]") {
  struct Case {
    double fs;
    int substeps;
    unsigned board;
    double level_to_hz;
  };
  constexpr double kEvery = bdsm::FullBoard::kEveryMode, kStrings = bdsm::FullBoard::kStringsEndHz;
  const Case c =
      GENERATE(Case{44100.0, 0, 1, kStrings}, Case{48000.0, 0, 2, kStrings}, Case{48000.0, 0, 2, kEvery},
               Case{48000.0, 4, 2, kStrings}, Case{96000.0, 0, 1, kStrings});
  Verdict v;
  const Known truth = gate_board(c.board);
  const Board board(truth.table().file(), c.fs, c.level_to_hz);
  CHECK(board.full.report().refused > 0);
  for (std::size_t key = 0; key < kKeys.size(); ++key) {
    const std::size_t s = 3 * key + 1;  // the middle string
    gate(truth, s, board.full.description(), static_cast<int>(s), kKeys[key], c.fs, c.substeps, v);
  }
  INFO(v.lines << "loss " << v.least << " to " << v.most << " of the right one, pitch within " << v.cents
               << " cent, direction within " << v.turned);
  CHECK(v.failed == 0);
  CHECK(v.vertical >= 12);
  CHECK((v.least > 0.99 && v.most < 1.02));
  CHECK(v.cents < (c.level_to_hz == kStrings ? 0.018 : 0.045));
}

// Claim: the gate holds even where the spring can do nothing, and there it is the modes above the strings'
// last partial that decide. A mode at its level at resonance gives a little too much far below it, and only
// what the modes above the engine's reach give can be set off against that (full_board.hpp, step 3). Method:
// the same boards without any such modes, so that every direction is refused. With the modes above 16 kHz
// exact at rest the losses are 0.998 to 1.016 of the right ones and the pitches right to 0.059 cent at 48 kHz
// and 0.073 at 44.1; with every mode at its level at resonance the pitch is 0.11 to 0.12 cent off, and the
// gate says so.
TEST_CASE("treble gate: a board with nothing above the engine's reach", "[treble_gate]") {
  const double fs = GENERATE(44100.0, 48000.0);
  const double level_to_hz = GENERATE(bdsm::FullBoard::kStringsEndHz, bdsm::FullBoard::kEveryMode);
  Verdict v;
  const Known truth = gate_board(1, 0.4499 * fs);
  const Board board(truth.table().file(), fs, level_to_hz);
  CHECK(board.full.report().spring == 0);
  for (std::size_t key = 0; key < kKeys.size(); ++key) {
    const std::size_t s = 3 * key + 1;
    gate(truth, s, board.full.description(), static_cast<int>(s), kKeys[key], fs, 0, v);
  }
  INFO(v.lines << "loss " << v.least << " to " << v.most << " of the right one, pitch within " << v.cents
               << " cent, direction within " << v.turned);
  CHECK(v.vertical >= 12);
  CHECK((v.least > 0.99 && v.most < 1.025));
  if (level_to_hz == bdsm::FullBoard::kStringsEndHz) {
    CHECK(v.failed == 0);
    CHECK(v.cents < 0.08);
  } else {
    CHECK((v.failed > 0 && v.cents > 0.1));
  }
}

// The same on a computed table, by hand: BDSM_BOARD_TABLE=<file>.bdsmt test_treble_gate "[table]"; the modes
// above BDSM_LEVEL_TO_HZ are exact at rest (16000 if it is not set; inf for none). It prints every vibration.
// The engine's board has all 472 rows of the piano, and so the spring that is right for all of them together.
// The board above the table's last mode is known by its give alone, on both sides.
TEST_CASE("treble gate: on a computed table", "[.][treble_gate][table]") {
  const char* const path = std::getenv("BDSM_BOARD_TABLE");
  if (path == nullptr) SKIP("BDSM_BOARD_TABLE names no table");
  const std::vector<std::byte> file = read_file(path);
  const char* const level = std::getenv("BDSM_LEVEL_TO_HZ");
  const double level_to_hz = level != nullptr ? std::atof(level) : bdsm::FullBoard::kStringsEndHz;
  Verdict v;
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    const Board board(file, fs, level_to_hz);
    const bdsm::FullBoard::Report& r = board.full.report();
    std::printf("%.0f Hz: %d modes, %d for the spring, %d directions refused, off by %.1e at rest\n", fs,
                r.carried, r.spring, r.refused, r.static_error);
    const bdsm::TableArray note = board.table.find("string.note");
    for (const int key : kKeys) {
      const int s = board.full.string_of(key, 1);  // the middle one of three
      REQUIRE(note.byte(static_cast<std::size_t>(s)) == key);
      const Known truth = one_place(board.table, static_cast<std::size_t>(s));
      for (const int substeps : {0, 4}) gate(truth, 0, board.full.description(), s, key, fs, substeps, v);
    }
  }
  std::printf(
      "%s%s\n%d along the normal: loss %.4f to %.4f of the right one, pitch within %.4f cent; %d across; "
      "%d not judged; %d outside\n",
      v.lines.c_str(), path, v.vertical, v.least, v.most, v.cents, v.across, v.other, v.failed);
  CHECK(v.failed == 0);
}
