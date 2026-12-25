// FdnTail: the high-band FDN (ADR-0002 5.5, 5.7, 8.3 B21; tests 9.3 item 4).
//
// The hidden test "[fdn-measure]" prints the measured numbers behind the bounds below:
//   test_fdn_tail "[fdn-measure]"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kL = bdsm::fdn::kLines;

template <class T>
struct OwnedFdn {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::FdnTail<T>> fdn = std::make_unique<bdsm::FdnTail<T>>();
  OwnedFdn(const bdsm::FdnTailParams& p, double fs) {
    const int cap = bdsm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::FdnTail<T>::required_bytes(cap));
    REQUIRE(fdn->init(*arena, cap, fs) == bdsm::Status::ok);
    REQUIRE(fdn->configure(p) == bdsm::Status::ok);
  }
};

// Deterministic uniform noise in [-1, 1).
struct Noise {
  std::uint64_t s;
  double next() {
    s = s * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<double>(s >> 11) * 0x1.0p-52 - 1.0;
  }
};

// RBJ band-pass (0 dB peak), transposed direct form II, in double.
struct Bandpass {
  double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  Bandpass(double fc, double q, double fs) {
    const double w = 2 * kPi * fc / fs, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    b0 = alpha / a0;
    b2 = -alpha / a0;
    a1 = -2 * std::cos(w) / a0;
    a2 = (1 - alpha) / a0;
  }
  double operator()(double x) {
    const double y = b0 * x + z1;
    z1 = -a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

// Four identical band-passes in cascade: about -86 dB at fc / 2 with q = 8.
struct Bandpass4 {
  Bandpass s[4];
  Bandpass4(double fc, double q, double fs) : s{{fc, q, fs}, {fc, q, fs}, {fc, q, fs}, {fc, q, fs}} {}
  double operator()(double x) {
    for (Bandpass& b : s) x = b(x);
    return x;
  }
};

// The bridge's drive as the test driver builds it: u = sqrt(R) vbar per segment, then the
// fourth-order high-pass at f_N, the bridge's own HighBandDrive (the one high-pass on the
// path). R from ADR-0002 5.1 (the stand-in's 377 kg/s).
template <class T>
struct TestDriver {
  bdsm::HeapArena arena{bdsm::HighBandDrive<T>::required_bytes(bdsm::fdn::kMaxLines)};
  bdsm::HighBandDrive<T> hp;
  double sqrt_r = std::sqrt(377.0);
  Noise noise{12345};
  int lines = kL;
  TestDriver(double f_n, double fs, int line_count = kL) : lines(line_count) {
    REQUIRE(hp.init(arena, lines, f_n, fs) == bdsm::Status::ok);
  }
  // One frame from segment velocities [m/s]: u_hp (lines values).
  void frame(const double* vbar, T* u_hp) {
    double u[bdsm::fdn::kMaxLines];
    for (int i = 0; i < lines; ++i) u[i] = static_cast<double>(static_cast<T>(sqrt_r * vbar[i]));
    bdsm::FrameDriveSink<T> sink{u_hp, lines};
    hp.push(std::span<const double>(u, static_cast<std::size_t>(lines)), sink);
  }
  // Broadband segment velocities of rms about vrms.
  void noise_frame(double vrms, T* u_hp) {
    double v[bdsm::fdn::kMaxLines];
    for (int i = 0; i < lines; ++i) v[i] = vrms * std::sqrt(3.0) * noise.next();
    frame(v, u_hp);
  }
};

// Slope fit of 10 log10(e) against time between from_db and to_db below e[0] (e sampled
// every `hop` samples): the T60 it implies [s].
double t60_from_energy(const std::vector<double>& e, int hop, double fs, double from_db, double to_db) {
  if (e.empty()) return 0.0;
  const double e0 = e.front();
  double sx = 0, sy = 0, sxx = 0, sxy = 0;
  int n = 0;
  for (std::size_t k = 0; k < e.size(); ++k) {
    const double db = 10 * std::log10(e[k] / e0);
    if (db > from_db) continue;
    if (db < to_db) break;
    const double t = static_cast<double>(k) * hop / fs;
    sx += t;
    sy += db;
    sxx += t * t;
    sxy += t * db;
    ++n;
  }
  if (n < 4) return 0.0;
  const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);  // dB per second
  return -60.0 / slope;
}

// T60 at fc measured on the network's stored energy: drive every line with independent
// noise band-passed at fc until the field is steady, stop, and fit the energy decay from
// -10 to -60 dB.
double measured_t60(bdsm::FdnTail<double>& fdn, double fc) {
  fdn.clear();
  const double fs = fdn.fs();
  int m_max = 0;
  for (int i = 0; i < fdn.lines(); ++i) m_max = std::max(m_max, fdn.line_length(i));
  const double t60 = fdn.target_t60(fc);
  const int on = std::max(static_cast<int>(4 * t60 * fs), 8 * m_max);
  std::vector<Bandpass4> bp;
  for (int i = 0; i < fdn.lines(); ++i) bp.emplace_back(fc, 8.0, fs);
  Noise nz{0xfdu + static_cast<std::uint64_t>(fc)};
  double u[bdsm::fdn::kMaxLines] = {};
  for (int n = 0; n < on; ++n) {
    for (int i = 0; i < fdn.lines(); ++i) u[i] = bp[static_cast<std::size_t>(i)](nz.next());
    fdn.step(u, nullptr);
  }
  const int hop = 4;
  const int off = static_cast<int>(4 * t60 * fs) + 4 * m_max;
  std::vector<double> e;
  for (int n = 0; n < off; ++n) {
    if (n % hop == 0) e.push_back(fdn.energy());
    for (int i = 0; i < fdn.lines(); ++i)
      u[i] = bp[static_cast<std::size_t>(i)](0.0);  // the filters ring out
    fdn.step(u, nullptr);
  }
  return t60_from_energy(e, hop, fs, -10.0, -60.0);
}

// |x| in units of the rounding an audited step can show: eps_T of the step's scale (gross)
// plus eps_double of the stored energy e (the double sum over every slot).
template <class T>
double rounding_units(double x, double gross, double e) {
  const auto eps_t = static_cast<double>(std::numeric_limits<T>::epsilon());
  return std::fabs(x) / (eps_t * gross + std::numeric_limits<double>::epsilon() * e);
}

bool is_prime(int n) {
  if (n < 2) return false;
  for (int d = 2; d * d <= n; ++d)
    if (n % d == 0) return false;
  return true;
}

}  // namespace

TEST_CASE("FdnTail line lengths: distinct primes summing to n fs", "[fdn]") {
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    for (const double n : {0.1318, 0.1920}) {
      for (const std::uint64_t seed : {1ULL, 2ULL, 77ULL}) {
        const int total = static_cast<int>(std::lround(n * fs));
        int m[kL];
        REQUIRE(bdsm::fdn::line_lengths(total, 0.3, seed, m) == bdsm::Status::ok);
        int sum = 0;
        for (int i = 0; i < kL; ++i) {
          CHECK(is_prime(m[i]));
          for (int j = 0; j < i; ++j) CHECK(m[i] != m[j]);
          const double mean = total / 16.0;
          CHECK(m[i] >= 0.8 * mean * 0.7);
          CHECK(m[i] <= 1.2 * mean * 1.3 + 16);
          sum += m[i];
        }
        CHECK(std::abs(sum - total) <= 2);
        int again[kL];
        REQUIRE(bdsm::fdn::line_lengths(total, 0.3, seed, again) == bdsm::Status::ok);
        for (int i = 0; i < kL; ++i) CHECK(again[i] == m[i]);
      }
    }
  }
  int a[kL], b[kL];
  REQUIRE(bdsm::fdn::line_lengths(6326, 0.3, 1, a) == bdsm::Status::ok);
  REQUIRE(bdsm::fdn::line_lengths(6326, 0.3, 2, b) == bdsm::Status::ok);
  bool differ = false;
  for (int i = 0; i < kL; ++i) differ = differ || a[i] != b[i];
  CHECK(differ);
  CHECK(bdsm::fdn::line_lengths(16 * 31, 0.3, 1, a) == bdsm::Status::invalid_argument);
  CHECK(bdsm::fdn::line_lengths(6326, 0.95, 1, a) == bdsm::Status::invalid_argument);
}

TEST_CASE("FdnTail line lengths: ok only within 2 samples of the total", "[fdn]") {
  // The sum sets the network's modal density, so a set that misses the total by more than 2
  // samples is refused, never returned. Sixteen odd primes have an even sum, so
  // an odd total is missed by at least 1.
  auto lengths = [](int total, double spread, std::uint64_t seed, int& sum, bool& valid) {
    // A refusal may leave entries unwritten (total 512, spread 0: the window holds 7 primes),
    // and sum and valid read all 16; the callers use them only where the status is ok.
    int m[kL] = {};
    const bdsm::Status st = bdsm::fdn::line_lengths(total, spread, seed, m);
    sum = 0;
    valid = true;
    const double mean = total / 16.0;
    for (int i = 0; i < kL; ++i) {
      sum += m[i];
      valid = valid && is_prime(m[i]) && m[i] >= std::floor(0.8 * mean * (1.0 - spread)) &&
              m[i] <= std::ceil(1.2 * mean * (1.0 + spread)) + 16;
      for (int j = 0; j < i; ++j) valid = valid && m[i] != m[j];
    }
    return st;
  };
  // Too few primes in the window around total / 16: the 16 smallest in [35, 114] (total 1000,
  // spread 0.3) sum to 1104, the only 16 in [17, 82] (total 512, spread 0.7) to 750.
  int sum = 0;
  bool valid = false;
  CHECK(lengths(1000, 0.3, 1, sum, valid) == bdsm::Status::invalid_argument);
  CHECK(lengths(512, 0.7, 1, sum, valid) == bdsm::Status::invalid_argument);
  // Sets that single-line moves leave 3 or 4 off: one line up and another down closes them
  // (9227 and 12621 are board totals; the last three need a farther free prime).
  struct Case {
    int total;
    double spread;
    std::uint64_t seed;
  };
  for (const Case& c : {Case{9227, 0.3, 2}, Case{12621, 0.3, 4}, Case{1406, 0.3, 1}, Case{2383, 0.1, 1},
                        Case{3439, 0.0, 1}}) {
    INFO("total " << c.total << " spread " << c.spread << " seed " << c.seed);
    REQUIRE(lengths(c.total, c.spread, c.seed, sum, valid) == bdsm::Status::ok);
    CHECK(valid);
    CHECK(std::abs(sum - c.total) <= 2);
  }
  // Every board total (n fs: 0.1056 /Hz at 44.1 kHz to 0.1920 /Hz at 96 kHz, 4657 to 18432)
  // succeeds.
  for (const double spread : {0.1, 0.3, 0.6}) {
    int refused = 0, wrong = 0, first = 0;
    for (int total = 4000; total <= 20000; total += 7)
      for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        const bdsm::Status st = lengths(total, spread, seed, sum, valid);
        const bool bad = st != bdsm::Status::ok || !valid || std::abs(sum - total) > 2;
        refused += st != bdsm::Status::ok ? 1 : 0;
        wrong += st == bdsm::Status::ok && bad ? 1 : 0;
        if (bad && first == 0) first = total;
      }
    INFO("board totals, spread " << spread << ": " << refused << " refused, " << wrong << " wrong (first at "
                                 << first << ")");
    CHECK(refused == 0);
    CHECK(wrong == 0);
  }
  // Any total, spread and seed: ok means a valid set within 2 samples.
  for (const double spread : {0.0, 0.1, 0.3, 0.6, 0.9}) {
    int wrong = 0, first = 0;
    for (int total = 512; total <= 4000; total += 3)
      for (std::uint64_t seed = 1; seed <= 3; ++seed)
        if (lengths(total, spread, seed, sum, valid) == bdsm::Status::ok &&
            (!valid || std::abs(sum - total) > 2) && wrong++ == 0)
          first = total;
    INFO("spread " << spread << ": " << wrong << " wrong (first at " << first << ")");
    CHECK(wrong == 0);
  }
  // configure() inherits the refusal instead of realizing another density (1104 for 1000).
  bdsm::FdnTailParams p;
  p.board.modal_density_per_hz = 1000.0 / 48000.0;
  bdsm::HeapArena arena(bdsm::FdnTail<float>::required_bytes(2000));
  bdsm::FdnTail<float> f;
  REQUIRE(f.init(arena, 2000, 48000.0) == bdsm::Status::ok);
  CHECK(f.configure(p) == bdsm::Status::invalid_argument);
  CHECK(!f.configured());
}

