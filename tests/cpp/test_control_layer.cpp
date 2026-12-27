// ControlLayer: hammer throws, damper engagement, pedals, sostenuto, una corda, timing and
// the pre-roll hook. M3 spec map I2: B3, B4, B5, B11-B15, B24, B25.
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"

#include "control_util.hpp"

namespace {

using bdsmtest::Rig;

constexpr double kFs = 48000.0;
constexpr int kC3 = 48;
constexpr int kC4 = 60;

/// The piano map with the sustain pedal unsmoothed, so pedal steps land on the next tick.
bdsm::ControlSpec crisp_piano() {
  bdsm::ControlSpec s = bdsm::piano_control_spec();
  s.pedals[0].smoothing_s = 0.0;
  return s;
}

double ramp_samples(int release_velocity) {
  return bdsm::ReleaseRamp{}.time_s(bdsm::velocity14(release_velocity)) * kFs;
}

}  // namespace

TEST_CASE("the piano map: 88 keys, dampers up to F6, CC64 lift, CC66 sostenuto, CC67 una corda",
          "[control][map][B14][B15]") {
  const bdsm::ControlSpec s = bdsm::piano_control_spec();
  CHECK(bdsm::invalid_field(s, kFs) == nullptr);
  CHECK(s.num_dampers == 69);
  Rig r;
  REQUIRE(r.status == bdsm::Status::ok);
  CHECK(r.layer->damper_of(21) == 0);
  CHECK(r.layer->damper_of(kC4) == 39);
  CHECK(r.layer->damper_of(89) == 68);  // F6
  int damperless = 0;
  for (int k = 90; k <= 108; ++k) damperless += r.layer->damper_of(k) == -1 ? 1 : 0;
  CHECK(damperless == 19);  // F#6-C8, DESIGN.md "No dampers above about F6 (top 19 keys)"
  CHECK(r.layer->damper_of(20) == -1);
  CHECK(r.layer->damper_of(-1) == -1);
  CHECK(r.layer->damper_of(128) == -1);
  // After reset every damper is engaged and the first frame reports no change.
  const bdsm::ControlFrame& f = r.frame_at(0);
  CHECK(f.time == 0);
  CHECK(f.num_dampers == 69);
  CHECK(f.num_pedals == 3);
  for (int d = 0; d < 69; ++d) CHECK(f.engagement[d] == 1.0);
  CHECK_FALSE(f.changed.any());
}

TEST_CASE("a note-on throws the hammer at its sample; the damper lifts at the tick at or after it",
          "[control][throw][B4]") {
  Rig r;
  r.on(100, kC4, 100);
  CHECK(r.engagement(96, kC4) == 1.0);
  // Between ticks the frame still says engaged; engagement_now (the B5 event-time hook) has the lift.
  r.run_to(101);
  CHECK(r.layer->frame().engagement[39] == 1.0);
  CHECK(r.layer->engagement_now(39) == 0.0);
  CHECK(r.layer->engagement_now(38) == 1.0);
  CHECK(r.layer->engagement_now(-1) == 1.0);
  CHECK(r.layer->engagement_now(69) == 1.0);
  const bdsm::ControlFrame& f = r.frame_at(128);
  REQUIRE(r.rec->n_throws == 1);
  const bdsm::HammerThrow& t = r.rec->throws[0];
  CHECK(t.time == 100);
  CHECK(t.arrival == 100);
  CHECK(t.key == kC4);
  CHECK(t.velocity14 == bdsm::velocity14(100));
  CHECK(t.touch == 100 / 127.0);
  CHECK(t.speed_mps == bdsm::TouchCurve{}.speed_mps(bdsm::velocity14(100)));
  CHECK(t.damper == 39);
  CHECK_FALSE(t.una_corda);
  CHECK_FALSE(t.restrike);
  CHECK(f.engagement[39] == 0.0);
  CHECK(f.changed.test(39));
  CHECK(f.changed.count() == 1);
  CHECK(f.keys_down.test(kC4));
  CHECK(f.keys_down.count() == 1);
  CHECK(r.layer->key_down(kC4));
  // With a CC88 prefix the throw is between the 7-bit steps.
  r.cc(200, 88, 64);
  r.on(200, kC3, 100);
  r.run_to(201);
  REQUIRE(r.rec->n_throws == 2);
  CHECK(r.rec->throws[1].velocity14 == bdsm::velocity14(100, 64));
  CHECK(r.rec->throws[1].speed_mps > t.speed_mps);
  CHECK(r.rec->throws[1].speed_mps < bdsm::TouchCurve{}.speed_mps(bdsm::velocity14(101)));
}

TEST_CASE("a release ramps the damper in over the release-velocity time with a smoothstep",
          "[control][release][B11]") {
  std::int64_t settled_at[3] = {0, 0, 0};
  int row = 0;
  for (int rv : {0, 64, 127}) {
    Rig r;
    r.on(0, kC4, 100);
    r.off(1000, kC4, rv);
    const double ramp = ramp_samples(rv);
    CHECK(r.engagement(992, kC4) == 0.0);
    std::int64_t first_settled = -1;
    for (std::int64_t T = 1024; T < 1000 + static_cast<std::int64_t>(ramp) + 128; T += bdsm::kControlPeriod) {
      const double e = r.engagement(T, kC4);
      const double x = static_cast<double>(T - 1000) / ramp;
      INFO("release velocity " << rv << ", tick " << T);
      CHECK(std::fabs(e - bdsm::smoothstep(x)) <= 1e-12);
      if (x >= 1.0) {
        CHECK(e == 1.0);
        if (first_settled < 0) first_settled = T;
      } else {
        CHECK(e < 1.0);
      }
    }
    REQUIRE(r.rec->n_releases == 1);
    const bdsm::KeyRelease& rel = r.rec->releases[0];
    CHECK(rel.time == 1000);
    CHECK(rel.key == kC4);
    CHECK(rel.velocity14 == bdsm::velocity14(rv));
    CHECK(rel.damper == 39);
    CHECK(rel.ramp_s == bdsm::ReleaseRamp{}.time_s(bdsm::velocity14(rv)));
    settled_at[row++] = first_settled;
  }
  // 100 ms, 54.5 ms and 30 ms: faster releases settle sooner.
  CHECK(settled_at[0] > settled_at[1]);
  CHECK(settled_at[1] > settled_at[2]);
  CHECK(settled_at[0] - 1000 >= 4800);
  CHECK(settled_at[2] - 1000 < 1440 + 32);
}

