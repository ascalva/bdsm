// T21's records and lockstep driver (t21/records.hpp, t21/driver.hpp), their self-test (ADR-0003
// 7.3 and 7.4; the P3 plan, P3.1):
//   - the comparator on bit patterns: a one-ulp change and a signed-zero flip fail, NaNs of other
//     bits are listed apart, a NaN against a number fails, in f64, f32 and integer words; the
//     sinks check every quantity's kind and count; the hashes tell NaN bits apart;
//   - the records' parts (the cluster's side of a sample, the scene's outputs, the state its trailing
//     output unit carries) keep apart in a layout, a fill and a comparison;
//   - filling, comparing and hashing records allocate nothing (T5's hook);
//   - the reference driven twice in lockstep gives 0 differences, per sample and in the final
//     states, on every scene of the library, in double and float, IEEE and flush-to-zero, at the
//     check's size (BDSM_T21_SIZE; quick by default, where each scene and precision runs one of its two
//     seeds) and at the TSan cut, its events counted in the threaded part and asserted;
//   - changes injected mid-run are caught at the sample where each is injected, in a recorded
//     quantity (a solver port's f_end, a contact's force) and in a state (the hammer's velocity
//     before a step, a caught hammer's velocity, a damper's engagement, a string's or a board's
//     mode written in place, which no other recorded quantity shows until a step reads it, and a
//     group's snapshot): a one-ulp change and a signed-zero flip fail there, under flush-to-zero
//     too, and so does a subnormal a float mode holds under flush-to-zero; NaNs of other payloads
//     are listed apart and pass; a change after the last step fails there and in the final hashes;
//   - the driver's rules: the lockstep buffer of 32 samples, jobs that never cross a tick, a
//     stepper that skips a sample or miscounts its events, scenes that differ, a step that leaves
//     the thread in another floating-point mode, and the sizes from the environment.
// Each run prints its report, one line (the test log is the record).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/rt/denormal.hpp"

#include "rt_probe.hpp"
#include "t21/driver.hpp"
#include "t21/scenes.hpp"

namespace {

using bdsm::ClusterTestAccess;
using bdsm::t21::Comparison;
using bdsm::t21::EventCounts;
using bdsm::t21::Layout;
using bdsm::t21::Length;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::Scene;
using bdsm::t21::SceneEntry;
using bdsm::t21::Segmentation;
using bdsm::t21::Stepper;
using bdsm::t21::StepperFactory;
using bdsm::t21::Word;

/// Under a sanitizer the check runs the TSan cuts (test_t21_scenes.cpp's rule); under TSan the
/// participant bound defaults to 4.
constexpr bool kTsan =
#if defined(__SANITIZE_THREAD__)
    true;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif
constexpr bool kSanitized =
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

const bdsm::t21::Sizes& sizes() {
  static const bdsm::t21::Sizes z = bdsm::t21::sizes_from_env(kSanitized, kTsan);
  return z;
}

template <class T>
const SceneEntry<T>* entry(std::string_view name) {
  for (const SceneEntry<T>& e : bdsm::t21::library<T>())
    if (name == e.name) return &e;
  return nullptr;
}

template <class T>
const char* precision_name() {
  return std::is_same_v<T, float> ? "float" : "double";
}

void print(const RunReport& r) { std::printf("[t21-ref] %s\n", r.summary().c_str()); }

bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

// ---- the comparator -----------------------------------------------------------------------------

/// A toy object's walk: three doubles (n of them), two floats, an integer.
struct Toy {
  double a[3] = {1.0, -2.5, 0.0};
  float b[2] = {0.5f, 0.0f};
  long long c = 7;
  int n = 3;
};

template <class S>
void walk_toy(S& s, const Toy& t) {
  s.push("toy");
  s.f64n("a", t.n, [&](int i) { return t.a[i]; });
  s.reals("b", std::span<const float>(t.b));
  s.i64("c", t.c);
  s.pop();
}

std::uint64_t nan64(int bit) { return 0x7ff8000000000000ULL | (std::uint64_t{1} << bit); }
std::uint64_t nan32(int bit) { return 0x7fc00000ULL | (std::uint64_t{1} << bit); }

TEST_CASE("t21 records: the comparator on bit patterns", "[t21]") {
  Layout l;
  {
    bdsm::t21::LayoutSink s(l);
    walk_toy(s, Toy{});
  }
  REQUIRE(l.quantities.size() == 3);
  REQUIRE(l.words == 6);
  CHECK(l.quantities[0].name == "toy.a");
  CHECK(l.quantities[1].word == Word::f32);
  CHECK(l.quantity_of(4) == 1);
  CHECK(l.quantity_of(5) == 2);

  Toy t;
  std::vector<std::uint64_t> ref(l.words, 0);
  {
    bdsm::t21::FillSink s(l, ref);
    walk_toy(s, t);
    REQUIRE(s.ok());
  }
  CHECK(ref[1] == std::bit_cast<std::uint64_t>(-2.5));
  CHECK(ref[4] == std::uint64_t{std::bit_cast<std::uint32_t>(0.0f)});
  CHECK(ref[5] == 7);

  // One change at a time against ref: {word, the changed bits, fails, NaN bits alone}.
  struct Case {
    std::size_t word;
    std::uint64_t bits;
    bool fails;
    bool nan;
    const char* what;
  };
  const Case cases[] = {
      {1, std::bit_cast<std::uint64_t>(std::nextafter(-2.5, 0.0)), true, false, "one ulp, f64"},
      {2, std::bit_cast<std::uint64_t>(-0.0), true, false, "+0 against -0, f64"},
      {4, std::uint64_t{std::bit_cast<std::uint32_t>(-0.0f)}, true, false, "+0 against -0, f32"},
      {3, std::uint64_t{std::bit_cast<std::uint32_t>(std::nextafter(0.5f, 1.0f))}, true, false,
       "one ulp, f32"},
      {5, 8, true, false, "an integer"},
  };
  for (const Case& k : cases) {
    INFO(k.what);
    std::vector<std::uint64_t> cand = ref;
    cand[k.word] = k.bits;
    Comparison c;
    const auto [failing, nans] = bdsm::t21::compare_words(l, ref.data(), cand.data(), 42, "end", false, c);
    CHECK(failing == 1);
    CHECK(nans == 0);
    CHECK(c.differing_words == 1);
    CHECK(c.first.sample == 42);
    CHECK(c.first.quantity == l.quantity_of(k.word));
    CHECK(c.first.index == k.word - l.quantities[l.quantity_of(k.word)].offset);
    CHECK(c.first.reference == ref[k.word]);
    CHECK(c.first.candidate == k.bits);
    const std::string d = bdsm::t21::describe(c.first);
    INFO(d);
    CHECK(contains(d, "sample 42 (end, plain) " + l.quantities[l.quantity_of(k.word)].name));
    CHECK(contains(d, "reference 0x"));
    CHECK(contains(d, "candidate 0x"));
  }
  // NaNs: two payloads are listed apart; a NaN against a number fails.
  {
    std::vector<std::uint64_t> a = ref;
    std::vector<std::uint64_t> b = ref;
    a[0] = nan64(29);
    b[0] = nan64(30);
    a[3] = nan32(0);
    b[3] = nan32(1);
    Comparison c;
    const auto [failing, nans] = bdsm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c);
    CHECK(failing == 0);
    CHECK(nans == 2);
    CHECK(c.first_nan.sample == 7);
    CHECK(c.first_nan.quantity == 0);
    CHECK(c.first_nan.reference == nan64(29));
    CHECK(c.first_nan.candidate == nan64(30));
    b[0] = std::bit_cast<std::uint64_t>(1.0);
    Comparison c2;
    const auto [failing2, nans2] = bdsm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c2);
    CHECK(failing2 == 1);
    CHECK(nans2 == 1);
    // A NaN's sign bit alone is NaN bits too (listed apart).
    b[0] = nan64(29) | 0x8000000000000000ULL;
    Comparison c3;
    CHECK(bdsm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c3) ==
          std::pair<std::int64_t, std::int64_t>{0, 2});
  }
  // The checked sinks: a count or a kind that is not the layout's stops the fill.
  {
    Toy shorter;
    shorter.n = 2;
    std::vector<std::uint64_t> out(l.words, 0);
    bdsm::t21::FillSink s(l, out);
    walk_toy(s, shorter);
    CHECK_FALSE(s.ok());
    std::vector<std::uint64_t> small(l.words - 1, 0);
    bdsm::t21::FillSink s2(l, small);
    walk_toy(s2, t);
    CHECK_FALSE(s2.ok());
  }
  // The hashes: nan1 keeps NaN bits out, raw has them; a zero's sign and one ulp change both.
  {
    const auto hashes = [&l](const Toy& x) {
      std::vector<std::uint64_t> h(2 * l.quantities.size(), 0);
      bdsm::t21::HashSink s(l, h);
      walk_toy(s, x);
      REQUIRE(s.ok());
      return h;
    };
    Toy n1, n2, z, u;
    n1.a[0] = std::bit_cast<double>(nan64(29));
    n2.a[0] = std::bit_cast<double>(nan64(30));
    z.a[2] = -0.0;
    u.a[1] = std::nextafter(-2.5, 0.0);
    const std::vector<std::uint64_t> h0 = hashes(t), h1 = hashes(n1), h2 = hashes(n2), hz = hashes(z),
                                     hu = hashes(u);
    CHECK(h1[0] == h2[0]);
    CHECK(h1[1] != h2[1]);
    CHECK(hz[0] != h0[0]);
    CHECK(hz[1] != h0[1]);
    CHECK(hu[0] != h0[0]);
    CHECK(h0[2] == hz[2]);  // the other quantities' hashes unchanged
  }
}

