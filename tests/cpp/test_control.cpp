// Control layer (core/include/bdsm/control): MIDI 1.0 decoding, the touch curve with the CC88
// prefix, release ramps and the half-pedal curve. M3 spec map I2: B4, B11, B12, B25.
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/control/midi.hpp"

namespace {

using bdsm::MidiEventKind;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

bdsm::MidiEvent decode(bdsm::MidiDecoder& dec, const std::vector<int>& bytes) {
  std::vector<std::uint8_t> b;
  for (int x : bytes) b.push_back(static_cast<std::uint8_t>(x));
  return dec.decode(b.empty() ? nullptr : b.data(), static_cast<int>(b.size()));
}

std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }

}  // namespace

TEST_CASE("the decoder maps MIDI 1.0 messages to key, control and mode events", "[control][midi]") {
  struct Row {
    std::vector<int> bytes;
    MidiEventKind kind;
    int number;
    int value;
    int velocity14;
  };
  const Row rows[] = {
      {{0x90, 60, 100}, MidiEventKind::key_down, 60, 0, 100 << 7},
      {{0x9F, 60, 1}, MidiEventKind::key_down, 60, 0, 1 << 7},  // channel 16: omni
      {{0x90, 21, 127}, MidiEventKind::key_down, 21, 0, 127 << 7},
      {{0x90, 108, 64}, MidiEventKind::key_down, 108, 0, 64 << 7},
      {{0x80, 60, 0}, MidiEventKind::key_up, 60, 0, 0},
      {{0x80, 60, 127}, MidiEventKind::key_up, 60, 0, 127 << 7},
      {{0x8A, 60, 33}, MidiEventKind::key_up, 60, 0, 33 << 7},
      {{0x90, 60, 0}, MidiEventKind::key_up, 60, 0, 64 << 7},  // velocity 0: release velocity 64
      {{0x90, 20, 100}, MidiEventKind::none, 0, 0, 0},         // below A0
      {{0x90, 109, 100}, MidiEventKind::none, 0, 0, 0},        // above C8
      {{0x80, 0, 64}, MidiEventKind::none, 0, 0, 0},
      {{0x90, 127, 64}, MidiEventKind::none, 0, 0, 0},
      {{0xB0, 64, 127}, MidiEventKind::control, 64, 127, 0},
      {{0xB3, 66, 0}, MidiEventKind::control, 66, 0, 0},
      {{0xB0, 67, 64}, MidiEventKind::control, 67, 64, 0},
      {{0xB0, 1, 10}, MidiEventKind::control, 1, 10, 0},  // unmapped: the pedal map ignores it
      {{0xB0, 88, 5}, MidiEventKind::none, 0, 0, 0},      // a prefix alone does nothing yet
      {{0xB0, 120, 0}, MidiEventKind::all_sound_off, 120, 0, 0},
      {{0xB0, 121, 0}, MidiEventKind::reset_controllers, 121, 0, 0},
      {{0xB0, 122, 0}, MidiEventKind::none, 0, 0, 0},  // local control
      {{0xB0, 123, 0}, MidiEventKind::all_notes_off, 123, 0, 0},
      {{0xB0, 124, 0}, MidiEventKind::all_notes_off, 124, 0, 0},  // mode messages: all notes off
      {{0xB0, 125, 0}, MidiEventKind::all_notes_off, 125, 0, 0},
      {{0xB0, 126, 1}, MidiEventKind::all_notes_off, 126, 1, 0},
      {{0xB0, 127, 0}, MidiEventKind::all_notes_off, 127, 0, 0},
      // Ignored and malformed.
      {{0xA0, 60, 10}, MidiEventKind::none, 0, 0, 0},  // poly pressure
      {{0xC0, 5}, MidiEventKind::none, 0, 0, 0},       // program change
      {{0xD0, 40}, MidiEventKind::none, 0, 0, 0},      // channel pressure
      {{0xE0, 0, 64}, MidiEventKind::none, 0, 0, 0},   // pitch bend
      {{0xF0, 1, 2}, MidiEventKind::none, 0, 0, 0},    // SysEx
      {{0xF8}, MidiEventKind::none, 0, 0, 0},          // clock
      {{0xFF}, MidiEventKind::none, 0, 0, 0},          // reset
      {{0x90, 60}, MidiEventKind::none, 0, 0, 0},      // short
      {{0x90}, MidiEventKind::none, 0, 0, 0},
      {{}, MidiEventKind::none, 0, 0, 0},
      {{60, 100}, MidiEventKind::none, 0, 0, 0},          // running status is not expanded here
      {{0x90, 0x80, 100}, MidiEventKind::none, 0, 0, 0},  // a status byte as data
      {{0x90, 60, 0x90}, MidiEventKind::none, 0, 0, 0},
      {{0xB0, 64, 0xFF}, MidiEventKind::none, 0, 0, 0},
  };
  int row = 0;
  for (const Row& r : rows) {
    bdsm::MidiDecoder dec;
    const bdsm::MidiEvent e = decode(dec, r.bytes);
    INFO("row " << row++);
    CHECK(e.kind == r.kind);
    if (r.kind != MidiEventKind::none) {
      CHECK(e.number == r.number);
      CHECK(e.value == r.value);
      CHECK(e.velocity14 == r.velocity14);
    }
  }
  bdsm::MidiDecoder dec;
  CHECK(dec.decode(nullptr, 3).kind == MidiEventKind::none);
  const std::uint8_t on[3] = {0x95, 60, 100};
  CHECK(dec.decode(on, 0).kind == MidiEventKind::none);
  CHECK(dec.decode(on, -1).kind == MidiEventKind::none);
  CHECK(dec.decode(on, 3).channel == 5);
}