TEST_CASE("the sustain pedal lifts dampers through the half-pedal curve; the lifts multiply",
          "[control][pedal][B12]") {
  const bdsm::LiftCurve curve;
  SECTION("engagement over the pedal position, key up and key down") {
    Rig r(crisp_piano());
    r.on(0, kC4, 90);
    std::int64_t t = 64;
    for (int v : {0, 40, 47, 48, 56, 63, 64, 72, 79, 80, 100, 127, 0}) {
      r.cc(t, 64, v);
      const bdsm::ControlFrame& f = r.frame_at(t);
      const double lift = curve.lift(v / 127.0);
      INFO("CC64 " << v);
      CHECK(f.pedal_position[0] == v / 127.0);
      CHECK(f.pedal_lift[0] == lift);
      CHECK(f.engagement[r.layer->damper_of(kC3)] == 1.0 - lift);
      CHECK(f.engagement[r.layer->damper_of(kC4)] == 0.0);  // its key holds it up
      t += 64;
    }
  }
  SECTION("during a release ramp at half pedal: (1 - pedal lift) (1 - key hold)") {
    Rig r(crisp_piano());
    r.cc(0, 64, 64);
    r.on(0, kC4, 90);
    r.off(320, kC4, 0);
    const double lift = curve.lift(64 / 127.0);
    REQUIRE(lift > 0.0);
    REQUIRE(lift < 1.0);
    for (std::int64_t T = 320; T < 320 + 4800 + 64; T += 96) {
      const double hold = 1.0 - bdsm::smoothstep(static_cast<double>(T - 320) / ramp_samples(0));
      CHECK(std::fabs(r.engagement(T, kC4) - (1.0 - lift) * (1.0 - hold)) <= 1e-15);
    }
    CHECK(r.engagement(320 + 4800 + 64, kC4) == 1.0 - lift);
  }
}

TEST_CASE("the sustain position is one-pole smoothed (10 ms) and sampled per tick",
          "[control][pedal][B12][B24]") {
  Rig r;  // default smoothing 10 ms
  const double tau = 0.010 * kFs;
  r.cc(64, 64, 127);
  CHECK(r.frame_at(64).pedal_position[0] == 0.0);  // continuous at the change
  for (std::int64_t T = 96; T < 64 + 50 * 480; T += 96) {
    const bdsm::ControlFrame& f = r.frame_at(T);
    const double expect = 1.0 - std::exp(-static_cast<double>(T - 64) / tau);
    INFO("tick " << T);
    CHECK(std::fabs(f.pedal_position[0] - expect) <= 1e-15);
    CHECK(f.pedal_lift[0] == bdsm::LiftCurve{}.lift(f.pedal_position[0]));
    CHECK(f.pedal_goal[0] == 1.0);  // from the first tick on, long before the first damper moves
    CHECK(f.engagement[0] == 1.0 - f.pedal_lift[0]);
    if (static_cast<double>(T - 64) >= bdsm::ControlLayer::kSettledTimeConstants * tau)
      CHECK(f.pedal_position[0] == 1.0);
  }
  // Released mid-tick: it decays from exactly 1 from the release sample on.
  r.cc(30005, 64, 0);
  for (std::int64_t T = 30016; T < 32000; T += 64) {
    const double expect = std::exp(-static_cast<double>(T - 30005) / tau);
    CHECK(std::fabs(r.frame_at(T).pedal_position[0] - expect) <= 1e-15);
    CHECK(r.frame_at(T).pedal_goal[0] == 0.0);
  }
}

TEST_CASE("keys without a damper throw and release but never touch the dampers", "[control][B14]") {
  Rig r;
  r.on(10, 100, 90);
  r.off(500, 100, 30);
  r.on(600, 108, 127);
  for (std::int64_t T = 0; T < 2000; T += 32) {
    const bdsm::ControlFrame& f = r.frame_at(T);
    CHECK_FALSE(f.changed.any());
    for (int d = 0; d < f.num_dampers; ++d) CHECK(f.engagement[d] == 1.0);
  }
  REQUIRE(r.rec->n_throws == 2);
  CHECK(r.rec->throws[0].damper == -1);
  CHECK(r.rec->throws[1].damper == -1);
  REQUIRE(r.rec->n_releases == 1);
  CHECK(r.rec->releases[0].damper == -1);
  CHECK(r.rec->releases[0].ramp_s == 0.0);
  CHECK(r.layer->key_down(108));
  CHECK_FALSE(r.layer->key_down(100));
}

TEST_CASE("una corda is latched per strike at the hammer throw", "[control][B3]") {
  Rig r;
  r.cc(10, 67, 127);
  r.on(20, kC4, 80);
  r.cc(40, 67, 0);
  r.on(50, kC4, 80);  // restrike with the pedal up
  r.cc(70, 67, 63);   // below the threshold: off
  r.on(80, kC3, 80);
  r.cc(100, 67, 64);  // at the threshold: on
  r.on(110, kC3, 80);
  CHECK(r.frame_at(32).una_corda_on);
  CHECK_FALSE(r.frame_at(64).una_corda_on);
  r.run_to(120);
  REQUIRE(r.rec->n_throws == 4);
  CHECK(r.rec->throws[0].una_corda);
  CHECK_FALSE(r.rec->throws[1].una_corda);
  CHECK_FALSE(r.rec->throws[2].una_corda);
  CHECK(r.rec->throws[3].una_corda);
  // The threshold is data.
  bdsm::ControlSpec s = bdsm::piano_control_spec();
  s.pedals[2].on_value = 100;
  Rig q(s);
  q.cc(0, 67, 99);
  q.on(1, kC4, 80);
  q.cc(2, 67, 100);
  q.on(3, kC4, 80);
  q.run_to(10);
  REQUIRE(q.rec->n_throws == 2);
  CHECK_FALSE(q.rec->throws[0].una_corda);
  CHECK(q.rec->throws[1].una_corda);
}

TEST_CASE("restrikes, the first note-off releases, velocity-0 note-ons and stray note-offs",
          "[control][B25]") {
  Rig r;
  r.on(0, kC4, 80);
  r.on(100, kC4, 90, 3);  // another channel: omni, the same key
  r.off(200, kC4, 40);
  r.off(300, kC4, 50);  // the key is up already
  r.off(400, kC3, 50);  // never pressed
  r.on(500, kC3, 70);
  r.on(600, kC3, 0);   // velocity 0: release velocity 64
  r.on(700, 10, 100);  // outside the keyboard
  r.run_to(1000);
  REQUIRE(r.rec->n_throws == 3);
  CHECK_FALSE(r.rec->throws[0].restrike);
  CHECK(r.rec->throws[1].restrike);
  CHECK(r.rec->throws[1].time == 100);
  CHECK(r.rec->throws[2].key == kC3);
  REQUIRE(r.rec->n_releases == 2);
  CHECK(r.rec->releases[0].time == 200);
  CHECK(r.rec->releases[0].velocity14 == bdsm::velocity14(40));
  CHECK(r.rec->releases[1].time == 600);
  CHECK(r.rec->releases[1].velocity14 == bdsm::velocity14(64));
  CHECK(r.rec->releases[1].ramp_s == bdsm::ReleaseRamp{}.time_s(bdsm::velocity14(64)));
  CHECK_FALSE(r.layer->key_down(kC4));
  CHECK_FALSE(r.layer->key_down(kC3));
}