TEST_CASE("FdnTail configure: the stand-in's delay, taps and refusals", "[fdn]") {
  bdsm::FdnTailParams p;  // the stand-in: n = 0.1318 /Hz, eta = 0.02, f_N = 1.5 kHz
  OwnedFdn<float> o(p, 48000.0);
  const auto& f = *o.fdn;
  CHECK(std::abs(f.total_delay() - 6326) <= 2);  // ADR-0002 5.7: 6326 samples at 48 kHz
  CHECK(std::abs(f.modal_density_per_hz() - 0.1318) < 1e-4);
  CHECK(f.sections() >= 1);
  CHECK(f.fit_error() <= p.fit_tolerance);
  // Taps: unit norm and orthogonal.
  double n0 = 0, n1 = 0, d01 = 0;
  for (int i = 0; i < kL; ++i) {
    n0 += f.mic_tap(0, i) * f.mic_tap(0, i);
    n1 += f.mic_tap(1, i) * f.mic_tap(1, i);
    d01 += f.mic_tap(0, i) * f.mic_tap(1, i);
  }
  CHECK(n0 == 1.0);
  CHECK(n1 == 1.0);
  CHECK(d01 == 0.0);

  bdsm::HeapArena arena(bdsm::FdnTail<float>::required_bytes(1000));
  bdsm::FdnTail<float> small;
  CHECK(small.configure(p) == bdsm::Status::not_ready);
  REQUIRE(small.init(arena, 1000, 48000.0) == bdsm::Status::ok);
  CHECK(small.configure(p) == bdsm::Status::out_of_memory);  // 6326 samples do not fit in 1000
  CHECK(!small.configured());
  float out[2] = {1.0f, 1.0f};
  small.step(nullptr, out);  // an unconfigured network is silent
  CHECK(out[0] == 0.0f);
  CHECK(out[1] == 0.0f);
  bdsm::FdnTailParams bad = p;
  bad.board.modal_density_per_hz = 0.005;  // 240 samples: fewer than 16 x 32
  CHECK(small.configure(bad) == bdsm::Status::invalid_argument);
  bad = p;
  bad.board.loss_factor = -0.1;
  CHECK(small.configure(bad) == bdsm::Status::invalid_argument);
  bad = p;
  bad.board.modal_cutoff_hz = 30000.0;
  CHECK(small.configure(bad) == bdsm::Status::invalid_argument);
  bad = p;
  bad.sections = bdsm::fdn::kMaxSections + 1;
  CHECK(small.configure(bad) == bdsm::Status::invalid_argument);
}

TEST_CASE("FdnTail loss filters: per-pass attenuation follows the constant loss factor", "[fdn]") {
  // Line i must pass exp(-pi eta f m_i / fs) per pass (every pole near f then sits at the
  // radius of decay rate pi eta f). Checked from the stored coefficients on a dense grid.
  auto run = [](auto tag, double fs) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    OwnedFdn<T> o(p, fs);
    const auto& f = *o.fdn;
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ", fs " << fs << " sections " << f.sections() << " fit error " << f.fit_error());
    CHECK(f.fit_error() <= p.fit_tolerance);
    const double lo = p.board.modal_cutoff_hz * 2.0 / 3.0, hi = std::min(p.fit_hi_hz, 0.35 * fs);
    for (int i = 0; i < kL; ++i) {
      for (int j = 0; j <= 200; ++j) {
        const double fr = lo * std::pow(hi / lo, j / 200.0);
        const double got = std::log(f.line_gain(i, fr)), want = std::log(f.target_gain(i, fr));
        INFO("line " << i << " f " << fr);
        CHECK(std::fabs(got / want - 1.0) <= p.fit_tolerance + 1e-3);
      }
      // Passive everywhere: |H| <= 1 from DC to Nyquist, and lossy at DC.
      for (int j = 0; j <= 100; ++j) CHECK(f.line_gain(i, 0.5 * fs * j / 100.0) <= 1.0);
      CHECK(f.line_gain(i, 0.0) < 1.0);
    }
  };
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    run(double{}, fs);
    run(float{}, fs);
  }
  // A tighter tolerance buys sections; the error follows it (kept a parameter, as the
  // user asked for the sub-stepping tolerance).
  bdsm::FdnTailParams tight;
  tight.fit_tolerance = 0.02;
  OwnedFdn<float> o2(tight, 48000.0);
  bdsm::FdnTailParams loose;
  OwnedFdn<float> o5(loose, 48000.0);
  CHECK(o2.fdn->fit_error() <= 0.02);
  CHECK(o2.fdn->sections() > o5.fdn->sections());
}

TEST_CASE("FdnTail section count: the search's rule on given error sequences", "[fdn]") {
  // fdn::choose_sections as configure() runs it, with fit(K) returning the next error of a
  // list (the first for the first count tried) and keep() recording the count it saves.
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  struct Case {
    const char* what;
    int k0;
    std::vector<double> errors;  // of counts k0, k0 + 1, ...
    int sections;                // chosen
    std::vector<int> tried;
    int kept;  // the count keep() saved last (0: none)
  };
  const Case cases[] = {
      {"met at the first count", 4, {0.03}, 4, {4}, 0},
      {"met after counts that each gain 2%", 4, {0.12, 0.08, 0.045}, 6, {4, 5, 6}, 5},
      {"one stall does not end the search", 4, {0.10, 0.099, 0.04}, 6, {4, 5, 6}, 4},
      {"two stalls in a row: the best count", 4, {0.10, 0.08, 0.0795, 0.079, 0.01}, 5, {4, 5, 6, 7}, 5},
      {"a 2% gain resets the stalls", 4, {0.10, 0.099, 0.09, 0.0895, 0.04}, 8, {4, 5, 6, 7, 8}, 6},
      {"the 2% is against the best so far", 4, {0.1, 0.0985, 0.0975, 0.0974, 0.0973}, 6, {4, 5, 6, 7, 8}, 6},
      {"kMaxSections ends it", 11, {0.10, 0.09, 0.01}, 12, {11, 12}, 12},
      {"kMaxSections ends it at once", 12, {0.10, 0.01}, 12, {12}, 12},
      {"k0 above kMaxSections starts at it", 20, {0.10, 0.01}, 12, {12}, 12},
      {"k0 below 1 starts at 1", 0, {0.03}, 1, {1}, 0},
      {"an infinite first error, then beaten", 4, {inf, 0.2, 0.15, 0.149, 0.148}, 6, {4, 5, 6, 7, 8}, 6},
      {"infinite errors throughout keep the first count", 4, {inf, inf, inf, 0.01}, 4, {4, 5, 6}, 4},
      {"NaN errors throughout keep the first count", 4, {nan, nan, nan, 0.01}, 4, {4, 5, 6}, 4},
  };
  for (const Case& c : cases) {
    std::vector<int> tried;
    int kept = 0;
    const bdsm::fdn::SectionChoice choice = bdsm::fdn::choose_sections(
        c.k0, 0.05,
        [&](int k) {
          tried.push_back(k);
          const auto j = static_cast<std::size_t>(k - tried.front());
          return j < c.errors.size() ? c.errors[j] : 0.0;
        },
        [&] { kept = tried.back(); });
    INFO(c.what << ": sections " << choice.sections << ", error " << choice.error << ", " << tried.size()
                << " counts tried, kept " << kept);
    CHECK(choice.sections == c.sections);
    const double want = c.errors[static_cast<std::size_t>(c.sections - c.tried.front())];
    CHECK((choice.error == want || (std::isnan(choice.error) && std::isnan(want))));
    CHECK(tried == c.tried);
    CHECK(kept == c.kept);
  }
}

TEST_CASE("FdnTail section count: a stalled line does not stop the search; the design is the one reported",
          "[fdn]") {
  // At 96 kHz, n 0.1318, eta 0.01 one line's fit gains less than 2% at K 7: stopping there
  // (or at the first such count) left the board at K 6 and 5.8%; K 8 meets the tolerance.
  // On both boards the stored network must realize the error fit_error() reports, on the
  // fit's check grid (256 points, log-spaced over the band): also at 96 kHz, n 0.1056, where
  // no count meets the tolerance and the search ends on its best count, restoring its design.
  struct Board {
    double n;
    bool meets;
  };
  for (const Board& b : {Board{0.1318, true}, Board{0.1056, false}}) {
    bdsm::FdnTailParams p;
    p.board.modal_density_per_hz = b.n;
    p.board.loss_factor = 0.01;
    const double fs = 96000.0;
    OwnedFdn<float> o(p, fs);
    const auto& f = *o.fdn;
    const double lo = p.board.modal_cutoff_hz * 2.0 / 3.0, hi = std::min(p.fit_hi_hz, 0.35 * fs);
    double realized = 0.0;
    for (int i = 0; i < kL; ++i)
      for (int j = 0; j < 256; ++j) {
        const double fr = lo * std::pow(hi / lo, j / 255.0);
        realized = std::max(realized,
                            std::fabs(std::log(f.line_gain(i, fr)) / std::log(f.target_gain(i, fr)) - 1.0));
      }
    INFO("n " << b.n << ": sections " << f.sections() << ", fit error " << f.fit_error() << ", realized "
              << realized);
    CHECK((f.fit_error() <= p.fit_tolerance) == b.meets);
    CHECK(std::fabs(realized - f.fit_error()) <= 1e-4);
  }
}

