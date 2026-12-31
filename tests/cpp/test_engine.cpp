// -- Tests / Engine: the parameter table, the facade through a probe instrument, and the stub piano --------
// OBJECT:    the tests of bdsm/engine on one thread: the parameter tables and the pinned BDSM Piano table
//            (spec map B26); the facade, through an instrument that writes down every hook call (Probe):
//            event timing (B24), parameters by index and ID, MIDI intake, the sidechain and output buffers
//            (B28), the further outputs, through an instrument whose samples say where they belong
//            (Several), the safety limiter on every output (I8), and the block's threads, on an executor
//            that writes down every call (RecordingExecutor); and the stub engine behind BDSM Piano, whose
//            output does not depend on how a host splits the stream into blocks (B24), with the limiter
//            idle or engaged, nor on being rendered as a job.
// INVARIANT: no case here starts a thread; the executors run a job on the calling thread alone.
// ENFORCED:  test (these cases), in every configuration's ctest, under the sanitizers too.
// SEE:       engine_fixture.hpp (the scores, and rendering them); test_engine_jobs.cpp (the same jobs on the
//            real pools); test_realtime.cpp (no allocation); engine.hpp, stub_piano.hpp.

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
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/params.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/output/safety_limiter.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "engine_fixture.hpp"

namespace {

using bdsm::engine::ParamKind;
using bdsm::engine::ParamSpec;
namespace pp = bdsm::engine::piano::param;

}  // namespace