TEST_CASE("CC120 is a sound-off action, CC123 releases every key, CC121 resets the pedals",
          "[control][B25]") {
  SECTION("CC120 changes no control state") {
    Rig r(crisp_piano());
    r.on(0, kC4, 80);
    r.cc(10, 64, 127);
    r.cc(50, 120, 0);
    const bdsm::ControlFrame& f = r.frame_at(64);
    REQUIRE(r.rec->n_sound_offs == 1);
    CHECK(r.rec->sound_offs[0] == 50);
    CHECK(f.keys_down.test(kC4));
    CHECK(f.pedal_position[0] == 1.0);
  }
  SECTION("CC123 releases every key down, in note order, with release velocity 64") {
    Rig r(crisp_piano());
    r.on(0, 67, 80);
    r.on(1, kC4, 80);
    r.on(2, 64, 80);
    r.on(3, 100, 80);  // no damper, still a key
    r.cc(4, 64, 127);
    r.cc(100, 123, 0);
    const bdsm::ControlFrame& f = r.frame_at(128);
    REQUIRE(r.rec->n_releases == 4);
    const int order[4] = {kC4, 64, 67, 100};
    for (int i = 0; i < 4; ++i) {
      CHECK(r.rec->releases[i].key == order[i]);
      CHECK(r.rec->releases[i].time == 100);
      CHECK(r.rec->releases[i].velocity14 == bdsm::velocity14(64));
    }
    CHECK_FALSE(f.keys_down.any());
    CHECK(f.engagement[r.layer->damper_of(kC4)] == 0.0);  // the sustain pedal still holds them up
    r.cc(200, 64, 0);
    CHECK(r.engagement(2912, kC4) == 1.0);  // after the 54.5 ms (2617-sample) ramp from 100
  }
  SECTION("CC121 resets the pedals: sustain up, sostenuto off (its dampers fall), una corda off") {
    Rig r(crisp_piano());
    r.on(0, kC4, 80);
    r.cc(10, 66, 127);  // catches C4
    r.off(20, kC4, 64);
    r.cc(30, 64, 127);
    r.cc(40, 67, 127);
    r.cc(50, 88, 33);
    const bdsm::ControlFrame& before = r.frame_at(64);
    CHECK(before.sostenuto_on);
    CHECK(before.sostenuto_held.test(39));
    CHECK(before.una_corda_on);
    r.cc(100, 121, 0);
    const bdsm::ControlFrame& after = r.frame_at(128);
    CHECK_FALSE(after.sostenuto_on);
    CHECK_FALSE(after.sostenuto_held.any());
    CHECK_FALSE(after.una_corda_on);
    CHECK(after.pedal_position[0] == 0.0);
    CHECK(r.layer->decoder().pending_prefix(0) == 0);
    CHECK(after.engagement[39] < 0.01);     // falling with release velocity 64
    CHECK(r.engagement(2752, kC4) == 1.0);  // down after the 54.5 ms ramp from 100
  }
}

TEST_CASE("sostenuto x sustain x key order: the state machine table", "[control][sostenuto][B13]") {
  struct Case {
    const char* name;
    bdsm::SostenutoMode mode;
    std::vector<std::string> steps;  // K+/K- C3 key, S+/S- sustain, O+/O- sostenuto
    std::vector<int> c3;             // settled engagement of C3's damper after each step
    std::vector<int> c4;             // and of C4's (never played)
  };
  using M = bdsm::SostenutoMode;
  const Case cases[] = {
      {"key, sostenuto, key up, sostenuto up",
       M::mechanical,
       {"K+", "O+", "K-", "O-"},
       {0, 0, 0, 1},
       {1, 1, 1, 1}},
      {"same, keys-down mode", M::keys_down, {"K+", "O+", "K-", "O-"}, {0, 0, 0, 1}, {1, 1, 1, 1}},
      {"sostenuto before the key: not caught",
       M::mechanical,
       {"O+", "K+", "K-", "O-"},
       {1, 0, 1, 1},
       {1, 1, 1, 1}},
      {"sustain down, sostenuto: the rod catches every raised damper",
       M::mechanical,
       {"S+", "O+", "S-", "O-"},
       {0, 0, 0, 1},
       {0, 0, 0, 1}},
      {"same, keys-down mode: nothing caught",
       M::keys_down,
       {"S+", "O+", "S-", "O-"},
       {0, 0, 1, 1},
       {0, 0, 1, 1}},
      {"key up under sustain, then sostenuto",
       M::mechanical,
       {"K+", "S+", "K-", "O+", "S-", "O-"},
       {0, 0, 0, 0, 0, 1},
       {1, 0, 0, 0, 0, 1}},
      {"same, keys-down mode",
       M::keys_down,
       {"K+", "S+", "K-", "O+", "S-", "O-"},
       {0, 0, 0, 0, 1, 1},
       {1, 0, 0, 0, 1, 1}},
      {"sustain while held",
       M::mechanical,
       {"K+", "O+", "S+", "S-", "K-", "O-"},
       {0, 0, 0, 0, 0, 1},
       {1, 1, 0, 1, 1, 1}},
      {"sostenuto with nothing raised, then sustain",
       M::mechanical,
       {"O+", "S+", "S-", "O-"},
       {1, 0, 1, 1},
       {1, 0, 1, 1}},
      {"sostenuto up while the key is down",
       M::mechanical,
       {"K+", "O+", "O-", "K-"},
       {0, 0, 0, 1},
       {1, 1, 1, 1}},
      {"restrike while held",
       M::mechanical,
       {"K+", "O+", "K-", "K+", "K-", "O-"},
       {0, 0, 0, 0, 0, 1},
       {1, 1, 1, 1, 1, 1}},
      {"no second edge", M::mechanical, {"O+", "K+", "O+", "K-", "O-"}, {1, 0, 0, 1, 1}, {1, 1, 1, 1, 1}},
      {"key under sustain, sostenuto",
       M::mechanical,
       {"S+", "K+", "O+", "K-", "S-", "O-"},
       {0, 0, 0, 0, 0, 1},
       {0, 0, 0, 0, 0, 1}},
      {"same, keys-down mode",
       M::keys_down,
       {"S+", "K+", "O+", "K-", "S-", "O-"},
       {0, 0, 0, 0, 0, 1},
       {0, 0, 0, 0, 1, 1}},
  };
  constexpr std::int64_t kStep = 6400;  // longer than the slowest ramp (4800 samples)
  for (const Case& c : cases) {
    bdsm::ControlSpec s = crisp_piano();
    s.params.sostenuto_mode = c.mode;
    Rig r(s);
    REQUIRE(r.status == bdsm::Status::ok);
    REQUIRE(c.c3.size() == c.steps.size());
    REQUIRE(c.c4.size() == c.steps.size());
    std::int64_t t = kStep;
    for (std::size_t i = 0; i < c.steps.size(); ++i, t += kStep) {
      const std::string& st = c.steps[i];
      if (st == "K+") r.on(t, kC3, 80);
      if (st == "K-") r.off(t, kC3, 64);
      if (st == "S+") r.cc(t, 64, 127);
      if (st == "S-") r.cc(t, 64, 0);
      if (st == "O+") r.cc(t, 66, 127);
      if (st == "O-") r.cc(t, 66, 0);
      const bdsm::ControlFrame& f = r.frame_at(t + kStep - bdsm::kControlPeriod);
      INFO(c.name << ", after step " << i << " (" << st << ")");
      CHECK(f.engagement[r.layer->damper_of(kC3)] == c.c3[i]);
      CHECK(f.engagement[r.layer->damper_of(kC4)] == c.c4[i]);
    }
  }
}