TEST_CASE("FdnTail loss filters: no line passes more than the floor's target at any frequency", "[fdn]") {
  // Below the fit band nothing is fitted; floor_hz bounds the loss from below instead. Every
  // line passes at most exp(-pi eta floor m_i / fs) at every frequency, from the stored
  // coefficients, so the network decays at least at sigma(floor) everywhere (Jot's rule)
  // and never stores energy. Boards inside DESIGN.md's ranges (n 0.1056-0.1920 /Hz, eta 0.01-0.03),
  // float and double, the default floor (f_N / 4) and an explicit one.
  struct Board {
    double fs, n, eta, floor_hz;
  };
  auto run = [](auto tag, const Board& b) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.board.modal_density_per_hz = b.n;
    p.board.loss_factor = b.eta;
    p.floor_hz = b.floor_hz;
    OwnedFdn<T> o(p, b.fs);
    const auto& f = *o.fdn;
    const double floor_hz = b.floor_hz > 0.0 ? b.floor_hz : p.board.modal_cutoff_hz / 4.0;
    INFO((sizeof(T) == 4 ? "float" : "double") << " fs " << b.fs << " n " << b.n << " eta " << b.eta
                                               << " floor " << floor_hz << " Hz, sections " << f.sections());
    CHECK(std::fabs(f.target_t60(0.0) * kPi * b.eta * floor_hz / std::log(1000.0) - 1.0) < 1e-12);
    int bad = 0, first = -1;
    double first_f = 0.0, first_excess = 0.0;
    for (int i = 0; i < kL; ++i) {
      const double cap = f.target_gain(i, 0.0);
      REQUIRE(cap < 1.0);
      for (int j = 0; j <= 200; ++j) {
        const double fr = 0.5 * b.fs * j / 200.0;
        const double g = f.line_gain(i, fr);
        if (!(g <= (j == 0 ? cap : cap * (1.0 + 1e-12))) && bad++ == 0) {
          first = i;
          first_f = fr;
          first_excess = g / cap - 1.0;
        }
      }
    }
    INFO(bad << " values above the floor's target; first line " << first << " at " << first_f << " Hz: x(1 "
             << (first_excess >= 0 ? "+ " : "- ") << std::fabs(first_excess) << ")");
    CHECK(bad == 0);
  };
  // The first four boards held lines that passed more than 1 at DC: 1 + 1.2e-7 (float, 96
  // kHz), 1 + 7.6e-7 (float) and 1 + 2.2e-16 (double) at 48 kHz, 1 + 6.3e-7 (float, 44.1
  // kHz); and the stand-in's line 5 at 44.1 kHz, whose DC T60 was 2.45 times the old floor's.
  for (const Board& b :
       {Board{96000, 0.1318, 0.03, 0}, Board{48000, 0.1920, 0.03, 0}, Board{44100, 0.1664, 0.03, 0},
        Board{44100, 0.1318, 0.02, 0}, Board{48000, 0.1318, 0.02, 0}, Board{96000, 0.1056, 0.01, 0},
        Board{48000, 0.1318, 0.02, 250.0}}) {
    run(float{}, b);
    run(double{}, b);
  }
}

TEST_CASE("FdnTail stored loss sections pass at most 1 at DC: b1 = 1 - p - b0 is rounded down", "[fdn]") {
  // fdn::store_shelf keeps p and q = 1 - p exact and rounds b1 = q - b0 down, so that
  // b0 + b1 <= q exactly: a stored section never passes more than 1 at DC. q - b0 is exact
  // unless q > 2 b0, which takes a plain lowpass (beta = e^20 alpha, the fit's top ratio)
  // whose rounded p moves q past 2 b0 (float only); it then rounds where it crosses a power
  // of two, b0 just below one: alpha just above 2^-8 to 2^-13 (2^-10 is a 30 Hz corner at
  // 96 kHz, inside the fit's range there). Rounded to nearest, half of those round up (DC
  // gain 1 + 2^-25): the windows must reach such cases, and every section keep b0 + b1 <= q.
  struct Count {
    int sections = 0, inexact = 0, nearest_up = 0, q_inexact = 0, above = 0;
  };
  auto store = [](auto tag, double alpha, double beta, Count& n) {
    using T = decltype(tag);
    T b0, b1, p;
    bdsm::fdn::store_shelf(bdsm::fdn::shelf_coeffs(alpha, beta), b0, b1, p);
    // TwoSum: a - b = s + e exactly.
    auto diff = [](T a, T b, T& e) {
      const T s = a - b, bv = s - a, av = s - bv;
      e = (a - av) + ((-b) - bv);
      return s;
    };
    T e1, e2;
    const T q = diff(T(1), p, e1);
    const T s = diff(q, b0, e2);  // q - b0 = s + e2
    ++n.sections;
    n.q_inexact += e1 != T(0) ? 1 : 0;
    n.inexact += e2 != T(0) ? 1 : 0;
    n.nearest_up += e2 < T(0) ? 1 : 0;
    n.above += (b1 < s || (b1 == s && e2 >= T(0))) ? 0 : 1;  // not b1 <= q - b0
  };
  Count win;
  for (int m = 8; m <= 13; ++m)
    for (int j = 0; j < 4000; ++j) {
      const double k = std::ldexp(1.0 - 1e-4 * j / 4000.0, -m);  // alpha / (1 + alpha), just below 2^-m
      const double alpha = k / (1.0 - k);
      store(float{}, alpha, alpha * std::exp(20.0), win);
    }
  INFO("windows: " << win.sections << " float sections, " << win.inexact << " with q - b0 inexact ("
                   << win.nearest_up << " rounding up to nearest), " << win.above << " above 1 at DC");
  CHECK(win.inexact > 0);
  CHECK(win.nearest_up > 0);
  CHECK(win.q_inexact == 0);
  CHECK(win.above == 0);
  // Over the fit's range (alpha from 1e-4 to e^5, beta / alpha from e^0.1 to e^20), float
  // and double.
  Count all;
  for (const double lr : {0.1, 0.5, 2.0, 5.0, 10.0, 20.0})
    for (int j = 0; j < 20000; ++j) {
      const double alpha = 1e-4 * std::pow(std::exp(5.0) / 1e-4, (j + 0.5) / 20000.0);
      store(float{}, alpha, alpha * std::exp(lr), all);
      store(double{}, alpha, alpha * std::exp(lr), all);
    }
  INFO("range: " << all.sections << " sections, " << all.inexact << " with q - b0 inexact");
  CHECK(all.q_inexact == 0);
  CHECK(all.above == 0);
}

TEST_CASE("FdnTail: a DC load decays even with one loss section", "[fdn]") {
  // configure() accepts sections = 1. Its fit misses the band, but the floor still holds: a
  // load at DC (every line driven with a constant) loses at least 60 dB in a second (the
  // floor's T60 is 293 ms at eta 0.02).
  auto run = [](auto tag) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.sections = 1;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    REQUIRE(f.sections() == 1);
    T u[kL];
    for (int i = 0; i < kL; ++i) u[i] = static_cast<T>(i % 2 == 0 ? 1e-3 : -1e-3);
    for (int n = 0; n < 4800; ++n) f.step(u, nullptr);
    const double e0 = f.energy();
    REQUIRE(e0 > 0.0);
    f.process(nullptr, nullptr, nullptr, 48000);
    INFO((sizeof(T) == 4 ? "float" : "double") << ": E(1 s) / E(0) = " << f.energy() / e0);
    CHECK(f.energy() <= 1e-6 * e0);
  };
  run(float{});
  run(double{});
}

TEST_CASE("FdnTail line_gain is finite up to Nyquist and never rises with f", "[fdn]") {
  // Plain-lowpass sections have b0 ~ b1, so |b0 + b1 e^{-jw}|^2 nearly cancels at Nyquist;
  // the accessor must not turn that into a negative number (NaN). Each stored section's
  // |H|^2 is a ratio of two functions linear in cos w, so |H| is monotone on [0, fs/2].
  // (Passivity, |H| <= 1, is the loss-filter tests' business.)
  auto run = [](auto tag, double fs, double eta) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.board.loss_factor = eta;
    OwnedFdn<T> o(p, fs);
    const auto& f = *o.fdn;
    int bad = 0, first = -1;
    double first_f = 0.0, first_g = 0.0;
    for (int i = 0; i < kL; ++i) {
      double prev = f.line_gain(i, 0.0);
      for (int j = 0; j <= 401; ++j) {
        const double fr = j <= 400 ? 0.5 * fs * j / 400.0 : 0.5 * fs * (1.0 - 1e-7);
        const double g = f.line_gain(i, fr);
        const double ref = j <= 400 ? prev : f.line_gain(i, 0.5 * fs);  // the last point lies below fs/2
        const bool ok =
            std::isfinite(g) && g >= 0.0 && (j <= 400 ? g <= ref * (1.0 + 1e-12) : ref <= g * (1.0 + 1e-12));
        if (!ok && bad++ == 0) {
          first = i;
          first_f = fr;
          first_g = g;
        }
        if (j <= 400) prev = g;
      }
    }
    INFO((sizeof(T) == 4 ? "float" : "double")
         << " fs " << fs << " eta " << eta << ": " << bad << " bad values, first line " << first << " at "
         << first_f << " Hz: " << first_g);
    CHECK(bad == 0);
  };
  run(double{}, 96000.0, 0.03);  // lines 5, 6, 10, 13, 15 returned NaN at 48 kHz
  run(double{}, 48000.0, 0.02);
  run(float{}, 96000.0, 0.03);
  run(float{}, 44100.0, 0.02);
}

TEST_CASE("FdnTail fit_loss matches the reference fits", "[fdn]") {
  // scipy least_squares fits of plain lowpass sections (zeros at Nyquist, a subset of this
  // model) as the reference: at 48 kHz, band 1-16 kHz, the 8.2 ms line (c = 3.94) reaches
  // 2.7% with 4 sections, the 11.2 ms line (c = 5.38) 5.0% with 5; at 96 kHz the 8.2 ms line
  // (c = 7.87) 2.9% with 7. The shelf fit must do at least as well with its gain at or below
  // the floor's level, here the default 375 Hz (f_N / 4). The reference's 750 Hz floor lay a
  // third below the band, where no gain at its level can bend to the band's slope (the
  // bounded fit stays 9-10% off at 1 kHz for K from 5 to 12); the reference left it free.
  struct Case {
    double fs, c;
    int k;
    double max_err;
  };
  for (const Case& cs :
       {Case{48000, 3.94, 4, 0.030}, Case{48000, 5.38, 5, 0.053}, Case{96000, 7.87, 7, 0.032}}) {
    bdsm::fdn::LossFit fit;
    const double wf = 2 * kPi * 375 / cs.fs, wl = 2 * kPi * 1000 / cs.fs, wh = 2 * kPi * 16000 / cs.fs;
    REQUIRE(bdsm::fdn::fit_loss(cs.c, wf, wl, wh, cs.k, fit) == bdsm::Status::ok);
    INFO("fs " << cs.fs << " c " << cs.c << " K " << cs.k << " error " << fit.max_rel_error);
    CHECK(fit.max_rel_error <= cs.max_err);
    CHECK(fit.gain <= std::exp(bdsm::fdn::loss_target(cs.c, wf, 0.0)));
    for (int k = 0; k < fit.sections; ++k) {
      if (k > 0) CHECK(fit.pole[k] >= fit.pole[k - 1]);
      CHECK(fit.zero[k] > fit.pole[k]);
    }
  }
  bdsm::fdn::LossFit fit;
  CHECK(bdsm::fdn::fit_loss(0.0, 0.1, 0.1, 1.0, 3, fit) == bdsm::Status::invalid_argument);
  CHECK(bdsm::fdn::fit_loss(3.0, 0.1, 1.0, 0.1, 3, fit) == bdsm::Status::invalid_argument);
  CHECK(bdsm::fdn::fit_loss(3.0, 0.1, 0.1, 1.0, 0, fit) == bdsm::Status::invalid_argument);
}