TEST_CASE("valid_table catches tables that would break host automation", "[engine][B26]") {
  using bdsm::engine::valid_table;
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
  static std::array<std::array<char, 8>, bdsm::engine::kMaxParams + 1> ids{};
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
  CHECK(exposed_first(bdsm::engine::kMaxHostParams, bdsm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(bdsm::engine::kMaxHostParams + 1, bdsm::engine::kMaxHostParams + 1));
  CHECK(exposed_first(bdsm::engine::kMaxParams, bdsm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(bdsm::engine::kMaxParams + 1, bdsm::engine::kMaxHostParams));
}

TEST_CASE("B26 the BDSM Piano parameter table is pinned", "[engine][B26]") {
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
  // What came later, behind them.
  const std::array<Pin, 19> later{{
      {pp::soundboard, "soundboard", 2, K::choice, 0.0F, 2.0F, 0.0F, 0.0F, 0.0F},
      {pp::mic_a1_level_db, "mic_a1_level_db", 3, K::continuous, -60.0F, 24.0F, 0.0F, 0.1F, 0.0F},
      {pp::mic_a1_pan, "mic_a1_pan", 3, K::continuous, -1.0F, 1.0F, -1.0F, 0.0F, 0.0F},
      {pp::mic_a1_trim_ms, "mic_a1_trim_ms", 3, K::continuous, -10.0F, 10.0F, 0.0F, 0.01F, 0.0F},
      {pp::mic_a1_mute, "mic_a1_mute", 3, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::mic_a2_level_db, "mic_a2_level_db", 3, K::continuous, -60.0F, 24.0F, 0.0F, 0.1F, 0.0F},
      {pp::mic_a2_pan, "mic_a2_pan", 3, K::continuous, -1.0F, 1.0F, 1.0F, 0.0F, 0.0F},
      {pp::mic_a2_trim_ms, "mic_a2_trim_ms", 3, K::continuous, -10.0F, 10.0F, 0.0F, 0.01F, 0.0F},
      {pp::mic_a2_mute, "mic_a2_mute", 3, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::mic_b1_level_db, "mic_b1_level_db", 3, K::continuous, -60.0F, 24.0F, -4.0F, 0.1F, 0.0F},
      {pp::mic_b1_pan, "mic_b1_pan", 3, K::continuous, -1.0F, 1.0F, -1.0F, 0.0F, 0.0F},
      {pp::mic_b1_trim_ms, "mic_b1_trim_ms", 3, K::continuous, -10.0F, 10.0F, 0.0F, 0.01F, 0.0F},
      {pp::mic_b1_mute, "mic_b1_mute", 3, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::mic_b2_level_db, "mic_b2_level_db", 3, K::continuous, -60.0F, 24.0F, -4.0F, 0.1F, 0.0F},
      {pp::mic_b2_pan, "mic_b2_pan", 3, K::continuous, -1.0F, 1.0F, 1.0F, 0.0F, 0.0F},
      {pp::mic_b2_trim_ms, "mic_b2_trim_ms", 3, K::continuous, -10.0F, 10.0F, 0.0F, 0.01F, 0.0F},
      {pp::mic_b2_mute, "mic_b2_mute", 3, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::piano, "piano", 4, K::choice, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::metal, "metal", 5, K::toggle, 0.0F, 1.0F, 1.0F, 0.0F, 0.0F},
  }};
  const auto& table = bdsm::engine::piano::kParams;
  REQUIRE(table.size() == exposed.size() + reserved.size() + later.size());
  REQUIRE(static_cast<std::size_t>(pp::count) == table.size());
  const auto check_exposed = [&](const Pin& want, std::size_t i) {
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
    CHECK(p.plan_time ==
          (want.index == pp::soundboard || want.index == pp::piano || want.index == pp::metal));
    // Only of the metal an older project means something else than what a new one begins with.
    CHECK(bdsm::engine::when_absent(p) == (want.index == pp::metal ? 0.0F : p.def));
    CHECK(bdsm::engine::exposed(p));
    CHECK(bdsm::engine::sanitize(p, p.def) == p.def);
    CHECK(bdsm::engine::sanitize(p, p.min) == p.min);
    CHECK(bdsm::engine::sanitize(p, p.max) == p.max);
  };
  for (std::size_t i = 0; i < exposed.size(); ++i) check_exposed(exposed[i], i);
  for (std::size_t i = 0; i < reserved.size(); ++i) {
    const Pin& want = reserved[i];
    const ParamSpec& p = table[exposed.size() + i];
    INFO(want.id);
    CHECK(want.index == static_cast<int>(exposed.size() + i));
    CHECK(p.id == want.id);
    CHECK(p.version == 0);
    CHECK_FALSE(bdsm::engine::exposed(p));
    CHECK(bdsm::engine::sanitize(p, p.def) == p.def);
  }
  for (std::size_t i = 0; i < later.size(); ++i)
    check_exposed(later[i], exposed.size() + reserved.size() + i);
  CHECK(bdsm::engine::piano::kTableVersion == 1);
  REQUIRE(table[pp::sostenuto_mode].choices.size() == 2);
  CHECK(table[pp::sostenuto_mode].choices[0] == "Mechanical");
  CHECK(table[pp::sostenuto_mode].choices[1] == "Keys down only");
  REQUIRE(table[pp::soundboard].choices.size() == 3);
  CHECK(table[pp::soundboard].choices[0] == "Simplified");
  CHECK(table[pp::soundboard].choices[1] == "Live");
  CHECK(table[pp::soundboard].choices[2] == "Full, live");
  REQUIRE(table[pp::piano].choices.size() == 2);
  CHECK(table[pp::piano].choices[0] == "Grand, 211 cm");
  CHECK(table[pp::piano].choices[1] == "Grand, 274 cm");
  STATIC_REQUIRE(bdsm::engine::valid_table(bdsm::engine::piano::kParams));
}

TEST_CASE("sanitize clamps, rounds toggles and choices, takes NaN to the default and does not snap",
          "[engine][B26]") {
  using bdsm::engine::sanitize;
  const auto& table = bdsm::engine::piano::kParams;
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

using bdsm::engine::Engine;
using bdsm::engine::MidiMessage;

// Events at absolute samples, and a driver that splits a stream into blocks as a host does.
using bdsmtest::engine::cc;
using bdsmtest::engine::first_difference;
using bdsmtest::engine::kFs;
using bdsmtest::engine::msg;
using bdsmtest::engine::note_off;
using bdsmtest::engine::note_on;
using bdsmtest::engine::push_block;
using bdsmtest::engine::score;
using bdsmtest::engine::set;
using bdsmtest::engine::short_msg;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;

constexpr int kPeriod = bdsm::kControlPeriod;

bool all_zero(const float* x, std::size_t n) {
  return std::all_of(x, x + n, [](float v) { return v == 0.0F; });
}

/// An instrument that records every hook call with sample_time() into fixed storage (the
/// hooks run inside BDSM_NONBLOCKING code) and passes the sidechain through to the outputs.
class Probe final : public Engine {
 public:
  /// What was called: a hook of the instrument's; the question how many participants it needs (ask); or, from
  /// the RecordingExecutor that shares its log, a block opened or closed.
  enum class Kind : std::uint8_t { midi, param, tick, render, reset, ask, open, close };
  struct Call {
    Kind kind = Kind::midi;
    std::uint64_t t = 0;  ///< sample_time(); open, close: the block's id
    int a = 0;       ///< midi: first data byte; param: index; render: n; ask: the cap; open: participants
    float v = 0.0F;  ///< param: value; render: 1 with a sidechain, 0 without; close: the output so far
    bool operator==(const Call&) const = default;
  };
  static constexpr std::array<ParamSpec, 2> kTable{{
      {.id = "alpha", .name = "Alpha"},
      {.id = "beta_db", .name = "Beta", .unit = "dB", .min = -10.0F, .max = 10.0F},
  }};
  static_assert(bdsm::engine::valid_table(kTable));
  static constexpr std::size_t kCapacity = 1U << 15U;

  Probe() noexcept : Engine(kTable) {}

  [[nodiscard]] std::vector<Call> calls() const {
    return {calls_.begin(), calls_.begin() + static_cast<std::ptrdiff_t>(count_)};
  }
  [[nodiscard]] bool overflowed() const noexcept { return lost_ > 0; }
  void clear() noexcept { count_ = 0; }
  /// One more call in the log (a hook's, or the executor's).
  void add(const Call& c) noexcept BDSM_NONBLOCKING {
    if (count_ < kCapacity) {
      calls_[count_++] = c;
    } else {
      ++lost_;
    }
  }

  bool fail_prepare = false;
  int prepares = 0;
  int replayed = 0;                      ///< on_param() calls since the last on_prepare() began
  bool jobs = false;                     ///< has_jobs()'s answer
  int needs = 0;                         ///< on_block_participants()'s answer
  int seen = 0;                          ///< block_participants() in the last render()
  bdsm::rt::Executor* handed = nullptr;  ///< executor() in the last on_prepare()

 private:
  bdsm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override {
    ++prepares;
    replayed = 0;
    handed = executor();
    return fail_prepare ? bdsm::Status::invalid_argument : bdsm::Status::ok;
  }
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override { return jobs; }
  [[nodiscard]] int on_block_participants(int cap) noexcept BDSM_NONBLOCKING override {
    add({Kind::ask, sample_time(), cap, 0.0F});
    return needs;
  }
  void on_reset() noexcept BDSM_NONBLOCKING override { add({Kind::reset, sample_time(), 0, 0.0F}); }
  void on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING override {
    add({Kind::midi, sample_time(), m.size > 1 ? m.bytes[1] : -1, 0.0F});
  }
  void on_param(int index, float value) noexcept BDSM_NONBLOCKING override {
    ++replayed;
    add({Kind::param, sample_time(), index, value});
  }
  void on_control_tick() noexcept BDSM_NONBLOCKING override { add({Kind::tick, sample_time(), 0, 0.0F}); }
  void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    const bool side = in_l != nullptr && in_r != nullptr;
    seen = block_participants();
    add({Kind::render, sample_time(), n, side ? 1.0F : 0.0F});
    for (int i = 0; i < n; ++i) {
      out_l[i] = side ? in_l[i] : 0.0F;
      out_r[i] = side ? in_r[i] : 0.0F;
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
Call ask_call(std::uint64_t t, int cap) { return {Kind::ask, t, cap, 0.0F}; }
Call open_call(std::uint64_t id, int participants) { return {Kind::open, id, participants, 0.0F}; }
Call close_call(std::uint64_t id, float output) { return {Kind::close, id, 0, output}; }

/// An executor whose workers never come: a job runs on the caller alone, whatever its cap (the protocol
/// absorbs absent workers). It refuses what every executor refuses (BlockGate), counts its blocks and jobs,
/// and, given a Probe, notes each block opened and closed in the Probe's log, a close with the value `watch`
/// then points to.
class RecordingExecutor final : public bdsm::rt::Executor {
 public:
  /// Up to `most` participants; `log`: where the blocks are noted.
  explicit RecordingExecutor(int most, Probe* log = nullptr) noexcept : most_(most), log_(log) {}

  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return most_; }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.begin(participants, most_);
    if (s != bdsm::Status::ok) return s;
    id_ = id;
    ++blocks;
    if (participants > 1) ++shared;
    last = participants;
    if (log_ != nullptr) log_->add({Kind::open, id, participants, 0.0F});
    return s;
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    ++closes;
    if (keep_open) return;
    if (log_ != nullptr) log_->add({Kind::close, id_, 0, watch != nullptr ? *watch : 0.0F});
    gate_.end();
  }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, most_);
    if (s != bdsm::Status::ok) return s;
    ++jobs;
    if (participants > last) ++over;
    job.fn(bdsm::rt::JobCall{job.ctx, nullptr, ++generation_, job.fp_control, 0, participants, job.kind});
    return s;
  }
  void quiesce() noexcept override { ++quiesces; }

  std::uint64_t blocks = 0;      ///< blocks opened
  std::uint64_t shared = 0;      ///< of them, for more than one participant
  std::uint64_t closes = 0;      ///< end_block() calls
  std::uint64_t jobs = 0;        ///< jobs run
  std::uint64_t over = 0;        ///< of them, asked for more participants than their block has
  int last = 0;                  ///< the last block's participants
  int quiesces = 0;              ///< quiesce() calls
  bool keep_open = false;        ///< end_block() does nothing: every block after this one is refused
  const float* watch = nullptr;  ///< a sample to note at each close

 private:
  int most_;                      ///< max_participants()
  Probe* log_;                    ///< the shared log; null: none
  bdsm::rt::BlockGate gate_;      ///< the refusals
  std::uint64_t id_ = 0;          ///< the open block's id
  std::uint64_t generation_ = 0;  ///< the last job's
};

/// Drives a fresh Probe through `s` with the given block sizes and returns every hook call
/// after prepare().
std::vector<Call> probe_run(const std::vector<Timed>& s, std::uint64_t total,
                            const std::function<int()>& next_block) {
  auto p = std::make_unique<Probe>();
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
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
  REQUIRE(p->prepare(kFs, 32) == bdsm::Status::ok);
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

/// An instrument that asks in every render() for how long only messages come, and writes down what it is
/// told.
class Scout final : public Engine {
 public:
  /// A message on the way.
  struct Heard {
    int at = 0;    ///< its sample in the block
    int data = 0;  ///< its second byte
    bool operator==(const Heard&) const = default;
  };
  /// What it was told in one sub-block.
  struct Look {
    int at = 0, n = 0;                ///< the sub-block's first sample in the block, and its length
    int way = 0;                      ///< only_messages_for(most)
    int count = 0;                    ///< how many messages there are on the way,
    std::array<Heard, 64> message{};  ///< and which
    bool in_block = true;             ///< each one's own offset is the one in the block
  };

  Scout() noexcept : Engine(Probe::kTable) {}
  int most = 1;                  ///< how far it wants to go
  int looks = 0;                 ///< the sub-blocks since this was set to 0,
  std::array<Look, 256> look{};  ///< and each one's answers

 private:
  bdsm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override { return bdsm::Status::ok; }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    std::fill_n(out_l, n, 0.0F), std::fill_n(out_r, n, 0.0F);
    Look& now = look[static_cast<std::size_t>(looks)];
    const int at = looks == 0 ? 0
                              : look[static_cast<std::size_t>(looks - 1)].at +
                                    look[static_cast<std::size_t>(looks - 1)].n;
    now = {.at = at, .n = n, .way = only_messages_for(most)};
    messages_within(now.way, [&now](const MidiMessage& m, int offset) noexcept BDSM_NONBLOCKING {
      now.in_block = now.in_block && std::cmp_equal(m.offset, now.at + offset);
      now.message[static_cast<std::size_t>(now.count++)] = {now.at + offset, m.bytes[1]};
    });
    ++looks;
  }
};

// Claim: in every sub-block an instrument can hear for how long nothing but messages comes, and each message
// on that way once, in order, with its sample. The way ends at the first parameter that changes, at the end
// of the block, or where the instrument wants no more; what comes just there is not on it. Method: blocks
// with up to twelve events at samples by chance, some of them behind the end; every answer against the list.
TEST_CASE("B24 looking ahead: as far as only messages come", "[engine][B24]") {
  std::mt19937 rng(41);
  const auto up_to = [&rng](int most) { return static_cast<int>(rng() % static_cast<unsigned>(most + 1)); };
  const auto e = std::make_unique<Scout>();
  REQUIRE(e->prepare(48000.0, 700) == bdsm::Status::ok);
  int cut = 0, met = 0;  // ways that a parameter ended, and messages on ways
  for (int round = 0; round < 400; ++round) {
    const int n = 1 + up_to(699);
    e->most = 1 + up_to(599), e->looks = 0;
    std::vector<Scout::Heard> coming(static_cast<std::size_t>(up_to(12)));  // data -1: a parameter
    for (std::size_t i = 0; i < coming.size(); ++i) {
      coming[i] = {up_to(n + 40), up_to(3) == 0 ? -1 : static_cast<int>(i)};
      const std::array<std::uint8_t, 3> key{0x90, static_cast<std::uint8_t>(i), 1};
      REQUIRE((coming[i].data < 0 ? e->set_param(0, 0.5F, coming[i].at)
                                  : e->push_midi(key.data(), 3, coming[i].at)));
    }
    std::stable_sort(coming.begin(), coming.end(),
                     [](const Scout::Heard& a, const Scout::Heard& b) { return a.at < b.at; });
    e->process(nullptr, nullptr, n);
    int at = 0;
    for (int k = 0; k < e->looks; ++k) {
      const Scout::Look& look = e->look[static_cast<std::size_t>(k)];
      CAPTURE(round, n, e->most, at);
      REQUIRE(look.at == at);
      int way = std::min(n - at, e->most);
      for (const Scout::Heard& c : coming)
        if (c.data < 0 && c.at > at && c.at < at + way) way = c.at - at, ++cut;
      std::vector<Scout::Heard> want;
      for (const Scout::Heard& c : coming)
        if (c.data >= 0 && c.at > at && c.at < at + way) want.push_back(c);
      CHECK(look.way == way);
      CHECK(std::vector(look.message.begin(), look.message.begin() + look.count) == want);
      CHECK(look.in_block);
      met += look.count, at += look.n;
    }
    REQUIRE(at == n);
  }
  CHECK((cut > 500 && met > 500));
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
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.0F), param_call(0, 1, 5.0F)});
  CHECK(p->replayed == 2);  // after on_prepare() had rebuilt it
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
  REQUIRE(p->prepare(44100.0, 64) == bdsm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.25F), param_call(0, 1, -7.0F)});
  CHECK(p->queued_events() == 0);
}

