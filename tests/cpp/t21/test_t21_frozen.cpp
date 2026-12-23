// -- Tests / T21 against the frozen reference: today's step and the step that does not change --------------
// OBJECT:    ADR-0003 7.3's Level-0 comparison (the P1 plan, P1.2): every scene of T21's library stepped by
//            today's code and by the frozen code (tests/reference) in lockstep, every sample's records and
//            the final states compared on bit patterns.
// INVARIANT: no difference on any scene, in double and in float, each under flush-to-zero and under IEEE, in
//            plain and audited samples, signed zeros included; every scene of the library has a frozen twin
//            with the same schedule, and every quantity of the records a frozen twin of the same shape, but
//            for those that kNotFrozenYet, kNotRecordedYet and kRecordedOtherwise name.
// ENFORCED:  this file is the check; its own teeth: a change of one bit in today's step found at its sample
//            and place, records that do not meet refused by name; scripts/mutants (the rows M18_frozen and
//            M19_frozen: a rounding changed in code that the serial step and the job path share).
// SEE:       frozen.hpp (how the two meet); scripts/freeze_reference.py (what is frozen, and when to freeze
//            again); test_t21.cpp (Leg A: today's job path against today's serial step); scripts/level0
//            (Leg B: two builds of two commits).
//
// What it adds to the other two. Leg A holds the job path at every P to the serial step of the same build:
// a change that both take, in a kernel, the plan or the contact solve, passes it. Leg B sees such a change,
// between two builds that somebody makes by hand on one machine. Here the old step is in the test program
// itself, so CI holds every commit to it on each of its platforms and compilers. (The jobs of the thread
// and the real-time sanitizer leave it out: it has no threads, and tests/reference would be compiled there
// for nothing.)
//
// What is stepped. Today's side is its serial step (step<false>, step<true>, and the assemblies' process()
// one sample at a time) as it is by default, so with the live set (ADR-0003 4.4). The job path needs no runs
// of its own here: Leg A asks bit equality with that step, on the same scenes and records.
//
// What no scene takes, so that a change there passes this file as it passes Leg A: linear junctions between
// ports, a string's sleep, a host rate other than 48 kHz, the whole piano (piano.hpp). The tests of those
// parts are what would show it. And two states are in no record: the FDN's delay lines, which show in its
// outputs once they are read, and the memory of the bridge's high-pass (HighBandDrive), which shows in what
// it passes on. A bit there that the next sum rounds away is not seen. Whoever changes one of the two should
// record it first.
//
// If a scene fails. A change meant to keep the bits has changed them: the report names the first sample,
// quantity and both words. If the change was meant to change them, it is not Level 0: it needs the accuracy
// gate, an approved change of the model or approved new default data, and freezes again as
// scripts/freeze_reference.py says.
//
// If you add a scene to the library, or change one: name it in kNotFrozenYet below. If you add a quantity to
// the records: name it in kNotRecordedYet. If a quantity keeps its name and changes its meaning, or goes:
// name it in kRecordedOtherwise, with the reason. What stands there is compared with nothing until the next
// freeze, in a pull request of its own (scripts/freeze_reference.py says why), which empties the three lists.
//
// Sizes: PM_T21_SIZE, PM_T21_SEEDS and PM_T21_SCENE (driver.hpp); under a sanitizer the TSan cut.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "t21/driver.hpp"
#include "t21/frozen.hpp"
#include "t21/run_check.hpp"
#include "t21/scenes.hpp"

