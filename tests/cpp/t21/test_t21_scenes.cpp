// T21's scene library, its own test (ADR-0003 7.3 and 7.4; the P3 plan, P3.1): every scene builds
// at every length in double and in float, its schedules sorted and inside the run; each TSan cut
// holds every event kind of its scene's other lengths, and, run serially, every phenomenon its quick
// run has (contacts, sub-stepped runs, several groups in one host step, re-solves, catches, host
// updates, parametric work, restrikes, non-finite values), every event taken and no hammer thrown
// again before its catch; and the scenes' own facts: the proxy's (1,941 contact samples and up to 23
// live contacts over the review's 24,000 samples; 1,702 with the data of the review), the pedal's
// host updates, the retune's parametric work, the NaN run, the subnormals, the row-ordered strings,
// the shared host's runs.
//
// BDSM_T21_SCENE=<name> runs the census cases for that scene alone (localizing); BDSM_T21_SIZE=full adds
// the 88-hammer proxy's full run to the facts. Each run prints its census, one line per scene and
// length (the test log is the record).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/rt/denormal.hpp"

#include "t21/census.hpp"
#include "t21/scenes.hpp"

namespace {

using bdsm::t21::Census;
using bdsm::t21::EventKind;
using bdsm::t21::Length;

/// Under a sanitizer (the CI asan job: Debug, about 20 times slower) the library's cases run the
/// TSan cuts, and of the long runs one quick run alone.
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

/// The lengths a scene's own case runs: the TSan cut, and the quick run but under a sanitizer.
std::vector<Length> cut_and_quick() {
  if (kSanitized) return {Length::tsan};
  return {Length::tsan, Length::quick};
}

/// The scene BDSM_T21_SCENE names, or every scene (an empty name).
std::string only_scene() {
  const char* s = std::getenv("BDSM_T21_SCENE");
  return s != nullptr ? std::string(s) : std::string();
}

template <class T>
const bdsm::t21::SceneEntry<T>* entry(std::string_view name) {
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>())
    if (name == e.name) return &e;
  return nullptr;
}

std::string kind_names(std::uint32_t kinds) {
  std::string s;
  for (int k = 0; k < bdsm::t21::kEventKinds; ++k)
    if ((kinds >> k) & 1U)
      s += std::string(s.empty() ? "" : ",") + bdsm::t21::event_name(static_cast<EventKind>(k));
  return s.empty() ? "-" : s;
}

std::string phenomenon_names(std::uint32_t bits) {
  std::string s;
  for (int k = 0; k < bdsm::t21::kPhenomena; ++k)
    if ((bits >> k) & 1U) s += std::string(s.empty() ? "" : ",") + bdsm::t21::phenomenon_name(k);
  return s.empty() ? "-" : s;
}

template <class T>
void print_census(const char* tn, const char* name, Length l, const Census<T>& c) {
  std::printf(
      "[t21] %s %-18s %-5s samples %6lld events %5lld refused %lld contact_samples %5lld max_live %3d a6 "
      "%5lld "
      "several %4lld resolves %4lld host_updates %4lld parametric %3lld catches %3lld restrikes %3lld (in "
      "flight "
      "%lld) nonfinite %5lld: %s\n",
      tn, name, bdsm::t21::length_name(l), static_cast<long long>(c.samples),
      static_cast<long long>(c.applied.total()), static_cast<long long>(c.refused),
      static_cast<long long>(c.contact_samples), c.max_live, static_cast<long long>(c.a6_samples),
      static_cast<long long>(c.a6_several_samples), static_cast<long long>(c.resolve_samples),
      static_cast<long long>(c.host_updates), static_cast<long long>(c.parametric_updates),
      static_cast<long long>(c.catches), static_cast<long long>(c.restrikes),
      static_cast<long long>(c.restrikes_in_flight), static_cast<long long>(c.nonfinite_samples),
      phenomenon_names(c.phenomena()).c_str());
}