TEST_CASE("the mechanical sostenuto catches a damper lifted at least catch_lift: ramps and half pedal",
          "[control][sostenuto][B13]") {
  const auto held_after = [](double ramp_fraction, int sustain, double catch_lift) {
    bdsm::ControlSpec s = crisp_piano();
    s.params.sostenuto_catch_lift = catch_lift;
    Rig r(s);
    if (sustain > 0) r.cc(0, 64, sustain);
    r.on(0, kC4, 80);
    r.off(6400, kC4, 0);  // a 100 ms (4800-sample) ramp
    r.cc(6400 + static_cast<std::int64_t>(ramp_fraction * 4800.0), 66, 127);
    return r.frame_at(6400 * 3).sostenuto_held.test(39);
  };
  // During the release ramp: the hold is 1 - smoothstep(x), 0.84 at x = 0.25 and 0.16 at 0.75.
  CHECK(held_after(0.25, 0, 0.5));
  CHECK_FALSE(held_after(0.75, 0, 0.5));
  CHECK(held_after(0.75, 0, 0.1));
  // After the ramp, the sustain alone: CC64 64 lifts 0.52, CC64 63 lifts 0.48.
  CHECK(held_after(2.0, 64, 0.5));
  CHECK_FALSE(held_after(2.0, 63, 0.5));
  CHECK_FALSE(held_after(2.0, 64, 0.9));
  CHECK(held_after(2.0, 127, 1.0));  // a full lift is caught even at catch_lift 1
}

TEST_CASE("the pre-roll hook (B5): throws come pre_roll samples late, the damper lifts at the first tick",
          "[control][B5]") {
  bdsm::ControlSpec s = bdsm::piano_control_spec();
  s.pre_roll_samples = 32;
  constexpr std::int64_t T0 = 3200;
  for (int o = 0; o < 32; ++o) {
    Rig r(s);
    REQUIRE(r.status == bdsm::Status::ok);
    r.on(T0 + o, kC4, 90);
    INFO("offset " << o);
    CHECK(r.engagement(T0 - 32, kC4) == 1.0);
    const std::int64_t first = o == 0 ? T0 : T0 + 32;  // the first tick at or after the note-on
    const bdsm::ControlFrame& f = r.frame_at(first);
    CHECK(f.engagement[39] == 0.0);
    CHECK(f.strikes_pending.test(kC4));
    CHECK_FALSE(f.keys_down.test(kC4));
    CHECK(r.rec->n_throws == 0);
    const bdsm::ControlFrame& g = r.frame_at(T0 + 64);
    REQUIRE(r.rec->n_throws == 1);
    CHECK(r.rec->throws[0].time == T0 + o + 32);
    CHECK(r.rec->throws[0].arrival == T0 + o);
    CHECK(first < r.rec->throws[0].time);  // lifted strictly before the throw
    CHECK(g.keys_down.test(kC4));
    CHECK_FALSE(g.strikes_pending.test(kC4));
    CHECK(g.engagement[39] == 0.0);
  }
}

TEST_CASE("every pre-roll configure accepts lifts the damper and names the strike at a tick before the throw",
          "[control][B5]") {
  // B5 option a, for a note-on at every phase within a tick: the first tick at or after the
  // note-on comes before the throw at note-on + N, names the key in strikes_pending and has
  // its damper lifted. Otherwise the hammer strikes a damped string that no frame woke.
  struct FirstTick : bdsm::ControlSink {
    std::int64_t arrival = 0;
    int damper = -1;
    std::int64_t throw_time = -1;  ///< the first throw
    std::int64_t tick = -1;        ///< the first tick at or after the arrival,
    bool pending = false;          ///< whether it names the key as a strike pending,
    double engagement = 1.0;       ///< and the key's damper there
    void on_throw(const bdsm::HammerThrow& t) noexcept {
      if (throw_time < 0) throw_time = t.time;
    }
    void on_tick(const bdsm::ControlFrame& f) noexcept {
      if (tick >= 0 || f.time < arrival) return;
      tick = f.time;
      pending = f.strikes_pending.test(kC4);
      engagement = f.engagement[damper];
    }
  };
  constexpr std::int64_t T0 = 2 * bdsm::kControlPeriod;
  std::vector<int> pre_rolls;
  for (int n = 1; n <= 3 * bdsm::kControlPeriod + 1; ++n) pre_rolls.push_back(n);
  pre_rolls.push_back(bdsm::ControlSpec::kMaxPreRollSamples);
  bdsm::ControlLayer layer;
  int broken = 0;  // (pre-roll, phase) pairs that miss the guarantee
  int first_n = 0;
  FirstTick first;
  for (const int n : pre_rolls) {
    bdsm::ControlSpec s = bdsm::piano_control_spec();
    s.pre_roll_samples = n;
    if (bdsm::invalid_field(s, kFs) != nullptr) {
      INFO("pre_roll_samples " << n << " is rejected");
      CHECK(n < bdsm::kControlPeriod);  // a control period or more is always enough
      CHECK(layer.configure(s, kFs) == bdsm::Status::invalid_argument);
      continue;
    }
    REQUIRE(layer.configure(s, kFs) == bdsm::Status::ok);
    for (int o = 0; o < bdsm::kControlPeriod; ++o) {
      layer.reset();
      FirstTick sink;
      sink.arrival = T0 + o;
      sink.damper = layer.damper_of(kC4);
      bdsm::TimedMidi on = bdsmtest::midi_at(0, 0x90, kC4, 90).msg;
      on.offset = static_cast<std::int32_t>(T0 + o);
      layer.process(&on, 1, static_cast<int>(T0 + o + n + bdsm::kControlPeriod + 1), sink);
      const bool holds = sink.throw_time == T0 + o + n && sink.tick >= 0 && sink.tick < sink.throw_time &&
                         sink.pending && sink.engagement == 0.0;
      if (!holds && broken++ == 0) {
        first_n = n;
        first = sink;
      }
    }
  }
  INFO("first miss: pre_roll_samples " << first_n << ", note-on at " << first.arrival << ", throw at "
                                       << first.throw_time << "; the first tick at or after the note-on, "
                                       << first.tick << ", names the key: " << first.pending
                                       << ", engagement " << first.engagement);
  CHECK(broken == 0);
}

