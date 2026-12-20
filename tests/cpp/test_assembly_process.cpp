// The assemblies' process() (assemblies/assembly_process.hpp; the P3 plan, P3.3): its per-sample work
// around the cluster's step, written as functions, and the observer that sees each sample's outputs in
// double before their cast to float.
// - Why it matters. Level 0 (ADR-0003 2.1) compares every output and double intermediate bit for bit,
//   and the float cast hides most differences of the double it rounds (ADR-0003 2.4 item 9), so T21's
//   records need the outputs in double; and an observer must change nothing, or a check that watches
//   would not check what runs unwatched.
// - How. Twins in lockstep, built alike and struck alike: one processed without an observer, one with
//   an observer writing its outputs, one with an observer and no output buffer (where the output is
//   computed for the observer alone). Blocks of random length, audited and plain alternating at random.
//   After every block the twins' float outputs are compared on bit patterns, and every state T21's
//   records show (tests/cpp/t21/records.hpp: every bank's modes and flows, every string, the cluster's
//   per-sample vectors, the groups, the contacts, the assembly's catch flags and balance carry) is
//   compared on bit patterns too. The observer checks its own calls: begin and end at every sample, in
//   order, with the call's sample index and Audit, and each output's cast equal to the twin's float.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/assembly_process.hpp"
#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/config.hpp"
#include "pm/rt/arena.hpp"

#include "t21/records.hpp"

namespace {

// ---------------------------------------------------------------------------------------------------
// Records and the observer
// ---------------------------------------------------------------------------------------------------

/// Records of a and b (T21's records: every state the parts show) as of sample k, compared on bit
/// patterns; an empty string when equal, else the first difference named in full.
template <class T>
std::string compare_records(const pm::t21::Recorder<T>& ra, const pm::t21::Recorder<T>& rb, std::int64_t k,
                            bool audit) {
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audit);
  ra.fill_end(sa, k, audit);
  rb.fill_begin(sb, k, audit);
  rb.fill_end(sb, k, audit);
  pm::t21::Comparison c;
  pm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return pm::t21::describe(c.first);
  return {};
}

/// An observer that notes what process() hands it, per call: every begin and end in order, the
/// outputs in double, and the first irregularity (a sample out of order, an Audit that is not the
/// call's, a count of values that is not `width`). Its buffer is sized before the call (start), so
/// that nothing inside process() allocates.
struct NotingObserver {
  int width = 1;                ///< values per sample the assembly hands on
  bool audit = false;           ///< the call's Audit
  int begun = 0;                ///< begin_sample calls this call
  int ended = 0;                ///< end_sample calls this call
  const char* fault = nullptr;  ///< the first irregularity, or null
  std::vector<double> buf;      ///< every value, sample by sample: width values per sample
  double* y = nullptr;          ///< buf's data, written inside process() without allocating
  std::size_t used = 0;         ///< values written

  void start(bool a, int n) {
    audit = a;
    begun = ended = 0;
    fault = nullptr;
    buf.assign(static_cast<std::size_t>(n * width), 0.0);
    y = buf.data();
    used = 0;
  }
  void note(const char* f) noexcept PM_NONBLOCKING {
    if (fault == nullptr) fault = f;
  }
  void begin_sample(int k, bool audited) noexcept PM_NONBLOCKING {
    if (k != begun || ended != begun || audited != audit) note("begin out of order");
    ++begun;
  }
  void end_sample(int k, bool audited, std::span<const double> v) noexcept PM_NONBLOCKING {
    if (k != ended || begun != ended + 1 || audited != audit) note("end out of order");
    if (static_cast<int>(v.size()) != width) note("width");
    ++ended;
    for (const double x : v) {
      if (used < buf.size()) y[used] = x;
      ++used;
    }
  }
  [[nodiscard]] double at(int k, int j = 0) const { return buf[static_cast<std::size_t>(k * width + j)]; }
};

/// The bits of x as float equal f's.
bool same_float(double x, float f) {
  return std::bit_cast<std::uint32_t>(static_cast<float>(x)) == std::bit_cast<std::uint32_t>(f);
}

// ---------------------------------------------------------------------------------------------------
// KeyChord
// ---------------------------------------------------------------------------------------------------