TEST_CASE("CC88 is the low seven bits of the next note message on its channel (CA-031)",
          "[control][midi][B4]") {
  bdsm::MidiDecoder dec;
  SECTION("the next note-on takes it, then it returns to 0") {
    CHECK(decode(dec, {0xB0, 88, 0x20}).kind == MidiEventKind::none);
    CHECK(dec.pending_prefix(0) == 0x20);
    CHECK(decode(dec, {0x90, 60, 100}).velocity14 == ((100 << 7) | 0x20));
    CHECK(dec.pending_prefix(0) == 0);
    CHECK(decode(dec, {0x90, 60, 100}).velocity14 == (100 << 7));
  }
  SECTION("each channel has its own prefix") {
    (void)decode(dec, {0xB0, 88, 0x20});
    (void)decode(dec, {0xB1, 88, 0x10});
    CHECK(decode(dec, {0x91, 60, 100}).velocity14 == ((100 << 7) | 0x10));
    CHECK(decode(dec, {0x90, 60, 100}).velocity14 == ((100 << 7) | 0x20));
  }
  SECTION("other messages may come in between, and the latest prefix wins") {
    (void)decode(dec, {0xB0, 88, 0x20});
    (void)decode(dec, {0xB0, 64, 127});
    (void)decode(dec, {0xA0, 60, 10});
    (void)decode(dec, {0xE0, 0, 64});
    (void)decode(dec, {0xB0, 88, 0x30});
    CHECK(decode(dec, {0x90, 60, 100}).velocity14 == ((100 << 7) | 0x30));
  }
  SECTION("a note-off takes it as release velocity") {
    (void)decode(dec, {0xB0, 88, 0x20});
    const bdsm::MidiEvent e = decode(dec, {0x80, 60, 16});
    CHECK(e.kind == MidiEventKind::key_up);
    CHECK(e.velocity14 == ((16 << 7) | 0x20));
    CHECK(dec.pending_prefix(0) == 0);
  }
  SECTION("a note-on with velocity 0 is a note-off the prefix does not touch, and consumes it") {
    (void)decode(dec, {0xB0, 88, 0x20});
    const bdsm::MidiEvent e = decode(dec, {0x90, 60, 0});
    CHECK(e.kind == MidiEventKind::key_up);
    CHECK(e.velocity14 == bdsm::MidiDecoder::kDefaultReleaseVelocity14);
    CHECK(dec.pending_prefix(0) == 0);
  }
  SECTION("a note outside the keyboard consumes it too") {
    (void)decode(dec, {0xB0, 88, 0x20});
    CHECK(decode(dec, {0x90, 10, 100}).kind == MidiEventKind::none);
    CHECK(dec.pending_prefix(0) == 0);
    CHECK(decode(dec, {0x90, 60, 100}).velocity14 == (100 << 7));
  }
  SECTION("CC121 and reset() clear it") {
    (void)decode(dec, {0xB0, 88, 0x20});
    CHECK(decode(dec, {0xB0, 121, 0}).kind == MidiEventKind::reset_controllers);
    CHECK(dec.pending_prefix(0) == 0);
    (void)decode(dec, {0xB2, 88, 0x21});
    dec.reset();
    CHECK(dec.pending_prefix(2) == 0);
  }
  SECTION("the largest 14-bit velocity") {
    (void)decode(dec, {0xB0, 88, 127});
    CHECK(decode(dec, {0x90, 108, 127}).velocity14 == bdsm::kVelocity14Max);
  }
}