TEST_CASE("t21 records: a slot compares in record order, its header checked", "[t21]") {
  const SceneEntry<double>* e = entry<double>("wired_key");
  REQUIRE(e != nullptr);
  const std::unique_ptr<Scene<double>> s = e->build(Length::tsan, 1);
  REQUIRE(s != nullptr);
  const bdsm::t21::Recorder<double> rec(s->parts());
  REQUIRE(rec.begin_layout().words > 0);
  std::vector<std::uint64_t> a(rec.slot_words(), 0);
  (void)s->apply(s->events().front());
  rec.fill_begin(a, 0, true);
  s->step(true);
  rec.fill_end(a, 0, true);
  CHECK(a[1] == (bdsm::t21::kSlotAudited | bdsm::t21::kSlotBegun | bdsm::t21::kSlotEnded));
  // An audited sample that differs in its begin part (T3's energy before) and in its end part: the
  // first difference is the begin part's, and the sample counts once.
  {
    std::vector<std::uint64_t> b = a;
    b.at(bdsm::t21::kSlotHeader) ^= 1;  // at(): GCC 14 takes the copy for one that may be empty
    b.at(bdsm::t21::kSlotHeader + rec.begin_layout().words) ^= 1;
    Comparison c;
    bdsm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
    CHECK(c.first.part == std::string_view("begin"));
    CHECK(c.first.index == 0);
    CHECK(c.differing_words == 2);
    CHECK(c.differing_samples == 1);
    CHECK(c.samples == 1);
  }
  // Headers that do not line up: another sample, another audit flag, a fill that failed, a record
  // not ended.
  for (int which = 0; which < 4; ++which) {
    INFO(which);
    std::vector<std::uint64_t> b = a;
    if (which == 0) b.at(0) = 1;
    if (which == 1) b.at(1) &= ~bdsm::t21::kSlotAudited;
    if (which == 2) b.at(1) |= bdsm::t21::kSlotBad;
    if (which == 3) b.at(1) &= ~bdsm::t21::kSlotEnded;
    Comparison c;
    bdsm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
    CHECK(c.structure_errors == 1);
    CHECK_FALSE(c.passed());
    CHECK(c.structure != nullptr);
  }
  // A slot ended for another sample than it was opened for is marked bad.
  {
    std::vector<std::uint64_t> b(rec.slot_words(), 0);
    rec.fill_begin(b, 1, false);
    rec.fill_end(b, 2, false);
    CHECK((b[1] & bdsm::t21::kSlotBad) != 0);
  }
}