template <class T>
void library_builds(const char* tn) {
  std::set<std::string> names;
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    INFO(tn << " " << e.name);
    CHECK(names.insert(e.name).second);
    std::int64_t tsan_samples = 0;
    for (const Length l : {Length::tsan, Length::quick, Length::full}) {
      INFO(bdsm::t21::length_name(l));
      const std::unique_ptr<bdsm::t21::Scene<T>> s = e.build(l, 1);
      REQUIRE(s != nullptr);
      CHECK(std::strcmp(s->name(), e.name) == 0);
      CHECK(s->length() == l);
      CHECK(s->samples() > 0);
      if (l == Length::tsan) tsan_samples = s->samples();
      if (l != Length::tsan) CHECK(s->samples() > tsan_samples);
      const std::span<const bdsm::t21::Event> ev = s->events();
      bool sorted = true;
      bool inside = true;
      for (std::size_t i = 0; i < ev.size(); ++i) {
        sorted = sorted && (i == 0 || ev[i - 1].sample <= ev[i].sample);
        inside = inside && ev[i].sample >= 0 && ev[i].sample < s->samples();
      }
      CHECK(sorted);
      CHECK(inside);
    }
  }
}

template <class T>
void cut_kinds(const char* tn) {
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    std::uint32_t kinds[3] = {};
    int i = 0;
    for (const Length l : {Length::tsan, Length::quick, Length::full}) {
      const std::unique_ptr<bdsm::t21::Scene<T>> s = e.build(l, 1);
      REQUIRE(s != nullptr);
      kinds[i++] = bdsm::t21::count_events(s->events()).kinds();
    }
    INFO(tn << " " << e.name << ": the TSan cut's kinds " << kind_names(kinds[0]) << ", quick's "
            << kind_names(kinds[1]) << ", full's " << kind_names(kinds[2]));
    CHECK((kinds[1] & ~kinds[0]) == 0);
    CHECK((kinds[2] & ~kinds[0]) == 0);
  }
}

/// The TSan cut and the quick run of every scene (or BDSM_T21_SCENE's), serially: every event taken,
/// and the cut has every phenomenon the quick run has.
template <class T>
void cut_phenomena(const char* tn) {
  const std::string only = only_scene();
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    if (!only.empty() && only != e.name) continue;
    const std::unique_ptr<bdsm::t21::Scene<T>> cut = e.build(Length::tsan, 1);
    REQUIRE(cut != nullptr);
    const Census<T> a = bdsm::t21::run_census(*cut);
    print_census(tn, e.name, Length::tsan, a);
    if (kSanitized) {  // the TSan cut alone: every event taken, no hammer thrown in flight
      CHECK(a.refused == 0);
      CHECK(a.restrikes_in_flight == 0);
      continue;
    }
    const std::unique_ptr<bdsm::t21::Scene<T>> quick = e.build(Length::quick, 1);
    REQUIRE(quick != nullptr);
    const Census<T> b = bdsm::t21::run_census(*quick);
    print_census(tn, e.name, Length::quick, b);
    INFO(tn << " " << e.name << ": the TSan cut's phenomena " << phenomenon_names(a.phenomena())
            << ", quick's " << phenomenon_names(b.phenomena()));
    CHECK(a.refused == 0);
    CHECK(b.refused == 0);
    CHECK(a.restrikes_in_flight == 0);
    CHECK(b.restrikes_in_flight == 0);
    CHECK(a.applied.total() == static_cast<std::int64_t>(cut->events().size()));
    CHECK(b.applied.total() == static_cast<std::int64_t>(quick->events().size()));
    CHECK((b.phenomena() & ~a.phenomena()) == 0);
  }
}

/// Builds scene `name` at length l (seed 1); null if it is not in the library.
template <class T>
std::unique_ptr<bdsm::t21::Scene<T>> make(std::string_view name, Length l) {
  const bdsm::t21::SceneEntry<T>* e = entry<T>(name);
  return e != nullptr ? e->build(l, 1) : nullptr;
}

}  // namespace

TEST_CASE("T21 library: every scene builds at every length, its schedules sorted and inside the run",
          "[t21][library]") {
  library_builds<double>("double");
  library_builds<float>("float");
}

TEST_CASE("T21 library: each TSan cut holds every event kind of its scene", "[t21][library]") {
  cut_kinds<double>("double");
}