TEST_CASE("the key range and channel mask are data", "[control][midi][B25]") {
  bdsm::MidiDecoder dec;
  REQUIRE(dec.configure(12, 108, 0x0001));  // a 97-key range on channel 1 only
  CHECK(decode(dec, {0x90, 12, 100}).kind == MidiEventKind::key_down);
  CHECK(decode(dec, {0x90, 11, 100}).kind == MidiEventKind::none);
  CHECK(decode(dec, {0x91, 60, 100}).kind == MidiEventKind::none);
  CHECK(decode(dec, {0xB1, 88, 0x20}).kind == MidiEventKind::none);  // an ignored channel keeps no prefix
  CHECK(dec.pending_prefix(1) == 0);
  CHECK(decode(dec, {0xB1, 64, 127}).kind == MidiEventKind::none);
  CHECK(decode(dec, {0xB0, 64, 127}).kind == MidiEventKind::control);
  // Invalid ranges are refused and change nothing.
  CHECK_FALSE(dec.configure(60, 59, 0xFFFF));
  CHECK_FALSE(dec.configure(-1, 100, 0xFFFF));
  CHECK_FALSE(dec.configure(0, 128, 0xFFFF));
  CHECK(dec.lowest_note() == 12);
  CHECK(dec.highest_note() == 108);
  CHECK(dec.channel_mask() == 0x0001);
  CHECK(dec.pending_prefix(-1) == 0);
  CHECK(dec.pending_prefix(16) == 0);
}

TEST_CASE("with no CC88 and gamma 1 the touch curve is speed_for_velocity bit for bit",
          "[control][touch][B4]") {
  STATIC_REQUIRE(bdsm::TouchCurve::kMaxSpeedMps == bdsm::HammerSpec::kMaxSpeedMps);
  // The defaults agree.
  CHECK(bdsm::TouchCurve{}.v_min_mps == bdsm::HammerSpec{}.v_min_mps);
  CHECK(bdsm::TouchCurve{}.v_max_mps == bdsm::HammerSpec{}.v_max_mps);
  for (int vel = 0; vel <= 127; ++vel)
    CHECK(bits(bdsm::velocity_fraction(bdsm::velocity14(vel))) == bits(vel / 127.0));
  // Rising and falling curves, from 0.1 to 100 m/s, as the string-key test sweeps them.
  long compared = 0;
  long mismatched = 0;
  std::vector<std::pair<double, double>> ranges = {{0.5, 6.0}, {0.3, 100.0}, {6.0, 0.5}};
  for (double v_max : {bdsm::HammerSpec::kMaxSpeedMps, 6.0, 0.5})
    for (int i = 1; i < 1000; ++i) ranges.emplace_back(i / 10.0, v_max);
  for (const auto& [v_min, v_max] : ranges) {
    bdsm::HammerSpec h;
    h.v_min_mps = v_min;
    h.v_max_mps = v_max;
    const bdsm::TouchCurve c{v_min, v_max, 1.0};
    REQUIRE(c.valid());
    for (int vel = 0; vel <= 127; ++vel) {
      ++compared;
      if (bits(c.speed_mps(bdsm::velocity14(vel))) != bits(h.speed_for_velocity(vel))) ++mismatched;
    }
  }
  CHECK(compared == 128L * 3000L);
  CHECK(mismatched == 0);
}

TEST_CASE("touch curve table over CC88 and gamma; exact endpoints; monotone", "[control][touch][B4]") {
  const bdsm::TouchCurve base{0.5, 6.0, 1.0};
  for (double gamma : {0.5, 1.0, 2.0}) {
    bdsm::TouchCurve c = base;
    c.gamma = gamma;
    REQUIRE(c.valid());
    for (int prefix : {0, 64, 127}) {
      for (int vel : {1, 32, 64, 100, 126, 127}) {
        const long double u = std::fmin(1.0L, (128.0L * vel + prefix) / (127.0L * 128.0L));
        const long double up = std::pow(u, static_cast<long double>(gamma));
        const long double v = 0.5L * std::pow(12.0L, up);
        const double got = c.speed_mps(bdsm::velocity14(vel, prefix));
        INFO("gamma " << gamma << ", velocity " << vel << ", prefix " << prefix);
        CHECK(std::fabs(got - static_cast<double>(v)) <= 1e-13 * static_cast<double>(v));
        CHECK(std::fabs(c.touch(bdsm::velocity14(vel, prefix)) - static_cast<double>(up)) <= 1e-15);
      }
      // 127 with any prefix saturates at exactly v_max (B4).
      CHECK(c.speed_mps(bdsm::velocity14(127, prefix)) == 6.0);
    }
    CHECK(c.speed_mps(0) == 0.5);
    // Non-decreasing over all 16384 values, strictly between the 7-bit steps.
    double prev = 0.0;
    int decreasing = 0;
    for (int v14 = 0; v14 <= bdsm::kVelocity14Max; ++v14) {
      const double s = c.speed_mps(static_cast<std::uint16_t>(v14));
      if (s < prev) ++decreasing;
      prev = s;
    }
    CHECK(decreasing == 0);
    for (int vel = 1; vel < 126; ++vel) {
      const double mid = c.speed_mps(bdsm::velocity14(vel, 64));
      CHECK(mid > c.speed_mps(bdsm::velocity14(vel)));
      CHECK(mid < c.speed_mps(bdsm::velocity14(vel + 1)));
    }
  }
  // gamma > 1 is softer in the middle, gamma < 1 harder, with the same endpoints.
  const bdsm::TouchCurve soft{0.5, 6.0, 2.0};
  const bdsm::TouchCurve hard{0.5, 6.0, 0.5};
  CHECK(soft.speed_mps(bdsm::velocity14(64)) < base.speed_mps(bdsm::velocity14(64)));
  CHECK(hard.speed_mps(bdsm::velocity14(64)) > base.speed_mps(bdsm::velocity14(64)));
  // Validation.
  for (const bdsm::TouchCurve& bad :
       {bdsm::TouchCurve{0.0, 6.0, 1.0}, bdsm::TouchCurve{0.5, 100.5, 1.0}, bdsm::TouchCurve{kNaN, 6.0, 1.0},
        bdsm::TouchCurve{0.5, 6.0, 0.0}, bdsm::TouchCurve{0.5, 6.0, -1.0}, bdsm::TouchCurve{0.5, 6.0, kInf}})
    CHECK_FALSE(bad.valid());
}