// Claim: the records' parts (records.hpp's "Parts"): every quantity of a record is in one; on the wired key
// the shown outputs are the scene's outputs and the trailing state what its key's trailing output unit and
// the balance after the job carry (the FDN's, the bridge's high-pass and mics' carry, the balance's
// running values), every other quantity the cluster's side; a fill of some parts writes their words, those a
// whole fill writes, and no other; a comparison of some parts finds a difference in each of theirs and
// none in the others'. Method: the wired key after 40 samples, its audited and plain layouts, every mask of
// parts, one word of every quantity flipped in turn.
TEST_CASE("t21 records: the parts keep apart in a layout, a fill and a comparison", "[t21]") {
  using bdsm::t21::Part;
  using bdsm::t21::part_bit;
  const SceneEntry<double>* e = entry<double>("wired_key");
  REQUIRE(e != nullptr);
  const std::unique_ptr<Scene<double>> s = e->build(Length::tsan, 1);
  REQUIRE(s != nullptr);
  const bdsm::t21::Recorder<double> rec(s->parts());
  (void)s->apply(s->events().front());
  for (int k = 0; k < 40; ++k) s->step(true);
  constexpr std::uint64_t kUnwritten = 0x5a5a5a5a5a5a5a5aULL;
  for (const bool audited : {false, true}) {
    INFO("audited " << audited);
    const bdsm::t21::Layout& l = rec.end_layout(audited);
    std::vector<std::string> trailing;
    std::size_t count[3] = {};
    for (const bdsm::t21::Quantity& q : l.quantities) {
      ++count[static_cast<int>(q.part)];
      CHECK((q.run == 0) == (q.part == Part::state));
      CHECK((q.part == Part::shown) == q.name.starts_with("outputs."));
      if (q.part == Part::trailing) trailing.push_back(q.name);
    }
    CHECK(count[0] > 100);
    CHECK(count[1] == (audited ? 13U : 11U));  // 8 float, 2 double, the observed doubles; 2 audits more
    std::vector<std::string> want{"bridge_key0.prev_gross"};
    if (audited) want.push_back("bridge_key0.max_balance_error");
    want.insert(want.end(), {"bridge_key0.bridge.drive.last_energy", "bridge_key0.bridge.mic_carry",
                             "bridge_key0.tail.out"});
    if (audited)
      want.insert(want.end(), {"bridge_key0.tail.audit.input", "bridge_key0.tail.audit.coupling",
                               "bridge_key0.tail.audit.dissipated", "bridge_key0.tail.audit.gross",
                               "bridge_key0.fdn_energy_after"});
    want.push_back("bridge_key0.tail.energy");
    CHECK(trailing == want);
    // The fills: a whole one, then every mask over a slot of unwritten words.
    const std::size_t end = bdsm::t21::kSlotHeader + rec.begin_layout().words;
    std::vector<std::uint64_t> whole(rec.slot_words(), 0);
    rec.fill_begin(whole, 39, audited);
    rec.fill_end(whole, 39, audited);
    REQUIRE((whole.at(1) & bdsm::t21::kSlotBad) == 0);
    for (bdsm::t21::PartMask mask = 1; mask <= bdsm::t21::kAllParts; ++mask) {
      INFO("mask " << mask);
      std::vector<std::uint64_t> some(rec.slot_words(), kUnwritten);
      rec.fill_begin(some, 39, audited, mask);
      rec.fill_end(some, 39, audited, mask);
      CHECK((some.at(1) & bdsm::t21::kSlotBad) == 0);
      bool right = true;
      for (const bdsm::t21::Quantity& q : l.quantities)
        for (std::size_t w = 0; w < q.count; ++w) {
          const std::uint64_t x = some[end + q.offset + w];
          right = right && x == ((mask & part_bit(q.part)) != 0 ? whole[end + q.offset + w] : kUnwritten);
        }
      if (audited)
        for (const bdsm::t21::Quantity& q : rec.begin_layout().quantities)
          for (std::size_t w = 0; w < q.count; ++w) {
            const std::uint64_t x = some[bdsm::t21::kSlotHeader + q.offset + w];
            right =
                right && x == ((mask & part_bit(q.part)) != 0 ? whole[bdsm::t21::kSlotHeader + q.offset + w]
                                                              : kUnwritten);
          }
      CHECK(right);
      // The comparison: a word of each quantity in turn.
      std::size_t wrong = 0;
      std::vector<std::uint64_t> other = whole;
      for (const bdsm::t21::Quantity& q : l.quantities) {
        if (q.count == 0) continue;
        other[end + q.offset] ^= 1;
        Comparison c;
        const auto [failing, nans] = bdsm::t21::compare_parts(
            rec, std::span<const std::uint64_t>(whole), std::span<const std::uint64_t>(other), 0, mask, c);
        const std::int64_t expect = (mask & part_bit(q.part)) != 0 ? 1 : 0;
        if (failing + nans != expect || c.structure_errors != 0) ++wrong;
        other[end + q.offset] ^= 1;
      }
      CHECK(wrong == 0);
    }
  }
}

// ---- no allocation in the per-sample path ----------------------------------------------------------

TEST_CASE("t21 records: filling, comparing and hashing allocate nothing", "[t21]") {
  if (!bdsmtest::rt::Probe::counts_allocations()) SKIP("T5's allocation hook is not linked in this build");
  for (const char* name : {"wired_key", "top_chord_ff_2", "damped_key_60_k2", "typical_pedal"}) {
    INFO(name);
    const SceneEntry<double>* e = entry<double>(name);
    REQUIRE(e != nullptr);
    const std::unique_ptr<Scene<double>> s = e->build(Length::tsan, 1);
    REQUIRE(s != nullptr);
    const bdsm::t21::Recorder<double> rec(s->parts());
    std::vector<std::uint64_t> a(rec.slot_words(), 0), b(rec.slot_words(), 0), h(rec.final_words(), 0);
    Comparison c;
    const std::span<const bdsm::t21::Event> ev = s->events();
    std::size_t next = 0;
    long allocations = 0;
    for (std::int64_t k = 0; k < 96; ++k) {
      for (; next < ev.size() && ev[next].sample == k; ++next) (void)s->apply(ev[next]);
      const bool audited = k % 2 == 1;
      const long before = bdsmtest::rt::g_allocs.load();
      bdsmtest::rt::g_watch = true;
      rec.fill_begin(a, k, audited);
      bdsmtest::rt::g_watch = false;
      s->step(audited);
      bdsmtest::rt::g_watch = true;
      rec.fill_end(a, k, audited);
      std::memcpy(b.data(), a.data(), a.size() * sizeof(std::uint64_t));
      bdsm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
      const bool hashed = rec.hash_final(h);
      bdsmtest::rt::g_watch = false;
      allocations += bdsmtest::rt::g_allocs.load() - before;
      CHECK(hashed);
    }
    CHECK(allocations == 0);
    CHECK(c.samples == 96);
    CHECK(c.passed());
    CHECK(c.nan_words == 0);
  }
}

// ---- the reference driven twice ----------------------------------------------------------------------

/// The segmentation and the FP mode a seed draws for the determinism runs: blocks drawn, of 7, 32,
/// 1, 128 or 1024 samples; jobs drawn on odd seeds; flush-to-zero on even seeds.
Segmentation segmentation_of(std::uint64_t seed) {
  constexpr int kBlocks[] = {0, 7, 32, 1, 128, 1024};
  return Segmentation{kBlocks[(seed - 1) % 6], seed % 2 == 1};
}

/// The determinism runs of the library's scenes of one half (entries i with i % 2 == half; ctest's
/// parallel jobs share the four cases), or of BDSM_T21_SCENE's scene (in half 0). At the quick length with
/// two seeds (ctest's default) a scene runs one of them per precision, the other one in the other, so each
/// scene meets both, and both FP modes, in half the time.
template <class T>
void reference_twice(Length length, std::size_t half) {
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  int runs = 0;
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  for (std::size_t i = 0; i < lib.size(); ++i) {
    const SceneEntry<T>& e = lib[i];
    if (z.scene.empty() ? i % 2 != half : (z.scene != e.name || half != 0)) continue;
    const bool share = length == Length::quick && z.seeds == 2 && z.scene.empty();
    const std::uint64_t mine = 1 + (i / 2 + (std::is_same_v<T, float> ? 1 : 0)) % 2;
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed) {
      if (share && seed != mine) continue;
      RunConfig cfg;
      cfg.scene = e.name;
      cfg.length = length;
      cfg.precision = precision_name<T>();
      cfg.seed = seed;
      cfg.ftz = seed % 2 == 0;
      cfg.segmentation = segmentation_of(seed);
      const RunReport r = bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, length, seed),
                                                     bdsm::t21::reference_of(e, length, seed), cfg);
      print(r);
      INFO(r.summary());
      CHECK(r.ok);
      CHECK(r.samples.samples == r.samples_run);
      CHECK(r.samples.differing_words == 0);
      CHECK(r.samples.nan_words == 0);  // one build twice: not even NaN bits differ
      CHECK(r.final_differences == 0);
      CHECK(r.final_nan_differences == 0);
      CHECK(r.final_quantities > 0);
      CHECK(r.longest_job <= bdsm::t21::kMaxJob);
      CHECK(r.taken.total() + r.refused.total() == r.scheduled.total());
      ++runs;
    }
  }
  INFO("BDSM_T21_SCENE=" << z.scene << " names no scene of the library");
  CHECK((runs > 0 || (!z.scene.empty() && half != 0)));
}