TEST_CASE("T21 library: each TSan cut has every phenomenon of its quick run, every event taken (double)",
          "[t21][library][census]") {
  cut_phenomena<double>("double");
}

TEST_CASE("T21 library: each TSan cut has every phenomenon of its quick run, every event taken (float)",
          "[t21][library][census]") {
  cut_phenomena<float>("float");
}

TEST_CASE("T21 library: EventCounts counts a schedule's events by kind over a range of samples",
          "[t21][library]") {
  const bdsm::t21::Event ev[] = {{0, EventKind::strike, 0, 0, 1.0},
                                 {5, EventKind::damper, 0, 0, 0.5},
                                 {5, EventKind::strike, 1, 0, 1.0},
                                 {9, EventKind::retune, 2, 0, 1.01},
                                 {12, EventKind::pedal, 0, 0, 0.0}};
  const bdsm::t21::EventCounts all = bdsm::t21::count_events(ev);
  CHECK(all.total() == 5);
  CHECK(all.of(EventKind::strike) == 2);
  CHECK(all.kinds() == (bdsm::t21::kind_bit(EventKind::strike) | bdsm::t21::kind_bit(EventKind::damper) |
                        bdsm::t21::kind_bit(EventKind::retune) | bdsm::t21::kind_bit(EventKind::pedal)));
  const bdsm::t21::EventCounts mid = bdsm::t21::count_events(ev, 5, 12);  // [5, 12)
  CHECK(mid.total() == 3);
  CHECK(mid.of(EventKind::pedal) == 0);
  CHECK(mid.of(EventKind::strike) == 1);
  CHECK(bdsm::t21::count_events(ev, 13, 20).total() == 0);
}

TEST_CASE("T21 library: typical_pedal commits a host update on the damped rows at every ramp tick",
          "[t21][typical]") {
  // Every pedal event lands on a tick; the step at that tick commits the 312 strings of the keys not
  // held, on the 26 rows that carry damped strings, with no parametric work (a damper's change).
  for (const Length l : cut_and_quick()) {
    const auto s = make<double>("typical_pedal", l);
    REQUIRE(s != nullptr);
    const bdsm::Cluster<double>& c = *s->parts().clusters.front();
    const std::span<const bdsm::t21::Event> ev = s->events();
    std::size_t next = 0;
    int updates = 0;
    for (std::int64_t k = 0; k < s->samples(); ++k) {
      bool pedal = false;
      for (; next < ev.size() && ev[next].sample == k; ++next) {
        REQUIRE(s->apply(ev[next]));
        pedal = pedal || ev[next].kind == EventKind::pedal;
      }
      if (pedal) REQUIRE(k % bdsm::kControlPeriod == 0);
      s->step(true);
      if (pedal) {
        const bdsm::HostUpdateReport& r = c.last_host_update();
        INFO(bdsm::t21::length_name(l) << " sample " << k);
        CHECK(r.sample == k);
        CHECK(r.strings == 312);
        CHECK(r.rows == 26);
        CHECK(r.parametric_work == 0.0);
        ++updates;
      }
    }
    CHECK(updates == static_cast<int>(bdsm::t21::count_events(ev).of(EventKind::pedal)));
    CHECK(updates == (l == Length::tsan ? 8 : 40));
  }
}