TEST_CASE("FdnTail fit_loss: a floor target below e^-50 and a band at Nyquist keep their bounds", "[fdn]") {
  // The gain is bounded above by the floor's target exp(-c w_floor) and below by e^-50; past
  // c w_floor = 50 (eta 1 and a 3 kHz floor on an 800-sample line: 157) the two crossed and
  // std::clamp got its bounds inverted, which is undefined: libc++'s hardened mode aborts
  // (unhardened, each clamp swapped the gain between e^-50 and the target). Now the gain is
  // held at the target, 0 where the target underflows. Likewise a band whose low edge lies
  // above the poles' top corner (0.498 fs) holds the poles there.
  const double fs = 48000.0;
  const double wf = 2 * kPi * 3000 / fs, wl = 2 * kPi * 1000 / fs, wh = 2 * kPi * 16000 / fs;
  for (const double c : {40.0, 400.0, 4000.0}) {
    bdsm::fdn::LossFit fit;
    REQUIRE(bdsm::fdn::fit_loss(c, wf, wl, wh, 4, fit) == bdsm::Status::ok);
    const double cap = std::exp(bdsm::fdn::loss_target(c, wf, 0.0));
    INFO("c " << c << ", c w_floor " << c * wf << ": gain " << fit.gain << " (target " << cap << "), error "
              << fit.max_rel_error);
    CHECK(fit.gain <= cap);
    if (c * wf > 50.0) CHECK(fit.gain == cap);
    if (cap > 0.0) CHECK(std::isfinite(fit.max_rel_error));
    for (int k = 0; k < fit.sections; ++k) {
      CHECK(fit.pole[k] > 0.0);
      CHECK(fit.zero[k] > fit.pole[k]);
    }
  }
  // A band in the last 0.003% below Nyquist: its low edge lies e^5.9 above the poles' top.
  bdsm::fdn::LossFit fit;
  REQUIRE(bdsm::fdn::fit_loss(3.0, 0.1, kPi - 1e-4, kPi - 5e-5, 3, fit) == bdsm::Status::ok);
  for (int k = 0; k < fit.sections; ++k) {
    INFO("section " << k << ": pole " << fit.pole[k] << ", zero " << fit.zero[k]);
    CHECK(fit.pole[k] <= std::exp(5.0));
    CHECK(fit.zero[k] > fit.pole[k]);
  }
  CHECK(fit.gain <= std::exp(bdsm::fdn::loss_target(3.0, 0.1, 0.0)));
}

TEST_CASE("FdnTail fit_loss: where no start has a finite cost the design still keeps its bounds", "[fdn]") {
  // The fit's cost is the sum of ((model - t) / t)^2 over the band. A start was kept only for
  // a cost below +inf, so where no start had one fit_loss returned its parameters' initial
  // zeros: gain 1 and every pole and zero 1, sections that are the identity (b0 1, b1 0, p 0)
  // with infinite storage and dissipation weights. (a) An infinite target, w_floor = +inf or
  // c w_floor past the largest double, makes every residual NaN; the result was gain 1
  // against a cap of 0 and max_rel_error 0 (std::max dropped every NaN point). (b) A target
  // near 0 makes the squared residuals overflow: c 1.7e-198 is the stand-in's line 0 at eta
  // 1e-200 (48 kHz), and configure() accepts any eta in (0, 1]; at 1.7e-308 1 / |t|
  // overflows too, and for the least subnormal c the target rounds to 0. Every design must
  // keep the bounds (gain at most exp(-c w_floor), every zero above its pole, all finite),
  // and max_rel_error must not hide the misfit: infinite where a point's error is not a
  // number, and at least the error at the band's low edge.
  const double inf = std::numeric_limits<double>::infinity();
  const double fs = 48000.0;
  const double wf = 2 * kPi * 375 / fs, wl = 2 * kPi * 1000 / fs, wh = 2 * kPi * 16000 / fs;
  struct Case {
    const char* what;
    double c, w_floor, w_lo, w_hi;
    int k;
  };
  for (const Case& cs :
       {Case{"w_floor +inf", 1.0, inf, 0.1, 1.0, 2}, Case{"c w_floor overflows", 1e300, 1e10, 0.1, 1.0, 2},
        Case{"c 1.7e-198", 1.735e-198, wf, wl, wh, 3}, Case{"c 1.7e-308", 1.735e-308, wf, wl, wh, 3},
        Case{"c the least subnormal", std::numeric_limits<double>::denorm_min(), wf, wl, wh, 3}}) {
    bdsm::fdn::LossFit fit;
    REQUIRE(bdsm::fdn::fit_loss(cs.c, cs.w_floor, cs.w_lo, cs.w_hi, cs.k, fit) == bdsm::Status::ok);
    const double cap = std::exp(bdsm::fdn::loss_target(cs.c, cs.w_floor, 0.0));
    const double t_lo = bdsm::fdn::loss_target(cs.c, cs.w_floor, cs.w_lo);
    const double err_lo = std::fabs((bdsm::fdn::loss_model(fit, cs.w_lo) - t_lo) / t_lo);
    INFO(cs.what << ": gain " << fit.gain << " (cap " << cap << "), max_rel_error " << fit.max_rel_error
                 << ", error at w_lo " << err_lo);
    CHECK(fit.sections == cs.k);
    CHECK(fit.gain >= 0.0);
    CHECK(fit.gain <= cap);
    for (int k = 0; k < fit.sections; ++k) {
      INFO("section " << k << ": pole " << fit.pole[k] << ", zero " << fit.zero[k]);
      CHECK(fit.pole[k] > 0.0);
      CHECK(fit.zero[k] > fit.pole[k]);
      CHECK(std::isfinite(fit.zero[k]));
    }
    CHECK(!std::isnan(fit.max_rel_error));
    CHECK((std::isnan(err_lo) ? fit.max_rel_error == inf : fit.max_rel_error >= err_lo));
  }
}

TEST_CASE("FdnTail fit_loss: a finite cost replaces a NaN one; with no finite cost the first start stays",
          "[fdn]") {
  // A start's NaN cost is kept as +inf, so a later finite one replaces it; kept as NaN, the
  // first start would stay whatever followed (nothing compares below NaN). The model makes a
  // cost NaN, not only the targets: the corner weight exp(-2 ln alpha) overflows for a pole
  // below e^-354.9, and where tan^2(w_lo / 2) has underflowed to 0 the product is 0 * inf.
  // Here the plain-lowpass spreads 0.3 and 0.6 put the first pole there (NaN costs) and 1.0
  // and 2.0 do not. Only direct fit_loss calls reach such inputs; configure() keeps c below
  // about 1e9 and its starting poles above e^-22.
  {
    bdsm::fdn::LossFit fit;
    REQUIRE(bdsm::fdn::fit_loss(1e154, 0.0, 1e-163, 1.0, 2, fit) == bdsm::Status::ok);
    INFO("gain " << fit.gain << ", max_rel_error " << fit.max_rel_error << ", poles " << fit.pole[0] << ", "
                 << fit.pole[1]);
    CHECK(std::isfinite(fit.max_rel_error));
  }
  // Equal costs do not replace. Where no start's cost is finite (c 1.7e-198: the squared
  // residuals overflow), the design is the first start, clamped: plain lowpass sections with
  // every zero e^20 above its pole. If ties replaced, the last start (zeros released a factor
  // 4 above their poles) would be the design.
  {
    const double fs = 48000.0;
    const double wf = 2 * kPi * 375 / fs, wl = 2 * kPi * 1000 / fs, wh = 2 * kPi * 16000 / fs;
    bdsm::fdn::LossFit fit;
    REQUIRE(bdsm::fdn::fit_loss(1.735e-198, wf, wl, wh, 3, fit) == bdsm::Status::ok);
    REQUIRE(fit.sections == 3);
    for (int k = 0; k < fit.sections; ++k) {
      const double ratio = fit.zero[k] / fit.pole[k];
      INFO("section " << k << ": pole " << fit.pole[k] << ", zero " << fit.zero[k] << ", ratio " << ratio);
      CHECK(std::fabs(ratio / std::exp(20.0) - 1.0) < 1e-12);
    }
  }
}

TEST_CASE("FdnTail configure: a floor target below e^-50 gives a network that passes at most it", "[fdn]") {
  // configure() accepts loss_factor up to 1 and any floor below Nyquist. With eta 1 and a
  // 5 kHz floor every line's floor target lies below e^-50 (c w_floor 93-165 at 48 kHz); with
  // a 23 kHz floor the longest line's (c w_floor 757) lies below the smallest double, so its
  // fit's gain underflows to 0 and every count's fit error is infinite. The count search then
  // kept no design at all (NaN coefficients). Every line must stay at or below its target,
  // with finite coefficients, and the network must lose its energy.
  auto run = [](auto tag, double floor_hz) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.board.loss_factor = 1.0;
    p.floor_hz = floor_hz;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ", floor " << floor_hz << " Hz: sections " << f.sections() << ", fit error " << f.fit_error());
    CHECK(f.sections() >= 1);
    int bad = 0;
    for (int i = 0; i < kL; ++i) {
      const double cap = f.target_gain(i, 0.0);
      for (int j = 0; j <= 200; ++j) {
        const double g = f.line_gain(i, 0.5 * 48000.0 * j / 200.0);
        bad += std::isfinite(g) && g >= 0.0 && g <= cap ? 0 : 1;
      }
    }
    CHECK(bad == 0);
    T u[kL];
    for (int i = 0; i < kL; ++i) u[i] = static_cast<T>(i % 2 == 0 ? 1e-3 : -1e-3);
    for (int n = 0; n < 4800; ++n) f.step(u, nullptr);
    const double e0 = f.energy();
    REQUIRE(std::isfinite(e0));
    REQUIRE(e0 > 0.0);
    f.process(nullptr, nullptr, nullptr, 48000);
    CHECK(f.energy() <= 1e-6 * e0);
  };
  for (const double floor_hz : {5000.0, 23000.0}) {
    run(float{}, floor_hz);
    run(double{}, floor_hz);
  }
}

TEST_CASE("FdnTail configure: a loss factor too small to fit still gives a passive network", "[fdn]") {
  // configure() accepts any loss_factor in (0, 1]. On the stand-in at 48 kHz below about
  // 1e-161 no start of any line's fit had a finite cost, every stored section was the
  // identity, with an infinite storage weight 1 / ((1 - b0)(1 - p)): energy() and the audit
  // were NaN (inf * 0) and fit_error() read 1. No section can follow such a target (the most
  // transparent still loses about 1e-5 neper per pass at the band's top), so the fit misses
  // it by orders of magnitude, and fit_error() must say so; the network must stay passive,
  // its energy and audit finite, each driven step balanced to rounding. 1e-12 is fitted, far
  // off; 1e-310 is subnormal (1 / |target| overflows).
  auto run = [](auto tag, double eta) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.board.loss_factor = eta;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ", eta " << eta << ": sections " << f.sections() << ", fit error " << f.fit_error());
    CHECK(f.sections() >= 1);
    CHECK(f.fit_error() > p.fit_tolerance);
    CHECK(!std::isnan(f.fit_error()));
    int bad = 0;
    for (int i = 0; i < kL; ++i) {
      const double cap = f.target_gain(i, 0.0);
      for (int j = 0; j <= 200; ++j) {
        const double g = f.line_gain(i, 0.5 * 48000.0 * j / 200.0);
        bad += std::isfinite(g) && g >= 0.0 && g <= cap ? 0 : 1;
      }
    }
    CHECK(bad == 0);
    T u[kL];
    for (int i = 0; i < kL; ++i) u[i] = static_cast<T>(i % 2 == 0 ? 1e-3 : -1e-3);
    bdsm::FdnAudit total;
    int unbalanced = 0;
    for (int n = 0; n < 4800; ++n) {
      const double before = f.energy();
      bdsm::FdnAudit au;
      f.process_audited(u, nullptr, nullptr, 1, au);
      const double resid = (f.energy() - before) - (au.input + au.coupling - au.dissipated);
      unbalanced += rounding_units<T>(resid, au.gross, before) <= 64.0 ? 0 : 1;  // NaN counts
      total.input += au.input;
      total.coupling += au.coupling;
      total.dissipated += au.dissipated;
    }
    const double e = f.energy();
    INFO("energy " << e << ", input " << total.input << ", coupling " << total.coupling << ", dissipated "
                   << total.dissipated << ", unbalanced steps " << unbalanced);
    CHECK(std::isfinite(e));
    CHECK(e > 0.0);
    CHECK(std::isfinite(total.coupling));
    CHECK(std::isfinite(total.dissipated));
    CHECK(total.dissipated >= 0.0);
    CHECK(unbalanced == 0);
  };
  for (const double eta : {1e-12, 1e-165, 1e-200, 1e-300, 1e-310}) {
    run(float{}, eta);
    run(double{}, eta);
  }
}

