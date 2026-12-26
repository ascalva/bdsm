// -- Tests / LiveBody: the live board under strings, against the same board written out ---------------------
// OBJECT:    the tests of bdsm/assemblies/live_body.hpp and bdsm/assemblies/own_blocks.hpp: how the strings'
//            ends move, the forces on them, the sound and the energy, held against the engine's own bank with
//            every mode at every string, which is solved with one matrix between all ends.
// INVARIANT: the reference knows no points, rows, bands or sets: it has the modes' weights at the ends, and
//            solves (1 + Y Z) d = a - Y R for all ends together; both sides start from one state and are
//            pulled alike.
// ENFORCED:  by construction (each case names its bound, and what was measured on 2026-12-25 beside it).
// SEE:       bdsm/assemblies/live_body.hpp (the overview: what is solved, and in which order);
//            made_live_board.hpp (the boards); test_live_blocks.cpp (the modes below the split by
//            themselves); test_live_board.cpp (the table, and the board written out).
//
// Why it matters. A string's end moves with some 200 modes through three matrices, and the forces go the same
// way back, are solved for in the middle, and reach the modes up to twelve samples later. A sign or an index
// that is wrong in one place of this gives a board that still rings. Written out, the same board is one
// matrix, and nothing of the way is left.
//
// The strings here are only what a sample asks of them: a number Z for each end, by which it answers a change
// of its speed, and a pull R.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"

#include "made_live_board.hpp"

// A build with a sanitizer (clang's spelling, then GCC's) takes some 70 times as long: there every run is a
// twentieth as long, and no board has the real one's size.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define BDSMTEST_LIVE_BODY_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(BDSMTEST_LIVE_BODY_SANITIZED)
#define BDSMTEST_LIVE_BODY_SANITIZED 1
#endif

namespace {

#if defined(BDSMTEST_LIVE_BODY_SANITIZED)
constexpr int kShorter = 20;  ///< runs are this many times shorter than the claims say
#else
constexpr int kShorter = 1;
#endif

using bdsm::LiveAtEveryString;
using bdsm::LiveBoard;
using bdsm::LiveBody;
using bdsm::Status;
using bdsmtest::MadeLive;
constexpr double kTwoPi = 2.0 * bdsmtest::kPi;
constexpr int kB = LiveBody::kSamples;

/// i as an index.
std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// Boards, and what strings do to them
// ===========================================================================================================

/// A made live board at a sample rate, written out in the engine's bank with a port for every string's end,
/// and strings on it.
struct Made {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory, of_bank;
  LiveBoard board;
  bdsm::ModalBank<double> bank;
  int ends = 0;
  std::vector<double> z;      ///< the strings' Z [N s/m]
  std::vector<double> y, lu;  ///< [ends][ends]: Y, and 1 + Y Z factored
  std::vector<int> pivot;     ///< its exchanges
  std::vector<double> e, d;   ///< the last sample's forces and moves
  std::vector<double> sound;  ///< ... and pressures
  double work = 0.0;          ///< ... and what the forces put in [J]