TEST_CASE("with a 32-sample pre-roll the output is the event-time output shifted by one tick",
          "[control][B5][B24]") {
  constexpr std::int64_t kTotal = 48000;
  const std::vector<bdsmtest::TimedEvent> stream = bdsmtest::random_stream(7, kTotal - 64);
  constexpr int kFrames = static_cast<int>(kTotal / bdsm::kControlPeriod) + 1;
  bdsm::ControlSpec s0 = bdsm::piano_control_spec();
  bdsm::ControlSpec s32 = s0;
  s32.pre_roll_samples = 32;
  bdsm::ControlLayer a;
  bdsm::ControlLayer b;
  REQUIRE(a.configure(s0, kFs) == bdsm::Status::ok);
  REQUIRE(b.configure(s32, kFs) == bdsm::Status::ok);
  bdsmtest::Recorder ra(1 << 15, kFrames);
  bdsmtest::Recorder rb(1 << 15, kFrames);
  bdsmtest::run_blocks(a, ra, stream, kTotal, {128});
  bdsmtest::run_blocks(b, rb, stream, kTotal + 32, {128});
  REQUIRE_FALSE(ra.overflow);
  REQUIRE_FALSE(rb.overflow);
  CHECK(b.overflow_count() == 0);
  REQUIRE(ra.n_throws > 100);
  REQUIRE(ra.n_throws == rb.n_throws);
  REQUIRE(ra.n_releases == rb.n_releases);
  REQUIRE(ra.n_sound_offs == rb.n_sound_offs);
  int mismatched = 0;
  for (int i = 0; i < ra.n_throws; ++i) {
    bdsm::HammerThrow t = ra.throws[i];
    t.time += 32;  // arrival stays the note-on's sample
    mismatched += bdsmtest::same(t, rb.throws[i]) ? 0 : 1;
  }
  for (int i = 0; i < ra.n_releases; ++i) {
    bdsm::KeyRelease r = ra.releases[i];
    r.time += 32;
    mismatched += bdsmtest::same(r, rb.releases[i]) ? 0 : 1;
  }
  for (int i = 0; i < ra.n_sound_offs; ++i) mismatched += ra.sound_offs[i] + 32 == rb.sound_offs[i] ? 0 : 1;
  CHECK(mismatched == 0);
  // Frames: b's frame at T + 32 is a's at T, except that keys with a strike pending already
  // have their dampers lifted in b.
  REQUIRE(rb.n_frames == ra.n_frames + 1);
  int frames_with_pending = 0;
  int frame_mismatches = 0;
  for (int i = 0; i < ra.n_frames; ++i) {
    const bdsm::ControlFrame& fa = ra.frames[i];
    const bdsm::ControlFrame& fb = rb.frames[i + 1];
    if (fb.time != fa.time + 32) ++frame_mismatches;
    if (fb.strikes_pending.any()) ++frames_with_pending;
    for (int d = 0; d < fa.num_dampers; ++d) {
      const int key = s0.damper_key[d];
      if (fb.strikes_pending.test(key)) {
        if (fb.engagement[d] != 0.0) ++frame_mismatches;
      } else if (fb.engagement[d] != fa.engagement[d]) {
        ++frame_mismatches;
      }
    }
    if (!(fb.keys_down == fa.keys_down) || !(fb.sostenuto_held == fa.sostenuto_held)) ++frame_mismatches;
    if (fb.sostenuto_on != fa.sostenuto_on || fb.una_corda_on != fa.una_corda_on) ++frame_mismatches;
    for (int p = 0; p < fa.num_pedals; ++p)
      if (fb.pedal_position[p] != fa.pedal_position[p] || fb.pedal_lift[p] != fa.pedal_lift[p])
        ++frame_mismatches;
  }
  CHECK(frames_with_pending > 50);
  CHECK(frame_mismatches == 0);
}

TEST_CASE("a pre-roll overflow applies the queued events early, in order, and counts it", "[control][B5]") {
  bdsm::ControlSpec s = bdsm::piano_control_spec();
  s.pre_roll_samples = bdsm::ControlSpec::kMaxPreRollSamples;
  Rig r(s);
  constexpr int kNotes = 300;
  for (int i = 0; i < kNotes; ++i) r.on(i, 21 + i % 88, 1 + i % 127);
  r.run_to(kNotes + bdsm::ControlSpec::kMaxPreRollSamples + 64);
  CHECK(r.layer->overflow_count() == 1);
  REQUIRE(r.rec->n_throws == kNotes);
  for (int i = 0; i < kNotes; ++i) {
    const bdsm::HammerThrow& t = r.rec->throws[i];
    INFO("note " << i);
    CHECK(t.key == 21 + i % 88);
    CHECK(t.arrival == i);
    // The first kMaxPendingEvents were flushed when the next one arrived.
    CHECK(t.time == (i < bdsm::ControlLayer::kMaxPendingEvents ? bdsm::ControlLayer::kMaxPendingEvents
                                                               : i + bdsm::ControlSpec::kMaxPreRollSamples));
  }
  CHECK_FALSE(r.layer->frame().strikes_pending.any());
}