TEST_CASE("T21 library: proxy_8_pedal's release commits its host updates while the chord's contacts are live",
          "[t21][typical]") {
  // The pedal's events on ticks, each a host update of the 312 strings of the keys not held at the step of
  // its tick; the first release's first ticks between samples in which hammers push their strings.
  for (const Length l : cut_and_quick()) {
    const auto s = make<double>("proxy_8_pedal", l);
    REQUIRE(s != nullptr);
    const bdsm::Cluster<double>& c = *s->parts().clusters.front();
    const auto live = [&c] {
      int n = 0;
      for (int k = 0; k < c.contacts(); ++k) n += c.contact_state(k).force > 0.0 ? 1 : 0;
      return n;
    };
    const std::span<const bdsm::t21::Event> ev = s->events();
    std::size_t next = 0;
    int updates = 0, among_contacts = 0;
    for (std::int64_t k = 0; k < s->samples(); ++k) {
      bool pedal = false;
      const int before = live();  // of the sample before
      for (; next < ev.size() && ev[next].sample == k; ++next) {
        REQUIRE(s->apply(ev[next]));
        pedal = pedal || ev[next].kind == EventKind::pedal;
      }
      if (pedal) REQUIRE(k % bdsm::kControlPeriod == 0);
      s->step(true);
      if (!pedal) continue;
      const bdsm::HostUpdateReport& r = c.last_host_update();
      INFO(bdsm::t21::length_name(l) << " sample " << k);
      CHECK(r.sample == k);
      CHECK(r.strings == 312);
      CHECK(r.rows == 30);
      ++updates;
      among_contacts += before > 0 && live() > 0 ? 1 : 0;
    }
    CHECK(updates == static_cast<int>(bdsm::t21::count_events(ev).of(EventKind::pedal)));
    CHECK(updates == (l == Length::tsan ? 14 : 40));  // the last ramp's last tick is the quick run's end
    CHECK(among_contacts >= 4);
  }
}

TEST_CASE("T21 library: typical_nonfinite is NaN from its non-finite effort on, finite before",
          "[t21][typical]") {
  for (const Length l : cut_and_quick()) {
    const auto s = make<double>("typical_nonfinite", l);
    REQUIRE(s != nullptr);
    std::int64_t nan_at = -1;
    for (const bdsm::t21::Event& e : s->events())
      if (!std::isfinite(e.value)) {
        CHECK(nan_at < 0);
        nan_at = e.sample;
      }
    REQUIRE(nan_at == s->samples() * 3 / 4);
    const Census<double> c = bdsm::t21::run_census(*s);
    CHECK(c.nonfinite_samples == s->samples() - nan_at);
    // typical_efforts is the same run with every effort finite
    const auto f = make<double>("typical_efforts", l);
    REQUIRE(f != nullptr);
    CHECK(bdsm::t21::run_census(*f).nonfinite_samples == 0);
  }
}

TEST_CASE("T21 library: the split scenes' boards are split, large_bank's partition by its seed",
          "[t21][ranges]") {
  // The builders ask for a split only where the tree has Cluster::set_bank_ranges (Leg B compiles the
  // library against older trees): on this tree every one must be in the plan, or Leg A would run these
  // scenes unsplit and show nothing of the range units.
  struct Want {
    const char* scene;
    std::uint64_t seed;
    int modes;
    int ports;
    int board;  ///< the board's modes
  };
  for (const Want& w : {Want{"typical_ranges", 1, 4, 4, 300}, Want{"typical_ranges", 2, 4, 4, 300},
                        Want{"typical_rows_ranges", 1, 4, 4, 300}, Want{"wired_ranges", 1, 5, 7, 81},
                        Want{"large_bank", 1, 8, 8, 3433}, Want{"large_bank", 2, 3, 5, 3433},
                        Want{"large_bank", 3, 32, 1, 3433}, Want{"large_bank", 4, 1, 32, 3433},
                        Want{"large_bank", 5, 8, 8, 3433}, Want{"shared_keys_ranges", 1, 3, 5, 81},
                        Want{"typical", 1, 0, 0, 300}}) {
    INFO(w.scene << ", seed " << w.seed);
    const bdsm::t21::SceneEntry<double>* e = entry<double>(w.scene);
    REQUIRE(e != nullptr);
    const auto s = e->build(Length::tsan, w.seed);
    REQUIRE(s != nullptr);
    const bdsm::ClusterPlan& p = s->stepped_cluster()->job_plan();
    CHECK(p.mode_ranges() == w.modes);
    CHECK(p.port_ranges() == w.ports);
    CHECK(p.bank(0).role == (w.modes > 0 ? bdsm::BankRole::split : bdsm::BankRole::whole));
    if (w.modes > 0) CHECK(p.mode_range(w.modes - 1).end == w.board);
    if (w.ports > 0) CHECK(p.port_range(w.ports - 1).end == 32);
  }
}