TEST_CASE("Engine rejects malformed MIDI and counts queue overflow", "[engine]") {
  auto probe = std::make_unique<Probe>();
  Probe& eng = *probe;
  const std::array<std::uint8_t, 3> on{0x90, 60, 100};
  CHECK_FALSE(eng.push_midi(on.data(), 3, 0));  // not prepared
  REQUIRE(eng.prepare(kFs, 64) == bdsm::Status::ok);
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
    CHECK(p->prepare(fs, 64) == bdsm::Status::invalid_argument);
    CHECK_FALSE(p->prepared());
  }
  CHECK(p->prepare(kFs, -1) == bdsm::Status::invalid_argument);
  CHECK(p->prepares == 0);  // refused before the instrument saw them
  CHECK(p->prepare(Engine::kMaxSampleRateHz, 0) == bdsm::Status::ok);
  CHECK(p->prepare(-1.0, 0) == bdsm::Status::invalid_argument);  // and of a prepared engine: silent again
  CHECK_FALSE(p->prepared());

  // A failing instrument leaves the engine unprepared: silence, and values stored at once.
  p->fail_prepare = true;
  CHECK(p->prepare(kFs, 64) == bdsm::Status::invalid_argument);
  CHECK_FALSE(p->prepared());
  p->clear();
  CHECK(p->set_param(0, 0.75F, 3));
  l.fill(1.0F);
  p->process(l.data(), r.data(), 32);
  CHECK(all_zero(l.data(), l.size()));
  CHECK(p->calls().empty());
  p->fail_prepare = false;
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(p->calls() == std::vector<Call>{param_call(0, 0, 0.75F), param_call(0, 1, 0.0F)});
  CHECK(p->sample_rate_hz() == kFs);
  CHECK(p->max_block() == 64);
}

TEST_CASE("B28 Engine sidechain and output buffers: in place, one channel, none, null outputs",
          "[engine][B28]") {
  auto p = std::make_unique<Probe>();  // renders its sidechain input
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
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

// ===========================================================================================================
// Further outputs
// ===========================================================================================================

namespace {

using bdsm::engine::BlockBuffers;
using bdsm::engine::kMostFurther;

/// An instrument whose samples say where they belong: each is a number made of its time, its output and its
/// side. It fills all further outputs but the last one, and in one of them it goes past full scale.
class Several final : public Engine {
 public:
  Several() noexcept : Engine(Probe::kTable) {}

  static constexpr int kFilled = kMostFurther - 1;  ///< the further outputs that it fills
  static constexpr int kLoud = 2;                   ///< the one that the limiter has to hold back

  /// Its sample `t` on a side of further output `j`, or of the main one, -1. No two outputs and no two times
  /// closer than 2,048 samples share a number at one place.
  [[nodiscard]] static float number(int j, int side, std::uint64_t t) noexcept BDSM_NONBLOCKING {
    const auto k = static_cast<std::uint64_t>(2 * (j + 1) + side);
    const float x = static_cast<float>((37 * t + 101 * k) % 2048) / 4096.0F - 0.25F;
    return j == kLoud ? 8.0F * x : x;
  }

 private:
  bdsm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override { return bdsm::Status::ok; }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    const auto fill = [&](float* to, int j, int side) noexcept BDSM_NONBLOCKING {
      if (to == nullptr) return;
      for (int i = 0; i < n; ++i) to[i] = number(j, side, sample_time() + static_cast<std::uint64_t>(i));
    };
    fill(out_l, -1, 0), fill(out_r, -1, 1);
    for (int j = 0; j < kFilled; ++j) fill(further(j, 0), j, 0), fill(further(j, 1), j, 1);
  }
};

}  // namespace

// Claim: a host that gives a further output two buffers finds the instrument's samples in them, each at its
// place, however the blocks and their events cut the time, and through the limiter; an output that the
// instrument leaves alone is silence; a side that the host does not want is not touched, and all of it leaves
// the main output as it is. An engine that is not prepared writes silence here too. Method: Several, whose
// numbers tell time, output and side apart, in blocks of 0 to 299 samples, each with three events somewhere.
TEST_CASE("Engine: further outputs, where a host wants them", "[engine][B28]") {
  constexpr std::size_t kTotal = 4096;
  constexpr float kUntouched = 9.0F;
  const auto of = [](int j) { return static_cast<std::size_t>(j); };
  using Sides = std::array<std::vector<float>, 2>;
  Sides main;
  std::array<Sides, kMostFurther> out;
  BlockBuffers io;
  const auto anew = [&] {
    for (Sides& s : out)
      for (std::vector<float>& x : s) x.assign(kTotal, kUntouched);
    for (std::vector<float>& x : main) x.assign(kTotal, kUntouched);
    io = {.out_l = main[0].data(), .out_r = main[1].data()};
    for (std::size_t j = 0; j < out.size(); ++j) io.further[j] = {out[j][0].data(), out[j][1].data()};
  };
  auto several = std::make_unique<Several>();
  std::mt19937 rng(11);
  const auto run = [&] {
    for (std::size_t t = 0; t < kTotal;) {
      const std::size_t n = std::min<std::size_t>(rng() % 300, kTotal - t);
      for (int e = 0; e < 3 && n > 0; ++e) REQUIRE(several->set_param(0, 0.5F, static_cast<int>(rng() % n)));
      several->process(io.from(static_cast<int>(t)), static_cast<int>(n));
      t += n;
    }
  };
  // How many of x's samples are not the limiter's output for the instrument's number.
  const bdsm::output::SafetyLimiter limiter;
  const auto wrong = [&](const std::vector<float>& x, int j, int side) {
    std::size_t bad = 0;
    for (std::size_t t = 0; t < kTotal; ++t)
      bad += x[t] == limiter.limit(Several::number(j, side, t)) ? 0 : 1;
    return bad;
  };
  const auto untouched = [](const std::vector<float>& x) {
    return std::all_of(x.begin(), x.end(), [](float v) { return v == kUntouched; });
  };

  // 1. Not prepared.
  anew();
  several->process(io, 100);
  for (const Sides& s : out)
    for (const std::vector<float>& x : s) CHECK((all_zero(x.data(), 100) && x[100] == kUntouched));

  // 2. All of them.
  REQUIRE(several->prepare(kFs, 256) == bdsm::Status::ok);
  anew();
  run();
  std::uint64_t over = 0;
  for (int side = 0; side < 2; ++side) {
    CAPTURE(side);
    CHECK(wrong(main[of(side)], -1, side) == 0);
    for (int j = 0; j < Several::kFilled; ++j) CHECK(wrong(out[of(j)][of(side)], j, side) == 0);
    CHECK(all_zero(out[kMostFurther - 1][of(side)].data(), kTotal));
    for (std::size_t t = 0; t < kTotal; ++t)
      over += std::fabs(Several::number(Several::kLoud, side, t)) > limiter.knee() ? 1 : 0;
  }
  CHECK((over > 1000 && several->limiter().stats().over_knee == over));

  // 3. One side of one, both of another, nothing of the rest.
  several->reset();
  anew();
  io.further[0][0] = nullptr, io.further[2] = {}, io.further[3] = {};
  run();
  CHECK((wrong(main[0], -1, 0) == 0 && wrong(main[1], -1, 1) == 0));
  CHECK((untouched(out[0][0]) && wrong(out[0][1], 0, 1) == 0));
  CHECK((wrong(out[1][0], 1, 0) == 0 && wrong(out[1][1], 1, 1) == 0));
  for (const std::size_t j : {std::size_t{2}, std::size_t{3}})
    CHECK((untouched(out[j][0]) && untouched(out[j][1])));
  CHECK(several->limiter().stats().over_knee == 0);  // nobody asked for the loud one

  // 4. The main one alone, by the call that knows no others.
  several->reset();
  anew();
  several->process(main[0].data(), main[1].data(), static_cast<int>(kTotal));
  CHECK((wrong(main[0], -1, 0) == 0 && wrong(main[1], -1, 1) == 0));
}

