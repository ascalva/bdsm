// -- Tests / the piano on the full board: every string at a place of its own on the bridge ------------------
// OBJECT:    the tests of what the piano does with a full board (bdsm::FullBoard): where each string stands,
//            which board and microphones it is heard through, what it refuses.
// INVARIANT: a place decides nothing but the weights with which a string meets the board's modes. So a full
//            board whose places have their segments' weights is the simple board again, and the piano on it
//            plays the same.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       bdsm/assemblies/piano.hpp ("Two boards", place_of, Ground); test_piano.cpp (the piano on its own
//            board); test_full_board.cpp and test_treble_gate.cpp (the full board, and one string on it);
//            test_wide_board.cpp (a cluster with a place for each string).
//
// Why it matters. More than 200 strings meet two rows each of the bridge here, in an order that is neither
// the keys' nor the table's. A string on its neighbour's place would sound like a piano still, only not like
// this one, and no ear would tell. The first test would: it needs every one of them in its place.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/sync.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "job_fixture.hpp"
#include "made_piano_board.hpp"
#include "made_table.hpp"
#include "test_util.hpp"

namespace {

using bdsm::Status;
using bdsmtest::Known;
using Piano = bdsm::Piano<double>;
constexpr double kFs = 48000.0;
constexpr int kLow = bdsm::PianoSpec::kLowestNote;

/// A piano with the notes given (all 88 for none), without what a full board stands in for.
std::unique_ptr<bdsm::PianoSpec> bare_piano(const std::vector<int>& notes) {
  auto s = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
  s->high_band = s->fdn = false;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    s->keys[k].present = notes.empty() || std::find(notes.begin(), notes.end(), kLow + k) != notes.end();
  return s;
}

/// A piano with everything it stands on: the spec's own board, or the full board of a table.
struct Rig {
  std::unique_ptr<bdsm::HeapArena> strings_arena, board_arena, arena;
  bdsm::PianoStringTable strings;
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::FullBoard> board;
  std::unique_ptr<Piano> piano = std::make_unique<Piano>();

  void own_strings(const bdsm::PianoSpec& s) {
    strings_arena = std::make_unique<bdsm::HeapArena>(bdsm::PianoStringTable::required_bytes(s));
    REQUIRE(bdsm::make_piano_strings(s, *strings_arena, strings) == Status::ok);
  }
  explicit Rig(const bdsm::PianoSpec& s) {
    own_strings(s);
    arena = std::make_unique<bdsm::HeapArena>(Piano::required_bytes(s, strings));
    REQUIRE(piano->init(*arena, s, strings) == Status::ok);
  }
  Rig(const bdsm::PianoSpec& s, const bdsmtest::MadeTable& t) : file(t.file()) {
    own_strings(s);
    REQUIRE(table.open(file) == Status::ok);
    board_arena = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(table, s.fs));
    board = std::make_unique<bdsm::FullBoard>();
    REQUIRE(board->init(*board_arena, table, s.fs) == Status::ok);
    arena = std::make_unique<bdsm::HeapArena>(Piano::required_bytes(s, strings, *board));
    REQUIRE(piano->init(*arena, s, strings, *board) == Status::ok);
    // Nothing of the board is needed any more, nor of its table.
    board.reset();
    board_arena.reset();
    std::fill(file.begin(), file.end(), std::byte{0xFF});
  }

  /// Some bars of music in `n` samples: a chord with the pedal, una corda, a repeated note, dampers that
  /// fall. Both channels, one after the other.
  std::vector<double> play(int n, const std::vector<int>& notes) const {
    std::vector<bdsm::TimedMidi> e;
    const auto send = [&](int at, int status, int a, int b) {
      bdsm::TimedMidi m;
      m.offset = at;
      m.size = 3;
      m.bytes[0] = static_cast<std::uint8_t>(status);
      m.bytes[1] = static_cast<std::uint8_t>(a);
      m.bytes[2] = static_cast<std::uint8_t>(b);
      e.push_back(m);
    };
    for (std::size_t i = 0; i < notes.size(); ++i)
      send(static_cast<int>(i) * 17, 0x90, notes[i], 60 + 7 * static_cast<int>(i % 9));
    send(n / 4, 0xB0, 64, 127);
    send(n / 3, 0xB0, 67, 127);
    send(n / 3 + 5, 0x90, notes[1], 110);
    for (const int note : notes) send(n / 2, 0x80, note, 64);
    send(3 * n / 4, 0xB0, 64, 0);
    std::vector<double> out(2 * static_cast<std::size_t>(n)), error(static_cast<std::size_t>(n));
    bdsm::PianoTelemetry tel;
    tel.board[0] = out.data();
    tel.board[1] = out.data() + n;
    tel.balance_error = error.data();
    piano->process<true>(e.data(), static_cast<int>(e.size()), nullptr, nullptr, n, &tel);
    CHECK(std::all_of(error.begin(), error.end(), [](double x) { return x < 1e-9; }));  // none a NaN
    CHECK(std::all_of(out.begin(), out.end(), [](double p) { return std::isfinite(p); }));
    CHECK(piano->solver_failures() == 0);
    return out;
  }
};