TEST_CASE("T21 library: the strings-form scenes' strings are units or split, on the kernels each names",
          "[t21][forms]") {
  // As the split boards': the forms are asked where the tree has them, so on this tree the plan must hold
  // every one, on the path its scene is for (runs or per bank, the bank's columns, its ports), or Leg A would
  // show nothing of it.
  using R = bdsm::StringRole;
  struct Want {
    const char* scene;
    R role;
    int strings;
    int runs;            ///< string runs: 0 none, 1 at least one
    int least_ports;     ///< every string's bank ports, at least ...
    int most_ports;      ///< ... and at most
    bool contiguous;     ///< columns of their own (an arena string), not a layout's blocks
    int ranges_each[2];  ///< mode and port ranges asked for of each string
  };
  for (const Want& w : {Want{"typical_units", R::unit, 472, 1, 2, 4, false, {0, 0}},
                        Want{"typical_split", R::split, 472, 1, 2, 4, false, {2, 2}},
                        Want{"typical_split_banks", R::split, 472, 0, 2, 4, false, {3, 2}},
                        Want{"split_arena", R::split, 79, 0, 2, 4, true, {3, 3}},
                        Want{"split_ports4", R::split, 79, 1, 4, 4, false, {3, 3}},
                        Want{"split_long", R::split, 40, 0, 6, 8, true, {4, 3}},
                        Want{"proxy_8_split", R::split, 472, 1, 2, 4, false, {2, 2}},
                        Want{"subnormal_split", R::split, 10, 1, 2, 3, false, {2, 2}},
                        Want{"typical", R::row, 472, 1, 2, 4, false, {0, 0}}}) {
    INFO(w.scene);
    const auto s = make<double>(w.scene, Length::tsan);
    REQUIRE(s != nullptr);
    const bdsm::Cluster<double>& c = *s->stepped_cluster();
    const bdsm::ClusterPlan& p = c.job_plan();
    const auto& strings = s->parts().strings;
    REQUIRE(static_cast<int>(strings.size()) == w.strings);
    CHECK((w.runs == 0 ? c.string_runs() == 0 : c.string_runs() > 0));
    int mode_ranges = 0;  // what each string's blocks and ports allow of the ranges asked for
    int port_ranges = 0;
    for (std::size_t i = 0; i < strings.size(); ++i) {
      const bdsm::ModalBank<double>& b = strings[i]->bank();
      INFO("string " << i << ", " << b.modes() << " modes");
      CHECK(p.string(static_cast<int>(i)).role == w.role);
      CHECK(b.ports() >= w.least_ports);
      CHECK(b.ports() <= w.most_ports);
      CHECK((strings[i]->layout() == nullptr) == w.contiguous);
      if (w.role != R::split) continue;
      // The cuts fall between the kernels' blocks; on the generic path (five ports and more), anywhere.
      const int block = b.ports() > 4 ? 1 : static_cast<int>(bdsm::ModalBank<double>::block_modes(b.ports()));
      mode_ranges += std::min(w.ranges_each[0], (b.modes() + block - 1) / block);
      port_ranges += std::min(w.ranges_each[1], b.ports());
    }
    CHECK(p.string_units() == (w.role == R::unit ? w.strings : 0));
    CHECK(p.string_mode_ranges() == mode_ranges);
    CHECK(p.string_port_ranges() == port_ranges);
    CHECK((p.table_units(bdsm::JobTable::folds) > 0) == (w.role != R::row));
    CHECK((p.mode_ranges() > 0) == (std::string_view(w.scene) == "typical_split_banks"));  // the board's
  }
  // The chord: four keys' strings are units, two sub-stepped keys' are their groups', and its rows are of
  // three kinds: units alone, both (C7 and C#7 on one bridge segment), sub-stepped strings alone, in the row
  // form.
  const auto s = make<double>("chord_units", Length::tsan);
  REQUIRE(s != nullptr);
  const bdsm::ClusterPlan& p = s->parts().chords.front()->cluster().job_plan();
  CHECK(p.groups() == 2);
  CHECK(p.string_units() == 16);
  int kinds[3] = {0, 0, 0};  // rows of units alone, of both, of sub-stepped strings alone
  for (int u = 0; u < p.units(); ++u) {
    int units = 0;
    int substepped = 0;
    for (const bdsm::PlanPiece& pc : p.pieces(u))
      for (int i = pc.first; i < pc.first + pc.count; ++i) {
        units += p.string(i).role == R::unit ? 1 : 0;
        substepped += p.string(i).role == R::substep ? 1 : 0;
      }
    INFO("row unit " << u);
    CHECK(units + substepped > 0);
    CHECK(p.unit(u).strings == (units > 0));
    ++kinds[units == 0 ? 2 : substepped > 0 ? 1 : 0];
  }
  CHECK(kinds[0] > 0);
  CHECK(kinds[1] > 0);
  CHECK(kinds[2] > 0);
}