TEST_CASE("I8 the facade passes each output through the safety limiter after the instrument renders",
          "[engine][I8]") {
  auto p = std::make_unique<Probe>();  // renders its sidechain input
  REQUIRE(p->prepare(kFs, 256) == bdsm::Status::ok);
  const bdsm::output::SafetyLimiter ref;  // the default knee (-1 dBFS) and ceiling (0 dBFS)
  CHECK(p->limiter().knee() == ref.knee());
  CHECK(p->limiter().ceiling() == 1.0F);

  // Left: a ramp from -4 to +4 (every level through the knee and past the ceiling) with inf,
  // -inf and NaN in it. Right: a sine at -6 dBFS, under the knee while the left is over, with
  // the largest float and a NaN in it.
  constexpr float kInf = std::numeric_limits<float>::infinity();
  const float nan = std::numeric_limits<float>::quiet_NaN();
  constexpr std::size_t kTotal = 4096;
  std::vector<float> in_l(kTotal);
  std::vector<float> in_r(kTotal);
  for (std::size_t i = 0; i < kTotal; ++i) {
    in_l[i] = -4.0F + 8.0F * static_cast<float>(i) / static_cast<float>(kTotal - 1);
    in_r[i] = 0.5F * std::sin(0.01F * static_cast<float>(i));
  }
  in_l[100] = kInf;
  in_l[101] = -kInf;
  in_l[2047] = nan;
  in_r[3000] = std::numeric_limits<float>::max();
  in_r[3001] = nan;
  std::uint64_t over = 0;
  for (std::size_t i = 0; i < kTotal; ++i) {
    over += std::fabs(in_l[i]) <= ref.knee() ? 0 : 1;
    over += std::fabs(in_r[i]) <= ref.knee() ? 0 : 1;
  }

  const auto bit_equal = [](float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; };
  const auto limited = [&](const std::vector<float>& in, const std::vector<float>& out,
                           const bdsm::output::SafetyLimiter& lim) {
    std::size_t bad = 0;
    for (std::size_t i = 0; i < in.size(); ++i) bad += bit_equal(out[i], lim.limit(in[i])) ? 0 : 1;
    return bad;
  };
  // Blocks of 1 to 300 samples: each output sample is the limiter's output for its input.
  std::vector<float> l(kTotal, 9.0F);
  std::vector<float> r(kTotal, 9.0F);
  std::mt19937 rng(5);
  std::uniform_int_distribution<int> size(1, 300);
  for (std::size_t t = 0; t < kTotal;) {
    const auto n = std::min<std::size_t>(static_cast<std::size_t>(size(rng)), kTotal - t);
    p->process(in_l.data() + t, in_r.data() + t, l.data() + t, r.data() + t, static_cast<int>(n));
    t += n;
  }
  CHECK(limited(in_l, l, ref) == 0);
  CHECK(limited(in_r, r, ref) == 0);
  CHECK(l[100] == 1.0F);
  CHECK(l[101] == -1.0F);
  CHECK(l[2047] == 0.0F);
  CHECK(r[3000] == 1.0F);
  // Unlinked: the right channel's samples under the knee pass unchanged while the left is over.
  std::size_t right_changed = 0;
  for (std::size_t i = 0; i < kTotal; ++i) {
    if (i != 3000 && i != 3001) right_changed += bit_equal(r[i], in_r[i]) ? 0 : 1;
  }
  CHECK(right_changed == 0);
  CHECK(p->limiter().stats().over_knee == over);
  CHECK(p->limiter().stats().nonfinite == 4);
  CHECK(p->limiter().stats().peak_over == kInf);

  // In place, and with one output null: the other is still limited.
  std::vector<float> bl = in_l;
  std::vector<float> br = in_r;
  p->process(bl.data(), br.data(), bl.data(), br.data(), static_cast<int>(kTotal));
  CHECK(limited(in_l, bl, ref) == 0);
  CHECK(limited(in_r, br, ref) == 0);
  r.assign(kTotal, 9.0F);
  p->process(in_l.data(), in_r.data(), nullptr, r.data(), static_cast<int>(kTotal));
  CHECK(limited(in_r, r, ref) == 0);

  // reset() and prepare() restart the statistics.
  p->reset();
  CHECK(p->limiter().stats().over_knee == 0);
  CHECK(p->limiter().stats().peak_over == 0.0F);
  p->process(in_l.data(), in_r.data(), l.data(), r.data(), 64);
  CHECK(p->limiter().stats().over_knee == 64);
  REQUIRE(p->prepare(kFs, 256) == bdsm::Status::ok);
  CHECK(p->limiter().stats().over_knee == 0);
  CHECK(p->limiter().stats().nonfinite == 0);

  // The knee and the ceiling through the facade; prepare() keeps them; bad values are refused.
  const bdsm::output::LimiterConfig custom{.knee_dbfs = -3.0, .ceiling_dbfs = -0.5};
  REQUIRE(p->configure_limiter(custom) == bdsm::Status::ok);
  CHECK(p->configure_limiter(bdsm::output::LimiterConfig{.knee_dbfs = 0.0, .ceiling_dbfs = 0.0}) ==
        bdsm::Status::invalid_argument);
  REQUIRE(p->prepare(kFs, 256) == bdsm::Status::ok);
  CHECK(p->limiter().config().knee_dbfs == -3.0);
  CHECK(p->limiter().config().ceiling_dbfs == -0.5);
  bdsm::output::SafetyLimiter ref_custom;
  REQUIRE(ref_custom.configure(custom) == bdsm::Status::ok);
  p->process(in_l.data(), in_r.data(), l.data(), r.data(), static_cast<int>(kTotal));
  CHECK(limited(in_l, l, ref_custom) == 0);
  CHECK(limited(in_r, r, ref_custom) == 0);
  const auto peak = [](const std::vector<float>& x) {
    float m = 0.0F;
    for (const float v : x) m = std::max(m, std::fabs(v));
    return m;
  };
  CHECK(peak(l) == ref_custom.ceiling());
  CHECK(static_cast<double>(peak(l)) <= std::pow(10.0, -0.5 / 20.0));
  CHECK(peak(r) <= ref_custom.ceiling());
}

// -- The block's threads ------------------------------------------------------------------------------------

// Claim: with an executor and an instrument that has jobs, process() asks the instrument how many
// participants it needs, before the block's events; opens one block on the executor, for that many; renders
// its sub-blocks inside it; and closes it before the output stage: at the close the output still holds what
// the instrument wrote (2.0), above the limiter's ceiling. Each block has an id of its own, over a reset()
// too. Method: the calls of the instrument and of the executor in one log.
TEST_CASE("Engine: the executor's block is opened once around the sub-blocks, closed before the limiter",
          "[engine][threads]") {
  auto p = std::make_unique<Probe>();
  RecordingExecutor ex(4, p.get());
  REQUIRE(p->prepare(kFs, 64, &ex) == bdsm::Status::ok);
  CHECK(p->handed == &ex);
  p->jobs = true;
  p->needs = 3;
  std::array<float, 64> in{};
  in.fill(2.0F);
  std::array<float, 64> l{};
  std::array<float, 64> r{};
  ex.watch = &l[63];
  p->clear();
  const std::array<std::uint8_t, 3> on60{0x90, 60, 1};
  REQUIRE(p->push_midi(on60.data(), 3, 0));
  REQUIRE(p->push_midi(on60.data(), 3, 40));
  p->process(in.data(), in.data(), l.data(), r.data(), 64);
  CHECK(p->calls() == std::vector<Call>{ask_call(0, 4), open_call(0, 3), midi_call(0, 60), tick_call(0),
                                        render_call(0, 32, true), tick_call(32), render_call(32, 8, true),
                                        midi_call(40, 60), render_call(40, 24, true), close_call(0, 2.0F)});
  CHECK(p->seen == 3);
  CHECK(l[63] <= 1.0F);  // the limiter came after
  p->reset();
  p->clear();
  p->process(l.data(), r.data(), 1);
  CHECK(p->calls().at(1) == open_call(1, 3));
  REQUIRE(p->prepare(kFs, 64, &ex) == bdsm::Status::ok);
  p->clear();
  p->process(l.data(), r.data(), 1);
  CHECK(p->calls().at(1) == open_call(2, 3));
  CHECK(p->opened_blocks() == 3);
  CHECK(p->refused_blocks() == 0);
}

// Claim: a block's participants are the instrument's need, of at most the front end's ceiling, or the front
// end's exact count, which the instrument is not asked about; the executor's maximum bounds both, and 1 is
// the least of each; a choice holds from the next block on, over a prepare() too. Method: every ceiling and
// count from -1 to 6, and none, against needs of 0 to 6, on an executor of 4.
TEST_CASE("Engine: set_participants caps a block's participants, or fixes them", "[engine][threads]") {
  auto p = std::make_unique<Probe>();
  RecordingExecutor ex(4, p.get());
  REQUIRE(p->prepare(kFs, 32, &ex) == bdsm::Status::ok);
  p->jobs = true;
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  const auto block = [&] {
    p->clear();
    p->process(l.data(), r.data(), 32);
    CHECK(p->seen == ex.last);
    return ex.last;
  };
  for (int need = 0; need <= 6; ++need) {
    p->needs = need;
    for (int count = -1; count <= 6; ++count) {
      INFO("the instrument needs " << need << ", the front end says " << count);
      const int cap = std::clamp(count, 1, 4);
      p->set_participants(count);
      CHECK(block() == std::clamp(need, 1, cap));
      CHECK(p->calls().at(0) == ask_call(p->sample_time() - 32, cap));
      p->set_participants(count, Engine::Count::exactly);
      CHECK(block() == cap);
      CHECK(p->calls().at(0).kind == Kind::open);  // not asked
    }
  }
  p->needs = 1;
  p->set_participants(3, Engine::Count::exactly);
  REQUIRE(p->prepare(kFs, 32, &ex) == bdsm::Status::ok);
  CHECK(block() == 3);  // still exactly 3: a forgotten choice would give the 1 that the instrument needs
  p->reset();
  CHECK(block() == 3);
  auto fresh = std::make_unique<Probe>();
  RecordingExecutor other(4);
  REQUIRE(fresh->prepare(kFs, 32, &other) == bdsm::Status::ok);
  fresh->jobs = true;
  fresh->needs = 9;
  fresh->process(l.data(), r.data(), 32);
  CHECK(other.last == 4);  // no ceiling unless one is set
}