  explicit Made(unsigned seed, double fs = 48000.0, const MadeLive::Size& size = {})
      : file(MadeLive(seed, size).table().file()) {
    REQUIRE(table.open(file) == Status::ok);
    memory = std::make_unique<bdsm::HeapArena>(LiveBoard::required_bytes(table));
    REQUIRE(board.init(*memory, table, fs) == Status::ok);
    const LiveAtEveryString all(board);
    ends = 2 * board.strings();
    of_bank =
        std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<double>::required_bytes(all.modes(), ends, 0));
    REQUIRE(bank.init(*of_bank, all.modes(), ends, fs, 0) == Status::ok);
    std::vector<double> w(at(all.modes()));
    for (int n = 0; n < all.modes(); ++n) bank.set_mode(n, coefficients(n));
    y.assign(at(ends * ends), 0.0);
    std::vector<double> weight(at(ends) * w.size());
    for (int i = 0; i < ends; ++i) {
      all.weights(i, w.data());
      std::copy(w.begin(), w.end(), weight.begin() + static_cast<std::ptrdiff_t>(at(i) * w.size()));
      for (int n = 0; n < all.modes(); ++n) bank.set_weight(i, n, w[at(n)]);
    }
    bank.prepare();
    for (int i = 0; i < ends; ++i)
      for (int j = 0; j < ends; ++j)
        for (std::size_t n = 0; n < w.size(); ++n)
          y[at(i * ends + j)] += weight[at(i) * w.size() + n] * weight[at(j) * w.size() + n] *
                                 coefficients(static_cast<int>(n)).y0;
    e.resize(at(ends)), d.resize(at(ends)), sound.resize(at(board.mics()));
    // Strings from hardly there to heavier than any real one, and one that answers nothing.
    std::mt19937_64 rng(seed + 100);
    std::uniform_real_distribution<double> power(-1.0, 2.5);
    for (int i = 0; i < ends; ++i) z.push_back(i == 3 ? 0.0 : std::pow(10.0, power(rng)));
    factor();
  }
  /// The step of the written-out board's mode n.
  [[nodiscard]] bdsm::ModeCoeffs coefficients(int n) const {
    return n < board.modes() ? board.mode(n) : board.own_mode((n - board.modes()) % board.own_modes());
  }
  /// 1 + Y Z for the strings z.
  void factor() {
    lu = y;
    for (int i = 0; i < ends; ++i)
      for (int j = 0; j < ends; ++j)
        lu[at(i * ends + j)] = (i == j ? 1.0 : 0.0) + y[at(i * ends + j)] * z[at(j)];
    pivot.resize(at(ends));
    REQUIRE(bdsm::la::lu_factor(lu.data(), ends, pivot.data()));
  }
  /// A random state, some millimetres a second.
  void stir(unsigned seed) {
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> g;
    for (int n = 0; n < bank.modes(); ++n) {
      const double omega = std::sqrt(bank.stiffness(n) / bank.mass(n));
      bank.set_state(n, 1e-3 * g(rng) / omega, 1e-3 * g(rng));
    }
  }
  /// One sample under the pull r: the moves d of all ends at once, the forces, the bank's step, the sound.
  void step(const std::vector<double>& r) {
    std::vector<double> before(at(bank.modes()));
    for (int n = 0; n < bank.modes(); ++n) before[at(n)] = bank.velocity(n);
    bank.free_pass(nullptr);
    std::vector<double> x(at(ends));
    for (int i = 0; i < ends; ++i) {
      x[at(i)] = bank.flow_free(i) - bank.flow_now(i);
      for (int j = 0; j < ends; ++j) x[at(i)] -= y[at(i * ends + j)] * r[at(j)];
    }
    bdsm::la::lu_solve(lu.data(), pivot.data(), ends, x.data());
    work = 0.0;
    for (int i = 0; i < ends; ++i) e[at(i)] = -(z[at(i)] * x[at(i)] + r[at(i)]);
    std::vector<double> start(at(ends));
    for (int i = 0; i < ends; ++i) start[at(i)] = bank.flow_now(i);
    bank.apply(e.data());
    for (int i = 0; i < ends; ++i) {
      d[at(i)] = bank.flow_end(i) - start[at(i)];
      work += 0.5 / board.fs() * e[at(i)] * (bank.flow_end(i) + start[at(i)]);
    }
    const LiveAtEveryString all(board);
    for (std::size_t j = 0; j < sound.size(); ++j) {
      const int mic = static_cast<int>(j);
      sound[j] = 0.0;
      for (int n = 0; n < bank.modes(); ++n)
        sound[j] += all.mic_acceleration(mic, n) * (bank.velocity(n) - before[at(n)]) * board.fs() +
                    0.5 * all.mic_velocity(mic, n) * (bank.velocity(n) + before[at(n)]);
    }
  }
};

/// A body on a board, with the memory that it lies in.
struct Body {
  bdsm::HeapArena memory;
  LiveBody body;
  Body(const LiveBoard& b, int ahead, const std::vector<double>& z)
      : memory(LiveBody::required_bytes(b, ahead)) {
    REQUIRE(body.init(memory, b, ahead) == Status::ok);
    // Other strings first, which the right ones have to take the place of altogether.
    const std::vector<double> others(z.size(), 40.0);
    REQUIRE((body.take_strings(others.data()) == Status::ok && body.take_strings(z.data()) == Status::ok));
    REQUIRE((body.ready() && body.rows() == 2 * b.strings()));
  }
  LiveBody* operator->() noexcept BDSM_NONBLOCKING { return &body; }
};