TEST_CASE("T21 library: subnormal_split's constructed strings show the padding's zero under flush-to-zero",
          "[t21][forms][ftz]") {
  // The first step under flush-to-zero: every lane of the two constructed strings' end flows is -0; the one
  // of 24 modes (whole chunks) keeps it, the other's padding slot makes its flows +0. So a port-range unit
  // that skipped the padding (M23) shows in these scenes' records at sample 0.
  const auto check = []<class T>(T) {
    const auto s = make<T>("subnormal_split", Length::tsan);
    REQUIRE(s != nullptr);
    const bdsm::DenormalGuard ftz;
    s->step(false);
    const auto& strings = s->parts().strings;
    for (int i = 0; i < 2; ++i) {
      const bdsm::ModalBank<T>& b = strings[strings.size() - 2 + static_cast<std::size_t>(i)]->bank();
      INFO("string of " << b.modes() << " modes");
      CHECK(b.modes() == 24 - i);
      for (int a = 0; a < b.ports(); ++a) {
        CHECK(b.flow_end(a) == 0.0);
        CHECK(std::signbit(b.flow_end(a)) == (i == 0));
      }
    }
  };
  check(0.0);
  check(0.0f);
}

TEST_CASE("T21 library: the row-ordered variants hold the same strings, ordered by host row", "[t21][rows]") {
  // typical's source order puts the damped strings first (two layout runs), wired's goes string by
  // string; the _rows variants sort them by host row at build time, the order A5's builder is to emit.
  struct Pair {
    const char* source;
    const char* rows;
    int source_runs;
    int rows_runs;
  };
  for (const Pair& pr : {Pair{"typical", "typical_rows", 2, 4}, Pair{"wired", "wired_rows", 1, 1}}) {
    const auto a = make<double>(pr.source, Length::tsan);
    const auto b = make<double>(pr.rows, Length::tsan);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    const bdsm::Cluster<double>& ca = *a->parts().clusters.front();
    const bdsm::Cluster<double>& cb = *b->parts().clusters.front();
    REQUIRE(a->parts().strings.size() == b->parts().strings.size());
    using Key = std::pair<int, std::pair<int, double>>;  // (row, (modes, Z))
    std::vector<Key> ka;
    std::vector<Key> kb;
    bool sorted_a = true;
    bool sorted_b = true;
    for (std::size_t s = 0; s < a->parts().strings.size(); ++s) {
      const int i = static_cast<int>(s);
      ka.push_back(
          {ca.string_host_row(i), {a->parts().strings[s]->bank().modes(), a->parts().strings[s]->Z()}});
      kb.push_back(
          {cb.string_host_row(i), {b->parts().strings[s]->bank().modes(), b->parts().strings[s]->Z()}});
      if (s > 0) {
        sorted_a = sorted_a && ka[s - 1].first <= ka[s].first;
        sorted_b = sorted_b && kb[s - 1].first <= kb[s].first;
      }
    }
    INFO(pr.source << " / " << pr.rows);
    CHECK(!sorted_a);
    CHECK(sorted_b);
    std::sort(ka.begin(), ka.end());
    std::sort(kb.begin(), kb.end());
    CHECK(ka == kb);
    CHECK(ca.string_runs() == pr.source_runs);
    CHECK(cb.string_runs() == pr.rows_runs);
  }
  // The other two scenes in that order, built so from the start: no string lies on an earlier row than the
  // one before it.
  for (const char* name : {"typical_rows_ranges", "proxy_8_pedal"}) {
    const auto s = make<double>(name, Length::tsan);
    REQUIRE(s != nullptr);
    const bdsm::Cluster<double>& c = *s->parts().clusters.front();
    const int strings = static_cast<int>(s->parts().strings.size());
    int back = 0;
    for (int i = 1; i < strings; ++i) back += c.string_host_row(i) < c.string_host_row(i - 1) ? 1 : 0;
    INFO(name << ", " << strings << " strings");
    CHECK(strings > 400);
    CHECK(back == 0);
  }
}