namespace {

using pm::ClusterTestAccess;
using pm::t21::Audits;
using pm::t21::FrozenReference;
using pm::t21::kSanitized;
using pm::t21::Lane;
using pm::t21::Length;
using pm::t21::ReferenceStepper;
using pm::t21::Rename;
using pm::t21::RunConfig;
using pm::t21::RunReport;
using pm::t21::Scene;
using pm::t21::SceneEntry;
using pm::t21::Segmentation;

const pm::t21::Sizes& sizes() {
  static const pm::t21::Sizes z = pm::t21::sizes_from_env(kSanitized, false);
  return z;
}

/// The scenes that are new or changed since the freeze: not compared until the next one, which empties the
/// list (scripts/freeze_reference.py writes `{}` here).
const std::vector<std::string_view> kNotFrozenYet = {};
/// The quantities that the records have gained since the freeze, each by the end of its name, from a dot on
/// (".contact.force"): not compared until the next one, which empties this list too.
const std::vector<std::string_view> kNotRecordedYet = {};
/// The quantities that the records hold in another meaning than at the freeze, or no longer, named in the
/// same way, each with its reason beside it. A step can keep its bits and need this: where it no longer forms
/// a number of its inside that a record took from there. Not compared until the next freeze, which empties
/// this list too.
const std::vector<std::string_view> kRecordedOtherwise = {
    // The quiet keys (cluster_quiet.hpp), which form no number that nobody reads:
    ".cached",     // the idle relation's sums count only for a running dashpot now
    ".xnext",      // formed with them
    ".slow.R0",    // the last step's relation: a quiet key's own record holds the coming one's
    ".run.rate0",  // the predicate's, which a quiet key does not ask
};

bool not_frozen_yet(std::string_view scene) {
  return std::find(kNotFrozenYet.begin(), kNotFrozenYet.end(), scene) != kNotFrozenYet.end();
}
/// Whether `quantity` ends as one of `ends` (one of the two lists above).
bool ends_as_one_of(std::string_view quantity, const std::vector<std::string_view>& ends) {
  return std::any_of(ends.begin(), ends.end(),
                     [quantity](std::string_view end) { return quantity.ends_with(end); });
}

template <class T>
const SceneEntry<T>& entry(std::string_view name) {
  const std::span<const SceneEntry<T>> lib = pm::t21::library<T>();
  const auto found = std::find_if(lib.begin(), lib.end(), [&](const auto& e) { return name == e.name; });
  INFO("the library has no scene " << name);
  REQUIRE(found != lib.end());
  return *found;
}

template <class T>
RunConfig config_of(const char* scene, Length length, std::uint64_t seed, bool ftz) {
  RunConfig c;
  c.scene = scene;
  c.length = length;
  c.precision = pm::t21::precision_name<T>();
  c.seed = seed;
  c.ftz = ftz;
  c.segmentation = Segmentation{0, true};
  return c;
}

/// Today's serial step: the candidate here, though the driver's reference everywhere else. It steps as a
/// Cluster does by default, with the live set (ADR-0003 4.4), which ReferenceStepper turns off.
template <class T>
class TodayStepper : public ReferenceStepper<T> {
 public:
  explicit TodayStepper(std::unique_ptr<Scene<T>> scene) : ReferenceStepper<T>(std::move(scene)) {
    if (this->error() != nullptr) return;
    for (const pm::Cluster<T>* c : pm::t21::top_clusters(this->scene().parts()))
      ClusterTestAccess::mutable_cluster(*c).set_live_set(pm::Cluster<T>::LiveSet::on);
  }
  [[nodiscard]] const char* policy() const noexcept override { return "serial-step"; }
};

/// Today's scene of `e`, stepped serially by `Live`, against the frozen scene `frozen_name`.
template <class T, class Live = TodayStepper<T>, class... Extra>
RunReport against_frozen(const SceneEntry<T>& e, const std::string& frozen_name, const RunConfig& config,
                         const Rename& rename = {}, Extra... extra) {
  auto reference = std::make_unique<FrozenReference<T>>(frozen_name, config.length, config.seed, rename);
  auto today = std::make_unique<Live>(e.build(config.length, config.seed), extra...);
  return pm::t21::run_lane<T>(std::make_unique<Lane<T>>(config, std::move(reference), std::move(today)),
                              config);
}
/// The report's line in the test's output, for the runs that check_run does not print.
void print(const RunReport& r) { std::printf("[t21-frozen] %s\n", r.summary().c_str()); }

// ===========================================================================================================
// Every scene
// ===========================================================================================================

/// The library's scenes with index i % 4 == part, each seed under flush-to-zero, as the plug-in and pmcore
/// step, and under IEEE.
template <class T>
void every_scene(std::size_t part) {
  const pm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const std::span<const SceneEntry<T>> lib = pm::t21::library<T>();
  if (!z.scene.empty()) (void)entry<T>(z.scene);  // PM_T21_SCENE must name one
  int runs = 0;
  std::int64_t audited = 0;
  std::int64_t jobs = 0;
  // The frozen quantities under today's names; under none those that today's records hold otherwise.
  const Rename same_meaning = [](const std::string& name) {
    return ends_as_one_of(name, kRecordedOtherwise) ? std::string() : name;
  };
  const auto run = [&](const SceneEntry<T>& e, Length length, std::uint64_t seed, bool ftz) {
    const RunReport r = against_frozen<T>(e, e.name, config_of<T>(e.name, length, seed, ftz), same_meaning);
    pm::t21::check_run("t21-frozen", r);
    for (const std::string& name : r.not_compared) {
      INFO(name << " has no frozen twin: see \"If you add a scene\" in this file");
      CHECK((ends_as_one_of(name, kNotRecordedYet) || ends_as_one_of(name, kRecordedOtherwise)));
    }
    ++runs;
    audited += r.audited_jobs;
    jobs += r.jobs;
  };
  for (std::size_t i = 0; i < lib.size(); ++i) {
    if (z.scene.empty() ? i % 4 != part : (z.scene != lib[i].name || part != 0)) continue;
    if (not_frozen_yet(lib[i].name)) {
      std::printf("[t21-frozen] scene=%s: NOT COMPARED, it is in kNotFrozenYet\n", lib[i].name);
      continue;
    }
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed) {
      // At the quick length with its two seeds a precision runs one of them, the other precision the other.
      const std::uint64_t mine = 1 + (i / 4 + (std::is_same_v<T, float> ? 1 : 0)) % 2;
      if (z.length == Length::quick && z.seeds == 2 && z.scene.empty() && seed != mine) continue;
      run(lib[i], z.length, seed, true);
      // The quick length is long for both modes: IEEE has its cut.
      run(lib[i], z.length == Length::quick ? Length::tsan : z.length, seed, false);
    }
  }
  CHECK((runs > 0 || !z.scene.empty()));
  if (runs > 0) {
    CHECK(audited > 0);
    CHECK(audited < jobs);
  }
}