/// What strings pull with, for a test: a tone of its own on every end, dying away, a click now and then and a
/// little noise; 0.1 N or so.
struct Pulls {
  std::mt19937_64 rng;
  std::normal_distribution<double> g;
  double fs;
  int t = 0;
  Pulls(unsigned seed, double rate) : rng(seed), fs(rate) {}
  void next(std::vector<double>& r) {
    const double s = t / fs, level = std::exp(-3.0 * s);
    const bool click = t % 4801 == 7;
    for (std::size_t i = 0; i < r.size(); ++i)
      r[i] = level * (std::sin(kTwoPi * (55.0 + 37.0 * static_cast<double>(i)) * s) + 0.05 * g(rng) +
                      (click ? 3.0 * g(rng) : 0.0));
    ++t;
  }
};

/// The largest differences between body and bank, each over the largest value of its kind.
struct Apart {
  double flow = 0.0, move = 0.0, force = 0.0, sound = 0.0;
};
Apart against_the_bank(Made& made, int ahead, int samples) {
  made.stir(5);
  Body body(made.board, ahead, made.z);
  body->load(made.bank);
  Pulls pulls(9, made.board.fs());
  std::vector<double> r(at(made.ends));
  Apart worst, most;
  const auto see = [](double& most_of, double& worst_of, double x, double plain) {
    most_of = std::max(most_of, std::fabs(plain));
    worst_of = std::max(worst_of, std::fabs(x - plain));
  };
  for (int k = 0; k < samples; ++k) {
    if (k % kB == 0) body->begin();
    pulls.next(r);
    body->sample(r.data());
    made.step(r);
    for (int i = 0; i < made.ends; ++i) {
      see(most.flow, worst.flow, body->flow(i), made.bank.flow_end(i));
      see(most.move, worst.move, body->move(i), made.d[at(i)]);
      see(most.force, worst.force, body->force(i), made.e[at(i)]);
    }
    for (std::size_t j = 0; j < made.sound.size(); ++j)
      see(most.sound, worst.sound, body->pressure(static_cast<int>(j)), made.sound[j]);
  }
  return {worst.flow / most.flow, worst.move / most.move, worst.force / most.force,
          made.sound.empty() ? 0.0 : worst.sound / most.sound};
}

}  // namespace

// ===========================================================================================================
// Against the bank
// ===========================================================================================================

// Claim: over a quarter of a second under strings that pull and answer, the ends' speeds, their moves, the
// forces on them and the sound are the written-out board's to rounding, with none, one and two blocks of
// look-ahead, at three sample rates. Method: from a random state, tones, noise and clicks on every end; the
// strings' Z between 0.1 and 300 N s/m, one of them 0. Measured, as a share of the largest value: speeds and
// moves 8e-15, forces 6e-14, sound 1.2e-14.
TEST_CASE("live body: the written-out board under strings, sample by sample", "[live_body]") {
  const int ahead = GENERATE(0, 1, 2);
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  Made made(1, fs);
  const Apart x = against_the_bank(made, ahead, static_cast<int>(0.25 * fs) / kShorter);
  CAPTURE(ahead, fs, x.flow, x.move, x.force, x.sound);
  CHECK(x.flow < 1e-13);
  CHECK(x.move < 1e-13);
  CHECK(x.force < 1e-12);
  CHECK(x.sound < 1e-12);
}

// Claim: the same where rows are points themselves, where nobody stands on a run, where a run has a single
// row or none or there is one bridge only, and with no microphone, one and four. Method: as before, 50 ms
// each. Measured: speeds and moves 1.4e-14, forces 3e-14, sound 4e-15.
TEST_CASE("live body: boards of other shapes", "[live_body]") {
  const int ahead = GENERATE(0, 1, 2);
  std::vector<MadeLive::Size> sizes(7);
  sizes[0].rows_are_points = true;
  sizes[1].rows_are_points = true, sizes[1].mics = 0;
  // Every point is a row, and nothing is left to mix.
  std::copy(std::begin(sizes[1].points), std::end(sizes[1].points), std::begin(sizes[1].rows));
  sizes[2].mics = 1, sizes[2].slices = 1;
  // One string to a key, and no key on the bass bridge: its points and rows are read by nobody.
  sizes[2].note = {60, 72, 90}, sizes[2].unison = {0, 0, 0};
  sizes[3].mics = 4, sizes[3].slices = 14;
  // One row to a run: its points move with it alone, but none as much as it does.
  sizes[4].rows[0] = sizes[4].rows[2] = 1;
  // No bass bridge at all.
  sizes[5].rows[0] = sizes[5].rows[2] = sizes[5].points[0] = sizes[5].points[2] = 0;
  sizes[5].bands = {{7, {0, 3, 0, 2}}, {40, {0, 6, 0, 9}}};
  sizes[5].note = {60, 60, 60, 72, 90}, sizes[5].unison = {0, 1, 2, 0, 0};
  // Points without a row: the treble bridge does not move across, though strings stand on it.
  sizes[6].rows[3] = 0;
  for (const MadeLive::Size& size : sizes) {
    Made made(2, 48000.0, size);
    const Apart x = against_the_bank(made, ahead, 2400 / kShorter);
    CAPTURE(ahead, size.mics, x.flow, x.move, x.force, x.sound);
    CHECK(x.flow < 1e-13);
    CHECK(x.move < 1e-13);
    CHECK(x.force < 1e-12);
    CHECK(x.sound < 1e-12);
  }
}