TEST_CASE("FdnTail configure: a line whose loss fit is refused makes the network refused", "[fdn]") {
  // configure() checks its parameters, then fits every line with fdn::fit_loss, whose checks
  // two such parameters fail only after rounding: the least subnormal loss factor makes
  // c_i = eta m_i / 2 round to 0, and a subnormal fit_lo_hz makes w_lo = 2 pi f / fs round to
  // 0. configure() ignored the refusal and stored the fits as they were, default ones (every
  // pole and zero 0): NaN coefficients and energy, and fit_error() 0. It must refuse too,
  // with the section count searched (sections 0) or given.
  auto run = [](auto tag, const char* what, const bdsm::FdnTailParams& p) {
    using T = decltype(tag);
    const double fs = 48000.0;
    const int cap = bdsm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
    bdsm::HeapArena arena(bdsm::FdnTail<T>::required_bytes(cap));
    auto f = std::make_unique<bdsm::FdnTail<T>>();
    REQUIRE(f->init(arena, cap, fs) == bdsm::Status::ok);
    const bdsm::Status st = f->configure(p);
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ", " << what << ", sections " << p.sections << ": status " << static_cast<int>(st)
         << ", fit error " << f->fit_error() << ", line 0 gain at DC " << f->line_gain(0, 0.0));
    CHECK(st == bdsm::Status::invalid_argument);
    CHECK(!f->configured());
  };
  bdsm::FdnTailParams eta;
  eta.board.loss_factor = std::numeric_limits<double>::denorm_min();
  bdsm::FdnTailParams lo;
  lo.fit_lo_hz = 1e-320;
  for (const auto& [what, p] :
       {std::pair{"eta the least subnormal", eta}, std::pair{"fit_lo_hz 1e-320", lo}}) {
    for (const int sections : {0, 3}) {
      bdsm::FdnTailParams q = p;
      q.sections = sections;
      run(float{}, what, q);
      run(double{}, what, q);
    }
  }
}

TEST_CASE("FdnTail conserves energy with orthogonal feedback and lossless filters", "[fdn]") {
  bdsm::FdnTailParams p;
  p.lossless = true;
  // Load the lines with a noise burst, then run free: the stored energy stays put. Per
  // step the change is rounding: of the step's float arithmetic (eps_T times its scale,
  // FdnAudit::gross) and of the double sum over the 6326 slots (eps_double times E).
  auto run = [&](auto tag, int steps, double tol_drift) {
    using T = decltype(tag);
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    REQUIRE(f.sections() == 0);
    Noise nz{7};
    T u[kL];
    for (int n = 0; n < 4000; ++n) {
      for (T& x : u) x = static_cast<T>(nz.next());
      f.step(u, nullptr);
    }
    const double e0 = f.energy();
    REQUIRE(e0 > 0.0);
    double worst = 0.0;
    for (int n = 0; n < 2000; ++n) {  // audited single steps
      const double before = f.energy();
      bdsm::FdnAudit au;
      f.process_audited(nullptr, nullptr, nullptr, 1, au);
      CHECK(au.dissipated == 0.0);
      CHECK(au.input == 0.0);
      worst = std::max(worst, rounding_units<T>(f.energy() - before, au.gross, before));
    }
    for (int n = 2000; n < steps; n += 1000) f.process(nullptr, nullptr, nullptr, 1000);
    const double drift = std::fabs(f.energy() - e0) / e0;
    INFO("drift " << drift << " worst step residual in rounding units " << worst);
    CHECK(drift <= tol_drift);
    CHECK(worst <= 64.0);
  };
  run(double{}, 200000, 1e-12);
  run(float{}, 200000, 1e-5);
}

TEST_CASE("FdnTail energy balance per step: input, coupling, dissipation", "[fdn]") {
  // Driven by the test driver (sqrt(R) vbar high-passed at f_N), each audited step closes
  // E+ - E = input + coupling - dissipated to rounding, dissipation is never negative, and
  // with the drive off the stored energy never grows.
  auto run = [&](auto tag) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    TestDriver<T> drv(p.board.modal_cutoff_hz, 48000.0);
    T u[kL];
    double worst = 0.0, worst_growth = 0.0;
    for (int n = 0; n < 30000; ++n) {
      const bool driven = n < 20000;
      if (driven) drv.noise_frame(1e-3, u);
      const double before = f.energy();
      bdsm::FdnAudit au;
      f.process_audited(driven ? u : nullptr, nullptr, nullptr, 1, au);
      const double after = f.energy();
      const double resid = (after - before) - (au.input + au.coupling - au.dissipated);
      worst = std::max(worst, rounding_units<T>(resid, au.gross, before));
      CHECK(au.dissipated >= 0.0);
      if (!driven)
        worst_growth =
            std::max(worst_growth, rounding_units<T>(std::max(0.0, after - before), au.gross, before));
    }
    INFO("worst residual " << worst << ", worst undriven growth " << worst_growth << " (rounding units)");
    CHECK(worst <= 64.0);
    CHECK(worst_growth <= 64.0);
  };
  run(double{});
  run(float{});
}
TEST_CASE("FdnTail input energy equals the high-passed drive's energy, bit-exact", "[fdn]") {
  auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    bdsm::FdnTailParams p;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    TestDriver<T> drv(p.board.modal_cutoff_hz, 48000.0);
    const double dt = 1.0 / 48000.0;
    constexpr int kBlock = 256;
    std::vector<T> drive(static_cast<std::size_t>(kBlock) * kL);
    double booked = 0.0;  // what the bridge books, frame by frame
    bdsm::FdnAudit au;
    for (int b = 0; b < 8; ++b) {
      for (int n = 0; n < kBlock; ++n) {
        T* frame = drive.data() + static_cast<std::ptrdiff_t>(n) * kL;
        drv.noise_frame(2e-3, frame);
        booked += bdsm::FdnTail<T>::drive_energy(frame, dt);
      }
      f.process_audited(drive.data(), nullptr, nullptr, kBlock, au);
      CHECK(au.input == booked);
    }
    CHECK(booked > 0.0);
  };
  run(double{});
  run(float{});
}

TEST_CASE("FdnTail drive high-pass: at least 20 dB down below f_N / 2", "[fdn]") {
  auto run = [](auto tag, double fs) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double") << " at " << fs << " Hz");
    bdsm::HeapArena arena(bdsm::HighBandDrive<T>::required_bytes(kL));
    bdsm::HighBandDrive<T> hp;
    REQUIRE(hp.init(arena, kL, 1500.0, fs) == bdsm::Status::ok);
    for (int j = 1; j <= 100; ++j) {
      const double fr = 750.0 * j / 100.0;
      CHECK(20 * std::log10(hp.magnitude(fr)) <= -24.0 + 0.05);
    }
    CHECK(std::fabs(20 * std::log10(hp.magnitude(1500.0)) + 3.0103) < 0.01);  // Butterworth corner
    for (const double fr : {3000.0, 6000.0, 12000.0})
      CHECK(std::fabs(20 * std::log10(hp.magnitude(fr))) < 0.2);
    // In the time domain: a sine at f_N / 2 through the filter, 16 lanes.
    TestDriver<T> drv(1500.0, fs);
    double in2 = 0, out2 = 0;
    const int n_settle = static_cast<int>(0.05 * fs), n_run = static_cast<int>(0.2 * fs);
    for (int n = 0; n < n_settle + n_run; ++n) {
      double v[kL];
      for (int i = 0; i < kL; ++i) v[i] = 1e-3 * std::sin(2 * kPi * 750.0 * n / fs + i);
      T uhp[kL];
      drv.frame(v, uhp);
      if (n >= n_settle)
        for (int i = 0; i < kL; ++i) {
          const double ui = drv.sqrt_r * v[i];
          in2 += ui * ui;
          out2 += static_cast<double>(uhp[i]) * static_cast<double>(uhp[i]);
        }
    }
    CHECK(10 * std::log10(out2 / in2) <= -20.0);
  };
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    run(double{}, fs);
    run(float{}, fs);
  }
  bdsm::HeapArena arena(bdsm::HighBandDrive<double>::required_bytes(kL));
  bdsm::HighBandDrive<double> bad;
  CHECK(bad.init(arena, kL, 30000.0, 48000.0) == bdsm::Status::invalid_argument);
}

TEST_CASE("FdnTail per-band decay matches T60 = 3 ln 10 / (pi eta f) within 10%", "[fdn]") {
  // ADR-0002 9.3 item 4 (T60(f) = 2.2 / (eta f): 73, 55, 28 ms at 1.5, 2, 4 kHz). Measured on
  // the stored energy after a steady narrowband excitation, where the decay spans at least
  // two passes through the lines; above that the per-pass attenuation test above holds.
  bdsm::FdnTailParams p;
  OwnedFdn<double> o(p, 48000.0);
  for (const double fc : {1500.0, 2000.0, 3000.0, 4000.0, 6000.0}) {
    const double t60 = measured_t60(*o.fdn, fc), want = o.fdn->target_t60(fc);
    INFO("fc " << fc << " T60 " << t60 << " target " << want);
    CHECK(std::fabs(t60 / want - 1.0) <= 0.10);
  }
}