// Claim: today's serial step gives the frozen step's bits: every recorded state, solved effort, output and
// audit of every sample, and the final states. Method: run_lanes against FrozenReference over the whole
// library, in jobs of drawn lengths, each audited or plain. Exact, but for a NaN's payload, which the report
// lists apart: the two sides are compiled apart, and where two NaNs meet a sum keeps the one it reads first.
TEST_CASE("t21 frozen: every scene against the frozen step, part 1 of 4, double", "[t21][frozen][scenes]") {
  every_scene<double>(0);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 2 of 4, double", "[t21][frozen][scenes]") {
  every_scene<double>(1);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 3 of 4, double", "[t21][frozen][scenes]") {
  every_scene<double>(2);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 4 of 4, double", "[t21][frozen][scenes]") {
  every_scene<double>(3);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 1 of 4, float", "[t21][frozen][scenes]") {
  every_scene<float>(0);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 2 of 4, float", "[t21][frozen][scenes]") {
  every_scene<float>(1);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 3 of 4, float", "[t21][frozen][scenes]") {
  every_scene<float>(2);
}
TEST_CASE("t21 frozen: every scene against the frozen step, part 4 of 4, float", "[t21][frozen][scenes]") {
  every_scene<float>(3);
}

// Claim: the cases above hold every scene of today's library but those that kNotFrozenYet names. Method: the
// lists of names. (A scene dropped from the library may stay in the frozen one.)
TEST_CASE("t21 frozen: every scene of the library is a frozen one", "[t21][frozen]") {
  const std::vector<std::string> frozen_ones = frozen::scenes();
  const std::span<const SceneEntry<double>> lib = pm::t21::library<double>();
  for (const SceneEntry<double>& e : lib) {
    INFO("the scene " << e.name << " is new since the freeze: see \"If you add a scene\" in this file");
    CHECK((not_frozen_yet(e.name) ||
           std::find(frozen_ones.begin(), frozen_ones.end(), e.name) != frozen_ones.end()));
  }
  for (const std::string_view name : kNotFrozenYet) {
    INFO(name << " is in kNotFrozenYet and no scene of the library");
    CHECK(std::any_of(lib.begin(), lib.end(), [&](const auto& e) { return name == e.name; }));
  }
  for (const std::vector<std::string_view>& ends : {kNotRecordedYet, kRecordedOtherwise}) {
    for (const std::string_view end : ends) {
      INFO(end << " is in one of the lists: give a quantity's whole last name, from its dot on");
      CHECK(end.starts_with('.'));
    }
  }
}