// Claim: at the size of the board of record, with every key's strings, too. Method: 236 strings as a grand
// has them, 80 samples: the reference solves 472 equations and has 2.5 million weights. Measured: speeds and
// moves 6.5e-14, forces 1.2e-13, sound 1.3e-14.
TEST_CASE("live body: the real board's size", "[live_body]") {
  if (kShorter > 1) return;
  const int ahead = GENERATE(0, 1, 2);
  Made made(3, 48000.0, MadeLive::of_record());
  REQUIRE((made.ends == 472 && made.bank.modes() == 2383 + 176 * 16));
  const Apart x = against_the_bank(made, ahead, 80);
  CAPTURE(ahead, x.flow, x.move, x.force, x.sound);
  CHECK(x.flow < 1e-12);
  CHECK(x.move < 1e-12);
  CHECK(x.force < 1e-12);
  CHECK(x.sound < 1e-12);
}

// ===========================================================================================================
// Energy, order, edges
// ===========================================================================================================

// Claim (ADR-0012's test 6, for board and solution): in every sample the energy of all modes changes by the
// work of the forces on the ends less what the modes lose, within 1e-13 of the larger of the energy and the
// gross work, which is what it says; it is the bank's energy; and to ask changes no bit. Method: every sample
// audited, in blocks and at their edges, beside a body that nobody asks. Measured: the balance 2.1e-15,
// against the bank 3e-15.
TEST_CASE("live body: every sample closes its energy balance", "[live_body][T3]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(5);
  made.stir(7);
  Body asked(made.board, ahead, made.z), plain(made.board, ahead, made.z);
  asked->load(made.bank);
  plain->load(made.bank);
  CHECK(std::fabs(asked->energy() / made.bank.energy() - 1.0) < 1e-13);
  Pulls pulls(2, 48000.0);
  std::vector<double> r(at(made.ends));
  double worst = 0.0, from_bank = 0.0, last = asked->energy();
  bool same = true, joined = true, gross = true;
  for (int k = 0; k < 2400 / kShorter; ++k) {
    if (k % kB == 0) asked->begin(), plain->begin();
    joined = joined && std::fabs(asked->energy() - last) <= 1e-15 * last;
    pulls.next(r);
    asked->sample(r.data());
    plain->sample(r.data());
    made.step(r);
    const bdsm::BoardSampleAudit a = asked->audit_sample();
    double work = 0.0, most = 0.0;  // most: every force on the faster of its end's two speeds
    for (int i = 0; i < made.ends; ++i) {
      work += 0.5 / 48000.0 * asked->force(i) * (2.0 * asked->flow(i) - asked->move(i));
      most += 1.0 / 48000.0 * std::fabs(asked->force(i)) *
              std::max(std::fabs(asked->flow(i)), std::fabs(asked->flow(i) - asked->move(i)));
      same = same && asked->flow(i) == plain->flow(i) && asked->force(i) == plain->force(i);
    }
    worst =
        std::max(worst, std::fabs(a.energy - last - work + a.dissipated) / std::max(a.energy, a.gross_work));
    from_bank = std::max(from_bank, std::fabs(a.energy / made.bank.energy() - 1.0));
    gross = gross && most > 0.0 && std::fabs(a.gross_work - most) <= 1e-13 * most;
    last = a.energy;
  }
  CAPTURE(ahead, worst, from_bank);
  CHECK(worst < 1e-13);
  CHECK(from_bank < 1e-11);
  CHECK((same && joined && gross));
}

