// pm/engine: the parameter tables and the pinned PM Piano table (spec map B26), and the engine
// facade checked through a probe instrument: event timing (B24), parameters by index and ID,
// MIDI intake, the sidechain and output buffers (B28).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "pm/config.hpp"
#include "pm/engine/engine.hpp"
#include "pm/engine/params.hpp"
#include "pm/engine/piano_params.hpp"

namespace {

using pm::engine::ParamKind;
using pm::engine::ParamSpec;
namespace pp = pm::engine::piano::param;

}  // namespace
TEST_CASE("valid_table catches tables that would break host automation", "[engine][B26]") {
  using pm::engine::valid_table;
  static constexpr std::array<std::string_view, 2> two{"A", "B"};
  constexpr ParamSpec ok{.id = "level_db", .name = "Level", .min = -10.0F, .max = 10.0F};
  STATIC_REQUIRE(valid_table(std::array{ok}));
  const auto with = [](ParamSpec p) { return valid_table(std::array{p}); };
  STATIC_REQUIRE_FALSE(valid_table(std::array{ok, ok}));  // duplicate ID
  CHECK_FALSE(with({.id = "Level_db", .name = "Level"}));
  CHECK_FALSE(with({.id = "2nd", .name = "Second"}));
  CHECK_FALSE(with({.id = "level_", .name = "Level"}));
  CHECK_FALSE(with({.id = "level-db", .name = "Level"}));
  CHECK_FALSE(with({.id = "", .name = "Level"}));
  CHECK_FALSE(with({.id = "level", .name = ""}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .min = 1.0F, .max = 1.0F, .def = 1.0F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .min = 0.0F, .max = 1.0F, .def = 2.0F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .max = std::numeric_limits<float>::infinity()}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .max = std::numeric_limits<float>::quiet_NaN()}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .step = -0.1F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .skew_centre = 1.0F}));  // not inside (0, 1)
  CHECK(with({.id = "level", .name = "Level", .skew_centre = 0.2F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .version = -1}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .max = 2.0F}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .def = 0.5F}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .step = 1.0F}));
  CHECK(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .def = 1.0F}));
  CHECK(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice, .choices = two}));
  CHECK_FALSE(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice, .max = 2.0F, .choices = two}));
  CHECK_FALSE(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice}));
  // At most kMaxHostParams exposed, kMaxParams in all.
  static std::array<std::array<char, 8>, pm::engine::kMaxParams + 1> ids{};
  std::vector<ParamSpec> many;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    ids[i] = {'p', static_cast<char>('a' + i / 26 % 26), static_cast<char>('a' + i % 26), '\0'};
    many.push_back({.id = std::string_view(ids[i].data(), 3), .name = "P"});
  }
  const auto exposed_first = [&](std::size_t n, std::size_t exposed) {
    std::vector<ParamSpec> t(many.begin(), many.begin() + static_cast<std::ptrdiff_t>(n));
    for (std::size_t i = exposed; i < n; ++i) t[i].version = 0;
    return valid_table(t);
  };
  CHECK(exposed_first(pm::engine::kMaxHostParams, pm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(pm::engine::kMaxHostParams + 1, pm::engine::kMaxHostParams + 1));
  CHECK(exposed_first(pm::engine::kMaxParams, pm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(pm::engine::kMaxParams + 1, pm::engine::kMaxHostParams));
}

TEST_CASE("B26 the PM Piano parameter table is pinned", "[engine][B26]") {
  // Host automation and saved projects refer to these IDs and store normalized values, which
  // kind, range, skew and step define. Renaming, reordering or re-ranging an exposed entry
  // breaks users' projects: change this list only by appending (params.hpp).
  struct Pin {
    int index;
    std::string_view id;
    int version;
    ParamKind kind;
    float min, max, def, step, skew_centre;
  };
  using K = ParamKind;
  const std::array<Pin, 14> exposed{{
      {pp::output_gain_db, "output_gain_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::touch_gamma, "touch_gamma", 1, K::continuous, 0.25F, 4.0F, 1.0F, 0.0F, 1.0F},
      {pp::hammer_speed_min_mps, "hammer_speed_min_mps", 1, K::continuous, 0.1F, 3.0F, 0.5F, 0.0F, 0.0F},
      {pp::hammer_speed_max_mps, "hammer_speed_max_mps", 1, K::continuous, 1.0F, 12.0F, 6.0F, 0.0F, 0.0F},
      {pp::damper_strength_scale, "damper_strength_scale", 1, K::continuous, 0.0F, 4.0F, 1.0F, 0.0F, 1.0F},
      {pp::damper_ramp_min_s, "damper_ramp_min_s", 1, K::continuous, 0.005F, 0.5F, 0.030F, 0.0F, 0.05F},
      {pp::damper_ramp_max_s, "damper_ramp_max_s", 1, K::continuous, 0.01F, 1.0F, 0.100F, 0.0F, 0.1F},
      {pp::half_pedal_bite, "half_pedal_bite", 1, K::continuous, 0.0F, 1.0F, 0.5F, 0.0F, 0.0F},
      {pp::half_pedal_width, "half_pedal_width", 1, K::continuous, 0.01F, 1.0F, 0.25F, 0.0F, 0.0F},
      {pp::una_corda_felt_scale, "una_corda_felt_scale", 1, K::continuous, 0.1F, 1.0F, 0.6F, 0.0F, 0.0F},
      {pp::sostenuto_mode, "sostenuto_mode", 1, K::choice, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::case_noise_level_db, "case_noise_level_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::high_band_level_db, "high_band_level_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::sidechain_monitor, "sidechain_monitor", 1, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
  }};
  // Reserved for M4: only the IDs and their places are fixed so far; M4 sets the ranges and
  // exposes them with version 2.
  const std::array<Pin, 6> reserved{{
      {pp::string_tension_scale, "string_tension_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::string_stiffness_scale, "string_stiffness_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::unison_detune_scale, "unison_detune_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::strike_offset, "strike_offset", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::board_material, "board_material", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::segment_resistance_kg_s, "segment_resistance_kg_s", 0, K::continuous, 0, 0, 0, 0, 0},
  }};
  const auto& table = pm::engine::piano::kParams;
  REQUIRE(table.size() == exposed.size() + reserved.size());
  REQUIRE(static_cast<std::size_t>(pp::count) == table.size());
  for (std::size_t i = 0; i < exposed.size(); ++i) {
    const Pin& want = exposed[i];
    const ParamSpec& p = table[i];
    INFO(want.id);
    CHECK(want.index == static_cast<int>(i));
    CHECK(p.id == want.id);
    CHECK(p.version == want.version);
    CHECK(p.kind == want.kind);
    CHECK(p.min == want.min);
    CHECK(p.max == want.max);
    CHECK(p.def == want.def);
    CHECK(p.step == want.step);
    CHECK(p.skew_centre == want.skew_centre);
    CHECK(pm::engine::exposed(p));
    CHECK(pm::engine::sanitize(p, p.def) == p.def);
    CHECK(pm::engine::sanitize(p, p.min) == p.min);
    CHECK(pm::engine::sanitize(p, p.max) == p.max);
  }
  for (std::size_t i = 0; i < reserved.size(); ++i) {
    const Pin& want = reserved[i];
    const ParamSpec& p = table[exposed.size() + i];
    INFO(want.id);
    CHECK(want.index == static_cast<int>(exposed.size() + i));
    CHECK(p.id == want.id);
    CHECK(p.version == 0);
    CHECK_FALSE(pm::engine::exposed(p));
    CHECK(pm::engine::sanitize(p, p.def) == p.def);
  }
  CHECK(pm::engine::piano::kTableVersion == 1);
  REQUIRE(table[pp::sostenuto_mode].choices.size() == 2);
  CHECK(table[pp::sostenuto_mode].choices[0] == "Mechanical");
  CHECK(table[pp::sostenuto_mode].choices[1] == "Keys down only");
  STATIC_REQUIRE(pm::engine::valid_table(pm::engine::piano::kParams));
}

TEST_CASE("sanitize clamps, rounds toggles and choices, takes NaN to the default and does not snap",
          "[engine][B26]") {
  using pm::engine::sanitize;
  const auto& table = pm::engine::piano::kParams;
  constexpr float inf = std::numeric_limits<float>::infinity();
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  const ParamSpec& gain = table[pp::output_gain_db];
  CHECK(sanitize(gain, -6.04F) == -6.04F);  // continuous values are not snapped to the step
  CHECK(sanitize(gain, 100.0F) == 12.0F);
  CHECK(sanitize(gain, -1.0e9F) == -60.0F);
  CHECK(sanitize(gain, inf) == 12.0F);
  CHECK(sanitize(gain, -inf) == -60.0F);
  CHECK(sanitize(gain, nan) == 0.0F);
  const ParamSpec& monitor = table[pp::sidechain_monitor];
  CHECK(sanitize(monitor, 0.7F) == 1.0F);
  CHECK(sanitize(monitor, 0.5F) == 1.0F);
  CHECK(sanitize(monitor, 0.2F) == 0.0F);
  CHECK(sanitize(monitor, -3.0F) == 0.0F);
  const ParamSpec& sostenuto = table[pp::sostenuto_mode];
  CHECK(sanitize(sostenuto, 0.6F) == 1.0F);
  CHECK(sanitize(sostenuto, 0.4F) == 0.0F);
  CHECK(sanitize(sostenuto, 9.0F) == 1.0F);
  CHECK(sanitize(sostenuto, nan) == 0.0F);
  const ParamSpec& resistance = table[pp::segment_resistance_kg_s];  // reserved entries alike
  CHECK(sanitize(resistance, 500.0F) == 500.0F);
  CHECK(sanitize(resistance, -1.0F) == 0.0F);
}

// The engine facade, through a probe instrument.

namespace {

using pm::engine::Engine;
using pm::engine::MidiMessage;

constexpr double kFs = 48000.0;
constexpr int kPeriod = pm::kControlPeriod;

// Events at absolute samples, and a driver that splits a stream into blocks as a host does.

/// One event at an absolute sample: a MIDI message, or a parameter change when param >= 0.
struct Timed {
  std::uint64_t t = 0;
  std::array<std::uint8_t, 3> b{};
  int size = 3;
  int param = -1;
  float value = 0.0F;
};

Timed msg(std::uint64_t t, int status, int d1, int d2) {
  Timed e;
  e.t = t;
  e.b = {static_cast<std::uint8_t>(status), static_cast<std::uint8_t>(d1), static_cast<std::uint8_t>(d2)};
  return e;
}
Timed note_on(std::uint64_t t, int key, int vel) { return msg(t, 0x90, key, vel); }
Timed note_off(std::uint64_t t, int key) { return msg(t, 0x80, key, 64); }
Timed short_msg(std::uint64_t t, std::uint8_t status, int size) {
  Timed e = msg(t, status, 0, 0);
  e.size = size;
  return e;
}
Timed set(std::uint64_t t, int index, float value) {
  Timed e;
  e.t = t;
  e.param = index;
  e.value = value;
  return e;
}

/// Pushes the events of `s` from index `e` that fall in [t0, t0 + n) with their offsets.
template <class E>
void push_block(E& eng, const std::vector<Timed>& s, std::size_t& e, std::uint64_t t0, int n) {
  for (; e < s.size() && s[e].t < t0 + static_cast<std::uint64_t>(n); ++e) {
    const auto offset = static_cast<int>(s[e].t - t0);
    if (s[e].param >= 0) {
      REQUIRE(eng.set_param(s[e].param, s[e].value, offset));
    } else {
      REQUIRE(eng.push_midi(s[e].b.data(), s[e].size, offset));
    }
  }
}

bool all_zero(const float* x, std::size_t n) {
  return std::all_of(x, x + n, [](float v) { return v == 0.0F; });
}

/// An instrument that records every hook call with sample_time() into fixed storage (the
/// hooks run inside PM_NONBLOCKING code) and passes the sidechain through to the outputs.
class Probe final : public Engine {
 public:
  enum class Kind : std::uint8_t { midi, param, tick, render, reset };
  struct Call {
    Kind kind = Kind::midi;
    std::uint64_t t = 0;
    int a = 0;       ///< midi: first data byte; param: index; render: n
    float v = 0.0F;  ///< param: value; render: 1 with a sidechain, 0 without
    bool operator==(const Call&) const = default;
  };
  static constexpr std::array<ParamSpec, 2> kTable{{
      {.id = "alpha", .name = "Alpha"},
      {.id = "beta_db", .name = "Beta", .unit = "dB", .min = -10.0F, .max = 10.0F},
  }};
  static_assert(pm::engine::valid_table(kTable));
  static constexpr std::size_t kCapacity = 1U << 15U;

  Probe() noexcept : Engine(kTable) {}

  [[nodiscard]] std::vector<Call> calls() const {
    return {calls_.begin(), calls_.begin() + static_cast<std::ptrdiff_t>(count_)};
  }
  [[nodiscard]] bool overflowed() const noexcept { return lost_ > 0; }
  void clear() noexcept { count_ = 0; }

  bool fail_prepare = false;
  int prepares = 0;

 private:
  pm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override {
    ++prepares;
    return fail_prepare ? pm::Status::invalid_argument : pm::Status::ok;
  }
  void on_reset() noexcept PM_NONBLOCKING override { add({Kind::reset, sample_time(), 0, 0.0F}); }
  void on_midi(const MidiMessage& m) noexcept PM_NONBLOCKING override {
    add({Kind::midi, sample_time(), m.size > 1 ? m.bytes[1] : -1, 0.0F});
  }
  void on_param(int index, float value) noexcept PM_NONBLOCKING override {
    add({Kind::param, sample_time(), index, value});
  }
  void on_control_tick() noexcept PM_NONBLOCKING override { add({Kind::tick, sample_time(), 0, 0.0F}); }
  void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
              int n) noexcept PM_NONBLOCKING override {
    const bool side = in_l != nullptr && in_r != nullptr;
    add({Kind::render, sample_time(), n, side ? 1.0F : 0.0F});
    for (int i = 0; i < n; ++i) {
      out_l[i] = side ? in_l[i] : 0.0F;
      out_r[i] = side ? in_r[i] : 0.0F;
    }
  }
  void add(const Call& c) noexcept PM_NONBLOCKING {
    if (count_ < kCapacity) {
      calls_[count_++] = c;
    } else {
      ++lost_;
    }
  }

  std::array<Call, kCapacity> calls_{};
  std::size_t count_ = 0;
  std::size_t lost_ = 0;
};

using Kind = Probe::Kind;
using Call = Probe::Call;

Call midi_call(std::uint64_t t, int d1) { return {Kind::midi, t, d1, 0.0F}; }
Call param_call(std::uint64_t t, int index, float v) { return {Kind::param, t, index, v}; }
Call tick_call(std::uint64_t t) { return {Kind::tick, t, 0, 0.0F}; }
Call render_call(std::uint64_t t, int n, bool side = false) {
  return {Kind::render, t, n, side ? 1.0F : 0.0F};
}

/// Drives a fresh Probe through `s` with the given block sizes and returns every hook call
/// after prepare().
std::vector<Call> probe_run(const std::vector<Timed>& s, std::uint64_t total,
                            const std::function<int()>& next_block) {
  auto p = std::make_unique<Probe>();
  REQUIRE(p->prepare(kFs, 64) == pm::Status::ok);
  p->clear();
  std::vector<float> l(total);
  std::vector<float> r(total);
  std::uint64_t t0 = 0;
  std::size_t e = 0;
  while (t0 < total) {
    const auto n =
        static_cast<int>(std::min<std::uint64_t>(static_cast<std::uint64_t>(next_block()), total - t0));
    push_block(*p, s, e, t0, n);
    p->process(l.data() + t0, r.data() + t0, n);
    t0 += static_cast<std::uint64_t>(n);
  }
  REQUIRE_FALSE(p->overflowed());
  return p->calls();
}

}  // namespace

TEST_CASE("B24 the instrument sees events at their samples and a tick at every multiple of the period",
          "[engine][B24]") {
  const std::uint64_t total = 4096;
  std::vector<Timed> s;
  int key = 21;
  for (const std::uint64_t t :
       {0ULL,   1ULL,   6ULL,   7ULL,   31ULL,  32ULL,   33ULL,   63ULL,   64ULL,   100ULL,
        127ULL, 128ULL, 129ULL, 511ULL, 512ULL, 1023ULL, 1024ULL, 1025ULL, 2047ULL, 4095ULL}) {
    s.push_back(note_on(t, key++, 1));
    s.push_back(set(t, 1, static_cast<float>(t % 19) - 9.0F));
    s.push_back(note_off(t, key - 1));
  }
  s.push_back(set(96, 0, 0.5F));
  s.push_back(short_msg(96, 0xFE, 1));  // active sensing: one byte
  std::stable_sort(s.begin(), s.end(), [](const Timed& a, const Timed& b) { return a.t < b.t; });

  std::vector<Call> expected_events;
  for (const Timed& e : s) {
    expected_events.push_back(e.param >= 0 ? param_call(e.t, e.param, e.value)
                                           : midi_call(e.t, e.size > 1 ? e.b[1] : -1));
  }

  // Checks one run and returns its events and ticks in order (the render calls vary with the
  // split). Failures are counted, so a block size of 1 does not make millions of assertions.
  const auto check = [&](const std::vector<Call>& calls) {
    std::vector<Call> events_and_ticks;
    std::uint64_t rendered = 0;
    std::uint64_t next_tick = 0;
    int bad_renders = 0;  // not contiguous, empty, too long, across a tick or an event, or with a sidechain
    int bad_ticks = 0;    // not the next multiple of the period, or not followed by its sub-block
    int bad_events = 0;   // not before the sample they are timed at
    for (std::size_t i = 0; i < calls.size(); ++i) {
      const Call& c = calls[i];
      if (c.kind == Kind::render) {
        const auto n = static_cast<std::uint64_t>(c.a);
        const bool event_inside =
            std::any_of(s.begin(), s.end(), [&](const Timed& e) { return e.t > c.t && e.t < c.t + n; });
        if (c.t != rendered || c.a < 1 || c.a > kPeriod || c.t % kPeriod + n > kPeriod || event_inside ||
            c.v != 0.0F) {
          ++bad_renders;
        }
        rendered += n;
        continue;
      }
      if (c.kind == Kind::tick) {
        // The sub-block after a tick starts at the tick: the events at its sample came first.
        const bool next_is_render = i + 1 < calls.size() && calls[i + 1].kind == Kind::render;
        if (c.t != next_tick || !next_is_render || calls[i + 1].t != c.t) ++bad_ticks;
        next_tick += kPeriod;
      } else if (c.t != rendered) {
        ++bad_events;
      }
      events_and_ticks.push_back(c);
    }
    CHECK(bad_renders == 0);
    CHECK(bad_ticks == 0);
    CHECK(bad_events == 0);
    CHECK(rendered == total);
    CHECK(next_tick == total);  // one tick per period, none missing
    std::vector<Call> events;
    std::copy_if(events_and_ticks.begin(), events_and_ticks.end(), std::back_inserter(events),
                 [](const Call& c) { return c.kind != Kind::tick; });
    CHECK(events == expected_events);
    return events_and_ticks;
  };

  const auto ref = check(probe_run(s, total, [&] { return static_cast<int>(total); }));
  for (const int block : {1, 7, 32, 128, 1024}) {
    INFO("block size " << block);
    CHECK(check(probe_run(s, total, [&] { return block; })) == ref);
  }
  std::mt19937 rng(11);
  std::uniform_int_distribution<int> size(0, 200);
  INFO("random splits with empty blocks");
  CHECK(check(probe_run(s, total, [&] { return size(rng); })) == ref);
}

TEST_CASE("B24 offsets past the block end and empty blocks", "[engine][B24]") {
  auto p = std::make_unique<Probe>();
  REQUIRE(p->prepare(kFs, 32) == pm::Status::ok);
  p->clear();
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  const std::array<std::uint8_t, 3> on60{0x90, 60, 1};
  const std::array<std::uint8_t, 3> on61{0x90, 61, 1};
  const std::array<std::uint8_t, 3> on62{0x90, 62, 1};

  // An offset past the end: after the last sample, before the next block's own events and
  // before the tick the block ends on.
  REQUIRE(p->push_midi(on60.data(), 3, 100));
  p->process(l.data(), r.data(), 32);
  CHECK(p->calls() == std::vector<Call>{tick_call(0), render_call(0, 32), midi_call(32, 60)});
  p->clear();
  REQUIRE(p->push_midi(on61.data(), 3, 0));
  p->process(l.data(), r.data(), 32);
  CHECK(p->calls() == std::vector<Call>{midi_call(32, 61), tick_call(32), render_call(32, 32)});

  // An empty block applies its events at sample_time() and leaves the tick to the next block.
  p->clear();
  REQUIRE(p->push_midi(on62.data(), 3, 5));
  p->process(l.data(), r.data(), 0);
  CHECK(p->calls() == std::vector<Call>{midi_call(64, 62)});
  CHECK(p->sample_time() == 64);
  p->clear();
  p->process(l.data(), r.data(), 1);
  CHECK(p->calls() == std::vector<Call>{tick_call(64), render_call(64, 1)});

  // A negative offset counts as 0; a negative n as 0.
  p->clear();
  REQUIRE(p->push_midi(on60.data(), 3, -5));
  p->process(l.data(), r.data(), -3);
  CHECK(p->calls() == std::vector<Call>{midi_call(65, 60)});
  CHECK(p->sample_time() == 65);
}

TEST_CASE("Engine parameters: by index or ID, queued with MIDI, replayed by prepare, kept by reset",
          "[engine][B26]") {
  auto p = std::make_unique<Probe>();
  const std::array<std::uint8_t, 3> on{0x90, 60, 1};
  CHECK(p->find_param("alpha") == 0);
  CHECK(p->find_param("beta_db") == 1);
  CHECK(p->find_param("gamma") == -1);
  CHECK(p->find_param("") == -1);
  CHECK(p->params().size() == 2);
  CHECK(p->param(0) == 0.0F);  // the defaults
  CHECK(p->param(1) == 0.0F);

  // Unprepared: values are stored at once, MIDI is refused, nothing reaches the instrument.
  CHECK(p->set_param(1, 5.0F, 10));
  CHECK(p->param(1) == 5.0F);
  CHECK(p->queued_events() == 0);
  CHECK_FALSE(p->push_midi(on.data(), 3, 0));
  CHECK(p->calls().empty());

  // prepare() hands every value to the instrument.
  REQUIRE(p->prepare(kFs, 64) == pm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.0F), param_call(0, 1, 5.0F)});
  p->clear();

  // Queued: param() is the value once the queue has run, so a later sample wins over a later push.
  CHECK(p->set_param(1, 2.0F, 20));
  CHECK(p->param(1) == 2.0F);
  CHECK(p->set_param(1, -2.0F, 10));
  CHECK(p->param(1) == 2.0F);
  CHECK(p->set_param("beta_db", 3.0F, 20));  // one sample: the later push wins
  CHECK(p->param(1) == 3.0F);
  CHECK(p->push_midi(on.data(), 3, 10));  // events at one sample keep their push order
  CHECK(p->set_param("alpha", 0.5F, 10));
  CHECK(p->param(0) == 0.5F);
  CHECK_FALSE(p->set_param("gamma", 1.0F, 0));
  CHECK_FALSE(p->set_param(2, 1.0F, 0));
  CHECK_FALSE(p->set_param(-1, 1.0F, 0));
  CHECK(p->param(2) == 0.0F);
  CHECK(p->param(-1) == 0.0F);
  CHECK(p->queued_events() == 5);
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  p->process(l.data(), r.data(), 32);
  CHECK(p->calls() == std::vector<Call>{tick_call(0), render_call(0, 10), param_call(10, 1, -2.0F),
                                        midi_call(10, 60), param_call(10, 0, 0.5F), render_call(10, 10),
                                        param_call(20, 1, 2.0F), param_call(20, 1, 3.0F),
                                        render_call(20, 12)});
  CHECK(p->queued_events() == 0);

  // reset(): silence, then the queued changes at once; the queued MIDI is dropped and time restarts.
  p->clear();
  CHECK(p->set_param(0, 0.25F, 7));
  CHECK(p->push_midi(on.data(), 3, 7));
  p->reset();
  CHECK(p->calls() == std::vector<Call>{{Kind::reset, 0, 0, 0.0F}, param_call(0, 0, 0.25F)});
  CHECK(p->param(0) == 0.25F);
  CHECK(p->param(1) == 3.0F);
  CHECK(p->sample_time() == 0);
  CHECK(p->queued_events() == 0);

  // A later prepare() drops queued MIDI but keeps queued values.
  CHECK(p->set_param(1, -7.0F, 3));
  CHECK(p->push_midi(on.data(), 3, 3));
  p->clear();
  REQUIRE(p->prepare(44100.0, 64) == pm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.25F), param_call(0, 1, -7.0F)});
  CHECK(p->queued_events() == 0);
}