TEST_CASE("release velocity sets the damper fall time: 100 ms at 0, 54.5 ms at 64, 30 ms at 127",
          "[control][release][B11]") {
  const bdsm::ReleaseRamp r;
  CHECK(r.time_s(bdsm::velocity14(0)) == 0.100);
  CHECK(r.time_s(bdsm::velocity14(127)) == 0.030);
  CHECK(r.time_s(bdsm::velocity14(127, 127)) == 0.030);
  const double t64 = r.time_s(bdsm::velocity14(64));
  CHECK(std::fabs(t64 - 0.1 * std::pow(0.3, 64.0 / 127.0)) <= 1e-15);
  CHECK(std::fabs(t64 - 0.0545) < 5e-5);
  double prev = 1.0;
  int increasing = 0;
  for (int v14 = 0; v14 <= bdsm::kVelocity14Max; ++v14) {
    const double t = r.time_s(static_cast<std::uint16_t>(v14));
    if (t > prev) ++increasing;
    prev = t;
  }
  CHECK(increasing == 0);
  CHECK(r.valid());
  CHECK_FALSE(bdsm::ReleaseRamp{0.0, 0.03}.valid());
  CHECK_FALSE(bdsm::ReleaseRamp{0.1, -0.03}.valid());
  CHECK_FALSE(bdsm::ReleaseRamp{0.1, kNaN}.valid());
  CHECK_FALSE(bdsm::ReleaseRamp{61.0, 0.03}.valid());
}

TEST_CASE("half-pedal lift curve: bite and width", "[control][pedal][B12]") {
  const bdsm::LiftCurve c;  // bite 0.5, width 0.25
  struct Row {
    double p, lift;
  };
  for (const Row& r : {Row{0.0, 0.0}, Row{0.375, 0.0}, Row{0.4375, 0.15625}, Row{0.5, 0.5},
                       Row{0.5625, 0.84375}, Row{0.625, 1.0}, Row{1.0, 1.0}}) {
    INFO("p " << r.p);
    CHECK(c.lift(r.p) == r.lift);
  }
  double prev = 0.0;
  for (int v = 0; v <= 127; ++v) {
    const double l = c.lift(v / 127.0);
    CHECK(l >= prev);
    prev = l;
  }
  const bdsm::LiftCurve sw{0.5, 0.0};  // a switch
  CHECK(sw.lift(0.49) == 0.0);
  CHECK(sw.lift(0.5) == 1.0);
  const bdsm::LiftCurve early{0.3, 0.1};  // 0.25 and 0.35 are the edges, up to rounding
  CHECK(early.lift(0.2) == 0.0);
  CHECK(std::fabs(early.lift(0.25)) <= 1e-12);
  CHECK(std::fabs(early.lift(0.3) - 0.5) <= 1e-12);
  CHECK(std::fabs(early.lift(0.35) - 1.0) <= 1e-12);
  CHECK(early.lift(0.4) == 1.0);
  CHECK_FALSE(bdsm::LiftCurve{-0.1, 0.25}.valid());
  CHECK_FALSE(bdsm::LiftCurve{0.5, -0.25}.valid());
  CHECK_FALSE(bdsm::LiftCurve{kNaN, 0.25}.valid());
  CHECK(bdsm::smoothstep(kNaN) == 0.0);
  CHECK(bdsm::smoothstep(-1.0) == 0.0);
  CHECK(bdsm::smoothstep(2.0) == 1.0);
}