/// The lengths of the determinism runs: the check's size and the TSan cut.
std::vector<Length> twice_lengths() {
  std::vector<Length> l{sizes().length};
  if (sizes().length != Length::tsan) l.push_back(Length::tsan);
  return l;
}

TEST_CASE("t21 reference: driven twice, the library's first half, double", "[t21]") {
  for (const Length l : twice_lengths()) reference_twice<double>(l, 0);
}
TEST_CASE("t21 reference: driven twice, the library's second half, double", "[t21]") {
  for (const Length l : twice_lengths()) reference_twice<double>(l, 1);
}
TEST_CASE("t21 reference: driven twice, the library's first half, float", "[t21]") {
  for (const Length l : twice_lengths()) reference_twice<float>(l, 0);
}
TEST_CASE("t21 reference: driven twice, the library's second half, float", "[t21]") {
  for (const Length l : twice_lengths()) reference_twice<float>(l, 1);
}

// ---- injections ---------------------------------------------------------------------------------------

/// A change the self-test makes at one sample: before the step (a state: its events applied,
/// begin_sample not called) or after it (end_sample not called yet). fn sets *found when it found
/// its target.
template <class T>
struct Injection {
  std::int64_t sample = -1;
  bool after = true;
  void (*fn)(Scene<T>&, const Injection&) = nullptr;
  std::uint64_t arg = 0;
  bool* found = nullptr;
  std::int64_t* out = nullptr;  ///< what fn found, where it reports it (a mode's index)
};

template <class T>
class InjectingStepper final : public bdsm::t21::ReferenceStepper<T> {
 public:
  InjectingStepper(std::unique_ptr<Scene<T>> s, const Injection<T>& inj)
      : bdsm::t21::ReferenceStepper<T>(std::move(s)), inj_(inj) {}
  [[nodiscard]] const char* policy() const noexcept override { return "reference+injection"; }

 protected:
  void before_step(std::int64_t k) noexcept override {
    if (!inj_.after && k == inj_.sample && inj_.fn != nullptr) inj_.fn(this->scene_for_test(), inj_);
  }
  void after_step(std::int64_t k) noexcept override {
    if (inj_.after && k == inj_.sample && inj_.fn != nullptr) inj_.fn(this->scene_for_test(), inj_);
  }

 private:
  Injection<T> inj_;
};

template <class T>
StepperFactory<T> injecting(const SceneEntry<T>& e, Length length, const Injection<T>& inj) {
  return [&e, length, inj]() -> std::unique_ptr<Stepper<T>> {
    return std::make_unique<InjectingStepper<T>>(e.build(length, 1), inj);
  };
}

template <class T>
bdsm::BridgeKey<T>& bridge_key(Scene<T>& s) {
  return *s.parts().bridge_keys.front();
}

/// v one ulp up in T.
template <class T>
double up(double v) {
  if constexpr (std::is_same_v<T, float>)
    return static_cast<double>(std::nextafter(static_cast<float>(v), std::numeric_limits<float>::infinity()));
  else
    return std::nextafter(v, std::numeric_limits<double>::infinity());
}

/// A recorded quantity: solver port 0's f_end one ulp up.
template <class T>
void f_end_ulp(Scene<T>& s, const Injection<T>& inj) {
  const std::span<double> f = ClusterTestAccess::f_end_for_test(bridge_key(s).cluster());
  if (f.empty()) return;
  f[0] = std::nextafter(f[0], std::numeric_limits<double>::infinity());
  *inj.found = true;
}

/// A recorded quantity: solver port 0's f_end a quiet NaN with payload bit arg.
template <class T>
void f_end_nan(Scene<T>& s, const Injection<T>& inj) {
  const std::span<double> f = ClusterTestAccess::f_end_for_test(bridge_key(s).cluster());
  if (f.empty()) return;
  f[0] = std::bit_cast<double>(nan64(static_cast<int>(inj.arg)));
  *inj.found = true;
}

/// A recorded quantity: contact 0's force, a zero, its sign flipped.
template <class T>
void contact_force_flip(Scene<T>& s, const Injection<T>& inj) {
  bdsm::ContactState& cs = ClusterTestAccess::contact_state_for_test(bridge_key(s).cluster(), 0);
  const auto bits = std::bit_cast<std::uint64_t>(cs.force);
  if ((bits & ~0x8000000000000000ULL) != 0) return;  // not a zero
  cs.force = std::bit_cast<double>(bits ^ 0x8000000000000000ULL);
  *inj.found = true;
}

/// A state: the hammer's velocity one ulp up (before the step: the step carries it).
template <class T>
void hammer_ulp(Scene<T>& s, const Injection<T>& inj) {
  bdsm::ModalBank<T>& h = bridge_key(s).hammer();
  h.set_state(0, h.position(0), up<T>(h.velocity(0)));
  *inj.found = true;
}

/// A state: a caught hammer's velocity (+0) set to -0 (after the step: the next step adds +0).
template <class T>
void hammer_zero_flip(Scene<T>& s, const Injection<T>& inj) {
  bdsm::ModalBank<T>& h = bridge_key(s).hammer();
  if (std::bit_cast<std::uint64_t>(h.position(0)) != 0 || std::bit_cast<std::uint64_t>(h.velocity(0)) != 0)
    return;
  h.set_state(0, h.position(0), -0.0);
  *inj.found = true;
}

/// A state: the hammer's velocity a quiet NaN with payload bit arg (29 or more: a float keeps it).
template <class T>
void hammer_nan(Scene<T>& s, const Injection<T>& inj) {
  bdsm::ModalBank<T>& h = bridge_key(s).hammer();
  h.set_state(0, h.position(0), std::bit_cast<double>(nan64(static_cast<int>(inj.arg))));
  *inj.found = true;
}

/// A state: a damped key's damper lifted with +0 (arg 0) or -0 (arg 1), before the step.
template <class T>
void damper_lift(Scene<T>& s, const Injection<T>& inj) {
  (void)s.parts().string_keys.front()->damper().set_engagement(0, inj.arg != 0 ? -0.0 : 0.0);
  *inj.found = true;
}

/// A state only the final records hold: the group's snapshot of its first string's last mode's
/// velocity, one ulp up, after the last step.
template <class T>
void snapshot_ulp(Scene<T>& s, const Injection<T>& inj) {
  const bdsm::SubstepString<T>& st = s.parts().string_keys.front()->substep_group().string(0);
  if (st.v0.empty()) return;
  T& v = st.v0[st.v0.size() - 1];
  v = std::nextafter(v, std::numeric_limits<T>::infinity());
  *inj.found = true;
}

/// A mode's position storage, reached through position(n, m)'s column access and written in
/// place: no set_state, so no recompute_flows and no edit(). Until a step reads the mode, nothing
/// recorded but the mode itself differs (the independent check's planted change of 2026-12-19).
template <class T>
T* mode_position(const bdsm::ModalBank<T>& b, int n) {
  T* p = nullptr;
  (void)b.position(n, [&p](const auto& col, std::size_t i) noexcept -> T {
    p = &col[i];
    return col[i];
  });
  return p;
}