// Claim: the executor is not touched for an instrument without jobs, whatever count the front end fixes, nor
// for a block without samples, nor before a prepare() succeeds; and without an executor nothing changes for
// an instrument with jobs. Method: the executor's counts after such blocks.
TEST_CASE("Engine: no block is opened where there is nothing to share", "[engine][threads]") {
  auto p = std::make_unique<Probe>();
  RecordingExecutor ex(4);
  std::array<float, 64> l{};
  std::array<float, 64> r{};
  p->jobs = true;
  p->set_participants(4, Engine::Count::exactly);
  p->process(l.data(), r.data(), 64);  // unprepared
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(p->handed == nullptr);
  p->process(l.data(), r.data(), 64);  // no executor
  CHECK(p->seen == 1);
  REQUIRE(p->prepare(kFs, 64, &ex) == bdsm::Status::ok);
  p->process(l.data(), r.data(), 0);
  p->process(l.data(), r.data(), -1);
  p->jobs = false;
  p->process(l.data(), r.data(), 64);
  CHECK(p->seen == 1);
  CHECK(ex.blocks + ex.closes == 0);
  p->fail_prepare = true;
  p->jobs = true;
  CHECK(p->prepare(kFs, 64, &ex) == bdsm::Status::invalid_argument);
  p->process(l.data(), r.data(), 64);
  CHECK(ex.blocks + ex.closes == 0);
  CHECK(p->opened_blocks() == 0);
  p->fail_prepare = false;
  REQUIRE(p->prepare(kFs, 64, &ex) == bdsm::Status::ok);
  p->process(l.data(), r.data(), 64);
  CHECK(p->seen == 4);  // a shared block, and after it, on one participant again:
  p->jobs = false;
  p->process(l.data(), r.data(), 64);  // no jobs any more
  CHECK(p->seen == 1);
  p->jobs = true;
  REQUIRE(p->prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(p->handed == nullptr);
  p->process(l.data(), r.data(), 64);  // no executor any more
  CHECK(p->seen == 1);
  CHECK(ex.blocks == 1);
  CHECK(p->refused_blocks() == 0);
}

/// An instrument that leaves the block's hooks at their defaults, has_jobs() too unless `Jobs`.
template <bool Jobs>
class Bare final : public Engine {
 public:
  Bare() noexcept : Engine(Probe::kTable) {}

 private:
  bdsm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override { return bdsm::Status::ok; }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    std::fill(out_l, out_l + n, 0.0F);
    std::fill(out_r, out_r + n, 0.0F);
  }
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override {
    return Jobs || Engine::has_jobs();
  }
};

// Claim: an instrument that says nothing has no jobs, so no block is opened for it; one that says only that
// it has jobs gets every participant the front end allows. Method: the blocks opened on an executor of 4.
TEST_CASE("Engine: the hooks' defaults are no jobs, and every participant", "[engine][threads]") {
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  RecordingExecutor ex(4);
  Bare<false> none;
  REQUIRE(none.prepare(kFs, 32, &ex) == bdsm::Status::ok);
  none.set_participants(4, Engine::Count::exactly);
  none.process(l.data(), r.data(), 32);
  CHECK(ex.blocks + ex.closes == 0);
  Bare<true> all;
  REQUIRE(all.prepare(kFs, 32, &ex) == bdsm::Status::ok);
  all.process(l.data(), r.data(), 32);
  CHECK(ex.last == 4);
}

// Claim: a block that the executor refuses to open runs with one participant, is counted, and is not closed,
// since it was not opened; its successor is opened again once the executor lets it. Method: an executor whose
// end_block does nothing for a while, so that its block stays open.
TEST_CASE("Engine: a block the executor refuses runs with one participant, and is counted",
          "[engine][threads]") {
  auto p = std::make_unique<Probe>();
  RecordingExecutor ex(4);
  REQUIRE(p->prepare(kFs, 32, &ex) == bdsm::Status::ok);
  p->jobs = true;
  p->needs = 4;
  std::array<float, 32> l{};
  std::array<float, 32> r{};
  ex.keep_open = true;
  for (int b = 0; b < 3; ++b) {
    p->process(l.data(), r.data(), 32);
    CHECK(p->seen == (b == 0 ? 4 : 1));
  }
  CHECK(p->refused_blocks() == 2);
  CHECK(p->opened_blocks() == 1);
  CHECK(ex.blocks == 1);
  CHECK(ex.closes == 1);
  ex.keep_open = false;
  ex.end_block();
  p->process(l.data(), r.data(), 32);
  CHECK(p->seen == 4);
  CHECK(ex.blocks == 2);
  p->reset();
  REQUIRE(p->prepare(kFs, 32, &ex) == bdsm::Status::ok);
  CHECK(p->refused_blocks() == 2);  // since construction
}

// The stub engine behind BDSM Piano.

namespace {

using bdsm::engine::StubPiano;

enum class Side { separate, in_place, none, left_only };

/// Renders `total` samples of `s` through a fresh StubPiano with blocks of the sizes
/// `next_block` gives (0 allowed). The sidechain is noise, different on each channel.
Stereo render(const std::vector<Timed>& s, std::uint64_t total, const std::function<int()>& next_block,
              Side side = Side::separate) {
  auto eng = std::make_unique<StubPiano>();
  REQUIRE(eng->prepare(kFs, 512) == bdsm::Status::ok);
  const Stereo noise = bdsmtest::engine::sidechain(total);
  Stereo out{std::vector<float>(total, 99.0F), std::vector<float>(total, 99.0F)};
  std::uint64_t t0 = 0;
  std::size_t e = 0;
  while (t0 < total) {
    const auto n =
        static_cast<int>(std::min<std::uint64_t>(static_cast<std::uint64_t>(next_block()), total - t0));
    push_block(*eng, s, e, t0, n);
    float* ol = out.l.data() + t0;
    float* orr = out.r.data() + t0;
    const float* il = noise.l.data() + t0;
    const float* ir = noise.r.data() + t0;
    switch (side) {
      case Side::separate:
        eng->process(il, ir, ol, orr, n);
        break;
      case Side::in_place:
        std::copy(il, il + n, ol);
        std::copy(ir, ir + n, orr);
        eng->process(ol, orr, ol, orr, n);
        break;
      case Side::none:
        eng->process(ol, orr, n);
        break;
      case Side::left_only:
        eng->process(il, nullptr, ol, orr, n);
        break;
    }
    t0 += static_cast<std::uint64_t>(n);
  }
  REQUIRE(e == s.size());
  REQUIRE(eng->sample_time() == total);
  REQUIRE(eng->dropped_events() == 0);
  return out;
}

}  // namespace

TEST_CASE("B24 the output does not depend on how the stream is split into blocks", "[engine][B24]") {
  const std::uint64_t total = 96000;
  const auto s = score();
  REQUIRE(s.back().t < total);
  const auto whole = [&] { return static_cast<int>(total); };
  const Stereo ref = render(s, total, whole);
  CHECK(std::any_of(ref.l.begin(), ref.l.end(), [](float x) { return std::fabs(x) > 0.01F; }));
  CHECK(first_difference(ref.l, ref.r) < total);  // each channel carries its own sidechain

  const auto same = [&](const Stereo& o, const Stereo& want) {
    CHECK(first_difference(o.l, want.l) == total);
    CHECK(first_difference(o.r, want.r) == total);
  };
  for (const int block : {1, 7, 32, 128, 1024}) {
    INFO("block size " << block);
    same(render(s, total, [&] { return block; }), ref);
  }
  for (const unsigned seed : {1U, 2U, 3U}) {
    INFO("random splits, seed " << seed);
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> size(1, 300);
    same(render(s, total, [&] { return size(rng); }), ref);
  }
  {
    INFO("blocks of 64 with the sidechain passed in place (in == out)");
    same(render(s, total, [] { return 64; }, Side::in_place), ref);
  }
  {
    INFO("zero-length blocks between the others");
    bool zero = false;
    same(render(s, total, [&] { return (zero = !zero) ? 0 : 100; }), ref);
  }
  for (const Side side : {Side::none, Side::left_only}) {
    INFO("sidechain mode " << static_cast<int>(side));
    const Stereo one = render(s, total, whole, side);
    for (const int block : {1, 7, 1024}) {
      INFO("block size " << block);
      same(render(s, total, [&] { return block; }, side), one);
    }
  }
  {
    INFO("the comparison sees a note-on moved by one sample: the sine starts at phase 0");
    auto moved = s;
    for (Timed& e : moved) {
      if (e.t == 70000) e.t = 70001;
    }
    CHECK(first_difference(render(moved, total, whole).l, ref.l) == 70001);
  }
  {
    INFO("and a parameter change moved by one sample: it acts on its own sample");
    auto moved = s;
    for (Timed& e : moved) {
      if (e.t == 15003) e.t = 15004;
    }
    CHECK(first_difference(render(moved, total, whole).l, ref.l) == 15003);
  }
}