// ===========================================================================================================
// A plan of another order
// ===========================================================================================================

// Claim: what the plan may choose stays invisible (ADR-0003 4.2: the strings ordered by host row; ADR-0005
// 7.3): the frozen `typical`, its strings in the builder's order, and today's `typical_rows`, the same
// strings sorted by row, agree in every string's, the board's and every row's bits. Method: a string's
// quantities looked up under its other number; the lists over the strings, which each stand in the order of
// their own plan, left out; plain samples, since an audit adds the strings up in that order and so may round
// otherwise (7.1).
TEST_CASE("t21 frozen: strings in another order, the same bits", "[t21][frozen][rows]") {
  const auto same = []<class T>(T) {
    const Length length = kSanitized ? Length::tsan : Length::quick;
    // Where each of typical's strings stands in typical_rows: sorted by row, stably.
    const std::unique_ptr<Scene<T>> source = entry<T>("typical").build(length, 1);
    const pm::Cluster<T>& c = *source->parts().clusters.front();
    std::vector<int> order(source->parts().strings.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return c.string_host_row(a) < c.string_host_row(b); });
    std::vector<int> place(order.size());
    for (std::size_t p = 0; p < order.size(); ++p)
      place[static_cast<std::size_t>(order[p])] = static_cast<int>(p);
    REQUIRE_FALSE(std::is_sorted(place.begin(), place.end()));  // an order of its own

    static constexpr std::string_view kLists[] = {"cluster0.string_row.effort",
                                                  "cluster0.string_row.external",
                                                  "cluster0.string_slot.reaction",
                                                  "cluster0.string_slot.vb0",
                                                  "cluster0.string_slot.dash_port",
                                                  "cluster0.pending.list",
                                                  "cluster0.pending.kind",
                                                  "cluster0.pending.z",
                                                  "dampers0.full",
                                                  "dampers0.applied",
                                                  "dampers0.blocked"};
    int renamed = 0;
    const Rename moved = [&](const std::string& name) -> std::string {
      static constexpr std::string_view kString = "cluster0.string";
      if (std::find(std::begin(kLists), std::end(kLists), name) != std::end(kLists)) return {};
      if (!name.starts_with(kString)) return name;
      const std::size_t dot = name.find('.', kString.size());
      const int i = std::stoi(name.substr(kString.size(), dot - kString.size()));
      ++renamed;
      return std::string(kString) + std::to_string(place[static_cast<std::size_t>(i)]) + name.substr(dot);
    };
    RunConfig config = config_of<T>("typical_rows", length, 1, true);
    config.audits = Audits::plain;
    const RunReport r = against_frozen<T>(entry<T>("typical_rows"), "typical", config, moved);
    pm::t21::check_run("t21-frozen", r);
    CHECK(renamed > 0);
    CHECK(r.not_compared.size() == std::size(kLists));
  };
  same(0.0);
  same(0.0f);
}

// ===========================================================================================================
// Its teeth
// ===========================================================================================================

/// Today's serial step with one change after sample `at`, made by `change`, which says whether it could.
template <class T>
class ChangedStepper final : public TodayStepper<T> {
 public:
  using Change = bool (*)(Scene<T>&);
  ChangedStepper(std::unique_ptr<Scene<T>> scene, std::int64_t at, Change change, bool* made)
      : TodayStepper<T>(std::move(scene)), at_(at), change_(change), made_(made) {}

 protected:
  void after_step(std::int64_t k) noexcept override {
    if (k == at_) *made_ = change_(this->scene_for_test());
  }

 private:
  std::int64_t at_;
  Change change_;
  bool* made_;
};

/// The wired key's cluster.
template <class T>
pm::Cluster<T>& wired_cluster(Scene<T>& s) {
  return s.parts().bridge_keys.front()->cluster();
}