TEST_CASE("Engine rejects malformed MIDI and counts queue overflow", "[engine]") {
  auto probe = std::make_unique<Probe>();
  Probe& eng = *probe;
  const std::array<std::uint8_t, 3> on{0x90, 60, 100};
  CHECK_FALSE(eng.push_midi(on.data(), 3, 0));  // not prepared
  REQUIRE(eng.prepare(kFs, 64) == pm::Status::ok);
  const std::array<std::uint8_t, 4> four{0x90, 60, 100, 0};
  const std::array<std::uint8_t, 3> data_high{0x90, 0x80, 100};
  const std::array<std::uint8_t, 3> no_status{0x10, 60, 100};
  const std::array<std::uint8_t, 3> sysex{0xF0, 0x7E, 0xF7};
  const std::array<std::uint8_t, 1> sysex_end{0xF7};
  const std::array<std::uint8_t, 1> clock{0xF8};
  CHECK_FALSE(eng.push_midi(nullptr, 3, 0));
  CHECK_FALSE(eng.push_midi(four.data(), 0, 0));
  CHECK_FALSE(eng.push_midi(four.data(), -1, 0));
  CHECK_FALSE(eng.push_midi(four.data(), 4, 0));
  CHECK_FALSE(eng.push_midi(data_high.data(), 3, 0));
  CHECK_FALSE(eng.push_midi(no_status.data(), 3, 0));
  CHECK_FALSE(eng.push_midi(sysex.data(), 3, 0));
  CHECK_FALSE(eng.push_midi(sysex_end.data(), 1, 0));
  CHECK(eng.queued_events() == 0);
  CHECK(eng.push_midi(clock.data(), 1, 0));
  CHECK(eng.dropped_events() == 0);

  int accepted = 1;  // the clock
  for (int i = 0; i < Engine::kMaxEventsPerBlock + 4; ++i) accepted += eng.push_midi(on.data(), 3, i) ? 1 : 0;
  CHECK(accepted == Engine::kMaxEventsPerBlock);
  CHECK(eng.queued_events() == Engine::kMaxEventsPerBlock);
  CHECK(eng.dropped_events() == 5);
  const float before = eng.param(1);
  CHECK_FALSE(eng.set_param(1, -20.0F, 3));  // a full queue refuses changes too
  CHECK(eng.param(1) == before);
  CHECK(eng.dropped_events() == 6);
  std::array<float, 64> l{};
  std::array<float, 64> r{};
  eng.process(l.data(), r.data(), 64);  // empties the queue
  CHECK(eng.queued_events() == 0);
  CHECK(eng.push_midi(on.data(), 3, 0));
}