/// The string a scene's first strike reaches first: the bridge key's cluster's slot 0
/// (wired_key), the string key's first (the damped keys), or Parts' first (typical, subnormal).
template <class T>
const bdsm::CBString<T>* first_string(Scene<T>& s) {
  if (!s.parts().bridge_keys.empty()) return ClusterTestAccess::string(bridge_key(s).cluster(), 0);
  if (!s.parts().string_keys.empty()) return &std::as_const(*s.parts().string_keys.front()).string(0, 0);
  return s.parts().strings.empty() ? nullptr : s.parts().strings.front();
}

/// The unsigned word of T's bits.
template <class T>
using Bits = std::conditional_t<std::is_same_v<T, float>, std::uint32_t, std::uint64_t>;

/// A state no other recorded quantity shows until a step reads it: the first string's mode arg,
/// its position one ulp up in T, in place (after the step).
template <class T>
void string_mode_ulp(Scene<T>& s, const Injection<T>& inj) {
  const bdsm::CBString<T>* str = first_string(s);
  if (str == nullptr || inj.arg >= static_cast<std::uint64_t>(str->bank().modes())) return;
  T* q = mode_position(str->bank(), static_cast<int>(inj.arg));
  *q = std::nextafter(*q, std::numeric_limits<T>::infinity());
  *inj.found = true;
}

/// The same in a board no output reads: the scene's first cluster's bank 0 (typical's board, a
/// plain bank of Parts), mode arg.
template <class T>
void board_mode_ulp(Scene<T>& s, const Injection<T>& inj) {
  if (s.parts().clusters.empty()) return;
  const bdsm::ModalBank<T>* b = ClusterTestAccess::bank(*s.parts().clusters.front(), 0);
  if (b == nullptr || inj.arg >= static_cast<std::uint64_t>(b->modes())) return;
  T* q = mode_position(*b, static_cast<int>(inj.arg));
  *q = std::nextafter(*q, std::numeric_limits<T>::infinity());
  *inj.found = true;
}

/// A zero mode state's sign flipped in place (after the step): Parts' strings in order, each from
/// its last mode down, the first mode whose position is a zero (under flush-to-zero the subnormal
/// scene's modes reach zero); its index goes to *out.
template <class T>
void string_mode_zero_flip(Scene<T>& s, const Injection<T>& inj) {
  constexpr Bits<T> sign = Bits<T>{1} << (8 * sizeof(T) - 1);
  for (const bdsm::CBString<T>* str : s.parts().strings)
    for (int n = str->bank().modes() - 1; n >= 0; --n) {
      T* q = mode_position(str->bank(), n);
      const Bits<T> bits = std::bit_cast<Bits<T>>(*q);
      if ((bits & ~sign) != 0) continue;
      *q = std::bit_cast<T>(static_cast<Bits<T>>(bits ^ sign));
      *inj.found = true;
      *inj.out = n;
      return;
    }
}

/// A state that holds a subnormal under flush-to-zero (a step reads it as 0; loads and stores keep
/// it): the first string's mode 9, its position set in place to the subnormal of bits arg.
template <class T>
void string_mode_subnormal(Scene<T>& s, const Injection<T>& inj) {
  const bdsm::CBString<T>* str = first_string(s);
  if (str == nullptr || str->bank().modes() <= 9) return;
  *mode_position(str->bank(), 9) = std::bit_cast<T>(static_cast<Bits<T>>(inj.arg));
  *inj.found = true;
}

/// Rounding toward zero, in the control register that the engine's arithmetic obeys. Not std::fesetround():
/// on x86-64 that changes the x87 unit's own register too, which nothing here computes in and nobody
/// restores.
#if defined(BDSM_DENORMAL_X86)
constexpr std::uint64_t kTowardZero = 0x6000;  // MXCSR's bits 13 and 14
#else
constexpr std::uint64_t kTowardZero = 0xC00000;  // FPCR's and FPSCR's bits 22 and 23
#endif
void round_toward_zero() noexcept { bdsm::rt::write_fp_control(bdsm::rt::fp_control_copy() | kTowardZero); }

/// The thread left flushing subnormals, as by a guard that nobody closes; with arg 1, rounding toward zero.
template <class T>
void leave_mode(Scene<T>&, const Injection<T>& inj) {
  alignas(bdsm::DenormalGuard) static std::byte never_closed[sizeof(bdsm::DenormalGuard)];
  if (inj.arg == 0)
    ::new (static_cast<void*>(never_closed)) bdsm::DenormalGuard;
  else
    round_toward_zero();
  *inj.found = true;
}

RunConfig injection_config(const char* scene, const char* precision) {
  RunConfig cfg;
  cfg.scene = scene;
  cfg.length = Length::tsan;
  cfg.precision = precision;
  cfg.seed = 1;
  cfg.segmentation = Segmentation{0, true};
  return cfg;
}

/// The run of the scene's reference against itself with `inj` in the candidate (and `ref_inj` in
/// the reference, if it has a function).
template <class T>
RunReport injected(const char* scene, const Injection<T>& inj, const Injection<T>& ref_inj = {},
                   bdsm::t21::Audits audits = bdsm::t21::Audits::drawn, bool ftz = false) {
  const SceneEntry<T>* e = entry<T>(scene);
  REQUIRE(e != nullptr);
  RunConfig cfg = injection_config(scene, precision_name<T>());
  cfg.audits = audits;
  cfg.ftz = ftz;
  const StepperFactory<T> ref = ref_inj.fn != nullptr ? injecting(*e, Length::tsan, ref_inj)
                                                      : bdsm::t21::reference_of(*e, Length::tsan, 1);
  const RunReport r = bdsm::t21::run_lockstep<T>(ref, injecting(*e, Length::tsan, inj), cfg);
  print(r);
  return r;
}

/// Bits that differ in the sign alone, between two zeros.
bool zero_flip(std::uint64_t a, std::uint64_t b, Word w) {
  const std::uint64_t sign = w == Word::f32 ? 0x80000000ULL : 0x8000000000000000ULL;
  return (a ^ b) == sign && (a & ~sign) == 0;
}

