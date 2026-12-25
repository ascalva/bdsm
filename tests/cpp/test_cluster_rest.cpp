// Cluster::rest() (cluster.hpp, "Rest"): a cluster set to rest steps on as one that never moved.
//
// What it has to be. A cluster is more than its modes: a sub-stepped string holds its bridge end's flow over
// the last step, a contact its last two forces, a spring its extension, a group its last runs. A rest that
// forgets one of them is not silent, or starts the next note with a ghost of the last. So the test compares
// everything, with everything there is: T4's random clusters (t4_scenes.hpp: banks, elements, strings on rows
// and on none, rigid and spring junctions, contacts, sub-stepped keys with dampers, known efforts) and T21's
// records (t21/records.hpp: every state, cached value and telemetry of a cluster and its parts).
//
// How. Two copies of a scene. One is played: struck, pushed, its dampers moved. The other gets the dampers'
// moves alone, so that it has the same constants, to the bit, with the rounding that its host blocks took on
// from being updated in place; and it has never moved. Then the played one is set to rest and given the
// other's contact distances (which are the caller's to set), and both are played alike. From the rest on,
// every record of the two is the same: a number for a number, except that a zero may have the other sign (a
// still bank's steps multiply zeros by negative coefficients, a bank set to rest holds plain ones; a sum or a
// product that is not zero comes out the same from either), and except the few that a rest keeps (kept):
// above all the counts of what each has done so far.

#include <algorithm>
#include <bit>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/cluster.hpp"

#include "t21/random_scene.hpp"
#include "t21/records.hpp"
#include "t21/run_check.hpp"
#include "t21/scene.hpp"

namespace {

using bdsm::t21::Event;
using bdsm::t21::EventKind;
using bdsm::t21::Layout;
using bdsm::t21::Quantity;
using bdsm::t21::RandomScene;
using bdsm::t21::RandomSpec;
using bdsm::t21::Recorder;
using bdsm::t21::Scene;
using bdsm::t21::Word;

bool ends_in(std::string_view name, std::initializer_list<std::string_view> ends) {
  return std::any_of(ends.begin(), ends.end(), [name](std::string_view e) { return name.ends_with(e); });
}
/// A quantity a rest keeps: a count of what the cluster has done since it was built, or when; and whether a
/// contact's row of admittances, a constant that is formed when the contact could first close, has been
/// formed yet (row_fresh; the rows' numbers are compared by themselves).
bool kept(std::string_view name) {
  return name.find(".counter.") != std::string_view::npos ||
         name.find(".host_update.") != std::string_view::npos ||
         ends_in(name, {".edits", ".commits", ".failed_commits", ".runs", ".active_steps", ".idle_steps",
                        ".failures", ".newton_iterations", ".newton_failures", ".max_runs", ".row_fresh"});
}
/// A quantity of a sub-stepped key that only its runs write, and only they read, after they have written it:
/// the tables formed when a run first asks for them and their mark, the modes a run starts from, the fast
/// cluster's working vectors, its strings' flows at the fast rate.
bool of_a_run(std::string_view name) {
  if (name.find(".snapshot.") != std::string_view::npos) return true;
  if (ends_in(name, {".stale", ".relation.R", ".relation.Y", ".audit.qd", ".audit.rho", ".dash.f0", ".dash.s",
                     ".R0", ".ftilde", ".bank.flow_free", ".bank.external_effort"}))
    return true;
  return name.find(".fast.") != std::string_view::npos &&
         ends_in(name, {".phi", ".f_start", ".f_end", ".e_S", ".bank_row.effort", ".string_row.effort",
                        ".string_slot.reaction", ".string_slot.vb0", ".flow_free", ".external_effort"});
}

/// The number a word holds, for a report.
std::string shown(Word w, std::uint64_t bits) { return bdsm::t21::word_text(w, bits); }

/// Two words that stand for the same number: equal bits, or two zeros.
bool same_number(Word w, std::uint64_t a, std::uint64_t b) {
  if (a == b) return true;
  if (w == Word::f64) return ((a | b) << 1U) == 0;
  if (w == Word::f32) return (((a | b) << 33U)) == 0;
  return false;
}

/// One sample's records of the two copies, compared.
template <class T>
class Compared {
 public:
  Compared(const Scene<T>& a, const Scene<T>& b)
      : a_(a.parts()), b_(b.parts()), slot_a_(a_.slot_words()), slot_b_(b_.slot_words()) {}
  [[nodiscard]] bool same_layouts() const { return a_.same_layouts(b_); }