TEST_CASE("T21 library: the proxy's facts (contact samples, live contacts) on today's tree", "[t21][proxy]") {
  // ADR-0003's review (s2emu over piano_proxy.inc, 24,000 samples, the held keys struck ff every
  // 2,400): 1,702 contact samples detuned and 1,648 undetuned, at most 23 live contacts, with 8
  // hammers and with 88; over 4,800 samples 319 and 318. Re-checked on today's tree with that
  // driver's own draws (artifacts/m3/p3/p3-1/b2/facts: every count and Newton iteration count the
  // same). The library's proxy scenes strike the same and change impedances on their own schedule,
  // which moves no contact sample (the review found the same counts at every seed); the 88-hammer
  // chord's quick run strikes at 0 and 1,200 (335). Those are the data of that time. On 2026-12-23 the piano
  // got a stiffer board, strings that lose less, a strike point for every key and a Steinway B's strings. A
  // hammer that comes back then meets more of the last blow's motion and touches longer:
  // 1,785 and 1,700, and 315 and 314 in the quick runs. Since 2026-12-25 the dampers rest on two points of
  // their strings, and both detuned long runs have two contact samples fewer: 1,783.
  struct Fact {
    const char* scene;
    Length length;
    std::int64_t contact_samples;
  };
  const Fact facts[] = {{"proxy_8", Length::quick, 314},         {"proxy_8_detuned", Length::quick, 315},
                        {"proxy_8_efforts", Length::quick, 315}, {"proxy_88_chord", Length::quick, 316},
                        {"proxy_8", Length::full, 1700},         {"proxy_8_detuned", Length::full, 1783},
                        {"proxy_88_chord", Length::full, 1783}};
  const char* size = std::getenv("BDSM_T21_SIZE");
  const bool all = size != nullptr && std::string_view(size) == "full";
  for (const Fact& f : facts) {
    // The full runs: the 8-key ones, the 88-hammer one (11 s) with BDSM_T21_SIZE=full. Under a
    // sanitizer one quick run alone.
    if (kSanitized && (f.length == Length::full || std::strcmp(f.scene, "proxy_8_detuned") != 0)) continue;
    if (f.length == Length::full && !all && std::strcmp(f.scene, "proxy_88_chord") == 0) continue;
    const auto s = make<double>(f.scene, f.length);
    REQUIRE(s != nullptr);
    const Census<double> c = bdsm::t21::run_census(*s);
    print_census("double", f.scene, f.length, c);
    INFO(f.scene << " " << bdsm::t21::length_name(f.length));
    CHECK(c.contact_samples == f.contact_samples);
    CHECK(c.max_live == 23);
    CHECK(c.restrikes_in_flight == 0);
  }
}

TEST_CASE("T21 library: shared_keys runs several damped sub-stepped groups in one host step", "[t21][a6]") {
  for (const Length l : cut_and_quick()) {
    const auto s = make<double>("shared_keys", l);
    REQUIRE(s != nullptr);
    const bdsm::Cluster<double>& host = *s->parts().clusters.front();
    REQUIRE(host.substep_groups() == 4);
    for (int g = 0; g < 4; ++g) {
      CHECK(host.substep_group(g).substeps() >= 2);
      for (int i = 0; i < host.substep_group(g).strings(); ++i)
        CHECK(host.substep_group(g).string(i).dport >= 0);
    }
    const Census<double> c = bdsm::t21::run_census(*s);
    INFO(bdsm::t21::length_name(l));
    CHECK(c.a6_several_samples > 0);
    CHECK(c.catches == (l == Length::tsan ? 4 : 8));  // the first throws (and in quick the restrikes')
    CHECK(c.restrikes == 4);
    CHECK(c.restrikes_in_flight == 0);
    CHECK(c.host_updates >= 10);  // the lifts at once, the engagements at ticks
    CHECK(host.newton_failures() == 0);
  }
}