/// The largest difference of a from b, over the largest value of b.
double off_by(const std::vector<double>& a, const std::vector<double>& b) {
  REQUIRE(a.size() == b.size());
  double worst = 0.0, most = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    worst = std::fmax(worst, std::fabs(a[i] - b[i]));
    most = std::fmax(most, std::fabs(b[i]));
  }
  REQUIRE(most > 0.0);
  return worst / most;
}

}  // namespace

// ===========================================================================================================
// Every string in its place
// ===========================================================================================================

// Claim: every string of the piano stands on its own place of the board, both ways, with the board's modes
// and microphones as the table has them. Method: a table made from the simple board's modes, in which the
// place of each string has the weights of its key's segment, so that the two pianos are one instrument: 32
// bridge rows in the one, two for each string in the other. FullBoard brings each mode to its level at this
// sample rate (its overview, step 2), which the simple board does not do, so the table has the weights
// divided by that; and it has the compliance of these modes and no more, so that there is no spring. The same
// bars on both, all keys present, agree to the rounding of two different orders of sums: 3e-14 of the peak
// (2026-12-23).
TEST_CASE("full board piano: places with their segments' weights play as the segments",
          "[piano][full_board]") {
  const std::vector<int> notes{21, 33, 45, 52, 57, 60, 64, 72, 81, 90, 96, 103, 108};
  const auto spec = bare_piano({});
  bdsm::HeapArena simple_arena(bdsm::StandinBoard::required_bytes(spec->board));
  bdsm::StandinBoard simple;
  REQUIRE(simple.init(simple_arena, spec->board) == Status::ok);
  const bdsm::BoardDescription d = simple.description();

  Known b;
  bdsmtest::every_string(b);
  const std::size_t S = b.strings(), N = static_cast<std::size_t>(d.modes);
  b.weight.assign(2 * S, std::vector<double>(N));
  b.mic_accel.assign(static_cast<std::size_t>(d.mics), std::vector<double>(N));
  b.mic_vel = b.mic_accel;
  std::vector<double> held(4 * S * S);
  for (std::size_t n = 0; n < N; ++n) {
    b.freq_hz.push_back(std::hypot(d.freq_hz[n], d.decay_per_s[n] / (2.0 * std::numbers::pi)));  // no loss
    b.decay_per_s.push_back(d.decay_per_s[n]);
    b.mass_kg.push_back(d.mass_kg[n]);
    bdsm::ModeCoeffs k;
    REQUIRE(bdsm::design_resonant_mode(d.freq_hz[n], d.decay_per_s[n], d.mass_kg[n], kFs, k) == Status::ok);
    const double g = std::sqrt(1.0 + 0.25 * k.stiffness / (k.mass * kFs * kFs));
    const double x = std::numbers::pi * d.freq_hz[n] / kFs;
    std::vector<double> row(2 * S);  // the weights as the engine will have them
    for (std::size_t s = 0; s < S; ++s) {
      const auto seg = static_cast<std::size_t>(bdsm::board_segment_of_note(d, b.note[s]));
      row[s] = d.w_vertical[seg * N + n];
      row[S + s] = d.w_horizontal[seg * N + n];
    }
    for (std::size_t p = 0; p < 2 * S; ++p) {
      b.weight[p][n] = row[p] / g;
      for (std::size_t q = 0; q < 2 * S; ++q) held[p * 2 * S + q] += row[p] * row[q] / k.stiffness;
    }
    for (std::size_t j = 0; j < b.mic_accel.size(); ++j) {
      b.mic_accel[j][n] = d.mic_accel[j * N + n] * std::sin(x) / x;
      b.mic_vel[j][n] = d.mic_vel[j * N + n] / g;
    }
  }
  bdsmtest::MadeTable t = b.table();
  t.numbers("port.compliance", 2 * S, 2 * S, held);

  const Rig on_segments(*spec), on_places(*spec, t);
  CHECK(on_segments.piano->cluster().host_ports() == 32);
  CHECK(on_places.piano->cluster().host_ports() == 2 * static_cast<int>(S));
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    for (int i = 0; i < spec->keys[k].key.unison; ++i)
      CHECK(b.note[static_cast<std::size_t>(on_places.piano->segment(k, i))] == kLow + k);
#ifdef NDEBUG
  constexpr int kSamples = 1200;
#else
  constexpr int kSamples = 240;  // the sanitizers' builds: each sample solves all of the bridge's rows
#endif
  const double off = off_by(on_places.play(kSamples, notes), on_segments.play(kSamples, notes));
  INFO("the two differ by " << off << " of the peak");
  CHECK(off < 1e-11);
}