TEST_CASE("FdnTail output is independent of the block size", "[fdn]") {
  auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    bdsm::FdnTailParams p;
    const int frames = 4096;
    std::vector<T> drive(static_cast<std::size_t>(frames) * kL);
    {
      TestDriver<T> drv(1500.0, 48000.0);
      for (int n = 0; n < frames; ++n)
        drv.noise_frame(1e-3, drive.data() + static_cast<std::ptrdiff_t>(n) * kL);
    }
    auto render = [&](const std::vector<int>& blocks, bool audited, bool by_step) {
      OwnedFdn<T> o(p, 48000.0);
      std::vector<T> out(2 * static_cast<std::size_t>(frames));
      int at = 0;
      std::size_t bi = 0;
      while (at < frames) {
        const int len = std::min(blocks[bi++ % blocks.size()], frames - at);
        const T* d = drive.data() + static_cast<std::ptrdiff_t>(at) * kL;
        if (by_step) {
          for (int n = 0; n < len; ++n) {
            T m[2];
            o.fdn->step(d + static_cast<std::ptrdiff_t>(n) * kL, m);
            out[static_cast<std::size_t>(at + n)] = m[0];
            out[static_cast<std::size_t>(frames + at + n)] = m[1];
          }
        } else if (audited) {
          bdsm::FdnAudit au;
          o.fdn->process_audited(d, out.data() + at, out.data() + frames + at, len, au);
        } else {
          o.fdn->process(d, out.data() + at, out.data() + frames + at, len);
        }
        at += len;
      }
      return out;
    };
    const std::vector<T> ref = render({frames}, false, false);
    double level = 0;
    for (const T v : ref) level = std::max(level, static_cast<double>(std::fabs(v)));
    CHECK(level > 0.0);
    for (const int bs : {1, 7, 32, 128, 1024}) CHECK(render({bs}, false, false) == ref);
    CHECK(render({3, 250, 1, 77, 1024, 5}, false, false) == ref);
    CHECK(render({64}, true, false) == ref);  // the audit changes nothing
    CHECK(render({1}, false, true) == ref);   // step() is process() of one frame
  };
  run(double{});
  run(float{});
}

TEST_CASE("FdnTail is deterministic for a seed", "[fdn]") {
  auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    auto render = [](std::uint64_t seed) {
      bdsm::FdnTailParams p;
      p.seed = seed;
      OwnedFdn<T> o(p, 48000.0);
      std::vector<T> out(8192);
      T u[kL] = {};
      for (int i = 0; i < kL; ++i) u[i] = (i % 3 == 0) ? T(1) : T(-0.5);
      o.fdn->step(u, nullptr);
      o.fdn->process(nullptr, out.data(), nullptr, 8192);
      return out;
    };
    CHECK(render(3) == render(3));
    CHECK(render(3) != render(4));
  };
  run(double{});
  run(float{});
}

TEST_CASE("FdnTail coupling term averages out for a broadband drive", "[fdn]") {
  // The drive's work against the field already in the lines, 2 T y.u, has zero mean when u
  // is uncorrelated with the drive m_i samples earlier (broadband). Over 2 s of high-passed
  // noise its sum stays a small fraction of the incident energy.
  bdsm::FdnTailParams p;
  OwnedFdn<double> o(p, 48000.0);
  TestDriver<double> drv(p.board.modal_cutoff_hz, 48000.0);
  bdsm::FdnAudit au;
  double u[kL];
  for (int n = 0; n < 96000; ++n) {
    drv.noise_frame(1e-3, u);
    o.fdn->process_audited(u, nullptr, nullptr, 1, au);
  }
  INFO("coupling / input " << au.coupling / au.input);
  CHECK(std::fabs(au.coupling) <= 0.01 * au.input);
}

TEST_CASE("FdnTail measurements", "[.][fdn-measure]") {
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    bdsm::FdnTailParams p;
    OwnedFdn<double> o(p, fs);
    auto& f = *o.fdn;
    std::printf("fs %.0f: total delay %d (n fs = %.1f), sections %d, fit error %.4f\nlines:", fs,
                f.total_delay(), p.board.modal_density_per_hz * fs, f.sections(), f.fit_error());
    for (int i = 0; i < kL; ++i) std::printf(" %d", f.line_length(i));
    std::printf("\n");
    for (const double fc : {1500.0, 2000.0, 3000.0, 4000.0, 6000.0, 8000.0, 10000.0, 12000.0}) {
      const double t60 = measured_t60(f, fc), want = f.target_t60(fc);
      std::printf("  %6.0f Hz: T60 %.2f ms, target %.2f ms, ratio %.4f\n", fc, 1e3 * t60, 1e3 * want,
                  t60 / want);
    }
  }
  // Lossless drift over 200k free steps, and the coupling share under a broadband drive.
  auto drift = [](auto tag) {
    using T = decltype(tag);
    bdsm::FdnTailParams p;
    p.lossless = true;
    OwnedFdn<T> o(p, 48000.0);
    Noise nz{7};
    T u[kL];
    for (int n = 0; n < 4000; ++n) {
      for (T& x : u) x = static_cast<T>(nz.next());
      o.fdn->step(u, nullptr);
    }
    const double e0 = o.fdn->energy();
    for (int n = 0; n < 200; ++n) o.fdn->process(nullptr, nullptr, nullptr, 1000);
    return (o.fdn->energy() - e0) / e0;
  };
  std::printf("lossless drift over 200k steps: double %.3g, float %.3g\n", drift(double{}), drift(float{}));
  for (const double vrms : {1e-3, 1e-1}) {
    bdsm::FdnTailParams p;
    OwnedFdn<double> o(p, 48000.0);
    TestDriver<double> drv(p.board.modal_cutoff_hz, 48000.0);
    bdsm::FdnAudit au;
    double u[kL];
    for (int n = 0; n < 96000; ++n) {
      drv.noise_frame(vrms, u);
      o.fdn->process_audited(u, nullptr, nullptr, 1, au);
    }
    std::printf(
        "2 s of noise, vbar rms %g m/s: input %.4g J, coupling / input %.4f, dissipated / input %.4f\n", vrms,
        au.input, au.coupling / au.input, au.dissipated / au.input);
  }
  // Tonal drives (a partial above f_N on every segment, seeded phases): the coupling is the
  // drive's work against the field it already built, so here it need not average out.
  for (const double ft : {1700.0, 2500.0, 4100.0, 7300.0}) {
    bdsm::FdnTailParams p;
    OwnedFdn<double> o(p, 48000.0);
    bdsm::FdnAudit au;
    double u[kL];
    for (int n = 0; n < 48000; ++n) {
      for (int i = 0; i < kL; ++i) u[i] = std::sin(2 * kPi * ft * n / 48000.0 + 0.7 * i * i);
      o.fdn->process_audited(u, nullptr, nullptr, 1, au);
    }
    std::printf("1 s of a %.0f Hz tone on every line: coupling / input %+.4f\n", ft, au.coupling / au.input);
  }
}

// ---------------------------------------------------------------------------------------
// 32 lines: the bridge's network, one line per high-band element (ADR-0002 5.7)

namespace {

/// The bridge's network: 32 lines on the stand-in's density (n 0.0611) with BridgeKey's spread, which at 48
/// kHz widens from 0.5 to 0.73: lines of 19 to 181 samples.
bdsm::FdnTailParams params32() {
  bdsm::FdnTailParams p;
  p.lines = 32;
  p.length_spread = 0.5;
  p.max_length_spread = bdsm::fdn::kMaxLengthSpread;
  p.board.modal_density_per_hz = 0.0611;
  return p;
}

/// The network of a board with more modes, the stand-in as it was until 2026-12-23 (n 0.1617), its spread
/// held at 0.5: that has a set at 48 kHz and none at 22.05 kHz.
bdsm::FdnTailParams params32_dense() {
  bdsm::FdnTailParams p = params32();
  p.max_length_spread = 0.0;
  p.board.modal_density_per_hz = 0.1617;
  return p;
}

}  // namespace

TEST_CASE("FdnTail 32 lines: distinct primes summing to n fs, refused counts, the scale", "[fdn][fdn32]") {
  // Every total from 4200 to 20000 (step 37) at spread 0.5 and seeds 1-3 has a set within 2
  // samples; 16 and 32 are the only counts.
  int refused = 0, wrong = 0, tried = 0;
  for (int total = 4200; total <= 20000; total += 37)
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
      int m[32] = {};
      ++tried;
      if (bdsm::fdn::line_lengths(total, 0.5, seed, std::span<int>(m, 32)) != bdsm::Status::ok) {
        ++refused;
        continue;
      }
      int sum = 0;
      for (int i = 0; i < 32; ++i) {
        sum += m[i];
        for (int j = 0; j < i; ++j) wrong += m[i] == m[j] ? 1 : 0;
      }
      wrong += std::abs(sum - total) > bdsm::fdn::kLengthSlack ? 1 : 0;
    }
  INFO(tried << " sets tried");
  CHECK(refused == 0);
  CHECK(wrong == 0);
  int m24[24] = {};
  CHECK(bdsm::fdn::line_lengths(7763, 0.5, 1, std::span<int>(m24, 24)) == bdsm::Status::invalid_argument);
  int m32[32] = {};
  CHECK(bdsm::fdn::line_lengths(32 * 31, 0.5, 1, std::span<int>(m32, 32)) == bdsm::Status::invalid_argument);
  // The feedback's scale: 32 s^2 <= 1 exactly, and the next value up would exceed it.
  const float sf = bdsm::fdn::hadamard_scale<float>(32);
  const double sd = bdsm::fdn::hadamard_scale<double>(32);
  CHECK(std::fma(32.0 * static_cast<double>(sf), static_cast<double>(sf), -1.0) <= 0.0);
  const float sf_up = std::nextafter(sf, 1.0f);
  CHECK(std::fma(32.0 * static_cast<double>(sf_up), static_cast<double>(sf_up), -1.0) > 0.0);
  CHECK(std::fma(32.0 * sd, sd, -1.0) <= 0.0);
  CHECK(std::fabs(sd * std::sqrt(32.0) - 1.0) < 1e-15);
  CHECK(bdsm::fdn::hadamard_scale<float>(16) == 0.25f);
  // The default taps: orthogonal and of unit norm on 32 lines.
  double taps[2][32];
  bdsm::fdn::default_mic_taps(5, 32, taps);
  double n0 = 0, n1 = 0, dot = 0;
  for (int i = 0; i < 32; ++i) {
    n0 += taps[0][i] * taps[0][i];
    n1 += taps[1][i] * taps[1][i];
    dot += taps[0][i] * taps[1][i];
  }
  CHECK(std::fabs(n0 - 1.0) < 1e-15);
  CHECK(std::fabs(n1 - 1.0) < 1e-15);
  CHECK(std::fabs(dot) < 1e-15);
  // The stand-in's network at 48 and 96 kHz, at 44.1 kHz on the 2800 samples that a BridgeKey raises it to
  // (kMinNetworkSamples), and the denser board's.
  auto network = [](auto tag, const bdsm::FdnTailParams& p, double fs) {
    using T = decltype(tag);
    const double n = p.board.modal_density_per_hz;
    INFO((sizeof(T) == 4 ? "float" : "double") << " at " << fs << " Hz, n " << n);
    OwnedFdn<T> o(p, fs);
    CHECK(o.fdn->lines() == 32);
    CHECK(std::abs(o.fdn->total_delay() - static_cast<int>(std::lround(n * fs))) <= 2);
    CHECK(o.fdn->feedback_loss() >= 0.0);
    CHECK(o.fdn->feedback_loss() < 1e-6);
  };
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    bdsm::FdnTailParams p = params32();
    p.board.modal_density_per_hz = std::max(p.board.modal_density_per_hz, 2800.0 / fs);
    for (const bdsm::FdnTailParams& q : {p, params32_dense()}) {
      network(double{}, q, fs);
      network(float{}, q, fs);
    }
  }
}