TEST_CASE("timing: ticks on the absolute count, events at their sample, clamped offsets, empty blocks",
          "[control][B24]") {
  SECTION("a tick reflects an event at its own sample, not one a sample later") {
    Rig r;
    r.on(320, kC4, 80);
    r.on(321, 64, 80);
    const bdsm::ControlFrame& f = r.frame_at(320);
    CHECK(f.engagement[r.layer->damper_of(kC4)] == 0.0);
    CHECK(f.engagement[r.layer->damper_of(64)] == 1.0);
    CHECK(r.engagement(352, 64) == 0.0);
  }
  SECTION("a block ending on a tick leaves it to the next block, after that block's first events") {
    bdsm::ControlLayer layer;
    REQUIRE(layer.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
    bdsmtest::Recorder rec(1024, 16);
    layer.process(nullptr, 0, 32, rec);
    CHECK(rec.n_frames == 1);
    const bdsmtest::TimedEvent on = bdsmtest::midi_at(0, 0x90, kC4, 80);
    rec.block_start = 32;
    layer.process(&on.msg, 1, 32, rec);
    REQUIRE(rec.n_frames == 2);
    CHECK(rec.frames[1].time == 32);
    CHECK(rec.frames[1].engagement[39] == 0.0);
    CHECK(rec.throws[0].time == 32);
    CHECK_FALSE(rec.render_gap);
    CHECK(rec.rendered_to == 64);
  }
  SECTION("offsets outside the block are clamped; an out-of-order event takes its predecessor's sample") {
    bdsm::ControlLayer layer;
    REQUIRE(layer.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
    bdsmtest::Recorder rec(1024);
    bdsm::TimedMidi ev[3];
    for (bdsm::TimedMidi& m : ev) {
      m.size = 3;
      m.bytes[0] = 0x90;
      m.bytes[2] = 80;
    }
    ev[0].offset = -5;
    ev[0].bytes[1] = 40;
    ev[1].offset = 50;
    ev[1].bytes[1] = 41;
    ev[2].offset = 10;  // earlier than its predecessor
    ev[2].bytes[1] = 42;
    layer.process(ev, 3, 128, rec);
    ev[0].offset = 500;
    ev[0].bytes[1] = 43;
    rec.block_start = 128;
    layer.process(ev, 1, 128, rec);
    REQUIRE(rec.n_throws == 4);
    CHECK(rec.throws[0].time == 0);
    CHECK(rec.throws[1].time == 50);
    CHECK(rec.throws[2].time == 50);
    CHECK(rec.throws[3].time == 128 + 127);
    CHECK_FALSE(rec.render_gap);
    CHECK(rec.rendered_to == 256);
  }
  SECTION("an empty block applies its events at now() and renders nothing; ticks are not skipped") {
    bdsm::ControlLayer layer;
    REQUIRE(layer.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
    bdsmtest::Recorder rec(1024);
    layer.process(nullptr, 0, 40, rec);
    const bdsmtest::TimedEvent on = bdsmtest::midi_at(0, 0x90, kC4, 80);
    bdsm::TimedMidi m = on.msg;
    m.offset = 7;
    layer.process(&m, 1, 0, rec);
    CHECK(rec.n_throws == 1);
    CHECK(rec.throws[0].time == 40);
    CHECK(rec.render_calls == 2);  // [0, 32) and [32, 40) before; nothing now
    CHECK(layer.now() == 40);
    rec.block_start = 40;
    layer.process(nullptr, 0, 100, rec);
    CHECK(rec.n_frames == 5);  // 0, 32, 64, 96, 128
    for (int i = 0; i < rec.n_frames; ++i) CHECK(rec.frame_time[i] == 32 * i);
    CHECK_FALSE(rec.render_gap);
  }
  SECTION("an unconfigured layer only renders") {
    bdsm::ControlLayer layer;
    bdsmtest::Recorder rec(16);
    const bdsmtest::TimedEvent on = bdsmtest::midi_at(0, 0x90, kC4, 80);
    layer.process(&on.msg, 1, 64, rec);
    CHECK(rec.render_calls == 1);
    CHECK(rec.n_throws == 0);
    CHECK(rec.n_frames == 0);
    CHECK(layer.now() == 64);
    CHECK(layer.damper_of(kC4) == -1);
    CHECK(layer.engagement_now(0) == 1.0);
  }
}

TEST_CASE("configure validates the map and keeps the previous one on failure", "[control][map]") {
  struct Row {
    const char* field;
    std::function<void(bdsm::ControlSpec&)> change;
  };
  const Row rows[] = {
      {"note_range",
       [](bdsm::ControlSpec& s) {
         s.lowest_note = 60;
         s.highest_note = 59;
       }},
      {"note_range", [](bdsm::ControlSpec& s) { s.highest_note = 128; }},
      {"note_range", [](bdsm::ControlSpec& s) { s.lowest_note = -1; }},
      {"num_dampers", [](bdsm::ControlSpec& s) { s.num_dampers = 129; }},
      {"num_dampers", [](bdsm::ControlSpec& s) { s.num_dampers = -1; }},
      {"damper_key", [](bdsm::ControlSpec& s) { s.damper_key[5] = s.damper_key[4]; }},
      {"damper_key", [](bdsm::ControlSpec& s) { s.damper_key[0] = 20; }},
      {"damper_key", [](bdsm::ControlSpec& s) { s.damper_key[0] = -2; }},
      {"num_pedals", [](bdsm::ControlSpec& s) { s.num_pedals = 9; }},
      {"pedals.controller", [](bdsm::ControlSpec& s) { s.pedals[0].controller = 88; }},
      {"pedals.controller", [](bdsm::ControlSpec& s) { s.pedals[0].controller = 121; }},
      {"pedals.controller", [](bdsm::ControlSpec& s) { s.pedals[0].controller = 200; }},
      {"pedals.on_value", [](bdsm::ControlSpec& s) { s.pedals[1].on_value = 128; }},
      {"pedals.curve", [](bdsm::ControlSpec& s) { s.pedals[0].curve.width = -0.1; }},
      {"pedals.curve", [](bdsm::ControlSpec& s) { s.pedals[0].curve.bite = std::nan(""); }},
      {"pedals.smoothing_s", [](bdsm::ControlSpec& s) { s.pedals[0].smoothing_s = -0.001; }},
      {"pedals.smoothing_s", [](bdsm::ControlSpec& s) { s.pedals[0].smoothing_s = 2.0; }},
      {"pedals.role", [](bdsm::ControlSpec& s) { s.pedals[2].role = bdsm::PedalRole::sostenuto; }},
      {"pedals.role", [](bdsm::ControlSpec& s) { s.pedals[1].role = bdsm::PedalRole::shift; }},
      {"pedals.role", [](bdsm::ControlSpec& s) { s.pedals[1].role = static_cast<bdsm::PedalRole>(9); }},
      {"pre_roll_samples", [](bdsm::ControlSpec& s) { s.pre_roll_samples = -1; }},
      {"pre_roll_samples", [](bdsm::ControlSpec& s) { s.pre_roll_samples = 1; }},  // shorter than a tick
      {"pre_roll_samples", [](bdsm::ControlSpec& s) { s.pre_roll_samples = bdsm::kControlPeriod - 1; }},
      {"pre_roll_samples",
       [](bdsm::ControlSpec& s) { s.pre_roll_samples = bdsm::ControlSpec::kMaxPreRollSamples + 1; }},
      {"params.touch", [](bdsm::ControlSpec& s) { s.params.touch.gamma = 0.0; }},
      {"params.touch", [](bdsm::ControlSpec& s) { s.params.touch.v_max_mps = 101.0; }},
      {"params.release", [](bdsm::ControlSpec& s) { s.params.release.fast_s = 0.0; }},
      {"params.sostenuto_mode",
       [](bdsm::ControlSpec& s) { s.params.sostenuto_mode = static_cast<bdsm::SostenutoMode>(5); }},
      {"params.sostenuto_catch_lift", [](bdsm::ControlSpec& s) { s.params.sostenuto_catch_lift = 1.5; }},
      {"params.sostenuto_catch_lift", [](bdsm::ControlSpec& s) { s.params.sostenuto_catch_lift = 0.0; }},
      {"params.sostenuto_release_velocity14",
       [](bdsm::ControlSpec& s) { s.params.sostenuto_release_velocity14 = 16384; }},
      {"params.notes_off_release_velocity14",
       [](bdsm::ControlSpec& s) { s.params.notes_off_release_velocity14 = 20000; }},
  };
  bdsm::ControlLayer layer;
  REQUIRE(layer.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
  for (const Row& row : rows) {
    bdsm::ControlSpec s = bdsm::piano_control_spec();
    row.change(s);
    const char* got = bdsm::invalid_field(s, kFs);
    INFO("expected " << row.field);
    REQUIRE(got != nullptr);
    CHECK(std::string(got) == row.field);
    CHECK(layer.configure(s, kFs) == bdsm::Status::invalid_argument);
  }
  for (double fs : {0.0, -48000.0, std::nan(""), 2.0e7}) {
    CHECK(std::string(bdsm::invalid_field(bdsm::piano_control_spec(), fs)) == "fs");
    CHECK(layer.configure(bdsm::piano_control_spec(), fs) == bdsm::Status::invalid_argument);
  }
  // The previous configuration is untouched and still plays.
  CHECK(layer.spec().num_dampers == 69);
  CHECK(layer.fs() == kFs);
  bdsmtest::Recorder rec(64);
  const bdsmtest::TimedEvent on = bdsmtest::midi_at(0, 0x90, kC4, 80);
  layer.process(&on.msg, 1, 64, rec);
  CHECK(rec.n_throws == 1);
  // A key may have no damper and a damper no key (-1): valid.
  bdsm::ControlSpec s = bdsm::piano_control_spec();
  s.damper_key[3] = -1;
  CHECK(bdsm::invalid_field(s, kFs) == nullptr);
  // An extended keyboard: 97 keys from C0.
  CHECK(bdsm::invalid_field(bdsm::piano_control_spec(12, 108, 89), kFs) == nullptr);
  CHECK(bdsm::piano_control_spec(12, 108, 89).num_dampers == 78);
}

TEST_CASE("Tier-B setters: touch, ramps and sostenuto params; pedal curve and smoothing",
          "[control][params]") {
  SECTION("set_params takes effect at the next throw; an invalid set changes nothing") {
    Rig r;
    bdsm::ControlParams p = r.layer->params();
    p.touch.gamma = 2.0;
    CHECK(r.layer->set_params(p));
    r.on(0, kC4, 64);
    r.run_to(1);
    REQUIRE(r.rec->n_throws == 1);
    CHECK(r.rec->throws[0].speed_mps == bdsm::TouchCurve{0.5, 6.0, 2.0}.speed_mps(bdsm::velocity14(64)));
    bdsm::ControlParams bad = p;
    bad.release.slow_s = -1.0;
    CHECK_FALSE(r.layer->set_params(bad));
    CHECK(r.layer->params().release.slow_s == 0.100);
    CHECK(r.layer->params().touch.gamma == 2.0);
  }
  SECTION("set_pedal_curve keeps the position continuous and glides with the new time constant") {
    Rig r;
    r.cc(0, 64, 127);
    r.run_to(200);
    const double before = r.layer->pedal_position(0);
    CHECK(r.layer->set_pedal_curve(0, bdsm::LiftCurve{0.4, 0.1}, 0.020));
    CHECK(r.layer->pedal_position(0) == before);
    const bdsm::ControlFrame& f = r.frame_at(320);
    const double expect = 1.0 + (before - 1.0) * std::exp(-120.0 / (0.020 * kFs));
    CHECK(std::fabs(f.pedal_position[0] - expect) <= 1e-15);
    CHECK(f.pedal_lift[0] == bdsm::LiftCurve{0.4, 0.1}.lift(f.pedal_position[0]));
    CHECK_FALSE(r.layer->set_pedal_curve(1, bdsm::LiftCurve{}, 0.01));  // the sostenuto
    CHECK_FALSE(r.layer->set_pedal_curve(3, bdsm::LiftCurve{}, 0.01));
    CHECK_FALSE(r.layer->set_pedal_curve(-1, bdsm::LiftCurve{}, 0.01));
    CHECK_FALSE(r.layer->set_pedal_curve(0, bdsm::LiftCurve{0.5, -1.0}, 0.01));
    CHECK_FALSE(r.layer->set_pedal_curve(0, bdsm::LiftCurve{}, 1.5));
    CHECK(r.layer->spec().pedals[0].smoothing_s == 0.020);
  }
  SECTION("sostenuto release velocity and the CC123 release velocity are parameters") {
    bdsm::ControlSpec s = crisp_piano();
    s.params.sostenuto_release_velocity14 = bdsm::velocity14(127);
    s.params.notes_off_release_velocity14 = bdsm::velocity14(0);
    Rig r(s);
    r.on(0, kC4, 80);
    r.cc(10, 66, 127);
    r.off(20, kC4);     // its own ramp ends long before the sostenuto lets go
    r.cc(6400, 66, 0);  // a 30 ms ramp: down 1440 samples later
    CHECK(r.engagement(6400 + 1408, kC4) < 1.0);
    CHECK(r.engagement(6400 + 1440, kC4) == 1.0);
    r.on(8000, kC3, 80);
    r.cc(8100, 123, 0);
    r.run_to(8101);
    REQUIRE(r.rec->n_releases == 2);
    CHECK(r.rec->releases[1].velocity14 == 0);
    CHECK(r.rec->releases[1].ramp_s == 0.100);
  }
}

TEST_CASE("the map is data: two lift pedals on disjoint dampers, a pedal-only damper, a partial sostenuto",
          "[control][map][B15]") {
  bdsm::ControlSpec s;
  s.lowest_note = 0;
  s.highest_note = 127;
  s.num_dampers = 4;
  s.damper_key[0] = 40;
  s.damper_key[1] = 41;
  s.damper_key[2] = -1;  // lifted by a pedal only
  s.damper_key[3] = 43;
  s.num_pedals = 3;
  s.pedals[0].controller = 64;  // a switch: width 0
  s.pedals[0].curve = bdsm::LiftCurve{0.5, 0.0};
  s.pedals[0].smoothing_s = 0.0;
  s.pedals[0].dampers = bdsm::Bits128::range(0, 1);
  s.pedals[1].controller = 4;  // a foot controller with the default half-pedal curve
  s.pedals[1].smoothing_s = 0.0;
  s.pedals[1].dampers = bdsm::Bits128::range(2, 3);
  s.pedals[2].controller = 69;
  s.pedals[2].role = bdsm::PedalRole::sostenuto;
  s.pedals[2].dampers = bdsm::Bits128{};
  s.pedals[2].dampers.set(0);
  s.pedals[2].dampers.set(3);
  Rig r(s);
  REQUIRE(r.status == bdsm::Status::ok);
  r.cc(0, 64, 127);
  {
    const bdsm::ControlFrame& f = r.frame_at(0);
    CHECK(f.engagement[0] == 0.0);
    CHECK(f.engagement[1] == 0.0);
    CHECK(f.engagement[2] == 1.0);
    CHECK(f.engagement[3] == 1.0);
  }
  r.cc(32, 64, 0);
  r.cc(32, 4, 64);
  {
    const bdsm::ControlFrame& f = r.frame_at(32);
    const double lift = bdsm::LiftCurve{}.lift(64 / 127.0);
    CHECK(f.engagement[0] == 1.0);
    CHECK(f.engagement[2] == 1.0 - lift);
    CHECK(f.engagement[3] == 1.0 - lift);
  }
  r.cc(64, 4, 0);
  r.on(64, 40, 80);
  r.on(64, 41, 80);
  r.on(64, 43, 80);
  r.cc(96, 69, 127);  // catches 40 and 43; 41 is not in its set
  r.off(128, 40);
  r.off(128, 41);
  r.off(128, 43);
  const bdsm::ControlFrame& f = r.frame_at(128 + 6400);
  CHECK(f.sostenuto_held.test(0));
  CHECK(f.sostenuto_held.test(3));
  CHECK_FALSE(f.sostenuto_held.test(1));
  CHECK(f.engagement[0] == 0.0);
  CHECK(f.engagement[1] == 1.0);
  CHECK(f.engagement[2] == 1.0);
  CHECK(f.engagement[3] == 0.0);
  CHECK(r.rec->throws[0].damper == 0);
  CHECK(r.layer->damper_of(42) == -1);
}

TEST_CASE("block-size invariance: blocks of 1, 7, 32, 128, 1024 and random splits are bit-identical",
          "[control][B24]") {
  constexpr std::int64_t kTotal = 2 * 48000;
  const std::vector<bdsmtest::TimedEvent> stream = bdsmtest::random_stream(2026, kTotal - 100);
  REQUIRE(stream.size() > 2000);
  std::vector<int> random_a;
  std::vector<int> random_b;
  std::uint32_t lcg = 12345;
  for (int i = 0; i < 997; ++i) {
    lcg = lcg * 1664525U + 1013904223U;
    random_a.push_back(1 + static_cast<int>((lcg >> 8) % 700));
    random_b.push_back(static_cast<int>((lcg >> 12) % 70));  // includes empty blocks
  }
  const std::vector<std::vector<int>> splits = {{1},    {7},      {32},     {128},
                                                {1024}, random_a, random_b, {31, 33, 1, 0, 64}};
  struct Variant {
    const char* name;
    bdsm::ControlSpec spec;
  };
  std::vector<Variant> variants = {{"piano", bdsm::piano_control_spec()}};
  variants.push_back({"keys-down sostenuto", bdsm::piano_control_spec()});
  variants.back().spec.params.sostenuto_mode = bdsm::SostenutoMode::keys_down;
  variants.push_back({"pre-roll 32", bdsm::piano_control_spec()});
  variants.back().spec.pre_roll_samples = 32;
  variants.push_back({"pre-roll 45, unsmoothed sustain", bdsm::piano_control_spec()});
  variants.back().spec.pre_roll_samples = 45;
  variants.back().spec.pedals[0].smoothing_s = 0.0;
  for (const Variant& v : variants) {
    bdsm::ControlLayer ref_layer;
    REQUIRE(ref_layer.configure(v.spec, kFs) == bdsm::Status::ok);
    bdsmtest::Recorder ref(1 << 14);
    bdsmtest::run_blocks(ref_layer, ref, stream, kTotal, {128});
    REQUIRE_FALSE(ref.overflow);
    REQUIRE(ref.n_throws > 300);
    REQUIRE(ref.n_releases > 300);
    REQUIRE(ref.n_sound_offs > 5);
    REQUIRE(ref.n_frames == kTotal / bdsm::kControlPeriod);
    int split_index = 0;
    for (const std::vector<int>& split : splits) {
      bdsm::ControlLayer layer;
      REQUIRE(layer.configure(v.spec, kFs) == bdsm::Status::ok);
      bdsmtest::Recorder rec(1 << 14);
      bdsmtest::run_blocks(layer, rec, stream, kTotal, split);
      INFO(v.name << ", split " << split_index++);
      CHECK_FALSE(rec.overflow);
      CHECK_FALSE(rec.render_gap);
      CHECK(rec.rendered_to == kTotal);
      REQUIRE(rec.n_throws == ref.n_throws);
      REQUIRE(rec.n_releases == ref.n_releases);
      REQUIRE(rec.n_sound_offs == ref.n_sound_offs);
      REQUIRE(rec.n_frames == ref.n_frames);
      int mismatched = 0;
      for (int i = 0; i < ref.n_throws; ++i)
        mismatched += bdsmtest::same(rec.throws[i], ref.throws[i]) ? 0 : 1;
      for (int i = 0; i < ref.n_releases; ++i)
        mismatched += bdsmtest::same(rec.releases[i], ref.releases[i]) ? 0 : 1;
      for (int i = 0; i < ref.n_sound_offs; ++i) mismatched += rec.sound_offs[i] == ref.sound_offs[i] ? 0 : 1;
      for (int i = 0; i < ref.n_frames; ++i) {
        mismatched += rec.frame_time[i] == ref.frame_time[i] ? 0 : 1;
        mismatched += rec.frame_hash[i] == ref.frame_hash[i] ? 0 : 1;
      }
      CHECK(mismatched == 0);
    }
  }
}