// Claim: the motion can be taken out and put back at any sample, inside a block or at its edge: after stop()
// the modes are the bank's, and what goes on from there is, to rounding, what would have happened anyway.
// Method: a stop after every 1 to 9 samples, every third one with the state written into a bank and read from
// it.
TEST_CASE("live body: stopped anywhere", "[live_body]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(6), other(6);
  made.stir(8);
  Body body(made.board, ahead, made.z);
  body->load(made.bank);
  Pulls pulls(4, 48000.0);
  std::vector<double> r(at(made.ends));
  double most = 0.0, flow = 0.0, place = 0.0, places = 0.0;
  for (int k = 0, in_block = 0, stops = 0, next = 3; k < 2400 / kShorter; ++k) {
    if (in_block == 0) body->begin();
    in_block = (in_block + 1) % kB;
    pulls.next(r);
    body->sample(r.data());
    made.step(r);
    for (int i = 0; i < made.ends; ++i) {
      most = std::max(most, std::fabs(made.bank.flow_end(i)));
      flow = std::max(flow, std::fabs(body->flow(i) - made.bank.flow_end(i)));
    }
    if (k < next) continue;
    next += 1 + ++stops % 9;
    in_block = 0;
    body->stop();
    if (stops % 3 != 0) continue;
    body->store(other.bank);
    for (int n = 0; n < made.bank.modes(); ++n) {
      places = std::max(places, std::fabs(made.bank.position(n)));
      place = std::max(place, std::fabs(other.bank.position(n) - made.bank.position(n)));
    }
    body->clear();
    body->load(other.bank);
  }
  CAPTURE(ahead, flow / most, place / places);
  CHECK(flow < 1e-13 * most);
  CHECK(place < 1e-13 * places);
}

// Claim (ADR-0012's test 8, for board and solution): which thread runs a piece, and when, changes no bit.
// Method: a body that does all by itself; one whose passes are made backwards; one whose passes run on four
// threads; and one whose samples run in parts, as a job would take them: a phase of chunks, each from one
// sample's end straight to the beginning of the next, beside what the last forces do in that one, and a phase
// of the solution beside what comes later; every phase on four threads.
TEST_CASE("live body: the pieces in any order and on any thread", "[live_body][tsan]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(7);
  made.stir(3);
  Body whole(made.board, ahead, made.z), back(made.board, ahead, made.z), shared(made.board, ahead, made.z),
      parts(made.board, ahead, made.z);
  for (Body* x : {&whole, &back, &shared, &parts}) (*x)->load(made.bank);
  // Every fourth piece each, two of the threads from the end backwards.
  const auto on_threads = [](int pieces, auto&& piece) {
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
      threads.emplace_back([&, t] {
        const int last = t + (pieces - 1 - t) / 4 * 4;
        for (int p = t; p < pieces; p += 4) piece(t % 2 == 0 ? p : last - (p - t));
      });
    for (std::thread& t : threads) t.join();
  };
  Pulls pulls(1, 48000.0);
  std::vector<double> r(at(made.ends)), by_seats(at(parts->seats()));
  bool same = true, owes = false;
  const auto as_whole = [&](Body& x) {
    for (int i = 0; i < made.ends; ++i)
      same = same && whole->flow(i) == x->flow(i) && whole->move(i) == x->move(i) &&
             whole->force(i) == x->force(i);
    for (int j = 0; j < whole->mics(); ++j) same = same && whole->pressure(j) == x->pressure(j);
  };
  // The first phase: the body in parts ends its last sample, if it still has to, and takes the pulls of the
  // next one, if any. Then it has caught up with the whole one's last sample.
  const auto ends = [&](const double* next) {
    const int chunks = parts->chunks();
    on_threads(chunks + (owes ? parts->later_pieces() : 0), [&](int u) {
      if (u >= chunks) return parts->soon(u - chunks);
      if (owes) parts->spread(u);
      if (next != nullptr) parts->gather(u, next);
    });
    if (!owes) return;
    parts->heard();
    owes = false;
    as_whole(parts);
  };
  for (int k = 0; k < 40; ++k) {
    if (ahead == 0) ends(nullptr);  // the pass that comes now takes in the last sample's forces
    parts->turn();
    whole->begin();
    for (int b = back->bands() - 1; b >= 0; --b) back->prepare(b);
    for (int p = back->units() - 1; p >= 0; --p) back->unit(p);
    for (int b = back->bands() - 1; b >= 0; --b) back->finish(b);
    back->join();
    back->begin();
    on_threads(shared->bands(), [&](int b) { shared->prepare(b); });
    on_threads(shared->units(), [&](int p) { shared->unit(p); });
    on_threads(shared->bands(), [&](int b) { shared->finish(b); });
    shared->join();
    shared->begin();
    for (int m = 0; m < kB; ++m) {
      pulls.next(r);
      for (int i = 0; i < made.ends; ++i) by_seats[at(parts->seat_of(i))] = r[at(i)];
      ends(by_seats.data());
      parts->offer();
      on_threads(1 + parts->later_pieces(), [&](int u) { u == 0 ? parts->solve() : parts->later(u - 1); });
      owes = true;
      for (Body* x : {&whole, &back, &shared}) (*x)->sample(r.data());
      as_whole(back), as_whole(shared);
    }
  }
  CHECK(same);
}