TEST_CASE("FdnTail 32 lines: lossless energy and the per-step balance", "[fdn][fdn32]") {
  // Lossless: the stored energy changes per step only by rounding and the stored scale's
  // shortfall (1 - 32 s^2 per pass, booked as dissipation): over 200k steps it can only fall,
  // by at most that per pass. Driven and lossy: every audited step closes to 64 rounding units.
  auto lossless = [](auto tag) {
    using T = decltype(tag);
    bdsm::FdnTailParams p = params32();
    p.lossless = true;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    Noise nz{7};
    T u[32];
    for (int n = 0; n < 4000; ++n) {
      for (T& x : u) x = static_cast<T>(nz.next());
      f.step(u, nullptr);
    }
    const double e0 = f.energy();
    double worst = 0.0;
    for (int n = 0; n < 2000; ++n) {
      const double before = f.energy();
      bdsm::FdnAudit au;
      f.process_audited(nullptr, nullptr, nullptr, 1, au);
      CHECK(au.dissipated >= 0.0);
      worst = std::max(worst, rounding_units<T>((f.energy() - before) + au.dissipated, au.gross, before));
    }
    for (int n = 2000; n < 200000; n += 1000) f.process(nullptr, nullptr, nullptr, 1000);
    const double passes = 200000.0 * 32.0 / f.total_delay();
    const double change = (f.energy() - e0) / e0;
    std::printf(
        "[fdn] 32 lines lossless (%s): relative change %.2e over 200k steps (%.0f passes, scale shortfall "
        "%.2e "
        "per pass); worst step %.1f rounding units\n",
        sizeof(T) == 4 ? "float" : "double", change, passes, f.feedback_loss(), worst);
    INFO("relative change " << change << ", feedback loss " << f.feedback_loss() << " per pass, " << passes
                            << " passes; worst step residual " << worst << " rounding units");
    CHECK(change <= 64.0 * static_cast<double>(std::numeric_limits<T>::epsilon()));
    CHECK(change >= -(passes * f.feedback_loss() + 1e-5));
    CHECK(worst <= 64.0);
  };
  lossless(double{});
  lossless(float{});
  auto driven = [](auto tag) {
    using T = decltype(tag);
    const bdsm::FdnTailParams p = params32();
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    TestDriver<T> drv(p.board.modal_cutoff_hz, 48000.0, 32);
    T u[32];
    double worst = 0.0;
    for (int n = 0; n < 30000; ++n) {
      const bool on = n < 20000;
      if (on) drv.noise_frame(1e-3, u);
      const double before = f.energy();
      bdsm::FdnAudit au;
      f.process_audited(on ? u : nullptr, nullptr, nullptr, 1, au);
      const double resid = (f.energy() - before) - (au.input + au.coupling - au.dissipated);
      worst = std::max(worst, rounding_units<T>(resid, au.gross, before));
      CHECK(au.dissipated >= 0.0);
    }
    INFO("worst residual " << worst << " rounding units");
    CHECK(worst <= 64.0);
  };
  driven(double{});
  driven(float{});
}

TEST_CASE(
    "FdnTail 32 lines: the stored scale's shortfall is booked; the lossless audit closes over 100k steps",
    "[fdn][fdn32]") {
  // The float network's stored scale s has 32 s^2 = 1 - 3.4e-8: each pass loses that share of
  // the energy through the matrix, and the audit books it as dissipation (1 - L s^2) ||x||^2.
  // Per step that is below the rounding the per-step check allows (64 units), so a lost booking
  // shows only over many steps: lossless and undriven, the energy's fall must equal the booked
  // dissipation, summed. Double's shortfall is a rounding unit or less; there too the sums agree.
  auto run = [](auto tag) {
    using T = decltype(tag);
    bdsm::FdnTailParams p = params32();
    p.lossless = true;
    OwnedFdn<T> o(p, 48000.0);
    auto& f = *o.fdn;
    Noise nz{3};
    T u[32];
    for (int n = 0; n < 4000; ++n) {
      for (T& x : u) x = static_cast<T>(nz.next());
      f.step(u, nullptr);
    }
    const double e0 = f.energy();
    bdsm::FdnAudit au;
    constexpr int kSteps = 100000;
    for (int n = 0; n < kSteps; n += 1000) f.process_audited(nullptr, nullptr, nullptr, 1000, au);
    const double fall = e0 - f.energy();
    const double passes = static_cast<double>(kSteps) * 32.0 / f.total_delay();
    const double residual = (f.energy() - e0) + au.dissipated;  // input and coupling are 0
    std::printf(
        "[fdn] 32 lines lossless (%s), %d steps (%.0f passes): the energy fell %.3e of itself, the booked "
        "dissipation %.3e, residual %.2e (shortfall %.2e per pass)\n",
        sizeof(T) == 4 ? "float" : "double", kSteps, passes, fall / e0, au.dissipated / e0, residual / e0,
        f.feedback_loss());
    CHECK(au.input == 0.0);
    CHECK(au.coupling == 0.0);
    if constexpr (sizeof(T) == 4) {
      REQUIRE(f.feedback_loss() > 1e-8);
      // The booked sum is the shortfall per pass times the passes, to a few percent (the energy
      // per pass is not constant), and the energy's fall matches it to 5% of itself.
      CHECK(au.dissipated / e0 > 0.8 * passes * f.feedback_loss());
      CHECK(au.dissipated / e0 < 1.2 * passes * f.feedback_loss());
      CHECK(std::fabs(residual) < 0.05 * au.dissipated);
    } else {
      CHECK(std::fabs(residual) < 1e-12 * e0);
    }
  };
  run(float{});
  run(double{});
}

TEST_CASE("FdnTail 32 lines: the input is the high-pass's energy to the bit; decay, blocks, seeds",
          "[fdn][fdn32]") {
  const bdsm::FdnTailParams p = params32();
  auto input = [&p](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    OwnedFdn<T> o(p, 48000.0);
    TestDriver<T> drv(p.board.modal_cutoff_hz, 48000.0, 32);
    double booked = 0.0;
    bdsm::FdnAudit au;
    for (int n = 0; n < 4096; ++n) {
      T u[32];
      drv.noise_frame(2e-3, u);
      booked += drv.hp.last_energy();  // the bridge's number for this frame
      CHECK(bdsm::FdnTail<T>::drive_energy(u, 32, 1.0 / 48000.0) == drv.hp.last_energy());
      o.fdn->process_audited(u, nullptr, nullptr, 1, au);
    }
    CHECK(au.input == booked);
  };
  input(double{});
  input(float{});
  {
    OwnedFdn<double> o(p, 48000.0);
    for (const double fc : {1500.0, 2000.0, 3000.0, 4000.0, 6000.0}) {
      const double t60 = measured_t60(*o.fdn, fc), want = o.fdn->target_t60(fc);
      INFO("fc " << fc << " T60 " << t60 << " target " << want);
      CHECK(std::fabs(t60 / want - 1.0) <= 0.10);
    }
  }
  auto blocks_and_seeds = [&p](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    const int frames = 4096;
    std::vector<T> drive(static_cast<std::size_t>(frames) * 32);
    {
      TestDriver<T> drv(1500.0, 48000.0, 32);
      for (int n = 0; n < frames; ++n)
        drv.noise_frame(1e-3, drive.data() + static_cast<std::ptrdiff_t>(n) * 32);
    }
    auto render = [&](int block, std::uint64_t seed) {
      bdsm::FdnTailParams q = p;
      q.seed = seed;
      OwnedFdn<T> o(q, 48000.0);
      std::vector<T> out(2 * static_cast<std::size_t>(frames));
      for (int at = 0; at < frames; at += block) {
        const int len = std::min(block, frames - at);
        o.fdn->process(drive.data() + static_cast<std::ptrdiff_t>(at) * 32, out.data() + at,
                       out.data() + frames + at, len);
      }
      return out;
    };
    const std::vector<T> ref = render(frames, 1);
    for (const int bs : {1, 7, 32, 128, 1000}) CHECK(render(bs, 1) == ref);
    CHECK(render(64, 1) == ref);
    CHECK(render(64, 2) != ref);
  };
  blocks_and_seeds(double{});
  blocks_and_seeds(float{});
}

namespace {

/// The status configure() returns for p on a network of capacity_for(n, fs) at fs (64 samples
/// where that is 0: n not a density), its spread and lengths (empty unless configured).
struct Configured {
  bdsm::Status status = bdsm::Status::not_ready;
  double spread = 0.0;
  std::vector<int> lens;
};

template <class T>
Configured configure_at(const bdsm::FdnTailParams& p, double fs) {
  Configured c;
  const int cap = std::max(bdsm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs), 64);
  bdsm::HeapArena arena(bdsm::FdnTail<T>::required_bytes(cap));
  auto f = std::make_unique<bdsm::FdnTail<T>>();
  if (f->init(arena, cap, fs) != bdsm::Status::ok) return c;
  c.status = f->configure(p);
  if (f->configured()) {
    c.spread = f->length_spread();
    for (int i = 0; i < f->lines(); ++i) c.lens.push_back(f->line_length(i));
  }
  return c;
}

}  // namespace