TEST_CASE("Engine refuses bad sample rates and renders silence until prepared", "[engine]") {
  auto p = std::make_unique<Probe>();
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  l.fill(1.0F);
  r.fill(1.0F);
  p->process(l.data(), r.data(), 32);
  CHECK(all_zero(l.data(), l.size()));
  CHECK(all_zero(r.data(), r.size()));
  CHECK(p->sample_time() == 0);
  for (const double fs : {0.0, -48000.0, std::nan(""), HUGE_VAL, -HUGE_VAL, 1.0e6}) {
    CHECK(p->prepare(fs, 64) == pm::Status::invalid_argument);
    CHECK_FALSE(p->prepared());
  }
  CHECK(p->prepare(kFs, -1) == pm::Status::invalid_argument);
  CHECK(p->prepares == 0);  // refused before the instrument saw them
  CHECK(p->prepare(Engine::kMaxSampleRateHz, 0) == pm::Status::ok);

  // A failing instrument leaves the engine unprepared: silence, and values stored at once.
  p->fail_prepare = true;
  CHECK(p->prepare(kFs, 64) == pm::Status::invalid_argument);
  CHECK_FALSE(p->prepared());
  p->clear();
  CHECK(p->set_param(0, 0.75F, 3));
  l.fill(1.0F);
  p->process(l.data(), r.data(), 32);
  CHECK(all_zero(l.data(), l.size()));
  CHECK(p->calls().empty());
  p->fail_prepare = false;
  REQUIRE(p->prepare(kFs, 64) == pm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.75F), param_call(0, 1, 0.0F)});
  CHECK(p->sample_rate_hz() == kFs);
  CHECK(p->max_block() == 64);
}