// Claim: the stub rendered as a job has the serial render's bits, in blocks of any size and any split: on the
// serial executor, also when it refuses the jobs from the middle of the stream on, and on one that lets every
// count of participants open while the calling thread runs all the units; each sub-block was a job, for no
// more participants than its block has; and so has the keys' sum, below what an output shows. Method: two
// scores, one with dozens of keys down, against the serial render of each; then a null test.
TEST_CASE("StubPiano: the job on the calling thread has the serial render's bits", "[engine][threads][B24]") {
  const std::uint64_t total = 96000;
  const Stereo side = bdsmtest::engine::sidechain(total);
  const auto nothing = [](int /*n*/) {};
  for (const bool busy : {false, true}) {
    INFO((busy ? "the busy score" : "the written score"));
    const auto s = busy ? bdsmtest::engine::busy_score(1, total) : score();
    auto serial = std::make_unique<StubPiano>();
    REQUIRE(serial->prepare(kFs, 512) == bdsm::Status::ok);
    int most_keys = 0;
    const Stereo ref = bdsmtest::engine::play(
        *serial, s, side, [] { return 512; }, nothing,
        [&](int /*n*/) { most_keys = std::max(most_keys, serial->sounding_keys()); });
    if (busy) CHECK(most_keys >= 30);
    bdsm::rt::SerialExecutor one;
    auto on_one = std::make_unique<StubPiano>();
    REQUIRE(on_one->prepare(kFs, 512, &one) == bdsm::Status::ok);
    REQUIRE(on_one->bind_executor<bdsm::rt::SerialSync>(one) == bdsm::Status::ok);
    std::mt19937 rng(3);
    std::uniform_int_distribution<int> size(0, 300);
    const Stereo a = bdsmtest::engine::play(*on_one, s, side, [&] { return size(rng); }, nothing, nothing);
    CHECK(first_difference(a.l, ref.l) == total);
    CHECK(first_difference(a.r, ref.r) == total);
    CHECK(on_one->refused_blocks() == 0);
    // An executor that runs out of generations in the middle: it refuses every job from there on, and the
    // serial render takes over, at any point of a note.
    bdsm::rt::SerialExecutor ending(bdsm::rt::kMaxGeneration - total / 64);
    auto on_ending = std::make_unique<StubPiano>();
    REQUIRE(on_ending->prepare(kFs, 512, &ending) == bdsm::Status::ok);
    REQUIRE(on_ending->bind_executor<bdsm::rt::SerialSync>(ending) == bdsm::Status::ok);
    const Stereo c = bdsmtest::engine::play(*on_ending, s, side, [&] { return size(rng); }, nothing, nothing);
    CHECK(ending.generation() == bdsm::rt::kMaxGeneration);
    CHECK(first_difference(c.l, ref.l) == total);
    CHECK(first_difference(c.r, ref.r) == total);
    for (const int block : {1, 7, 32, 128, 1024}) {
      INFO("block size " << block);
      RecordingExecutor many(6);
      auto on_many = std::make_unique<StubPiano>();
      REQUIRE(on_many->prepare(kFs, 512, &many) == bdsm::Status::ok);
      REQUIRE(on_many->bind_executor<bdsm::rt::SpinWait>(many) == bdsm::Status::ok);
      const Stereo b = bdsmtest::engine::play(
          *on_many, s, side, [&] { return block; },
          [&](int /*n*/) { on_many->set_participants(1 + size(rng) % 6, Engine::Count::exactly); }, nothing);
      CHECK(first_difference(b.l, ref.l) == total);
      CHECK(first_difference(b.r, ref.r) == total);
      // A job per sub-block: at least one per control period and one per block (one per sample at block 1).
      CHECK(many.jobs >= total / static_cast<std::uint64_t>(std::min(block, 32)));
      CHECK(many.over == 0);
      CHECK(many.shared > many.blocks / 2);
      CHECK(on_many->refused_blocks() == 0);
    }
  }
  INFO("the sum's low bits, which no output shows (engine_fixture.hpp's null test)");
  const bdsmtest::engine::NullTest take = bdsmtest::engine::null_test(9, total);
  RecordingExecutor ex(6);
  auto eng = std::make_unique<StubPiano>();
  REQUIRE(eng->prepare(kFs, 512, &ex) == bdsm::Status::ok);
  REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
  eng->set_participants(6, Engine::Count::exactly);
  const Stereo low =
      bdsmtest::engine::play(*eng, take.score, take.side, [] { return 100; }, nothing, nothing);
  CHECK(first_difference(low.l, take.low.l) == total);
  CHECK(first_difference(low.r, take.low.r) == total);
  CHECK(ex.jobs >= total / 32);
}

// Claim: blocks that the executor refuses have the serial render's bits with a job bound too: each
// sub-block's job runs on one participant, inside the block left open. Method: an executor that leaves every
// third block open for the length of two more, against the serial render.
TEST_CASE("StubPiano: refused blocks have the serial render's bits", "[engine][threads]") {
  const std::uint64_t total = 24000;
  const auto s = bdsmtest::engine::busy_score(3, total);
  const Stereo side = bdsmtest::engine::sidechain(total);
  const auto nothing = [](int /*n*/) {};
  auto serial = std::make_unique<StubPiano>();
  REQUIRE(serial->prepare(kFs, 512) == bdsm::Status::ok);
  const Stereo ref = bdsmtest::engine::play(*serial, s, side, [] { return 512; }, nothing, nothing);
  RecordingExecutor ex(4);
  auto eng = std::make_unique<StubPiano>();
  REQUIRE(eng->prepare(kFs, 512, &ex) == bdsm::Status::ok);
  REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
  eng->set_participants(4, Engine::Count::exactly);
  int block = 0;
  const Stereo out = bdsmtest::engine::play(
      *eng, s, side, [] { return 100; }, [&](int /*n*/) { ex.keep_open = block % 3 == 0; },
      [&](int /*n*/) {
        ++block;
        if (block % 3 == 0) ex.end_block();  // the one left open two blocks ago
      });
  CHECK(first_difference(out.l, ref.l) == total);
  CHECK(first_difference(out.r, ref.r) == total);
  CHECK(eng->refused_blocks() == 2 * total / 300);
  CHECK(ex.jobs >= total / 32);
}

// Claim: the job is bound only by its own prepare()'s executor, after it: before, without one, or with
// another, bind_executor is refused and the stub renders serially, never touching an executor. A prepare()
// waits for the executor before it, and unbinds, also when it is given the same one again: until
// bind_executor is called again the render is serial. The job's memory is enough for an executor of as many
// participants as a job plan may have; one that allows more fails prepare(). Method: a recording executor's
// counts through these calls, and the output against the serial render's.
TEST_CASE("StubPiano: who may bind the job, and when it is let go", "[engine][threads]") {
  const std::uint64_t total = 9600;
  const auto s = bdsmtest::engine::busy_score(2, total);
  const Stereo side = bdsmtest::engine::sidechain(total);
  const auto nothing = [](int /*n*/) {};
  auto eng = std::make_unique<StubPiano>();
  RecordingExecutor a(4);
  RecordingExecutor b(4);
  CHECK(eng->bind_executor<bdsm::rt::SpinWait>(a) == bdsm::Status::not_ready);
  REQUIRE(eng->prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(eng->bind_executor<bdsm::rt::SpinWait>(a) == bdsm::Status::not_ready);
  eng->set_participants(4, Engine::Count::exactly);
  const auto run = [&] { return bdsmtest::engine::play(*eng, s, side, [] { return 64; }, nothing, nothing); };
  const Stereo ref = run();
  const auto same = [&](const Stereo& o) {
    CHECK(first_difference(o.l, ref.l) == total);
    CHECK(first_difference(o.r, ref.r) == total);
  };
  REQUIRE(eng->prepare(kFs, 64, &a) == bdsm::Status::ok);
  CHECK(eng->bind_executor<bdsm::rt::SpinWait>(b) == bdsm::Status::invalid_argument);
  same(run());  // prepared for an executor, not bound: serial
  CHECK(a.blocks + a.jobs + b.blocks + b.jobs == 0);
  REQUIRE(eng->prepare(kFs, 64, &a) == bdsm::Status::ok);
  REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(a) == bdsm::Status::ok);
  same(run());
  CHECK(a.blocks == total / 64);
  CHECK(a.jobs >= total / 32);
  const std::uint64_t jobs = a.jobs;
  const int waited = a.quiesces;
  CHECK(eng->prepare(-1.0, 64, &b) == bdsm::Status::invalid_argument);
  CHECK(a.quiesces == waited);  // a refused prepare leaves the job where it was
  REQUIRE(eng->prepare(kFs, 64, &b) == bdsm::Status::ok);
  CHECK(a.quiesces > waited);
  same(run());
  CHECK(a.jobs == jobs);
  CHECK(b.blocks == 0);
  REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(b) == bdsm::Status::ok);
  REQUIRE(eng->prepare(kFs, 64) == bdsm::Status::ok);  // without an executor: serial again
  same(run());
  CHECK(b.blocks == 0);
  RecordingExecutor most(bdsm::rt::JobPlan::kMaxParticipants);
  REQUIRE(eng->prepare(kFs, 64, &most) == bdsm::Status::ok);
  REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(most) == bdsm::Status::ok);
  same(run());
  const std::uint64_t bound = most.jobs;
  CHECK(bound >= total / 32);
  REQUIRE(eng->prepare(kFs, 64, &most) == bdsm::Status::ok);  // the same one, and no longer bound to it
  same(run());
  CHECK(most.jobs == bound);
  RecordingExecutor huge(bdsm::rt::JobPlan::kMaxParticipants + 1);
  CHECK(eng->prepare(kFs, 64, &huge) == bdsm::Status::invalid_argument);
  CHECK_FALSE(eng->prepared());
}