/// A KeyChord of three keys on the board stand-in's bridge: MIDI 84 at the host rate, 96 sub-stepped at
/// K = 3 and 103 at K = 2, two unison strings each (test_cluster_job.cpp's chord), so that a catch can
/// happen on a host-rate key and on a sub-stepped one.
template <class T>
struct ChordPart {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
  pm::t21::Parts<T> parts;
  void build() {
    pm::KeyChordSpec cs;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = 2;
      cs.key[k].substeps = ks[k];
    }
    arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<pm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == pm::Status::ok);
    parts.chords = {chord.get()};
  }
  /// The strikes before sample k: every key at 0, key 1 again at 1,500 and key 2 at 1,530.
  void events(std::int64_t k) {
    if (k == 0)
      for (int key = 0; key < 3; ++key) REQUIRE(chord->strike_velocity(key, 90.0 + 10.0 * key));
    if (k == 1500) REQUIRE(chord->strike_velocity(1, 70.0));
    if (k == 1530) REQUIRE(chord->strike_velocity(2, 120.0));
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k == 0 || k == 1500 || k == 1530; }
};

}  // namespace

// Claim: KeyChord::process with an observer writes the float outputs it writes without one, bit for
// bit, and leaves every state the same (the observer changes nothing, nor does the output computed for
// an observer where out is null); the observer sees begin_sample and end_sample at every sample, in
// order, with the call's sample index and Audit, and end_sample's one value is the output in double
// whose cast process() writes. Method: three chords stepped alike over 2,400 samples (every key struck,
// two struck again, the hammers caught) in blocks of 1-97 samples, audited at random: a without an
// observer, b with one, c with one and no output buffer; after every block a's and b's outputs and the
// observer's values compared on bit patterns, and the three chords' records (T21's) compared. Exact
// bits, no tolerance.
TEMPLATE_TEST_CASE(
    "KeyChord: the observer sees each output in double, the bits process() casts, and changes nothing",
    "[assembly][observer]", float, double) {
  ChordPart<TestType> a, b, c;
  a.build();
  b.build();
  c.build();
  const pm::t21::Recorder<TestType> ra(a.parts), rb(b.parts), rc(c.parts);
  REQUIRE(ra.same_layouts(rb));
  REQUIRE(ra.same_layouts(rc));
  NotingObserver ob, oc;
  std::mt19937_64 rng(97);
  std::vector<float> outa(97), outb(97);
  std::int64_t k = 0;
  int audited = 0;
  int catches = 0;
  bool was_caught[3] = {};
  while (k < 2400) {
    a.events(k);
    b.events(k);
    c.events(k);
    for (int key = 0; key < 3; ++key) was_caught[key] = pm::ClusterTestAccess::caught(*a.chord, key);
    int n = 1 + static_cast<int>(rng() % 97U);
    for (int i = 1; i < n; ++i)
      if (ChordPart<TestType>::event_at(k + i)) {
        n = i;
        break;
      }
    n = static_cast<int>(std::min<std::int64_t>(n, 2400 - k));
    const bool audit = (rng() & 1U) != 0;
    audited += audit ? 1 : 0;
    ob.start(audit, n);
    oc.start(audit, n);
    if (audit) {
      a.chord->template process<true>(outa.data(), n);
      b.chord->template process<true>(outb.data(), n, &ob);
      c.chord->template process<true>(nullptr, n, &oc);
    } else {
      a.chord->template process<false>(outa.data(), n);
      b.chord->template process<false>(outb.data(), n, &ob);
      c.chord->template process<false>(nullptr, n, &oc);
    }
    INFO("block at " << k << ", " << n << " samples, audit " << audit);
    REQUIRE(ob.fault == nullptr);
    REQUIRE(oc.fault == nullptr);
    REQUIRE(ob.begun == n);
    REQUIRE(ob.ended == n);
    REQUIRE(oc.ended == n);
    REQUIRE(ob.used == static_cast<std::size_t>(n));
    REQUIRE(oc.used == static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
      const auto s = static_cast<std::size_t>(i);
      REQUIRE(std::bit_cast<std::uint32_t>(outa[s]) == std::bit_cast<std::uint32_t>(outb[s]));
      REQUIRE(same_float(ob.at(i), outa[s]));
      REQUIRE(std::bit_cast<std::uint64_t>(ob.at(i)) == std::bit_cast<std::uint64_t>(oc.at(i)));
    }
    const std::string ab = compare_records(ra, rb, k + n - 1, audit);
    const std::string ac = compare_records(ra, rc, k + n - 1, audit);
    INFO(ab << " / " << ac);
    REQUIRE(ab.empty());
    REQUIRE(ac.empty());
    REQUIRE(std::bit_cast<std::uint64_t>(a.chord->max_balance_error()) ==
            std::bit_cast<std::uint64_t>(b.chord->max_balance_error()));
    for (int key = 0; key < 3; ++key)
      catches += !was_caught[key] && pm::ClusterTestAccess::caught(*a.chord, key) ? 1 : 0;
    k += n;
  }
  CHECK(audited > 10);
  // The catch ran inside the compared blocks: every throw (three strikes, two restrikes) was caught.
  CHECK(catches == 5);
}