  /// The first quantity that differs after sample k's step; `ran`: every sub-stepped key has run since the
  /// rest, so that what its runs write is compared too.
  std::string difference(std::int64_t k, bool audited, bool ran) {
    fill(a_, slot_a_, k, audited);
    fill(b_, slot_b_, k, audited);
    const Layout& l = a_.end_layout(audited);
    const std::size_t base = bdsm::t21::kSlotHeader + a_.begin_layout().words;
    for (const Quantity& q : l.quantities) {
      if (kept(q.name) || (!ran && of_a_run(q.name))) continue;
      for (std::size_t i = 0; i < q.count; ++i) {
        const std::uint64_t x = slot_a_[base + q.offset + i], y = slot_b_[base + q.offset + i];
        if (!same_number(q.word, x, y))
          return q.name + "[" + std::to_string(i) + "] at sample " + std::to_string(k) + ": " +
                 shown(q.word, x) + " after a rest, " + shown(q.word, y) + " never moved";
      }
    }
    return {};
  }

 private:
  /// Sample k's record of one copy, into its slot.
  static void fill(const Recorder<T>& r, std::vector<std::uint64_t>& slot, std::int64_t k, bool audited) {
    r.fill_begin(slot, k, audited);
    r.fill_end(slot, k, audited);
  }
  Recorder<T> a_, b_;
  std::vector<std::uint64_t> slot_a_, slot_b_;
};

/// Events that change what a cluster is made of and move nothing.
bool changes_constants(const Event& e) {
  return e.kind == EventKind::damper || e.kind == EventKind::damper_lift;
}

/// The scene's events from sample 0 on, each before its step; `all`: false for the constants' alone.
template <class T>
class Play {
 public:
  explicit Play(Scene<T>& s) : scene_(s) {}
  void step(std::int64_t k, bool all, bool audited) {
    for (; next_ < scene_.events().size() && scene_.events()[next_].sample <= k; ++next_)
      if (const Event& e = scene_.events()[next_]; all || changes_constants(e)) (void)scene_.apply(e);
    scene_.step(audited);
  }
  void again() { next_ = 0; }