// ===========================================================================================================
// On a board of its own
// ===========================================================================================================

// Claim: on a board on which no two strings share a place the piano closes its energy books, and the case is
// heard by the board's own microphones. Method: 60 random modes, some keys, a few bars with every step
// audited (Rig::play); the delays of the case against the microphones' distances, one of them moved.
TEST_CASE("full board piano: its energy, and its own microphones", "[piano][full_board][energy]") {
  const std::vector<int> notes{28, 47, 60, 76, 95};
  const auto spec = bare_piano(notes);
  bdsmtest::MadeTable t = bdsmtest::some_piano_board(60).table();
  t.numbers("mic.place_m", 2, 3, {0.35, -0.40, 2.5, -1.0, 0.5, 1.5});
  const Rig r(*spec, t);
  CHECK(r.piano->cluster().host_ports() == 2 * (1 + 3 + 3 + 3 + 3));
  CHECK_FALSE(r.piano->standin().ready());
  const std::vector<double> out = r.play(3000, notes);
  CHECK(off_by(std::vector<double>(out.size(), 0.0), out) == 1.0);  // something is heard
  const bdsm::PianoBooks& books = r.piano->books();
  CHECK(std::fabs(r.piano->energy() - books.expected_energy()) < 1e-11 * books.turnover());

  const Rig simple(*spec);  // the first microphone stands where the simple board's does
  CHECK(r.piano->case_delay(0) == simple.piano->case_delay(0));
  const bdsm::CaseBankSpec& c = spec->case_spec.bank;
  const double far = std::hypot(-1.0 - c.centre_dx_m, 0.5 - c.centre_dy_m, 1.5 - c.centre_z_m);
  const double late = (far - std::hypot(-1.0, 0.5, 1.5)) / c.sound_speed_m_s * kFs;
  CHECK(r.piano->case_delay(1) == static_cast<int>(std::fmax(std::floor(late + 0.5), 0.0)));
}

// Claim: through jobs the piano on a full board plays the serial piano's bits, its one wide bank handed over
// whole or in ranges of its modes and of its ports. Method: a few bars on 60 random modes; one thread does
// the work of four (job_fixture.hpp's LoneExecutor), so a wide row read or written at the wrong place shows,
// and nothing else can. test_cluster_job.cpp has such banks on several threads.
TEST_CASE("full board piano: through jobs, the serial piano's bits", "[piano][full_board][job]") {
  constexpr int kSamples = 2000;
  const std::vector<int> notes{28, 47, 60, 76, 95};
  const auto serial = bare_piano(notes);
  const bdsmtest::MadeTable t = bdsmtest::some_piano_board(60).table();
  const std::vector<double> want = Rig(*serial, t).play(kSamples, notes);
  for (const bdsm::BoardRanges ranges : {bdsm::BoardRanges{}, bdsm::BoardRanges{4, 3}}) {
    auto spec = std::make_unique<bdsm::PianoSpec>(*serial);
    spec->max_participants = 4;
    spec->board_ranges = ranges;
    bdsmtest::job::LoneExecutor lone(4);
    const Rig r(*spec, t);
    REQUIRE(r.piano->bind_executor<bdsm::rt::SpinWait>(lone) == Status::ok);
    REQUIRE(lone.begin_block(1, 4) == Status::ok);
    const std::vector<double> got = r.play(kSamples, notes);
    lone.end_block();
    CHECK(r.piano->last_job_status() == Status::ok);
    CHECK(lone.jobs() > 50);
    CHECK(std::memcmp(got.data(), want.data(), got.size() * sizeof(double)) == 0);
  }
}

