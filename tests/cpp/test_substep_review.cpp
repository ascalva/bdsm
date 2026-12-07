// Review fixes of step A6 (ADR-0002 section 6): the reproductions of the confirmed defects, kept
// in the suite.
//   - The audit's least contact work is the least over every group's contacts.
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/rt/arena.hpp"

namespace {

template <class T>
struct Chord {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
};

template <class T>
Chord<T> make_chord(const pm::KeyChordSpec& cs) {
  Chord<T> c;
  c.arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
  c.chord = std::make_unique<pm::KeyChord<T>>();
  REQUIRE(c.chord->init(*c.arena, cs) == pm::Status::ok);
  return c;
}

pm::KeyChordSpec chord_spec(std::initializer_list<int> notes, std::initializer_list<int> ks, int segment) {
  pm::KeyChordSpec cs;
  cs.fs = 48000.0;
  const int* k = ks.begin();
  for (const int note : notes) {
    const int i = cs.keys++;
    cs.key[i] = pm::default_piano_key(note, cs.fs);
    cs.key[i].substeps = *k++;
    cs.segment[i] = segment;
  }
  return cs;
}

}  // namespace

// ClusterAudit::contact_actual_dissipated_min is the least per-sub-step contact work of the step
// over every contact. With two sub-stepped keys and no host-rate contact it must not depend on the
// order the keys were added in: key 1 struck while key 0 is in contact, so in some steps one group
// has open sub-steps (work 0) while the other is in contact throughout (work > 0).
TEST_CASE("Sub-stepping review: the audit's least contact work is over every group", "[substep][review]") {
  const pm::KeyChordSpec xs = chord_spec({100, 96}, {3, 2}, -1);
  const pm::KeyChordSpec ys = chord_spec({96, 100}, {2, 3}, -1);
  Chord<double> x = make_chord<double>(xs);
  Chord<double> y = make_chord<double>(ys);
  float out = 0.0f;
  double worst = 0.0;
  int both = 0;
  for (int n = 0; n < 600; ++n) {
    if (n == 0) {
      REQUIRE(x.chord->strike_velocity(0, 127.0));  // note 100 first
      REQUIRE(y.chord->strike_velocity(1, 127.0));
    }
    if (n == 12) {
      REQUIRE(x.chord->strike_velocity(1, 127.0));  // then note 96, inside 100's contact
      REQUIRE(y.chord->strike_velocity(0, 127.0));
    }
    x.chord->process<true>(&out, 1);
    y.chord->process<true>(&out, 1);
    if (!(x.chord->group(0).last_active() && x.chord->group(1).last_active())) continue;
    ++both;
    const double a = x.chord->cluster().last_audit().contact_actual_dissipated_min;
    const double b = y.chord->cluster().last_audit().contact_actual_dissipated_min;
    const double scale = std::max({std::fabs(a), std::fabs(b), 1e-300});
    worst = std::max(worst, std::fabs(a - b) / scale);
  }
  INFO(both << " steps with both groups running; worst relative difference of the least work " << worst);
  REQUIRE(both > 0);
  CHECK(worst <= 1e-6);
}
