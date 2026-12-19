// T21's records (t21/records.hpp: Leg A's frame), their self-test (ADR-0003 7.3 and 7.4; the P3 plan,
// P3.1): the comparator on bit patterns (a one-ulp change and a signed-zero flip fail, NaNs of other
// bits are listed apart, a NaN against a number fails, in f64, f32 and integer words); the sinks check
// every quantity's kind and count; the hashes tell NaN bits apart; a slot compares in record order,
// its header checked; filling, comparing and hashing records allocate nothing (T5's hook).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "rt_probe.hpp"
#include "t21/records.hpp"
#include "t21/scenes.hpp"

namespace {

using pm::t21::Comparison;
using pm::t21::Layout;
using pm::t21::Length;
using pm::t21::Scene;
using pm::t21::SceneEntry;
using pm::t21::Word;

template <class T>
const SceneEntry<T>* entry(std::string_view name) {
  for (const SceneEntry<T>& e : pm::t21::library<T>())
    if (name == e.name) return &e;
  return nullptr;
}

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
    pm::t21::LayoutSink s(l);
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
    pm::t21::FillSink s(l, ref);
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
    const auto [failing, nans] = pm::t21::compare_words(l, ref.data(), cand.data(), 42, "end", false, c);
    CHECK(failing == 1);
    CHECK(nans == 0);
    CHECK(c.differing_words == 1);
    CHECK(c.first.sample == 42);
    CHECK(c.first.quantity == l.quantity_of(k.word));
    CHECK(c.first.index == k.word - l.quantities[l.quantity_of(k.word)].offset);
    CHECK(c.first.reference == ref[k.word]);
    CHECK(c.first.candidate == k.bits);
    const std::string d = pm::t21::describe(c.first);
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
    const auto [failing, nans] = pm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c);
    CHECK(failing == 0);
    CHECK(nans == 2);
    CHECK(c.first_nan.sample == 7);
    CHECK(c.first_nan.quantity == 0);
    CHECK(c.first_nan.reference == nan64(29));
    CHECK(c.first_nan.candidate == nan64(30));
    b[0] = std::bit_cast<std::uint64_t>(1.0);
    Comparison c2;
    const auto [failing2, nans2] = pm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c2);
    CHECK(failing2 == 1);
    CHECK(nans2 == 1);
    // A NaN's sign bit alone is NaN bits too (listed apart).
    b[0] = nan64(29) | 0x8000000000000000ULL;
    Comparison c3;
    CHECK(pm::t21::compare_words(l, a.data(), b.data(), 7, "end", true, c3) ==
          std::pair<std::int64_t, std::int64_t>{0, 2});
  }
  // The checked sinks: a count or a kind that is not the layout's stops the fill.
  {
    Toy shorter;
    shorter.n = 2;
    std::vector<std::uint64_t> out(l.words, 0);
    pm::t21::FillSink s(l, out);
    walk_toy(s, shorter);
    CHECK_FALSE(s.ok());
    std::vector<std::uint64_t> small(l.words - 1, 0);
    pm::t21::FillSink s2(l, small);
    walk_toy(s2, t);
    CHECK_FALSE(s2.ok());
  }
  // The hashes: nan1 keeps NaN bits out, raw has them; a zero's sign and one ulp change both.
  {
    const auto hashes = [&l](const Toy& x) {
      std::vector<std::uint64_t> h(2 * l.quantities.size(), 0);
      pm::t21::HashSink s(l, h);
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
  const pm::t21::Recorder<double> rec(s->parts(), false);
  REQUIRE(rec.begin_layout().words > 0);
  std::vector<std::uint64_t> a(rec.slot_words(), 0);
  (void)s->apply(s->events().front());
  rec.fill_begin(a, 0, true);
  s->step(true);
  rec.fill_end(a, 0, true);
  CHECK(a[1] == (pm::t21::kSlotAudited | pm::t21::kSlotBegun | pm::t21::kSlotEnded));
  // An audited sample that differs in its begin part (T3's energy before) and in its end part: the
  // first difference is the begin part's, and the sample counts once.
  {
    std::vector<std::uint64_t> b = a;
    b[pm::t21::kSlotHeader] ^= 1;
    b[pm::t21::kSlotHeader + rec.begin_layout().words] ^= 1;
    Comparison c;
    pm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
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
    if (which == 0) b[0] = 1;
    if (which == 1) b[1] &= ~pm::t21::kSlotAudited;
    if (which == 2) b[1] |= pm::t21::kSlotBad;
    if (which == 3) b[1] &= ~pm::t21::kSlotEnded;
    Comparison c;
    pm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
    CHECK(c.structure_errors == 1);
    CHECK_FALSE(c.passed());
    CHECK(c.structure != nullptr);
  }
  // A slot ended for another sample than it was opened for is marked bad.
  {
    std::vector<std::uint64_t> b(rec.slot_words(), 0);
    rec.fill_begin(b, 1, false);
    rec.fill_end(b, 2, false);
    CHECK((b[1] & pm::t21::kSlotBad) != 0);
  }
}

// ---- no allocation in the per-sample path ----------------------------------------------------------

TEST_CASE("t21 records: filling, comparing and hashing allocate nothing", "[t21]") {
  if (!pmtest::rt::Probe::counts_allocations()) SKIP("T5's allocation hook is not linked in this build");
  for (const char* name : {"wired_key", "top_chord_ff_2", "damped_key_60_k2", "typical_pedal"}) {
    INFO(name);
    const SceneEntry<double>* e = entry<double>(name);
    REQUIRE(e != nullptr);
    const std::unique_ptr<Scene<double>> s = e->build(Length::tsan, 1);
    REQUIRE(s != nullptr);
    const pm::t21::Recorder<double> rec(s->parts(), false);
    std::vector<std::uint64_t> a(rec.slot_words(), 0), b(rec.slot_words(), 0), h(rec.final_words(), 0);
    Comparison c;
    const std::span<const pm::t21::Event> ev = s->events();
    std::size_t next = 0;
    long allocations = 0;
    for (std::int64_t k = 0; k < 96; ++k) {
      for (; next < ev.size() && ev[next].sample == k; ++next) (void)s->apply(ev[next]);
      const bool audited = k % 2 == 1;
      const long before = pmtest::rt::g_allocs.load();
      pmtest::rt::g_watch = true;
      rec.fill_begin(a, k, audited);
      pmtest::rt::g_watch = false;
      s->step(audited);
      pmtest::rt::g_watch = true;
      rec.fill_end(a, k, audited);
      std::memcpy(b.data(), a.data(), a.size() * sizeof(std::uint64_t));
      pm::t21::compare_slot(rec, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b), c);
      const bool hashed = rec.hash_final(h);
      pmtest::rt::g_watch = false;
      allocations += pmtest::rt::g_allocs.load() - before;
      CHECK(hashed);
    }
    CHECK(allocations == 0);
    CHECK(c.samples == 96);
    CHECK(c.passed());
    CHECK(c.nan_words == 0);
  }
}

}  // namespace