// Claim: what cannot be built is refused, and a refused one says so; strings may be told again, and the same
// ones again cost nothing and change nothing.
TEST_CASE("live body: what is refused", "[live_body]") {
  Made made(8);
  const std::size_t bytes = LiveBody::required_bytes(made.board, 1);
  REQUIRE(bytes > 0);
  bdsm::HeapArena memory(4 * bytes);
  LiveBody body;
  CHECK(body.take_strings(made.z.data()) == Status::invalid_argument);
  CHECK(LiveBody::required_bytes(made.board, 3) == 0);
  CHECK(LiveBody::required_bytes(LiveBoard(), 0) == 0);
  CHECK(body.init(memory, made.board, -1) == Status::invalid_argument);
  bdsm::HeapArena small(bytes / 2);
  CHECK(body.init(small, made.board, 1) == Status::out_of_memory);
  CHECK((!body.ready() && body.init(memory, made.board, 1) == Status::ok && !body.ready()));
  std::vector<double> z = made.z;
  for (const double bad : {-1.0, std::numeric_limits<double>::infinity(), std::nan("")}) {
    z[5] = bad;
    CHECK((body.take_strings(z.data()) == Status::invalid_argument && !body.ready()));
  }
  CHECK((body.take_strings(made.z.data()) == Status::ok && body.ready()));
  CHECK((body.take_strings(made.z.data()) == Status::ok && body.ready()));
  {
    // Strings much stiffer than their board, whose ends have no give of their own to soften that: refused
    // before the rounding of a sample's solution shows.
    MadeLive rigid(8);
    for (std::vector<double>* x : {&rigid.own_weight, &rigid.give_above})
      std::fill(x->begin(), x->end(), 0.0);
    const std::vector<std::byte> bytes_of_rigid = rigid.table().file();
    bdsm::ModeTable t;
    REQUIRE(t.open(bytes_of_rigid) == Status::ok);
    bdsm::HeapArena of_board(LiveBoard::required_bytes(t));
    LiveBoard board;
    REQUIRE(board.init(of_board, t, 48000.0) == Status::ok);
    bdsm::HeapArena of_body(LiveBody::required_bytes(board, 1));
    LiveBody stiff;
    REQUIRE(stiff.init(of_body, board, 1) == Status::ok);
    for (const auto& [each, status] : {std::pair{300.0, Status::ok},
                                       {1e10, Status::unstable},
                                       {1e308, Status::unstable},
                                       {3.0, Status::ok}}) {
      std::fill(z.begin(), z.end(), each);
      CAPTURE(each);
      CHECK(stiff.take_strings(z.data()) == status);
      CHECK(stiff.ready() == (status == Status::ok));
    }
  }
  // A key whose strings stand on both bridges has no run of its own.
  MadeLive table(8);
  const MadeLive::Size& size = table.size;
  for (int k = 0; k < 4; ++k)  // string 1 of key 40 reads what the string of key 60 does
    table.string_point[at(2 * 4 + k)] = table.string_point[at(3 * 4 + k)];
  REQUIRE((size.note[1] == 40 && size.note[2] == 40 && size.note[3] == 60));
  const std::vector<std::byte> file = table.table().file();
  bdsm::ModeTable t;
  REQUIRE(t.open(file) == Status::ok);
  bdsm::HeapArena of_board(LiveBoard::required_bytes(t));
  LiveBoard torn;
  REQUIRE(torn.init(of_board, t, 48000.0) == Status::ok);
  CHECK(LiveBody::required_bytes(torn, 1) == 0);
}