// Claim: what cannot stand on a full board is refused by its name, and nothing is built. Method: one thing
// wrong at a time; then the piano built on its own board, on the full one, and on its own again.
TEST_CASE("full board piano: what it refuses", "[piano][full_board]") {
  const auto good = bare_piano({60, 72});
  const Known known = bdsmtest::some_piano_board(12);
  const std::vector<std::byte> file = known.table().file();
  bdsm::ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  const auto make = [&](const bdsm::ModeTable& t, double fs, std::unique_ptr<bdsm::HeapArena>& at) {
    at = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(t, fs));
    auto b = std::make_unique<bdsm::FullBoard>();
    REQUIRE(b->init(*at, t, fs) == Status::ok);
    return b;
  };
  std::unique_ptr<bdsm::HeapArena> a0, a1, a2, a3;
  const auto board = make(table, kFs, a0);
  int key = 7;
  CHECK(Piano::invalid_field(*good, *board, &key) == nullptr);
  CHECK(key == -1);

  // Refused by that name, for the key `at` of the piano (-1: for no key).
  const auto refused = [&](const bdsm::PianoSpec& s, const bdsm::FullBoard& b, const char* name,
                           int at = -1) {
    key = 7;
    const char* const f = Piano::invalid_field(s, b, &key);
    REQUIRE(f != nullptr);
    CHECK(std::string(f) == name);
    CHECK(key == at);
    bdsm::PianoStringTable strings;
    bdsm::HeapArena strings_arena(bdsm::PianoStringTable::required_bytes(*good));
    REQUIRE(bdsm::make_piano_strings(*good, strings_arena, strings) == Status::ok);
    CHECK(Piano::required_bytes(s, strings, b) == 0);
    bdsm::HeapArena arena(64);
    auto p = std::make_unique<Piano>();
    CHECK(p->init(arena, s, strings, b) == Status::invalid_argument);
    CHECK_FALSE(p->ready());
    CHECK(arena.used() == 0);
  };
  refused(*good, bdsm::FullBoard(), "board");
  refused(*good, *make(table, 44100.0, a1), "board");  // made for another sample rate
  const auto stale = make(table, kFs, a3);             // ready once, but its last init() failed
  bdsm::HeapArena too_small(64);
  REQUIRE(stale->init(too_small, table, kFs) == Status::out_of_memory);
  refused(*good, *stale, "board");
  auto s = std::make_unique<bdsm::PianoSpec>(*good);
  s->high_band = true;
  refused(*s, *board, "high_band");
  *s = *good;
  s->fdn = true;
  refused(*s, *board, "fdn");
  *s = *good;
  s->keys[72 - kLow].segment = 3;
  refused(*s, *board, "segment", 72 - kLow);
  Known two = known;  // a board with two places for C5, whose key has three strings
  const auto third = std::find(two.note.begin(), two.note.end(), 72) - two.note.begin() + 2;
  two.note.erase(two.note.begin() + third);
  two.unison.erase(two.unison.begin() + third);
  two.weight.erase(two.weight.begin() + static_cast<std::ptrdiff_t>(known.strings()) + third);
  two.weight.erase(two.weight.begin() + third);
  const std::vector<std::byte> two_file = two.table().file();
  bdsm::ModeTable two_table;
  REQUIRE(two_table.open(two_file) == Status::ok);
  refused(*good, *make(two_table, kFs, a2), "segment", 72 - kLow);

  // One piano object on one board after the other.
  const std::vector<int> notes{60, 72};
  Rig r(*good);
  const std::vector<double> first = r.play(600, notes);
  bdsm::HeapArena full_arena(Piano::required_bytes(*good, r.strings, *board));
  REQUIRE(r.piano->init(full_arena, *good, r.strings, *board) == Status::ok);
  CHECK_FALSE(r.piano->standin().ready());
  CHECK(off_by(r.play(600, notes), first) > 0.01);
  r.arena->reset();
  REQUIRE(r.piano->init(*r.arena, *good, r.strings) == Status::ok);
  CHECK(r.piano->standin().ready());
  CHECK(off_by(r.play(600, notes), first) == 0.0);
}