// Claim: threads on demand give the stub one participant at 48 kHz, all 88 keys sounding, whatever the
// ceiling, so no worker is ever woken for it; and one more where its predicted work passes a quarter of the
// period, at 768 kHz with every key down (4 ns a key and sample: 1.08 quarters). Method: the participants of
// the blocks opened on a recording executor.
TEST_CASE("StubPiano: a light block asks for one participant", "[engine][threads]") {
  for (const double fs : {48000.0, 768000.0}) {
    INFO(fs << " Hz");
    RecordingExecutor ex(4);
    auto eng = std::make_unique<StubPiano>();
    REQUIRE(eng->prepare(fs, 256, &ex) == bdsm::Status::ok);
    REQUIRE(eng->bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
    std::array<float, 256> l{};
    std::array<float, 256> r{};
    eng->process(l.data(), r.data(), 256);
    CHECK(ex.last == 1);  // silent
    for (int key = 21; key <= 108; ++key) {
      const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(key), 100};
      REQUIRE(eng->push_midi(on.data(), 3, 0));
    }
    eng->process(l.data(), r.data(), 256);
    CHECK(ex.last == 1);  // the keys come after the question
    eng->process(l.data(), r.data(), 256);
    CHECK(eng->sounding_keys() == StubPiano::kKeys);
    CHECK(ex.last == (fs > 700000.0 ? 2 : 1));
    CHECK(ex.blocks == 3);
  }
}

TEST_CASE("I8 B24 with the safety limiter engaged the output still does not depend on the block split",
          "[engine][B24][I8]") {
  // +12 dB of output gain and a 24-key chord at velocity 127 drive the stub far over 0 dBFS
  // (up to 24 x 0.05 x 4 = 4.8 before the limiter); later the gain steps down through the knee
  // (the 10 ms smoother) and back up, with restrikes, the sidechain noise and CC120.
  std::vector<Timed> s{set(0, pp::output_gain_db, 12.0F), set(0, pp::sidechain_monitor, 1.0F)};
  for (int key = 36; key < 60; ++key)
    s.push_back(note_on(static_cast<std::uint64_t>(key - 36) * 37, key, 127));
  s.push_back(set(20000, pp::output_gain_db, -6.0F));
  s.push_back(note_on(25001, 72, 127));
  s.push_back(set(30007, pp::output_gain_db, 12.0F));
  s.push_back(note_on(35000, 40, 127));
  s.push_back(cc(40000, 120, 0));
  s.push_back(note_on(41023, 60, 127));
  std::stable_sort(s.begin(), s.end(), [](const Timed& a, const Timed& b) { return a.t < b.t; });
  const std::uint64_t total = 48000;
  const Stereo ref = render(s, total, [&] { return static_cast<int>(total); });

  const bdsm::output::SafetyLimiter lim;
  std::size_t over = 0;
  float peak = 0.0F;
  for (const std::vector<float>* ch : {&ref.l, &ref.r}) {
    for (const float x : *ch) {
      over += std::fabs(x) > lim.knee() ? 1 : 0;
      peak = std::max(peak, std::fabs(x));
    }
  }
  INFO(over << " samples above the knee, peak " << 20.0 * std::log10(static_cast<double>(peak)) << " dBFS");
  CHECK(over > 1000);  // the limiter's curve shaped these
  CHECK(peak <= 1.0F);
  CHECK(peak > 0.999F);

  const auto same = [&](const Stereo& o) {
    CHECK(first_difference(o.l, ref.l) == total);
    CHECK(first_difference(o.r, ref.r) == total);
  };
  for (const int block : {1, 7, 32, 128, 1024}) {
    INFO("block size " << block);
    same(render(s, total, [&] { return block; }));
  }
  for (const unsigned seed : {4U, 5U}) {
    INFO("random splits, seed " << seed);
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> size(0, 300);
    same(render(s, total, [&] { return size(rng); }));
  }
  {
    INFO("blocks of 64 with the sidechain passed in place (in == out)");
    same(render(s, total, [] { return 64; }, Side::in_place));
  }
}

TEST_CASE("Engine: a caller can split a block where the queue fills and lose nothing", "[engine][B24]") {
  // 3000 note-ons and offs at every sample of one 1500-sample block, against the same stream
  // with nothing refused: the caller processes up to a refused event and pushes the rest again.
  std::vector<Timed> s;
  for (std::uint64_t t = 0; t < 1500; ++t) {
    s.push_back(note_on(t, 21 + static_cast<int>(t % 88), 1 + static_cast<int>(t % 127)));
    s.push_back(note_off(t, 21 + static_cast<int>((t + 44) % 88)));
  }
  const auto ref = render(s, 1500, [] { return 200; });  // under the capacity per block

  auto eng = std::make_unique<StubPiano>();
  REQUIRE(eng->prepare(kFs, 1500) == bdsm::Status::ok);
  std::vector<float> l(1500);
  std::vector<float> r(1500);
  const Stereo side = bdsmtest::engine::sidechain(1500);  // as render() uses
  std::uint64_t t0 = 0;                                   // start of the rest of the host block
  std::size_t e = 0;
  int splits = 0;
  while (t0 < 1500) {
    std::uint64_t t1 = 1500;  // end of this sub-block
    for (; e < s.size(); ++e) {
      if (!eng->push_midi(s[e].b.data(), s[e].size, static_cast<int>(s[e].t - t0))) {
        t1 = s[e].t;
        ++splits;
        break;
      }
    }
    const auto n = static_cast<int>(t1 - t0);
    eng->process(side.l.data() + t0, side.r.data() + t0, l.data() + t0, r.data() + t0, n);
    t0 = t1;
  }
  CHECK(splits >= 2);
  CHECK(eng->dropped_events() == static_cast<std::uint64_t>(splits));
  CHECK(first_difference(l, ref.l) == l.size());
  CHECK(first_difference(r, ref.r) == r.size());
}

TEST_CASE("StubPiano: a message takes effect at its sample offset", "[engine][B24]") {
  StubPiano eng;
  REQUIRE(eng.prepare(kFs, 128) == bdsm::Status::ok);
  std::array<float, 128> l{};
  std::array<float, 128> r{};
  const std::array<std::uint8_t, 3> on{0x90, 69, 127};
  REQUIRE(eng.push_midi(on.data(), 3, 37));
  eng.process(l.data(), r.data(), 128);
  // The sine starts at phase 0: sample 37 is the first rendered with the key down, sample 38
  // the first that is not zero.
  CHECK(all_zero(l.data(), 38));
  CHECK(l[38] > 0.0F);
  CHECK(l == r);
  CHECK(eng.sounding_keys() == 1);
}

TEST_CASE("StubPiano: events at one offset keep their push order", "[engine][B24]") {
  std::array<float, 256> l{};
  std::array<float, 256> r{};
  const std::array<std::uint8_t, 3> on{0x90, 60, 100};
  const std::array<std::uint8_t, 3> off{0x80, 60, 0};

  StubPiano a;  // pushed out of order: on at 10, off at 200
  REQUIRE(a.prepare(kFs, 256) == bdsm::Status::ok);
  REQUIRE(a.push_midi(off.data(), 3, 200));
  REQUIRE(a.push_midi(on.data(), 3, 10));
  a.process(l.data(), r.data(), 256);
  CHECK(l[100] != 0.0F);
  CHECK(a.sounding_keys() == 1);  // still releasing

  StubPiano b;  // on then off at one sample: silent
  REQUIRE(b.prepare(kFs, 256) == bdsm::Status::ok);
  REQUIRE(b.push_midi(on.data(), 3, 10));
  REQUIRE(b.push_midi(off.data(), 3, 10));
  b.process(l.data(), r.data(), 256);
  CHECK(all_zero(l.data(), l.size()));
  CHECK(b.sounding_keys() == 0);

  StubPiano c;  // off then on at one sample: sounds
  REQUIRE(c.prepare(kFs, 256) == bdsm::Status::ok);
  REQUIRE(c.push_midi(off.data(), 3, 10));
  REQUIRE(c.push_midi(on.data(), 3, 10));
  c.process(l.data(), r.data(), 256);
  CHECK(c.sounding_keys() == 1);
}

TEST_CASE("StubPiano plays A4 at 440 Hz and its peak level at every supported rate", "[engine]") {
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    INFO("fs " << fs);
    StubPiano eng;
    REQUIRE(eng.prepare(fs, 512) == bdsm::Status::ok);
    const std::array<std::uint8_t, 3> on{0x90, 69, 127};
    REQUIRE(eng.push_midi(on.data(), 3, 0));
    const auto n = static_cast<std::size_t>(fs * 1.2);
    std::vector<float> l(n);
    std::vector<float> r(n);
    eng.process(l.data(), r.data(), static_cast<int>(n));
    // Rising zero crossings over the second after the attack, interpolated.
    const auto a = static_cast<std::size_t>(fs * 0.1);
    const std::size_t b = a + static_cast<std::size_t>(fs);
    double first = -1.0;
    double last = -1.0;
    int crossings = 0;
    float peak = 0.0F;
    for (std::size_t i = a; i < b; ++i) {
      peak = std::max(peak, std::fabs(l[i]));
      if (l[i - 1] < 0.0F && l[i] >= 0.0F) {
        const double t = static_cast<double>(i - 1) + static_cast<double>(l[i - 1] / (l[i - 1] - l[i]));
        if (first < 0.0) first = t;
        last = t;
        ++crossings;
      }
    }
    const double f_hz = (crossings - 1) * fs / (last - first);
    CHECK_THAT(f_hz, Catch::Matchers::WithinAbs(440.0, 1e-3));
    CHECK_THAT(peak, Catch::Matchers::WithinRel(static_cast<float>(StubPiano::kPeakLevel), 1e-4F));
  }
}