 private:
  Scene<T>& scene_;
  std::size_t next_ = 0;
};

/// The contacts' distances of `from`, given to `to`.
template <class T>
void copy_distances(const bdsm::Cluster<T>& from, bdsm::Cluster<T>& to) {
  for (int c = 0; c < from.contacts(); ++c) to.set_contact_compression(c, from.contact_state(c).compression);
}

/// What the scenes of a case held and reached.
struct Met {
  int scenes = 0, contacts = 0, junctions = 0, keys = 0;
  int moving = 0;   ///< scenes whose played copy still moved when it was set to rest
  int pressed = 0;  ///< of them, with a felt pressed
  int all_ran = 0;  ///< scenes whose keys all ran after the rest, so that everything was compared
};

/// Whether a felt is pressed, on the host or in a sub-stepped key.
template <class T>
bool pressed(const bdsm::Cluster<T>& c) {
  for (int i = 0; i < c.contacts(); ++i)
    if (c.contact_state(i).active) return true;
  for (int g = 0; g < c.substep_groups(); ++g)
    if (c.substep_group(g).last_active()) return true;
  return false;
}
/// The runs of every group so far.
template <class T>
std::vector<std::uint64_t> runs_of(const bdsm::Cluster<T>& c) {
  std::vector<std::uint64_t> r;
  for (int g = 0; g < c.substep_groups(); ++g)
    r.push_back(static_cast<std::uint64_t>(c.substep_group(g).runs()));
  return r;
}

template <class T>
void rested_beside_still(std::uint64_t seed, bool keys, Met& met) {
  RandomSpec spec;
  spec.seed = seed;
  spec.samples = bdsm::t21::kSanitized ? 400 : 1200;
  spec.keys = keys;
  const auto played = RandomScene<T>::build(spec, nullptr);
  const auto still = RandomScene<T>::build(spec, nullptr);
  if (played == nullptr) return;  // a topology prepare() refuses
  INFO("seed " << seed << (keys ? ", with keys" : "") << (sizeof(T) == 4 ? ", float" : ", double"));
  bdsm::Cluster<T>& a = *played->stepped_cluster();
  bdsm::Cluster<T>& b = *still->stepped_cluster();
  Compared<T> compared(*played, *still);
  REQUIRE(compared.same_layouts());
  Play<T> play_a(*played), play_b(*still);

  // 1. Every contact open, or the scene would move by itself. Then one is played, and the other only keeps up
  //    with its dampers.
  for (bdsm::Cluster<T>* const c : {&a, &b})
    for (int i = 0; i < c->contacts(); ++i)
      if (const double d = c->contact_state(i).compression; d > 0.0) c->set_contact_compression(i, -d);
  //    The rest comes in the middle of things: with a felt pressed, if there is one, in the second half.
  for (std::int64_t k = 0; k < spec.samples; ++k) {
    play_a.step(k, true, false);
    play_b.step(k, false, false);
    if (k > spec.samples / 2 && pressed(a)) {
      ++met.pressed;
      break;
    }
  }
  CHECK(b.energy() == 0.0);
  met.moving += a.energy() > 0.0 ? 1 : 0;

  // 2. The rest, with efforts waiting for a next step that must not get them, and the distances of the one
  //    that never moved.
  a.external_bank_effort(0, 0, 1.0);
  if (bdsm::ClusterTestAccess::strings(a) > 0) a.external_string_effort(0, 0, 1.0);
  a.rest();
  copy_distances(b, a);
  met.scenes += 1;
  met.contacts += a.contacts();
  met.junctions += bdsm::ClusterTestAccess::junctions(a);
  met.keys += a.substep_groups();
  for (int g = 0; g < a.substep_groups(); ++g)
    copy_distances(*b.substep_group(g).fast(), const_cast<bdsm::Cluster<T>&>(*a.substep_group(g).fast()));
  CHECK(a.energy() == 0.0);
  //    The contacts' admittances, some of them stored while the one was played, the other's formed here.
  int apart = 0;
  for (int c = 0; c < a.contacts(); ++c)
    for (int d = 0; d < a.contacts(); ++d) {
      const double x = bdsm::ClusterTestAccess::contact_admittance(a, c, d);
      const double y = bdsm::ClusterTestAccess::contact_admittance(b, c, d);
      apart +=
          same_number(Word::f64, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y)) ? 0 : 1;
    }
  CHECK(apart == 0);
  const std::vector<std::uint64_t> runs = runs_of(a);
  bool ran = runs.empty();
  std::string first;

  // 3. Both are played alike, and compared after every step: what a step computes on its way (a flow, a row's
  //    reaction) is of that step alone, and a rest leaves the last step's to be read.
  play_a.again();
  play_b.again();
  for (std::int64_t k = 0; k < spec.samples && first.empty(); ++k) {
    const bool audited = k % 5 == 0;
    play_a.step(k, true, audited);
    play_b.step(k, true, audited);
    if (!ran) {
      const std::vector<std::uint64_t> now = runs_of(a);
      ran = std::equal(now.begin(), now.end(), runs.begin(), std::greater<>{});
    }
    first = compared.difference(spec.samples + 1 + k, audited, ran);
  }
  met.all_ran += ran ? 1 : 0;
  INFO(first);
  CHECK(first.empty());
}

}  // namespace

TEST_CASE("a cluster set to rest steps on as one that never moved", "[cluster][rest]") {
  Met met;
  const int n = bdsm::t21::kSanitized ? 4 : 24;
  for (int i = 0; i < n; ++i) {
    rested_beside_still<double>(100 + static_cast<std::uint64_t>(i), i % 2 == 1, met);
    rested_beside_still<float>(500 + static_cast<std::uint64_t>(i), i % 2 == 1, met);
  }
  INFO(met.scenes << " scenes, " << met.contacts << " contacts, " << met.junctions << " junctions, "
                  << met.keys << " keys; " << met.moving << " moved at the rest, " << met.pressed
                  << " had a felt pressed, " << met.all_ran << " had every key run after it");
  CHECK(met.scenes >= n);
  CHECK(met.contacts > 0);
  CHECK(met.junctions > 0);
  CHECK(met.keys > 0);
  CHECK(met.moving == met.scenes);
  CHECK(met.pressed > met.scenes / 4);
  CHECK(met.all_ran > met.scenes / 2);
}