TEST_CASE("FdnTail max_length_spread: the first spread of the 0.01 grid that has a set", "[fdn][fdn32]") {
  // A spread of 0.5 (bridge_key_fdn_defaults) has no set of 32 lines for fewer than about 4120 samples, and
  // the denser board has 3565 at 22.05 kHz. With max_length_spread the network takes the first spread of
  // 0.5, 0.5 + k 0.01 (capped at the max) that has one.
  const double fs = 22050.0;
  bdsm::FdnTailParams p = params32_dense();
  const int total = static_cast<int>(std::lround(p.board.modal_density_per_hz * fs));
  REQUIRE(total == 3565);
  auto grid = [](int k) {
    return std::min(0.5 + k * bdsm::fdn::kLengthSpreadStep, bdsm::fdn::kMaxLengthSpread);
  };
  int first = -1;
  std::vector<int> want(32);
  for (int k = 0; k <= 40 && first < 0; ++k)
    if (bdsm::fdn::line_lengths(total, grid(k), p.seed, std::span<int>(want)) == bdsm::Status::ok) first = k;
  REQUIRE(first > 0);  // 0.5 itself has no set
  std::printf("[fdn32] n fs = %d at 22.05 kHz: spread 0.5 has no set of 32 lines, %.2f the first that has\n",
              total, grid(first));
  p.max_length_spread = 0.9;
  for (const auto& c : {configure_at<float>(p, fs), configure_at<double>(p, fs)}) {
    CHECK(c.status == bdsm::Status::ok);
    CHECK(c.spread == grid(first));
    CHECK(c.lens == want);
  }
  CHECK(bdsm::FdnTail<float>::validate(p, fs) == bdsm::Status::ok);
  int sum = 0;
  for (std::size_t i = 0; i < want.size(); ++i) {
    sum += want[i];
    for (std::size_t j = 0; j < i; ++j) CHECK(want[i] != want[j]);
  }
  CHECK(std::abs(sum - total) <= bdsm::fdn::kLengthSlack);
  // The wider spread keeps the board's decay: T60 per band within 10% of 3 ln 10 / (pi eta f),
  // as at 48 kHz, through the band the fit covers here (to 0.35 fs = 7.7 kHz).
  {
    OwnedFdn<double> o(p, fs);
    REQUIRE(o.fdn->length_spread() == grid(first));
    std::printf("[fdn32] the network at 22.05 kHz, spread %.2f: %d sections, fit error %.4f\n",
                o.fdn->length_spread(), o.fdn->sections(), o.fdn->fit_error());
    CHECK(o.fdn->fit_error() <= p.fit_tolerance);
    for (const double fc : {1500.0, 2000.0, 3000.0, 4000.0, 6000.0}) {
      const double t60 = measured_t60(*o.fdn, fc), target = o.fdn->target_t60(fc);
      std::printf("[fdn32]   %.0f Hz: T60 %.4f s, target %.4f s (%+.1f%%)\n", fc, t60, target,
                  100.0 * (t60 / target - 1.0));
      INFO("fc " << fc << " T60 " << t60 << " target " << target);
      CHECK(std::fabs(t60 / target - 1.0) <= 0.10);
    }
  }
  // A max at the grid point before the first: refused, as without one (max 0); at the first: ok.
  for (const double max : {0.0, grid(first - 1), grid(first)}) {
    p.max_length_spread = max;
    const bdsm::Status want_status = max == grid(first) ? bdsm::Status::ok : bdsm::Status::invalid_argument;
    INFO("max_length_spread " << max);
    CHECK(configure_at<float>(p, fs).status == want_status);
    CHECK(bdsm::FdnTail<float>::validate(p, fs) == want_status);
    CHECK(bdsm::FdnTail<double>::validate(p, fs) == want_status);
  }
  // A max below length_spread tries length_spread alone.
  p.length_spread = 0.52;
  p.max_length_spread = 0.51;
  CHECK(configure_at<float>(p, fs).status == bdsm::Status::invalid_argument);

  // Where length_spread has a set (48 kHz) the max changes nothing: the same network.
  {
    bdsm::FdnTailParams q = params32_dense();
    OwnedFdn<float> a(q, 48000.0);
    q.max_length_spread = 0.9;
    OwnedFdn<float> b(q, 48000.0);
    CHECK(a.fdn->length_spread() == 0.5);
    CHECK(b.fdn->length_spread() == 0.5);
    CHECK(a.fdn->total_delay() == b.fdn->total_delay());
    CHECK(a.fdn->sections() == b.fdn->sections());
    CHECK(a.fdn->fit_error() == b.fdn->fit_error());
    for (int i = 0; i < 32; ++i) {
      CHECK(a.fdn->line_length(i) == b.fdn->line_length(i));
      for (const double f : {100.0, 1500.0, 6000.0, 16000.0})
        CHECK(a.fdn->line_gain(i, f) == b.fdn->line_gain(i, f));
      CHECK(a.fdn->mic_tap(0, i) == b.fdn->mic_tap(0, i));
      CHECK(a.fdn->mic_tap(1, i) == b.fdn->mic_tap(1, i));
    }
    q.length_spread = 0.6;
    q.max_length_spread = 0.5;  // below: 0.6 alone, which has a set
    OwnedFdn<float> c(q, 48000.0);
    CHECK(c.fdn->length_spread() == 0.6);
  }
  // Spreads out of [0, 0.9] are refused, also where widening would reach a set.
  for (const auto& [spread, max] :
       {std::pair{0.5, std::numeric_limits<double>::quiet_NaN()}, std::pair{0.5, -0.01}, std::pair{0.5, 0.91},
        std::pair{-0.1, 0.9}, std::pair{0.95, 0.9},
        std::pair{std::numeric_limits<double>::quiet_NaN(), 0.9}}) {
    bdsm::FdnTailParams q = params32_dense();
    q.length_spread = spread;
    q.max_length_spread = max;
    INFO("length_spread " << spread << ", max_length_spread " << max);
    CHECK(configure_at<float>(q, 48000.0).status == bdsm::Status::invalid_argument);
    CHECK(bdsm::FdnTail<float>::validate(q, 48000.0) == bdsm::Status::invalid_argument);
  }
}

TEST_CASE("FdnTail::validate is configure()'s refusals, without an arena or the fit", "[fdn]") {
  // validate(p, fs) is ok exactly when configure(p) builds the network on a network initialized
  // at fs with capacity_for(n, fs) samples: for each refusal configure() makes, and for random
  // parameter sets around their limits, at three rates, in float and double.
  auto agree = [](const bdsm::FdnTailParams& p, double fs, const char* what, bool both_types = true) {
    const Configured f = configure_at<float>(p, fs);
    const Configured d = both_types ? configure_at<double>(p, fs) : f;
    const bdsm::Status vf = bdsm::FdnTail<float>::validate(p, fs);
    const bdsm::Status vd = bdsm::FdnTail<double>::validate(p, fs);
    INFO(what << " at " << fs << " Hz: configure " << static_cast<int>(f.status) << " / "
              << static_cast<int>(d.status) << ", validate " << static_cast<int>(vf) << " / "
              << static_cast<int>(vd));
    CHECK((vf == bdsm::Status::ok || vf == bdsm::Status::invalid_argument));
    CHECK(vf == vd);
    CHECK((vf == bdsm::Status::ok) == (f.status == bdsm::Status::ok));
    CHECK((vd == bdsm::Status::ok) == (d.status == bdsm::Status::ok));
    CHECK((f.status == bdsm::Status::ok || f.status == bdsm::Status::invalid_argument));
    return vf == bdsm::Status::ok;
  };
  int accepted = 0, refused = 0;
  auto count = [&](bool ok) { ++(ok ? accepted : refused); };
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  for (const double fs : {16000.0, 22050.0, 48000.0}) {
    count(agree(bdsm::FdnTailParams{}, fs, "the defaults"));
    count(agree(params32(), fs, "the bridge's network"));
    count(agree(params32_dense(), fs, "32 lines at spread 0.5"));
    // Each of configure()'s refusals, a few accepted variants, from the denser board's network.
    struct Edit {
      const char* what;
      void (*apply)(bdsm::FdnTailParams&, double rate);
    };
    const Edit edits[] = {
        {"n 0", [](bdsm::FdnTailParams& p, double) { p.board.modal_density_per_hz = 0.0; }},
        {"n NaN", [](bdsm::FdnTailParams& p, double) { p.board.modal_density_per_hz = kNaN; }},
        {"n inf", [](bdsm::FdnTailParams& p, double) { p.board.modal_density_per_hz = kInf; }},
        {"n fs below 32 x 32", [](bdsm::FdnTailParams& p, double) { p.board.modal_density_per_hz = 0.02; }},
        {"eta < 0", [](bdsm::FdnTailParams& p, double) { p.board.loss_factor = -0.01; }},
        {"eta > 1", [](bdsm::FdnTailParams& p, double) { p.board.loss_factor = 1.5; }},
        {"eta the least subnormal",
         [](bdsm::FdnTailParams& p, double) {
           p.board.loss_factor = std::numeric_limits<double>::denorm_min();
         }},
        {"eta 0 (lossless)", [](bdsm::FdnTailParams& p, double) { p.board.loss_factor = 0.0; }},
        {"f_N 0", [](bdsm::FdnTailParams& p, double) { p.board.modal_cutoff_hz = 0.0; }},
        {"f_N at Nyquist", [](bdsm::FdnTailParams& p, double rate) { p.board.modal_cutoff_hz = 0.5 * rate; }},
        {"floor at Nyquist", [](bdsm::FdnTailParams& p, double rate) { p.floor_hz = 0.5 * rate; }},
        {"fit_lo_hz 1e-320", [](bdsm::FdnTailParams& p, double) { p.fit_lo_hz = 1e-320; }},
        {"fit_hi_hz below the band", [](bdsm::FdnTailParams& p, double) { p.fit_hi_hz = 900.0; }},
        {"fit_tolerance 0", [](bdsm::FdnTailParams& p, double) { p.fit_tolerance = 0.0; }},
        {"sections -1", [](bdsm::FdnTailParams& p, double) { p.sections = -1; }},
        {"sections 13", [](bdsm::FdnTailParams& p, double) { p.sections = bdsm::fdn::kMaxSections + 1; }},
        {"sections 2", [](bdsm::FdnTailParams& p, double) { p.sections = 2; }},
        {"24 lines", [](bdsm::FdnTailParams& p, double) { p.lines = 24; }},
        {"spread 0.5 held", [](bdsm::FdnTailParams& p, double) { p.max_length_spread = 0.0; }},
        {"spread 0.3 held",
         [](bdsm::FdnTailParams& p, double) {
           p.length_spread = 0.3;
           p.max_length_spread = 0.0;
         }},
        {"lossless, eta the least subnormal",
         [](bdsm::FdnTailParams& p, double) {
           p.lossless = true;
           p.board.loss_factor = std::numeric_limits<double>::denorm_min();
         }},
        {"the draft board's n, spread 0.5 held",
         [](bdsm::FdnTailParams& p, double) {
           p.board.modal_density_per_hz = 0.1318;
           p.max_length_spread = 0.0;
         }},
    };
    for (const Edit& e : edits) {
      bdsm::FdnTailParams p = params32_dense();
      p.max_length_spread = 0.9;
      e.apply(p, fs);
      count(agree(p, fs, e.what));
    }
  }
  // Random parameter sets around the limits: each field its default with probability 0.6.
  Noise rng{12345};
  auto pick = [&](double def, std::initializer_list<double> others) {
    if (rng.next() < 0.2) return def;  // next() is uniform in [-1, 1): 0.6 below 0.2
    const auto i = static_cast<std::size_t>((rng.next() + 1.0) * 0.5 * static_cast<double>(others.size()));
    return *(others.begin() + std::min(i, others.size() - 1));
  };
  for (int draw = 0; draw < 100; ++draw) {
    const double fs = pick(48000.0, {16000.0, 22050.0, 24000.0, 96000.0});
    bdsm::FdnTailParams p;
    p.lines = static_cast<int>(pick(32.0, {16.0, 24.0}));
    p.board.modal_density_per_hz = pick(0.1617, {0.03, 0.0611, 0.1318, 0.3, 0.0});
    p.board.loss_factor = pick(0.02, {0.0, 0.2, 1.0, 1.01});
    p.board.modal_cutoff_hz = pick(1500.0, {400.0, 5000.0, 0.499 * fs, 0.5 * fs});
    p.floor_hz = pick(0.0, {100.0, 1500.0, 0.499 * fs, 0.5 * fs});
    p.fit_lo_hz = pick(0.0, {300.0, 4000.0, 1e-320});
    p.fit_hi_hz = pick(16000.0, {2500.0, 600.0, 0.5 * fs});
    p.fit_tolerance = pick(0.05, {0.3, 0.0});
    p.sections = static_cast<int>(pick(0.0, {1.0, 6.0, 12.0, 13.0, -1.0}));
    p.length_spread = pick(0.5, {0.0, 0.3, 0.9, 0.91});
    p.max_length_spread = pick(0.9, {0.0, 0.6, 0.91});
    p.lossless = pick(0.0, {1.0}) != 0.0;
    p.seed = static_cast<std::uint64_t>(pick(1.0, {2.0, 3.0}));
    count(agree(p, fs, "a random set", false));
  }
  std::printf("[fdn] validate against configure: %d sets accepted, %d refused, all agreeing\n", accepted,
              refused);
  CHECK(accepted >= 20);
  CHECK(refused >= 40);
  // init()'s rate, which validate checks as well.
  for (const double fs : {0.0, -48000.0, kNaN, 1e7}) {
    CHECK(bdsm::FdnTail<float>::validate(params32(), fs) == bdsm::Status::invalid_argument);
    bdsm::HeapArena arena(bdsm::FdnTail<float>::required_bytes(8000));
    bdsm::FdnTail<float> f;
    CHECK(f.init(arena, 8000, fs) == bdsm::Status::invalid_argument);
  }
}