TEST_CASE("T21 library: retune's host updates book parametric work, and the balance holds", "[t21][retune]") {
  // Each retune commits at the next tick, an odd sample (the cluster's clock starts at 1), audited
  // here: the update books nonzero parametric work, and E(k+1) - E(k) = ext - dissipated + W_p.
  const auto s = make<double>("retune", Length::quick);
  REQUIRE(s != nullptr);
  const bdsm::Cluster<double>& c = *s->parts().clusters.front();
  const std::span<const bdsm::t21::Event> ev = s->events();
  std::size_t next = 0;
  int booked = 0;
  int staged = 0;
  double worst = 0.0;
  double prev_gross = 0.0;
  for (std::int64_t k = 0; k < s->samples(); ++k) {
    for (; next < ev.size() && ev[next].sample == k; ++next) {
      REQUIRE(s->apply(ev[next]));
      ++staged;
    }
    const double e0 = c.energy();
    s->step(true);
    const double e1 = c.energy();
    const bdsm::ClusterAudit& au = c.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    const double den =
        std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
    prev_gross = au.gross_work;
    worst = std::max(worst, std::fabs(err) / den);
    if (au.parametric_work != 0.0) {
      CHECK((k + 1) % bdsm::kControlPeriod == 0);
      ++booked;
    }
  }
  std::printf("[t21] retune: %d retunes staged, %d ticks booked parametric work, worst relative T3 %.2e\n",
              staged, booked, worst);
  CHECK(staged > 20);
  CHECK(booked > 20);
  CHECK(booked <= staged);
  CHECK(worst < 1e-9);
}

namespace {

/// Subnormal values among the positions and velocities of the scene's banks and strings.
template <class T>
std::int64_t subnormals(const bdsm::t21::Parts<T>& p) {
  std::int64_t n = 0;
  const auto bank = [&n](const bdsm::ModalBank<T>& b) {
    for (int m = 0; m < b.modes(); ++m)
      for (const T x : {static_cast<T>(b.position(m)), static_cast<T>(b.velocity(m))})
        n += std::fpclassify(x) == FP_SUBNORMAL ? 1 : 0;
  };
  for (const bdsm::ModalBank<T>* b : p.banks) bank(*b);
  for (const bdsm::CBString<T>* s : p.strings) bank(s->bank());
  return n;
}

template <class T>
void subnormal_scene(const char* tn) {
  for (const bool ftz : {false, true}) {
    const auto s = make<T>("subnormal", Length::quick);
    REQUIRE(s != nullptr);
    std::unique_ptr<bdsm::DenormalGuard> guard;
    if (ftz) guard = std::make_unique<bdsm::DenormalGuard>();
    std::int64_t seen = 0;
    std::int64_t samples_with = 0;
    const std::span<const bdsm::t21::Event> ev = s->events();
    std::size_t next = 0;
    for (std::int64_t k = 0; k < s->samples(); ++k) {
      for (; next < ev.size() && ev[next].sample == k; ++next) REQUIRE(s->apply(ev[next]));
      s->step(k % 2 == 1);
      const std::int64_t n = subnormals(s->parts());
      seen += n;
      samples_with += n > 0 ? 1 : 0;
    }
    std::printf("[t21] subnormal %s %s: %lld subnormal states over %lld samples (%lld of them)\n", tn,
                ftz ? "ftz" : "ieee", static_cast<long long>(seen), static_cast<long long>(s->samples()),
                static_cast<long long>(samples_with));
    INFO(tn << (ftz ? " ftz" : " ieee"));
    if (ftz)
      CHECK(seen == 0);
    else
      CHECK(samples_with > s->samples() / 2);
  }
}

}  // namespace

TEST_CASE("T21 library: the subnormal scene's states underflow into subnormals (IEEE), none flushed (FTZ)",
          "[t21][subnormal]") {
  subnormal_scene<double>("double");
  subnormal_scene<float>("float");
}