// Claim: the comparison sees one bit. Method: today's step is changed after sample 100 (380 for the zero, the
// hammer caught by then): a solved effort one ulp up; the last mode of the first string, whose change shows
// elsewhere in that sample only in what is computed from it, one ulp up; a contact force of 0 made -0. The
// report must name the sample, the quantity and the place in it.
TEST_CASE("t21 frozen: one changed bit is found at its sample and place", "[t21][frozen]") {
  const auto teeth = []<class T>(T) {
    struct Case {
      const char* what;
      std::int64_t at;
      typename ChangedStepper<T>::Change change;
      const char* quantity;
      std::size_t place;
    };
    const std::unique_ptr<Scene<T>> key = entry<T>("wired_key").build(Length::tsan, 1);
    const auto last_mode =
        static_cast<std::size_t>(ClusterTestAccess::string(wired_cluster(*key), 0)->bank().modes() - 1);
    const Case cases[] = {
        {"a solved effort", 100,
         [](Scene<T>& s) {
           double& f = ClusterTestAccess::f_end_for_test(wired_cluster(s))[0];
           f = std::nextafter(f, std::numeric_limits<double>::infinity());
           return true;
         },
         "bridge_key0.cluster.f_end", 0},
        {"a string's mode", 100,
         [](Scene<T>& s) {
           const pm::ModalBank<T>& b = ClusterTestAccess::string(wired_cluster(s), 0)->bank();
           T* q = nullptr;
           (void)b.position(b.modes() - 1, [&q](const auto& column, std::size_t i) noexcept -> T {
             q = &column[i];
             return column[i];
           });
           *q = std::nextafter(*q, std::numeric_limits<T>::infinity());
           return true;
         },
         "bridge_key0.cluster.string0.bank.q", last_mode},
        {"a zero's sign", 380,
         [](Scene<T>& s) {
           double& force = ClusterTestAccess::contact_state_for_test(wired_cluster(s), 0).force;
           if (force != 0.0) return false;
           force = std::signbit(force) ? 0.0 : -0.0;
           return true;
         },
         "bridge_key0.cluster.contact.force", 0},
    };
    for (const Case& k : cases) {
      bool made = false;
      RunConfig config = config_of<T>("wired_key", Length::tsan, 1, false);
      config.audits = Audits::plain;
      const RunReport r = against_frozen<T, ChangedStepper<T>>(entry<T>("wired_key"), "wired_key", config, {},
                                                               k.at, k.change, &made);
      print(r);
      INFO(k.what << ": " << r.summary());
      CHECK(made);
      CHECK_FALSE(r.ok);
      CHECK(r.samples.first.sample == k.at);
      CHECK(r.first_name == k.quantity);
      CHECK(r.samples.first.index == k.place);
    }
  };
  teeth(0.0);
  teeth(0.0f);
}

// Claim: the two sides' records either meet, name by name, or the run does not start and says why. Method: a
// name that this tree does not have, two that fall on one, one whose length is another's; and one left out,
// with which the run is made, and says that it left something out.
TEST_CASE("t21 frozen: records that do not meet are refused by name", "[t21][frozen]") {
  const SceneEntry<double>& e = entry<double>("wired_key");
  const RunConfig config = config_of<double>(e.name, Length::tsan, 1, false);
  const auto with = [&](const char* from, const char* to) {
    return against_frozen<double>(e, e.name, config,
                                  [=](const std::string& name) { return name == from ? to : name; });
  };
  const auto says = [](const RunReport& r, const char* what) {
    print(r);
    INFO(r.failure);
    CHECK_FALSE(r.ok);
    CHECK(r.samples_run == 0);
    CHECK(r.failure.find(what) != std::string::npos);
  };
  says(with("bridge_key0.cluster.f_end", "bridge_key0.cluster.f_last"),
       "this tree does not record the reference's bridge_key0.cluster.f_last");
  says(with("bridge_key0.cluster.f_start", "bridge_key0.cluster.f_end"),
       "two quantities of the reference are called bridge_key0.cluster.f_end");
  says(with("bridge_key0.cluster.R0H", "bridge_key0.cluster.f_end"), "in the reference and");
  says(against_frozen<double>(e, "no_such_scene", config), "the frozen library does not have this scene");
  says(against_frozen<double>(e, "typical", config), "the reference's and the candidate's scenes differ");

  const RunReport left_out = with("bridge_key0.cluster.f_end", "");
  pm::t21::check_run("t21-frozen", left_out);
  CHECK(left_out.not_compared == std::vector<std::string>{"bridge_key0.cluster.f_end"});
}

}  // namespace