TEST_CASE("B28 Engine sidechain and output buffers: in place, one channel, none, null outputs",
          "[engine][B28]") {
  auto p = std::make_unique<Probe>();  // renders its sidechain input
  REQUIRE(p->prepare(kFs, 64) == pm::Status::ok);
  constexpr std::size_t n = 100;  // several control periods, and more than max_block
  std::vector<float> in_l(n);
  std::vector<float> in_r(n);
  for (std::size_t i = 0; i < n; ++i) {
    in_l[i] = 0.001F * static_cast<float>(i + 1);
    in_r[i] = -0.002F * static_cast<float>(i + 1);
  }
  std::vector<float> l(n, 9.0F);
  std::vector<float> r(n, 9.0F);
  p->process(in_l.data(), in_r.data(), l.data(), r.data(), static_cast<int>(n));
  CHECK(l == in_l);
  CHECK(r == in_r);

  std::vector<float> io_l = in_l;  // in place
  std::vector<float> io_r = in_r;
  p->process(io_l.data(), io_r.data(), io_l.data(), io_r.data(), static_cast<int>(n));
  CHECK(io_l == in_l);
  CHECK(io_r == in_r);

  std::vector<float> crossed_l = in_l;  // in place, channels crossed
  std::vector<float> crossed_r = in_r;
  p->process(crossed_r.data(), crossed_l.data(), crossed_l.data(), crossed_r.data(), static_cast<int>(n));
  CHECK(crossed_l == in_r);
  CHECK(crossed_r == in_l);

  p->process(in_l.data(), nullptr, l.data(), r.data(), static_cast<int>(n));  // a missing channel is silent
  CHECK(l == in_l);
  CHECK(all_zero(r.data(), n));
  p->process(nullptr, in_r.data(), l.data(), r.data(), static_cast<int>(n));
  CHECK(all_zero(l.data(), n));
  CHECK(r == in_r);

  p->clear();
  l.assign(n, 9.0F);
  r.assign(n, 9.0F);
  p->process(l.data(), r.data(), static_cast<int>(n));  // no sidechain: the instrument gets none
  CHECK(all_zero(l.data(), n));
  CHECK(all_zero(r.data(), n));
  const auto calls = p->calls();
  CHECK(std::none_of(calls.begin(), calls.end(),
                     [](const Call& c) { return c.kind == Kind::render && c.v != 0.0F; }));

  // Null outputs are rendered and discarded; time moves on.
  const std::uint64_t t = p->sample_time();
  p->process(in_l.data(), in_r.data(), nullptr, r.data(), static_cast<int>(n));
  CHECK(r == in_r);
  p->process(in_l.data(), in_r.data(), l.data(), nullptr, static_cast<int>(n));
  CHECK(l == in_l);
  p->process(nullptr, nullptr, static_cast<int>(n));
  CHECK(p->sample_time() == t + 3 * n);
}