template <class T>
void injections() {
  // A recorded quantity, one ulp: f_end[0] after sample 100's step.
  {
    bool found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{100, true, &f_end_ulp<T>, 0, &found});
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 100);
    CHECK(r.first_name == "bridge_key0.cluster.f_end");
    CHECK(r.samples.first.index == 0);
    CHECK(r.samples.first.part == std::string_view("end"));
    // One ulp toward +inf: the bits move by one, up for a positive value, down for a negative one.
    CHECK((r.samples.first.candidate - r.samples.first.reference == 1 ||
           r.samples.first.reference - r.samples.first.candidate == 1));
    CHECK(contains(r.failure, "seed=1"));
    CHECK(contains(r.failure, "policy=reference+injection"));
    CHECK(contains(r.failure, "sample 100"));
  }
  // A recorded quantity, a signed zero: contact 0's force after the catch (329) and before the
  // cut's restrike (400).
  {
    bool found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{380, true, &contact_force_flip<T>, 0, &found});
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 380);
    CHECK(r.first_name == "bridge_key0.cluster.contact.force");
    CHECK(zero_flip(r.samples.first.reference, r.samples.first.candidate, r.samples.first.word));
  }
  // A state mid-run, one ulp: the hammer's velocity before sample 24's step (in flight).
  {
    bool found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{24, false, &hammer_ulp<T>, 0, &found});
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 24);
    CHECK(r.samples.differing_samples > 1);  // a state: it carries on
  }
  // A state mid-run, a signed zero: the caught hammer's velocity after sample 380's step; the next
  // step adds +0, so that sample alone differs.
  {
    bool found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{380, true, &hammer_zero_flip<T>, 0, &found});
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 380);
    CHECK(zero_flip(r.samples.first.reference, r.samples.first.candidate, r.samples.first.word));
  }
  // A state mid-run, a signed zero: a damped key's damper lifted with -0 against +0 before sample
  // 300's step.
  {
    bool found = false;
    bool ref_found = false;
    const RunReport r = injected<T>("damped_key_60_k2", Injection<T>{300, false, &damper_lift<T>, 1, &found},
                                    Injection<T>{300, false, &damper_lift<T>, 0, &ref_found});
    REQUIRE(found);
    REQUIRE(ref_found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 300);
    CHECK(zero_flip(r.samples.first.reference, r.samples.first.candidate, r.samples.first.word));
  }
  // NaN payloads, in a state mid-run: the hammer's velocity a NaN of payload bit 29 in the
  // reference and 30 in the candidate before sample 200's step: listed apart, the run passes.
  {
    bool found = false;
    bool ref_found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{200, false, &hammer_nan<T>, 30, &found},
                                    Injection<T>{200, false, &hammer_nan<T>, 29, &ref_found});
    REQUIRE(found);
    REQUIRE(ref_found);
    INFO(r.summary());
    CHECK(r.ok);
    CHECK(r.samples.differing_words == 0);
    CHECK(r.samples.nan_words > 0);
    CHECK(r.samples.first_nan.sample == 200);
    CHECK(r.final_differences == 0);
    CHECK(r.final_nan_differences > 0);
    CHECK_FALSE(r.nan_listing.empty());
  }
  // NaN payloads, in a recorded quantity: f_end[0] after sample 250's step.
  {
    bool found = false;
    bool ref_found = false;
    const RunReport r = injected<T>("wired_key", Injection<T>{250, true, &f_end_nan<T>, 30, &found},
                                    Injection<T>{250, true, &f_end_nan<T>, 29, &ref_found});
    REQUIRE(found);
    REQUIRE(ref_found);
    INFO(r.summary());
    CHECK(r.ok);
    CHECK(r.samples.differing_words == 0);
    CHECK(r.samples.first_nan.sample == 250);
    CHECK(r.nan_name == "bridge_key0.cluster.f_end");
  }
  // A state mid-run that no other quantity shows until a step reads it: a string's mode, one ulp
  // in its position, in place after sample 100's step, plain samples. Every bank's modes are in
  // every sample's records, ahead of the displacements computed from them, so each is caught at
  // 100 and named, mode and all. While only hammers and boards behind outputs were recorded per
  // sample, in double, wired_key's mode 9, typical's 6 and damped_key_60_k2's 10 passed, wired_key's
  // 20 and 43 were first reported at 110 (f_end[1]) and 248 (phi[1]), and its 0 as a displacement
  // (the independent check found these, 2026-12-19).
  {
    struct Case {
      const char* scene;
      std::uint64_t mode;
      const char* prefix;  // the string's record name begins so
    };
    for (const Case& k : {Case{"wired_key", 0, "bridge_key0.cluster.string0."},
                          Case{"wired_key", 9, "bridge_key0.cluster.string0."},
                          Case{"wired_key", 20, "bridge_key0.cluster.string0."},
                          Case{"wired_key", 43, "bridge_key0.cluster.string0."}, Case{"typical", 6, ""},
                          Case{"damped_key_60_k2", 10, "string_key0."}}) {
      bool found = false;
      const RunReport r = injected<T>(k.scene, Injection<T>{100, true, &string_mode_ulp<T>, k.mode, &found},
                                      {}, bdsm::t21::Audits::plain);
      INFO(k.scene << " mode " << k.mode << ": " << r.summary());
      REQUIRE(found);
      CHECK_FALSE(r.ok);
      CHECK(r.samples.first.sample == 100);
      CHECK(r.first_name.starts_with(k.prefix));
      CHECK(r.first_name.ends_with(".bank.q"));
      CHECK(r.samples.first.index == k.mode);
      CHECK(r.samples.first.word == (std::is_same_v<T, float> ? Word::f32 : Word::f64));
      CHECK(contains(r.failure, "sample 100 (end, plain) "));
    }
  }
  // The same in a board no output reads (typical's, a plain bank of its cluster): caught at 100.
  {
    bool found = false;
    const RunReport r = injected<T>("typical", Injection<T>{100, true, &board_mode_ulp<T>, 5, &found}, {},
                                    bdsm::t21::Audits::plain);
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 100);
    CHECK(r.first_name == "cluster0.bank0.q");
    CHECK(r.samples.first.index == 5);
  }
  // A state mid-run, a signed zero: under flush-to-zero the subnormal scene's string modes reach
  // zero; the first zero position found after sample 100's step has its sign flipped in place.
  // Nothing else showed it while only hammers and boards behind outputs were recorded per sample
  // (the run passed; the independent check's, 2026-12-19).
  {
    bool found = false;
    std::int64_t mode = -1;
    const RunReport r =
        injected<T>("subnormal", Injection<T>{100, true, &string_mode_zero_flip<T>, 0, &found, &mode}, {},
                    bdsm::t21::Audits::plain, true);
    REQUIRE(found);
    INFO("mode " << mode << ": " << r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 100);
    CHECK(r.first_name.ends_with(".bank.q"));
    CHECK(static_cast<std::int64_t>(r.samples.first.index) == mode);
    CHECK(zero_flip(r.samples.first.reference, r.samples.first.candidate, r.samples.first.word));
    CHECK(contains(r.failure, "fp=ftz"));
  }
  // A state that holds a subnormal under flush-to-zero: the first string's mode 9 set in place to
  // the subnormal of bits 3 in the reference and 5 in the candidate, after sample 100's step. A
  // step reads both as 0, so only sample 100 differs; a mode is recorded in T's own bits, since a
  // float converted to double under flush-to-zero reads as 0 (FPCR.FZ flushes the conversion).
  {
    bool found = false;
    bool ref_found = false;
    const RunReport r = injected<T>(
        "wired_key", Injection<T>{100, true, &string_mode_subnormal<T>, 5, &found},
        Injection<T>{100, true, &string_mode_subnormal<T>, 3, &ref_found}, bdsm::t21::Audits::plain, true);
    REQUIRE(found);
    REQUIRE(ref_found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 100);
    CHECK(r.first_name == "bridge_key0.cluster.string0.bank.q");
    CHECK(r.samples.first.index == 9);
    CHECK(r.samples.first.reference == 3);
    CHECK(r.samples.first.candidate == 5);
    CHECK(r.samples.differing_samples == 1);
  }
  // A group's snapshot mid-run (plain samples, so that no energy reads it): caught at its sample.
  {
    bool found = false;
    const RunReport r = injected<T>("damped_key_60_k2", Injection<T>{300, true, &snapshot_ulp<T>, 0, &found},
                                    {}, bdsm::t21::Audits::plain);
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == 300);
    CHECK(r.first_name == "string_key0.cluster.group0.string0.snapshot.v0");
  }
  // The same after the last step: caught in the last sample's records, and the final hashes differ.
  {
    const SceneEntry<T>* e = entry<T>("damped_key_60_k2");
    REQUIRE(e != nullptr);
    const std::int64_t last = e->build(Length::tsan, 1)->samples() - 1;
    bool found = false;
    const RunReport r = injected<T>("damped_key_60_k2", Injection<T>{last, true, &snapshot_ulp<T>, 0, &found},
                                    {}, bdsm::t21::Audits::plain);
    REQUIRE(found);
    INFO(r.summary());
    CHECK_FALSE(r.ok);
    CHECK(r.samples.differing_samples == 1);
    CHECK(r.samples.first.sample == last);
    CHECK(r.first_name == "string_key0.cluster.group0.string0.snapshot.v0");
    CHECK(r.final_differences == 1);
    CHECK(r.final_first == "string_key0.cluster.group0.string0.snapshot.v0");
  }
}