TEST_CASE("StubPiano: every key at every rate stays finite; keys at or above 0.45 fs stay silent",
          "[engine]") {
  StubPiano eng;
  for (const double fs : {8000.0, 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
    INFO("fs " << fs);
    REQUIRE(eng.prepare(fs, 0) == bdsm::Status::ok);
    for (int key = 0; key <= 127; ++key) {
      const std::array<std::uint8_t, 3> k{0x90, static_cast<std::uint8_t>(key), 127};
      REQUIRE(eng.push_midi(k.data(), 3, 0));
    }
    std::vector<float> bl(4096);
    std::vector<float> br(4096);
    eng.process(bl.data(), br.data(), 4096);  // n > max_block is fine
    CHECK(std::all_of(bl.begin(), bl.end(), [](float x) { return std::isfinite(x) && std::fabs(x) < 5.0F; }));
    int audible = 0;
    for (int key = 21; key <= 108; ++key) audible += 440.0 * std::exp2((key - 69) / 12.0) < 0.45 * fs ? 1 : 0;
    CHECK(eng.sounding_keys() == audible);
    if (fs == 8000.0) CHECK(audible == 85);  // A#7 to C8 are silent at 8 kHz
  }
}

TEST_CASE("StubPiano: sustain holds, releases fade to silence, CC120, CC121 and CC123", "[engine]") {
  StubPiano eng;
  REQUIRE(eng.prepare(kFs, 4800) == bdsm::Status::ok);
  std::vector<float> l(4800);
  std::vector<float> r(4800);
  auto push = [&](std::array<std::uint8_t, 3> m) { REQUIRE(eng.push_midi(m.data(), 3, 0)); };
  auto run = [&] { eng.process(l.data(), r.data(), 4800); };  // 100 ms
  auto silent = [&] { return all_zero(l.data(), l.size()); };

  push({0xB3, 64, 127});  // any channel
  push({0x90, 60, 100});
  push({0x80, 60, 0});
  run();
  run();
  CHECK(eng.sustain_down());
  CHECK(eng.sounding_keys() == 1);  // held by the pedal
  push({0xB0, 64, 63});
  run();  // 50 ms release inside these 100 ms
  CHECK_FALSE(eng.sustain_down());
  CHECK(eng.sounding_keys() == 0);
  run();
  CHECK(silent());

  push({0xB0, 64, 64});  // CC121 resets the pedal and releases what it held
  push({0x90, 62, 100});
  push({0x80, 62, 0});
  run();
  CHECK(eng.sounding_keys() == 1);
  push({0xB0, 121, 0});
  run();
  CHECK_FALSE(eng.sustain_down());
  CHECK(eng.sounding_keys() == 0);

  push({0x90, 60, 100});
  push({0x90, 64, 100});
  run();
  push({0xB0, 123, 0});  // all notes off: released
  run();
  CHECK(eng.sounding_keys() == 0);

  push({0x90, 60, 100});
  run();
  push({0xB0, 120, 0});  // all sound off: silent at once
  run();
  CHECK(eng.sounding_keys() == 0);
  CHECK(silent());

  push({0x90, 20, 100});  // outside 21-108
  push({0x90, 109, 100});
  run();
  CHECK(eng.sounding_keys() == 0);
  CHECK(silent());
}

TEST_CASE("B28 StubPiano: output gain and the sidechain monitor, each change at its sample",
          "[engine][B28]") {
  StubPiano eng;
  REQUIRE(eng.prepare(kFs, 4800) == bdsm::Status::ok);
  REQUIRE(eng.set_param(pp::output_gain_db, -6.0F));  // before the first sample: no ramp
  std::vector<float> in(4800, 0.25F);
  std::vector<float> l(4800);
  std::vector<float> r(4800);
  eng.process(in.data(), in.data(), l.data(), r.data(), 4800);
  CHECK(all_zero(l.data(), l.size()));  // monitor off

  REQUIRE(eng.set_param("sidechain_monitor", 1.0F));
  eng.process(in.data(), in.data(), l.data(), r.data(), 4800);
  const float g = std::pow(10.0F, -6.0F / 20.0F);
  CHECK(l[0] < 0.25F * g * 0.01F);                                    // ramps in (10 ms time constant)
  CHECK_THAT(l[4799], Catch::Matchers::WithinRel(0.25F * g, 1e-4F));  // 10 time constants
  CHECK(l == r);

  // In place, one channel each: the sidechain buffers are the outputs.
  std::vector<float> io_l(4800, 0.25F);
  std::vector<float> io_r(4800, -0.25F);
  eng.process(io_l.data(), io_r.data(), io_l.data(), io_r.data(), 4800);
  CHECK_THAT(io_l[4799], Catch::Matchers::WithinRel(0.25F * g, 1e-6F));  // 20 time constants in
  CHECK_THAT(io_r[4799], Catch::Matchers::WithinRel(-0.25F * g, 1e-6F));

  // A change at offset 100 leaves the first 100 samples alone and moves the 101st.
  eng.process(in.data(), in.data(), l.data(), r.data(), 4800);  // settle
  const float settled = l[4799];
  REQUIRE(eng.set_param(pp::output_gain_db, 0.0F, 100));
  eng.process(in.data(), in.data(), l.data(), r.data(), 200);
  CHECK(std::all_of(l.begin(), l.begin() + 100, [&](float x) { return x == settled; }));
  CHECK(l[100] > settled);
}

TEST_CASE("StubPiano: reset silences at once, restarts time and keeps the parameters", "[engine]") {
  StubPiano eng;
  REQUIRE(eng.prepare(kFs, 256) == bdsm::Status::ok);
  REQUIRE(eng.set_param(pp::output_gain_db, -12.0F));
  const std::array<std::uint8_t, 3> on{0x90, 69, 127};
  const std::array<std::uint8_t, 3> pedal{0xB0, 64, 127};
  REQUIRE(eng.push_midi(pedal.data(), 3, 0));
  REQUIRE(eng.push_midi(on.data(), 3, 0));
  std::array<float, 256> l{};
  std::array<float, 256> r{};
  eng.process(l.data(), r.data(), 256);
  CHECK(eng.sounding_keys() == 1);
  REQUIRE(eng.push_midi(on.data(), 3, 10));  // dropped by reset()
  eng.reset();
  CHECK(eng.sounding_keys() == 0);
  CHECK_FALSE(eng.sustain_down());
  CHECK(eng.sample_time() == 0);
  CHECK(eng.param(pp::output_gain_db) == -12.0F);
  eng.process(l.data(), r.data(), 256);
  CHECK(all_zero(l.data(), l.size()));

  // After reset() the stub plays as after prepare(), at the kept gain: bit for bit.
  StubPiano fresh;
  REQUIRE(fresh.prepare(kFs, 256) == bdsm::Status::ok);
  REQUIRE(fresh.set_param(pp::output_gain_db, -12.0F));
  std::array<float, 256> fl{};
  std::array<float, 256> fr{};
  eng.reset();
  REQUIRE(eng.push_midi(on.data(), 3, 3));
  REQUIRE(fresh.push_midi(on.data(), 3, 3));
  eng.process(l.data(), r.data(), 256);
  fresh.process(fl.data(), fr.data(), 256);
  CHECK(l == fl);
  CHECK_FALSE(all_zero(l.data(), l.size()));
}

TEST_CASE("StubPiano takes the whole BDSM Piano table, by index and by ID; values survive prepare",
          "[engine][B26]") {
  const auto& table = bdsm::engine::piano::kParams;
  StubPiano eng;
  REQUIRE(eng.params().size() == table.size());
  CHECK(eng.params().data() == table.data());
  for (std::size_t i = 0; i < table.size(); ++i) {
    INFO(table[i].id);
    CHECK(eng.find_param(table[i].id) == static_cast<int>(i));
    CHECK(eng.param(static_cast<int>(i)) == table[i].def);
  }
  REQUIRE(eng.prepare(kFs, 64) == bdsm::Status::ok);
  CHECK(eng.set_param("output_gain_db", -6.04F));
  CHECK(eng.param(pp::output_gain_db) == -6.04F);
  CHECK(eng.set_param(pp::sidechain_monitor, 0.7F));
  CHECK(eng.param(pp::sidechain_monitor) == 1.0F);
  CHECK(eng.set_param("segment_resistance_kg_s", 500.0F));  // reserved IDs are accepted
  CHECK(eng.set_param("string_tension_scale", 1.25F));
  CHECK_FALSE(eng.set_param("no_such_param", 1.0F));
  CHECK_FALSE(eng.set_param(pp::count, 1.0F));
  REQUIRE(eng.prepare(96000.0, 64) == bdsm::Status::ok);
  CHECK(eng.param(pp::output_gain_db) == -6.04F);
  CHECK(eng.param(pp::sidechain_monitor) == 1.0F);
  CHECK(eng.param(pp::segment_resistance_kg_s) == 500.0F);
  CHECK(eng.param(pp::string_tension_scale) == 1.25F);
}