TEST_CASE("t21 reference: injected changes caught at their sample, double", "[t21]") { injections<double>(); }
TEST_CASE("t21 reference: injected changes caught at their sample, float", "[t21]") { injections<float>(); }

// ---- the driver's rules ---------------------------------------------------------------------------------

/// A candidate whose observer misses one sample's end_sample.
template <class T>
class SkippingStepper final : public bdsm::t21::ReferenceStepper<T> {
 public:
  SkippingStepper(std::unique_ptr<Scene<T>> s, std::int64_t skip)
      : bdsm::t21::ReferenceStepper<T>(std::move(s)), skip_(skip) {}
  [[nodiscard]] bool step_block(int n, bool audit, bdsm::t21::Observer<T>& obs) noexcept override {
    Filter f(obs, skip_);
    return bdsm::t21::ReferenceStepper<T>::step_block(n, audit, f);
  }

 private:
  struct Filter final : bdsm::t21::Observer<T> {
    Filter(bdsm::t21::Observer<T>& o, std::int64_t s) : inner(o), skip(s) {}
    void begin_sample(std::int64_t k, bool a) noexcept override { inner.begin_sample(k, a); }
    void end_sample(std::int64_t k, bool a) noexcept override {
      if (k != skip) inner.end_sample(k, a);
    }
    bdsm::t21::Observer<T>& inner;
    std::int64_t skip;
  };
  std::int64_t skip_;
};

/// A candidate that reports one strike fewer than it took.
template <class T>
class MiscountingStepper final : public bdsm::t21::ReferenceStepper<T> {
 public:
  using bdsm::t21::ReferenceStepper<T>::ReferenceStepper;
  [[nodiscard]] const EventCounts& taken() const noexcept override {
    fake_ = bdsm::t21::ReferenceStepper<T>::taken();
    if (fake_.n[0] > 0) --fake_.n[0];
    return fake_;
  }

 private:
  mutable EventCounts fake_;
};

/// A candidate that changes a state after its last sample's records: the first string's mode 0, one
/// ulp, in its end_block once the run is done.
template <class T>
class LateStepper final : public bdsm::t21::ReferenceStepper<T> {
 public:
  using bdsm::t21::ReferenceStepper<T>::ReferenceStepper;
  [[nodiscard]] const char* policy() const noexcept override { return "reference+late-change"; }
  void end_block() noexcept override {
    if (this->position() != this->scene().samples()) return;
    const bdsm::CBString<T>* str = first_string(this->scene_for_test());
    if (str == nullptr) return;
    T* q = mode_position(str->bank(), 0);
    *q = std::nextafter(*q, std::numeric_limits<T>::infinity());
  }
};

TEST_CASE("t21 driver: the lockstep buffer, jobs and ticks", "[t21]") {
  // The buffer: 32 slots, refused outside.
  bdsm::t21::LockstepBuffer buf(5);
  CHECK(bdsm::t21::LockstepBuffer::kSamples == 32);
  CHECK(buf.bytes() == 32 * 5 * sizeof(std::uint64_t));
  CHECK(buf.slot(31).size() == 5);
  CHECK(buf.slot(32).empty());
  CHECK(buf.slot(-1).empty());

  // A job never crosses a tick: retune's cluster starts its clock at 1, so its first tick is at
  // sample 31.
  const SceneEntry<double>* e = entry<double>("retune");
  REQUIRE(e != nullptr);
  bdsm::t21::ReferenceStepper<double> st(e->build(Length::tsan, 1));
  REQUIRE(st.error() == nullptr);
  CHECK(st.max_job() == 31);
  struct Count final : bdsm::t21::Observer<double> {
    void begin_sample(std::int64_t, bool) noexcept override { ++begun; }
    void end_sample(std::int64_t, bool) noexcept override { ++ended; }
    int begun = 0;
    int ended = 0;
  } obs;
  CHECK_FALSE(st.step_block(32, false, obs));
  CHECK_FALSE(st.step_block(0, false, obs));
  CHECK(obs.begun == 0);
  CHECK(st.step_block(31, false, obs));
  CHECK(obs.ended == 31);
  CHECK(st.position() == 31);
  CHECK(st.max_job() == 32);
  CHECK_FALSE(st.step_block(33, true, obs));
  CHECK(st.step_block(32, true, obs));
  CHECK(st.max_job() == 32);

  // The driver's jobs: the longest allowed fills the buffer.
  RunConfig cfg = injection_config("wired_key", "double");
  cfg.segmentation = Segmentation{1024, false};
  const SceneEntry<double>* w = entry<double>("wired_key");
  REQUIRE(w != nullptr);
  const RunReport r = bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1),
                                                      bdsm::t21::reference_of(*w, Length::tsan, 1), cfg);
  print(r);
  CHECK(r.ok);
  CHECK(r.longest_job == 32);
  CHECK(r.buffer_bytes == 32 * r.slot_words * sizeof(std::uint64_t));
  // wired_key's TSan cut: 512 samples in jobs of 32, but for the restrike at 400, which a job may
  // not straddle: [384, 400) and [400, 416).
  CHECK(r.jobs == 17);
  CHECK(r.shortest_job == 16);
}

// Claim: a step that leaves the thread in another floating-point mode fails its run, and the report names it,
// though both sides then step in that mode and their records agree. So does a run that begins in one. After
// the run the thread has its first mode again. Method: the wired key against itself; one side leaves
// flush-to-zero on, or rounding toward zero, after sample 100. The mode is read in the control register that
// the driver holds.
TEST_CASE("t21 driver: a floating-point mode left behind is found", "[t21]") {
  {
    const bdsm::DenormalGuard probe;
    if (!bdsm::DenormalGuard::active()) SKIP("this build knows no floating-point control register");
  }
  const std::uint64_t first_mode = bdsm::rt::fp_control_copy();
  const auto first_mode_again = [first_mode] { CHECK(bdsm::rt::fp_control_copy() == first_mode); };
  // The bits above are the rounding's: 1/10 rounds up to nearest, down toward zero. Volatile, so that each
  // quotient is computed at its place, in the mode there.
  volatile double ten = 10.0;
  volatile double nearest = 1.0 / ten;
  round_toward_zero();
  volatile double down = 1.0 / ten;
  bdsm::rt::write_fp_control(first_mode);
  CHECK(down < nearest);
  for (const std::uint64_t mode : {0U, 1U}) {
    INFO((mode == 0 ? "flush-to-zero" : "toward zero"));
    bool found = false;
    const Injection<double> leaves{100, true, &leave_mode<double>, mode, &found};
    const RunReport cand = injected<double>("wired_key", leaves);
    CHECK(found);
    CHECK_FALSE(cand.ok);
    CHECK((cand.samples.passed() || mode != 0));  // rounding shows in the job's last samples, flushing not
    CHECK(contains(cand.failure, "the candidate left the thread in another floating-point mode"));
    first_mode_again();
    found = false;
    const RunReport ref = injected<double>("wired_key", Injection<double>{}, leaves);
    CHECK(found);
    CHECK_FALSE(ref.ok);
    CHECK(ref.samples.passed());
    CHECK(contains(ref.failure, "the reference left the thread in another floating-point mode"));
    first_mode_again();
  }
  round_toward_zero();
  const RunReport late = injected<double>("wired_key", Injection<double>{});
  CHECK_FALSE(late.ok);
  CHECK(late.samples_run == 0);
  CHECK(contains(late.failure, "the run began in another floating-point mode"));
  first_mode_again();
}

TEST_CASE("t21 driver: refusals and event counts", "[t21]") {
  const SceneEntry<double>* w = entry<double>("wired_key");
  const SceneEntry<double>* d = entry<double>("damped_key_60_k2");
  const SceneEntry<double>* tp = entry<double>("typical_efforts");
  REQUIRE(w != nullptr);
  REQUIRE(d != nullptr);
  REQUIRE(tp != nullptr);
  // A candidate that misses a sample's end.
  {
    RunConfig cfg = injection_config("wired_key", "double");
    const StepperFactory<double> skipping = [w]() -> std::unique_ptr<Stepper<double>> {
      return std::make_unique<SkippingStepper<double>>(w->build(Length::tsan, 1), 77);
    };
    const RunReport r =
        bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1), skipping, cfg);
    print(r);
    CHECK_FALSE(r.ok);
    CHECK(contains(r.failure, "the candidate refused or broke the job"));
  }
  // A candidate that miscounts its events.
  {
    RunConfig cfg = injection_config("wired_key", "double");
    const StepperFactory<double> miscounting = [w]() -> std::unique_ptr<Stepper<double>> {
      return std::make_unique<MiscountingStepper<double>>(w->build(Length::tsan, 1));
    };
    const RunReport r =
        bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1), miscounting, cfg);
    print(r);
    CHECK_FALSE(r.ok);
    CHECK(contains(r.failure, "events in the threaded part"));
  }
  // Scenes that differ, and schedules that differ (one scene, two seeds).
  {
    RunConfig cfg = injection_config("wired_key", "double");
    const RunReport r = bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1),
                                                        bdsm::t21::reference_of(*d, Length::tsan, 1), cfg);
    CHECK_FALSE(r.ok);
    CHECK(contains(r.failure, "scenes differ"));
    RunConfig cfg2 = injection_config("typical_efforts", "double");
    const RunReport r2 = bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*tp, Length::tsan, 1),
                                                         bdsm::t21::reference_of(*tp, Length::tsan, 2), cfg2);
    CHECK_FALSE(r2.ok);
    CHECK(contains(r2.failure, "scenes differ"));
    CHECK(bdsm::t21::run_lockstep<double>(nullptr, bdsm::t21::reference_of(*w, Length::tsan, 1), cfg)
              .failure.size() > 0);
    RunConfig bad = cfg;
    bad.threaded_from = -1;
    CHECK_FALSE(bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1),
                                                bdsm::t21::reference_of(*w, Length::tsan, 1), bad)
                    .ok);
  }
  // A change after the last sample's records (in the candidate's last end_block): every sample's
  // records agree, and the final hashes fail the run.
  {
    RunConfig cfg = injection_config("wired_key", "double");
    const StepperFactory<double> late = [w]() -> std::unique_ptr<Stepper<double>> {
      return std::make_unique<LateStepper<double>>(w->build(Length::tsan, 1));
    };
    const RunReport r =
        bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*w, Length::tsan, 1), late, cfg);
    print(r);
    CHECK_FALSE(r.ok);
    CHECK(r.samples.passed());
    CHECK(r.final_differences >= 1);  // the mode, and what is computed from it (its displacement)
    CHECK(r.final_first == "bridge_key0.cluster.string0.bank.q");
    CHECK(contains(r.failure, "every sample's records agreed"));
  }
  // The threaded part starting mid-run: its events counted from there, kind by kind.
  {
    const SceneEntry<double>* pedal = entry<double>("typical_pedal");
    REQUIRE(pedal != nullptr);
    RunConfig cfg = injection_config("typical_pedal", "double");
    cfg.threaded_from = 100;
    const RunReport r =
        bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(*pedal, Length::tsan, 1),
                                        bdsm::t21::reference_of(*pedal, Length::tsan, 1), cfg);
    print(r);
    CHECK(r.ok);
    const std::unique_ptr<Scene<double>> s = pedal->build(Length::tsan, 1);
    const EventCounts want = bdsm::t21::count_events(s->events(), 100, s->samples());
    for (int k = 0; k < bdsm::t21::kEventKinds; ++k) {
      CHECK(r.scheduled.n[k] == want.n[k]);
      CHECK(r.taken.n[k] + r.refused.n[k] == want.n[k]);
    }
    CHECK(r.scheduled.total() < bdsm::t21::count_events(s->events()).total());
  }
}

TEST_CASE("t21 driver: the sizes from the environment", "[t21]") {
  using bdsm::t21::parse_sizes;
  const bdsm::t21::Sizes d = parse_sizes(nullptr, nullptr, nullptr, nullptr, false, false);
  CHECK(d.error.empty());
  CHECK(d.length == Length::quick);
  CHECK(d.max_p == 8);
  CHECK(d.seeds == 2);
  CHECK(d.scene.empty());
  const bdsm::t21::Sizes t = parse_sizes(nullptr, nullptr, nullptr, nullptr, true, true);
  CHECK(t.length == Length::tsan);
  CHECK(t.max_p == 4);
  CHECK(t.seeds == 1);
  const bdsm::t21::Sizes f = parse_sizes("full", "6", nullptr, "wired_key", false, false);
  CHECK(f.error.empty());
  CHECK(f.length == Length::full);
  CHECK(f.seeds == 8);
  CHECK(f.max_p == 6);
  CHECK(f.scene == "wired_key");
  for (const auto& [size, p, seeds] :
       {std::tuple{"long", "4", "2"}, std::tuple{"quick", "0", "2"}, std::tuple{"quick", "17", "2"},
        std::tuple{"quick", "4x", "2"}, std::tuple{"quick", "4", "0"}, std::tuple{"quick", "4", ""}}) {
    INFO(size << " " << p << " " << seeds);
    CHECK_FALSE(parse_sizes(size, p, seeds, nullptr, false, false).error.empty());
  }
  CHECK_FALSE(parse_sizes(nullptr, nullptr, nullptr, "", false, false).error.empty());
  // This process's own variables parse (the scene runs above require it too).
  INFO(sizes().error);
  CHECK(sizes().error.empty());
}

}  // namespace
