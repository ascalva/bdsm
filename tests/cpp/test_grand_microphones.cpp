// -- Tests / GrandMicrophones: a piano with microphones, against the same thing put together by hand --------
// OBJECT:    engine/grand_microphones.hpp and mic_rig.hpp, through GrandPiano (use_microphones, set_mic_rig,
//            the microphones' parameters): what the four microphones make of a performance; how their travel
//            times count; the case at their places; the outputs that they have besides the mix; when they
//            sleep; a microphone that is moved; another piano in the place of the one that they hear; which
//            of their memory is kept in place; and what belongs to which soundboard.
// INVARIANT: the sound that these cases compare with is made here (ByHand): the live piano without a facade,
//            the filters and tables that have tests of their own, and the overview's formulas written out
//            sample by sample. The files are made up; nothing is read from the disk.
// ENFORCED:  test (these cases); those with threads in the tsan label, RUN_SERIAL (tests/cpp/CMakeLists.txt).
// SEE:       grand_microphones.hpp (the formulas); grand_live_fixture.hpp (the piano); mic_files_fixture.hpp
//            (the files); test_live_microphones.cpp, test_mic_builder.cpp, test_mic_placer.cpp and
//            test_mic_desk.cpp (the parts).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/live_microphones.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_placer.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "grand_change_fixture.hpp"
#include "grand_live_fixture.hpp"
#include "memory_keeper_fixture.hpp"
#include "mic_bytes_fixture.hpp"
#include "mic_files_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::engine::GrandMicrophones;
using bdsm::engine::GrandPiano;
using bdsm::engine::MicRig;
using bdsm::engine::MicTravel;
using bdsm::engine::usual_rig;
using bdsm::output::MicBuilder;
using bdsm::output::MicFilters;
using bdsm::output::MicHeard;
using bdsm::output::MicPlacer;
using bdsm::output::MicPlan;
using bdsm::output::Vec3;
using bdsmtest::MicBytes;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::engine::cc;
using bdsmtest::engine::kFs;
using bdsmtest::engine::note_off;
using bdsmtest::engine::note_on;
using bdsmtest::engine::play;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::grand_live::Alone;
using bdsmtest::grand_live::board;
using bdsmtest::grand_live::board_for;
using bdsmtest::grand_live::check_same;
using bdsmtest::grand_live::few_keys;
using bdsmtest::grand_live::kNotes;
using bdsmtest::grand_live::kPerformance;
using bdsmtest::grand_live::messages;
using bdsmtest::grand_live::performance;
using bdsmtest::grand_live::render;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;
namespace pp = bdsm::engine::piano::param;

constexpr int kMics = MicRig::kMics;
/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// The files, and the microphones by hand
// ===========================================================================================================

/// Those for the board that most cases play on.
const MicBytes& files() {
  static const MicBytes made(board());
  return made;
}

/// The output's level in all cases [dB]: made-up filters are louder than real ones, and the facade's limiter
/// has to stay out of what is compared.
constexpr double kOutputDb = -14.0;

/// What a case sets besides the rig: a number for each microphone, as the parameters have them.
struct Desk {
  std::array<double, kMics> level_db{0.0, 0.0, -4.0, -4.0};
  std::array<double, kMics> pan{-1.0, 1.0, -1.0, 1.0};
  std::array<double, kMics> trim_ms{};
  std::array<bool, kMics> mute{};
  double case_db = 0.0;
  /// To an instrument that has not played yet, so that all of it holds from the first sample on: the levels
  /// by themselves, the trims by the settle() that a front end calls after a prepare.
  void give(GrandPiano& grand) const {
    for (int m = 0; m < kMics; ++m) {
      const int first = pp::mic_a1_level_db + m * pp::mic_entries;
      REQUIRE(grand.set_param(first + pp::mic_level_db, static_cast<float>(level_db[at(m)])));
      REQUIRE(grand.set_param(first + pp::mic_pan, static_cast<float>(pan[at(m)])));
      REQUIRE(grand.set_param(first + pp::mic_trim_ms, static_cast<float>(trim_ms[at(m)])));
      REQUIRE(grand.set_param(first + pp::mic_mute, mute[at(m)] ? 1.0F : 0.0F));
    }
    REQUIRE(grand.set_param(pp::case_noise_level_db, static_cast<float>(case_db)));
    grand.reset();
    REQUIRE(grand.microphones()->settle() == Status::ok);
  }
};

/// The piano without a facade, its four microphones set up by hand, and the overview's formulas.
struct ByHand {
  ByHand(const MicRig& rig, const Desk& desk) : rig_(rig), desk_(desk), alone_(board()) {
    REQUIRE((of_board_.open(files().board) == Status::ok && of_air_.open(files().air) == Status::ok));
    // 1. The filters, the builder and the tables.
    MicPlan::Spec cut;
    cut.sample_rate = kFs, cut.patterns = MicBuilder::patterns(of_board_);
    room(MicPlan::required_bytes(cut), [&](bdsm::Arena& a) { return plan_.init(a, cut); });
    room(MicBuilder::required_bytes(of_board_, of_air_, plan_),
         [&](bdsm::Arena& a) { return builder_.init(a, of_board_, of_air_, plan_); });
    MicFilters::Spec spec;
    spec.plan = &plan_, spec.pattern = files().weight, spec.run = files().run;
    spec.mics = kMics, spec.tables = kMics + 1, spec.most_delay = kMost, spec.most_block = 64;
    room(bdsm::LiveMicrophones::required_bytes(alone_.live, spec, 1),
         [&](bdsm::Arena& a) { return mics_.init(a, *alone_.piano, alone_.live, spec, 1); });
    std::vector<std::byte> scratch(builder_.scratch() + 64);
    std::byte* const s = scratch.data() + (64 - reinterpret_cast<std::uintptr_t>(scratch.data()) % 64) % 64;
    REQUIRE(placer_.init(builder_, mics_.filters(), s) == Status::ok);
    for (int m = 0; m < kMics; ++m) {
      REQUIRE(placer_.make(m, rig.stand[at(m)].at, 0, s));
      REQUIRE(placer_.heard(m, heard_[at(m)]));
    }
    // 2. The tables' ways, known once a round has taken them; then the rule for them.
    MicFilters& f = mics_.filters();
    const std::vector<double> nothing(at(alone_.piano->listener_inputs()));
    while (!f.full()) f.put(nothing.data());
    f.begin(), f.run();
    double nearest = 1e9;
    for (int m = 0; m < kMics; ++m)
      if (rig.stand[at(m)].on) nearest = std::min(nearest, f.way(m));
    for (int m = 0; m < kMics; ++m) {
      const double off = rig.travel == MicTravel::nearest_first ? nearest
                         : rig.travel == MicTravel::aligned     ? f.way(m)
                                                                : 0.0;
      way_[at(m)] = std::clamp(f.way(m) - off + desk.trim_ms[at(m)] * kFs / 1000.0, 0.0, double{kMost});
      moved_[at(m)] = way_[at(m)] - f.way(m);
      f.set_offset(m, way_[at(m)] - f.way(m));
      f.set_on(m, rig.stand[at(m)].on);
    }
    mics_.clear();
    mics_.listen_to(*alone_.piano);
  }

  /// `samples` samples of `score`.
  Stereo play(const std::vector<Timed>& score, std::uint64_t samples) {
    // 1. Each microphone's board, and the case at the piano's own two.
    std::array<std::vector<double>, kMics> heard;
    for (auto& h : heard) h.resize(samples);
    std::array<std::vector<double>, 2> knocks{std::vector<double>(samples), std::vector<double>(samples)};
    const std::vector<bdsm::TimedMidi> all = messages(score);
    std::size_t next = 0;
    for (std::uint64_t t = 0; t < samples; t += 64) {
      const int n = static_cast<int>(std::min<std::uint64_t>(64, samples - t));
      std::vector<bdsm::TimedMidi> now;
      for (; next < all.size() && static_cast<std::uint64_t>(all[next].offset) < t + 64; ++next) {
        now.push_back(all[next]);
        now.back().offset -= static_cast<std::int32_t>(t);
      }
      bdsm::PianoTelemetry record;
      for (std::size_t j = 0; j < 2; ++j) record.case_noise[j] = &knocks[j][t];
      mics_.begin_buffer(1);
      alone_.piano->process(now.data(), static_cast<int>(now.size()), nullptr, nullptr, n, &record);
      std::array<double*, kMics> out{};
      for (std::size_t m = 0; m < kMics; ++m) out[m] = &heard[m][t];
      mics_.take(out.data(), n);
    }
    // 2. The desk: two numbers for each microphone.
    bool solo = false;
    for (const auto& s : rig_.stand) solo = solo || s.solo;
    Stereo sum{std::vector<float>(samples), std::vector<float>(samples)};
    std::vector<double> left(samples), right(samples);
    for (int m = 0; m < kMics; ++m) {
      const auto& stand = rig_.stand[at(m)];
      if (desk_.mute[at(m)] || (solo && !stand.solo)) continue;
      const double g = std::pow(10.0, desk_.level_db[at(m)] / 20.0) * (stand.flipped ? -1.0 : 1.0);
      const double angle = (1.0 + desk_.pan[at(m)]) * 0.25 * 3.14159265358979323846;
      const std::vector<double> p = with_case(m, heard[at(m)], knocks[at(m % 2)]);
      for (std::size_t t = 0; t < samples; ++t)
        left[t] += g * std::cos(angle) * p[t], right[t] += g * std::sin(angle) * p[t];
    }
    const double full = alone_.spec.mic_gain_per_pa / GrandPiano::kLiveLevel * GrandPiano::kMicsLevel *
                        std::pow(10.0, kOutputDb / 20.0);
    for (std::size_t t = 0; t < samples; ++t)
      sum.l[t] = static_cast<float>(full * left[t]), sum.r[t] = static_cast<float>(full * right[t]);
    return sum;
  }
  /// How far microphone m is from the middle of the case [m]: 1.45 m before the middle of the board, 15 cm
  /// below it.
  [[nodiscard]] double from_case(int m) const {
    const Vec3 p = heard_[at(m)].setting.place;
    return std::hypot(p.x - (0.5 * mic_fixture::kBoardLong - 1.45), p.y - 0.5 * mic_fixture::kBoardWide,
                      p.z + 0.15);
  }
  [[nodiscard]] double way(int m) const { return way_[at(m)]; }

 private:
  static constexpr int kMost = 1920;  ///< GrandMicrophones::kFarthestS at 48 kHz [samples]

  /// p = board + (r_0 / r) p_0(t - (r - r_0) / c), as loud and as late as the board's sound was made.
  std::vector<double> with_case(int m, std::vector<double> p, const std::vector<double>& knocks) const {
    if (!rig_.stand[at(m)].on) return p;
    const int j = m % 2;
    const double r = from_case(m), r0 = alone_.piano->case_noise().description().mic_distance_m[j];
    const double gain = std::pow(10.0, desk_.case_db / 20.0) * heard_[at(m)].gain * r0 / std::max(r, 0.3);
    // The piano gives its own microphone's sound late already. The board's sound comes 8 samples later than
    // its way says, because a delay reads between samples; so does this one.
    const double late = r / 343.0 * kFs + moved_[at(m)] - alone_.piano->case_delay(j);
    const auto behind = static_cast<std::size_t>(std::round(std::clamp(late, 0.0, double{kMost}))) + 8;
    for (std::size_t t = behind; t < p.size(); ++t) p[t] += gain * knocks[t - behind];
    return p;
  }
  /// `make(arena)` in an arena of its own.
  template <class Make>
  void room(std::size_t bytes, Make&& make) {
    REQUIRE(bytes > 0);
    memory_.push_back(std::make_unique<bdsm::HeapArena>(bytes));
    REQUIRE(make(*memory_.back()) == Status::ok);
  }

  MicRig rig_;
  Desk desk_;
  Alone alone_;
  bdsm::ModeTable of_board_, of_air_;
  std::vector<std::unique_ptr<bdsm::HeapArena>> memory_;
  MicPlan plan_;
  MicBuilder builder_;
  bdsm::LiveMicrophones mics_;
  MicPlacer placer_;
  std::array<MicHeard, kMics> heard_{};
  std::array<double, kMics> way_{}, moved_{};
};

/// An instrument with microphones, in a tuning (null: as its tables are), ready to play its first sample.
/// With two pools (`now`, and `later` for the board) it can be bound to them, and is not yet.
std::unique_ptr<GrandPiano> with_microphones(const MicRig& rig = usual_rig(),
                                             const MicBytes& its_files = files(),
                                             GrandPiano::SpecOf its_spec = &few_keys,
                                             const bdsm::PianoTuning* tuning = nullptr, RtPool* now = nullptr,
                                             RtPool* later = nullptr) {
  auto grand = std::make_unique<GrandPiano>(its_spec);
  grand->use_tuning(tuning);
  grand->use_live_board(board());
  grand->use_microphones(its_files.board, its_files.air);
  grand->set_mic_rig(rig);
  REQUIRE(grand->prepare(kFs, 512, now, later) == Status::ok);
  REQUIRE(grand->microphones() != nullptr);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  REQUIRE(grand->set_param(pp::output_gain_db, static_cast<float>(kOutputDb)));
  grand->reset();  // it acts before the first sample
  return grand;
}

/// A helper's work until there is nothing left to do.
void help(GrandMicrophones& mics) {
  std::vector<std::byte> room(mics.scratch_bytes() + 64);
  std::byte* const s = room.data() + (64 - reinterpret_cast<std::uintptr_t>(room.data()) % 64) % 64;
  int pieces = 0;
  while (mics.work(s) == MicPlacer::Work::done) REQUIRE(++pieces < 100000);
}

/// The loudest sample of both channels from `from` on.
double loudest(const Stereo& x, std::size_t from = 0) {
  double most = 0.0;
  for (std::size_t i = from; i < x.l.size(); ++i)
    most = std::max({most, std::fabs(static_cast<double>(x.l[i])), std::fabs(static_cast<double>(x.r[i]))});
  return most;
}
/// The largest difference between two of them from `from` on.
double apart(const Stereo& a, const Stereo& b, std::size_t from = 0) {
  double most = 0.0;
  for (std::size_t i = from; i < a.l.size(); ++i)
    most = std::max({most, std::fabs(static_cast<double>(a.l[i]) - static_cast<double>(b.l[i])),
                     std::fabs(static_cast<double>(a.r[i]) - static_cast<double>(b.r[i]))});
  return most;
}

/// The microphones' own outputs, besides the mix.
constexpr int kOwn = GrandMicrophones::kOwn;
/// Which of them a host asks for.
using Wanted = std::array<bool, kOwn>;
constexpr Wanted kEvery{true, true, true, true};  ///< every one

/// Every output of an instrument over one piece of time.
struct Outputs {
  Stereo main;                   ///< the mix
  std::array<Stereo, kOwn> own;  ///< the microphones' own; empty: nobody asked
};

/// few_keys(), softer: the microphones' own outputs have no gain that could keep them out of the limiter.
bdsm::PianoSpec soft_keys(double fs) noexcept {
  bdsm::PianoSpec spec = few_keys(fs);
  spec.mic_gain_per_pa *= 0.15;
  return spec;
}

/// `samples` samples of `score` through a prepared instrument, in blocks of the lengths next_block() gives,
/// with the outputs `wanted`. before(t) runs before the block that begins at sample t.
template <class NextBlock, class Before>
Outputs play_out(GrandPiano& grand, const std::vector<Timed>& score, std::uint64_t samples,
                 const Wanted& wanted, NextBlock&& next_block, Before&& before) {
  const auto room = [&] { return Stereo{std::vector<float>(samples), std::vector<float>(samples)}; };
  Outputs out;
  out.main = room();
  bdsm::engine::BlockBuffers io{.out_l = out.main.l.data(), .out_r = out.main.r.data()};
  for (std::size_t j = 0; j < out.own.size(); ++j)
    if (wanted[j]) out.own[j] = room(), io.further[j] = {out.own[j].l.data(), out.own[j].r.data()};
  std::size_t e = 0;
  for (std::uint64_t t = 0; t < samples;) {
    const int n =
        static_cast<int>(std::min<std::uint64_t>(static_cast<std::uint64_t>(next_block()), samples - t));
    before(t);
    bdsmtest::engine::push_block(grand, score, e, t, n);
    grand.process(io.from(static_cast<int>(t)), n);
    t += static_cast<std::uint64_t>(n);
  }
  REQUIRE(grand.limiter().stats().over_knee == 0);  // what is compared must not be the limiter's work
  return out;
}
/// The performance in blocks of 256.
Outputs play_out(GrandPiano& grand, const Wanted& wanted = kEvery) {
  return play_out(grand, performance(), kPerformance, wanted, [] { return 256; }, [](std::uint64_t /*t*/) {});
}

}  // namespace

// ===========================================================================================================
// The sound
// ===========================================================================================================

// Claim: the usual rig is ADR-0007's on the Steinway B's board: small omnis, two over the hammers looking
// down, two in the audience looking at the middle of the board, to a centimeter; all on, the nearest heard
// first.
TEST_CASE("grand microphones: the usual rig", "[grand_piano][mics]") {
  const MicRig rig = usual_rig();
  CHECK(rig.travel == MicTravel::nearest_first);
  for (const auto& s : rig.stand) {
    CHECK((s.on && !s.flipped && !s.solo && s.at.even && s.at.kind == bdsm::output::MicKind::small_omni));
  }
  CHECK((rig.stand[0].at.place == Vec3{0.02, 0.58, 0.28} && rig.stand[1].at.place == Vec3{0.02, 0.88, 0.28}));
  CHECK((rig.stand[0].at.aim == Vec3{0.0, 0.0, -1.0} && rig.stand[1].at.aim == Vec3{0.0, 0.0, -1.0}));
  CHECK((rig.stand[2].at.place == Vec3{0.40, 3.32, 0.80} && rig.stand[3].at.place == Vec3{0.80, 3.32, 0.80}));
  for (const std::size_t m : {std::size_t{2}, std::size_t{3}}) {
    const Vec3 to = rig.stand[m].at.place + rig.stand[m].at.aim;
    CHECK(bdsm::output::length(to - Vec3{0.7485, 0.6615, 0.0}) < 0.01);
  }
}

// Claim: an instrument knows the measures of the piano that its microphones' files are of, and every listed
// place of that piano may be taken: the one over the hammers is where they strike, the one at the open side a
// quarter of a meter outside it, the audience's two meters from the rim. A board whose outline is a
// millimeter off has the same places. Method: the small piano, once with a board that fills its rectangle and
// once with a bent one; and the Steinway B by its numbers.
TEST_CASE("grand microphones: the listed places of three pianos", "[grand_piano][mics]") {
  using bdsm::engine::kMicSpots;
  using bdsm::engine::MicSpot;
  using bdsm::engine::PianoPlan;
  using bdsm::engine::place_at;
  const bool bent = GENERATE(false, true);
  CAPTURE(bent);
  const MicBytes its_files(board(), bent);
  const std::unique_ptr<GrandPiano> grand = with_microphones(usual_rig(), its_files);
  const GrandMicrophones& mics = *grand->microphones();
  const PianoPlan plan = mics.plan();
  CHECK((plan.long_m == 2.10 && plan.wide_m == 1.45));
  CHECK(mics.outline_m().rows == (bent ? 8 : 0));
  // Half-way along the bent board its side runs from (0.76, 0.86) to (1.60, 0.75).
  CHECK(plan.strike_m == (bent ? 0.02 : 0.45));
  CHECK(std::abs(plan.side_m - (bent ? 0.86 - 0.11 * 0.29 / 0.84 : 1.45)) < 1e-12);

  for (int spot = 0; spot < kMicSpots; ++spot)
    for (const int side : {-1, 0, 1}) {
      const auto there = place_at(static_cast<MicSpot>(spot), side, plan);
      CAPTURE(spot, side);
      CHECK(mics.allowed(there.place) == there.place);
      CHECK(bdsm::output::length(there.aim) > 0.5);
    }
  CHECK(std::abs(place_at(MicSpot::hammers, 0, plan).place.x - plan.strike_m) < 0.0051);
  CHECK(std::abs(place_at(MicSpot::open_side, 0, plan).place.y - plan.side_m - 0.25) < 0.0051);
  CHECK(std::abs(place_at(MicSpot::audience, 0, plan).place.y - plan.wide_m - 2.0) < 0.0051);

  // The Steinway B's outline as its file has it, against the rounded numbers of the usual rig.
  constexpr PianoPlan kFile{1.49721542, 1.32320685, 0.02, 0.87147366};
  for (int spot = 0; spot < kMicSpots; ++spot)
    for (const int side : {-1, 0, 1}) {
      const auto one = place_at(static_cast<MicSpot>(spot), side),
                 other = place_at(static_cast<MicSpot>(spot), side, kFile);
      CAPTURE(spot, side);
      CHECK((one.place == other.place && one.aim == other.aim));
    }
}

// Claim: what comes out is the sum of the overview: for each microphone the board through its own filter and
// the case's knocks by 1 / r and by the way they have to go, both moved by the rule for the travel times and
// the trim; then level, pan, polarity, mute and solo. Method: four settings that between them use every
// switch and every rule, a microphone close to the case among them, against ByHand, to a millionth of the
// loudest sample (the instrument's output is a float).
TEST_CASE("grand microphones: the filters' own sound at the desk", "[grand_piano][mics]") {
  MicRig rig = usual_rig();
  Desk desk;
  const int which = GENERATE(0, 1, 2, 3);
  if (which == 1) {  // as far as they stand; a level, a pan, a trim and a polarity
    rig.travel = MicTravel::real;
    desk.level_db = {-6.0, 3.5, 0.0, -12.0}, desk.pan = {-0.4, 0.3, 0.0, 1.0},
    desk.trim_ms = {0.0, 0.5, 3.0, 0.0};
    desk.mute[1] = true, rig.stand[0].flipped = true;
  } else if (which == 2) {  // all at once; one is off, one would have to come before its string
    rig.travel = MicTravel::aligned;
    rig.stand[2].on = false, desk.trim_ms = {0.0, -2.0, 0.0, 7.0}, desk.case_db = 9.0;
  } else if (which == 3) {  // the nearest one off, two alone, one at the keyboard
    rig.stand[0].on = false, rig.stand[1].solo = rig.stand[3].solo = true;
    rig.stand[1].at.place = {-0.35, 0.70, 0.10}, rig.stand[3].at.even = false;
    rig.stand[3].at.pressure = 0.5, desk.pan = {0.0, -0.7, 0.0, 0.6};
  }
  CAPTURE(which);
  ByHand hand(rig, desk);
  if (which == 3) CHECK(hand.from_case(1) < 0.3);  // so near that the case gets no louder
  const Stereo ref = hand.play(performance(), kPerformance);
  const double most = loudest(ref);
  CAPTURE(most, hand.way(0), hand.way(1), hand.way(2), hand.way(3));
  REQUIRE((most > 1e-3 && most < 0.8));
  const std::unique_ptr<GrandPiano> grand = with_microphones(rig);
  desk.give(*grand);
  const Stereo got = render(*grand);
  CHECK(apart(got, ref) < 1e-6 * most);
}

// Claim: a microphone's sound is late by what its place, the rule and its trim say. Method: one hard note;
// the first sample above a thousandth of the loudest, with one microphone alone at two distances.
TEST_CASE("grand microphones: how the travel times count", "[grand_piano][mics]") {
  const std::vector<Timed> note{note_on(0, 60, 110)};
  const auto first = [&](MicTravel travel, double trim_ms) {
    MicRig rig = usual_rig();
    rig.travel = travel;
    for (int m = 0; m < 3; ++m) rig.stand[at(m)].solo = false;
    rig.stand[3].solo = true;  // in the audience; the pair over the hammers is nearer, and on
    Desk desk;
    desk.trim_ms[3] = trim_ms, desk.case_db = -60.0;
    const std::unique_ptr<GrandPiano> grand = with_microphones(rig);
    desk.give(*grand);
    const Stereo side{std::vector<float>(4000), std::vector<float>(4000)};
    const auto nothing = [](int /*n*/) {};
    const Stereo out = play(*grand, note, side, [] { return 256; }, nothing, nothing);
    const double floor = 1e-3 * loudest(out);
    int t = 0;
    while (std::fabs(static_cast<double>(out.r[at(t)])) < floor) ++t;
    return t;
  };
  const int real = first(MicTravel::real, 0.0), nearest = first(MicTravel::nearest_first, 0.0),
            aligned = first(MicTravel::aligned, 0.0);
  // The ways in whole samples: from this piano's rim to the audience, some 2 m, and 28 cm for the pair over
  // the hammers. The filters begin 72 samples after the force, so that pair is late in "real", and in
  // "nearest first" everybody with it.
  const Vec3 there = usual_rig().stand[3].at.place;
  const double far = std::floor(std::hypot(there.y - mic_fixture::kBoardWide, there.z) / 343.0 * kFs),
               near = std::floor(0.28 / 343.0 * kFs);
  CAPTURE(real, nearest, aligned, far, near);
  CHECK(std::fabs((nearest - aligned) - (far - near)) <= 2.0);
  CHECK(std::fabs((real - aligned) - (far - 72.0)) <= 2.0);
  CHECK(first(MicTravel::nearest_first, 4.0) == nearest + 192);  // 4 ms more
}

// Claim: the samples do not depend on the host's blocks. Method: the performance, with a level, a pan, a trim
// and a mute that move in the middle of it, in blocks of 512, 100, 7 and lengths by chance, on the main
// output and the pairs' own; the parameters stand in the score, at their own samples.
TEST_CASE("grand microphones: the same bits whatever the blocks", "[grand_piano][mics][identity]") {
  std::vector<Timed> score = performance();
  using bdsmtest::engine::set;
  score.push_back(set(1000, pp::mic_a1_level_db, -9.0F));
  score.push_back(set(1111, pp::mic_b1_trim_ms, 2.5F));
  score.push_back(set(1717, pp::mic_a2_pan, -0.5F));
  score.push_back(set(3003, pp::mic_b2_mute, 1.0F));
  score.push_back(set(3300, pp::case_noise_level_db, 6.0F));
  bdsmtest::engine::sort_score(score);
  const auto in_blocks = [&](auto&& length) {
    const std::unique_ptr<GrandPiano> grand = with_microphones(usual_rig(), files(), &soft_keys);
    return play_out(*grand, score, kPerformance, kEvery, length, [](std::uint64_t /*t*/) {});
  };
  const Outputs ref = in_blocks([] { return 512; });
  const auto check = [&](const Outputs& got) {
    check_same(got.main, ref.main), check_same(got.own[0], ref.own[0]), check_same(got.own[1], ref.own[1]);
  };
  std::mt19937 rng(3);
  check(in_blocks([] { return 100; }));
  check(in_blocks([] { return 7; }));
  check(in_blocks([&] { return static_cast<int>(rng() % 300); }));
}

/// What `grand` plays when it is woken without a note, between two blocks: three times a chord, everything
/// still, asleep; then it is told to stay awake (GrandPiano::linger_for), so many samples after a control
/// tick, and struck again two blocks later. `woken` is called after the first block of each time awake.
template <class Woken>
Stereo roused(GrandPiano& grand, const Woken& woken) {
  Stereo out;
  std::array<float, 512> l{}, r{};
  const auto push = [&](std::array<std::uint8_t, 3> m, int offset) {
    REQUIRE(grand.push_midi(m.data(), 3, offset));
  };
  const auto run = [&](int n) {
    grand.process(l.data(), r.data(), n);
    out.l.insert(out.l.end(), l.begin(), l.begin() + n);
    out.r.insert(out.r.end(), r.begin(), r.begin() + n);
  };
  for (const int past : {0, 7, 31}) {
    grand.linger_for(0.0);
    push({0x90, 60, 90}, 3), push({0x90, 24, 70}, 100);
    run(512);
    push({0x80, 60, 64}, 0), push({0x80, 24, 64}, 0), push({0xB0, 120, 0}, 0);
    for (int b = 0; b < 40 && !grand.live_piano()->asleep(); ++b) run(480);
    run(32 - static_cast<int>(grand.sample_time() % 32) + past);
    REQUIRE(grand.live_piano()->asleep());
    grand.linger_for(std::numeric_limits<double>::infinity());
    run(128);
    woken();
    run(128);
    push({0x90, 60, 80}, 0), push({0x90, 64, 80}, 77);
    for (int b = 0; b < 6; ++b) run(256);
    push({0xB0, 120, 0}, 0);
  }
  return out;
}

// Claim: nor on the threads. With the strings on one pool, and the board's passes and the microphones' rounds
// on another, the samples are those of one thread, however many threads each block has; workers of both did
// some of it. And a piano that is woken between two blocks goes on so in the very next one, which has all the
// threads that it may have. Method: as test_grand_piano_live.cpp's case of this kind; then roused().
TEST_CASE("grand microphones: the same bits on two groups of threads",
          "[grand_piano][mics][identity][tsan]") {
  const int cores = rt_participants(5);
  if (cores < 3) SKIP("fewer than three cores: no room for a worker in each group");
  // What one thread plays comes first, before the threads and their watchdog: there is nobody to watch in it,
  // and nothing in it ticks. At the end of the test it took a third of the whole time, and on a slow machine
  // of GitHub's, under AddressSanitizer, longer than the watchdog's minute (2026-12-29).
  const Stereo ref = render(*with_microphones());
  const Stereo alone = roused(*with_microphones(), [] {});
  CHECK(loudest(alone) > 1e-3);
  const int first = cores >= 4 ? 3 : 2, second = cores - first + 1;  // the caller is in both
  RtPool now(first, rt_timing());
  RtPool later(second, rt_timing());
  bool realtime = false;
  REQUIRE(bdsmtest::rt_pool::start_workers(now, first - 1, realtime));
  REQUIRE(bdsmtest::rt_pool::start_workers(later, second - 1, realtime));
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  REQUIRE(grand->prepare(kFs, 600, &now, &later) == Status::ok);
  REQUIRE(grand->bind_executor<RtPool::Wait>(now) == Status::ok);
  REQUIRE(grand->bind_ahead<RtPool::Wait>(later) == Status::ok);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  bdsmtest::Watchdog wd = guard("the microphones' threads", later);
  std::mt19937 rng(29);
  std::uint64_t by_second = 0;
  const TimeBound on(5.0 * kBoundS * kSlow);
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  do {
    const Stereo got = play(
        *grand, performance(), side, [&] { return 1 + static_cast<int>(rng() % 600); },
        [&](int /*n*/) {
          grand->set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(first)));
          grand->set_participants_ahead(1 + static_cast<int>(rng() % static_cast<unsigned>(second)));
        },
        [&](int /*n*/) {
          for (std::size_t w = 1; w < at(second); ++w) by_second += later.last_block().units[w];
          wd.tick();
        });
    check_same(got, ref);
    grand->reset();
  } while (by_second == 0 && on.left());
  CHECK(by_second > 0);

  grand->set_participants(first), grand->set_participants_ahead(second);
  const Stereo woken = roused(*grand, [&] {
    CHECK((now.last_block().participants == first && later.last_block().participants == second));
    wd.tick();
  });
  CHECK((grand->refused_blocks() == 0 && grand->refused_blocks_ahead() == 0));
  CHECK(grand->live_piano()->last_job_status() == Status::ok);
  grand->linger_for(0.0);
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // without either; the pools may go
  check_same(render(*grand), ref);
  check_same(woken, alone);
}

// ===========================================================================================================
// Outputs of their own
// ===========================================================================================================

// Claim: an output of the microphones' own has them as they are before the mix, with their polarity, their
// trim and the case, and without level, pan and the output's gain. So with the mix's levels and pans they add
// up to the main output (ADR-0007, test 9). The left microphone of a pair is on the left side alone, two on
// one side are added, an output that has none is silent; and whether a host asks for one of them changes no
// bit of the others. Method: a mix that uses everything a strip has, and its sum by hand, to a millionth of
// the loudest sample (the outputs are floats).
TEST_CASE("grand microphones: outputs of their own", "[grand_piano][mics]") {
  MicRig rig = usual_rig();
  rig.stand[1].flipped = true;
  rig.stand[0].to[3] = rig.stand[2].to[3] = true;  // both pairs' left ones into the third as well
  Desk desk;
  desk.level_db = {-6.0, 3.5, 0.0, -9.0}, desk.pan = {-0.4, 0.3, 0.0, 1.0};
  desk.trim_ms = {0.0, 0.5, 3.0, 0.0}, desk.case_db = 6.0;
  const std::unique_ptr<GrandPiano> grand = with_microphones(rig, files(), &soft_keys);
  desk.give(*grand);
  const Outputs all = play_out(*grand);
  double most = 0.0;
  for (const Stereo& pair : all.own) most = std::max(most, loudest(pair));

  // 1. The mix by hand, from the first two.
  double off = 0.0, off_there = 0.0;
  for (std::size_t t = 0; t < kPerformance; ++t) {
    double left = 0.0, right = 0.0;
    for (int m = 0; m < kMics; ++m) {
      const Stereo& pair = all.own[at(m / 2)];
      const double p = static_cast<double>(m % 2 == 0 ? pair.l[t] : pair.r[t]);
      const double g = std::pow(10.0, (desk.level_db[at(m)] + kOutputDb) / 20.0);
      const double angle = (1.0 + desk.pan[at(m)]) * 0.25 * 3.14159265358979323846;
      left += g * std::cos(angle) * p, right += g * std::sin(angle) * p;
    }
    off = std::max({off, std::fabs(left - static_cast<double>(all.main.l[t])),
                    std::fabs(right - static_cast<double>(all.main.r[t]))});
    const double two = static_cast<double>(all.own[0].l[t]) + static_cast<double>(all.own[1].l[t]);
    off_there = std::max(off_there, std::fabs(two - static_cast<double>(all.own[2].l[t])));
  }
  CAPTURE(most, off, off_there, loudest(all.main));
  REQUIRE((most > 1e-2 && loudest(all.main) > 1e-3));
  CHECK((off < 1e-6 * most && off_there < 1e-6 * most));

  // 2. Nothing where nobody stands.
  CHECK(std::all_of(all.own[2].r.begin(), all.own[2].r.end(), [](float x) { return x == 0.0F; }));
  CHECK(loudest(all.own[3]) == 0.0);

  // 3. One of them, and none.
  const auto again = [&](const Wanted& wanted) {
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    REQUIRE(grand->microphones()->settle() == Status::ok);
    return play_out(*grand, wanted);
  };
  const Outputs second = again({false, true, false, false});
  check_same(second.main, all.main), check_same(second.own[1], all.own[1]);
  check_same(again({}).main, all.main);
}

// Claim: a microphone that goes to no output is as good as one that is off: it is not heard, and the others'
// travel times forget it. One that goes to an output of its own only is as good as mute in the mix; its solo,
// which is the mix's, silences nobody there. Method: the nearest microphone, against an instrument in which
// it is off, and against one in which it is mute, bit for bit.
TEST_CASE("grand microphones: one that goes nowhere, and one that is not in the mix", "[grand_piano][mics]") {
  const auto played = [](const MicRig& rig, const Desk& desk) {
    const std::unique_ptr<GrandPiano> grand = with_microphones(rig, files(), &soft_keys);
    desk.give(*grand);
    return play_out(*grand);
  };
  MicRig usual = usual_rig();
  usual.stand[0].at.place.z = 0.14;  // nearer than the one beside it
  MicRig nowhere = usual, off = usual, not_in_mix = usual;
  nowhere.stand[0].to = {}, off.stand[0].on = false;
  const Outputs a = played(nowhere, Desk{}), b = played(off, Desk{});
  check_same(a.main, b.main), check_same(a.own[1], b.own[1]);
  CHECK(bdsmtest::engine::first_difference(a.own[0].r, b.own[0].r) == kPerformance);
  CHECK(std::all_of(a.own[0].l.begin(), a.own[0].l.end(), [](float x) { return x == 0.0F; }));

  not_in_mix.stand[0].to[0] = false, not_in_mix.stand[0].solo = true;
  Desk mute;
  mute.mute[0] = true;
  const Outputs c = played(not_in_mix, Desk{}), d = played(usual, mute);
  check_same(c.main, d.main), check_same(c.own[0], d.own[0]);
  CHECK(apart(c.main, a.main) > 1e-3 * loudest(a.main));  // the travel times still count it
}

// Claim: while notes ring a microphone joins an output, or leaves one, as softly as by a mute: by the desk's
// glide, from the control tick at which the rig comes. Method: a chord; one microphone joins an empty output,
// one leaves its pair's, one leaves the mix. The first two against the same microphone elsewhere times the
// glide's own formula, to a millionth; the third against an instrument on which it is muted at that sample,
// bit for bit.
TEST_CASE("grand microphones: an output changes hands while it plays", "[grand_piano][mics]") {
  std::vector<Timed> chord{note_on(0, 36, 90), note_on(10, 60, 100), note_on(20, 24, 80)};
  constexpr std::uint64_t kSamples = 30000, kChange = 8192;  // the glide ends some 13,300 samples later
  const auto blocks = [] { return 256; };
  MicRig then = usual_rig();
  then.stand[0].to[3] = true, then.stand[2].to[2] = false, then.stand[1].to[0] = false;
  const std::unique_ptr<GrandPiano> grand = with_microphones(usual_rig(), files(), &soft_keys);
  const Outputs got = play_out(*grand, chord, kSamples, kEvery, blocks, [&](std::uint64_t t) {
    if (t == kChange) grand->set_mic_rig(then);
  });
  chord.push_back(bdsmtest::engine::set(kChange, pp::mic_a2_mute, 1.0F));
  const Outputs muted = play_out(*with_microphones(usual_rig(), files(), &soft_keys), chord, kSamples, kEvery,
                                 blocks, [](std::uint64_t /*t*/) {});
  check_same(got.main, muted.main);
  check_same(got.own[0], muted.own[0]);

  const double s = 1.0 - std::exp(-1.0 / (bdsm::output::MicDesk::kSmoothingS * kFs));
  double part = 0.0, off = 0.0;  // how much of the way the glide has gone
  for (std::size_t t = 0; t < kSamples; ++t) {
    if (t >= kChange) part += s * (1.0 - part);
    const double joins = part * static_cast<double>(got.own[0].l[t]),
                 leaves = (1.0 - part) * static_cast<double>(muted.own[1].l[t]);
    off = std::max({off, std::fabs(joins - static_cast<double>(got.own[2].l[t])),
                    std::fabs(leaves - static_cast<double>(got.own[1].l[t]))});
  }
  const double most = loudest(got.own[0]);
  CAPTURE(most, off);
  CHECK((most > 1e-2 && off < 1e-6 * most));
  for (std::size_t t = kSamples - 1000; t < kSamples; ++t)
    REQUIRE((got.own[1].l[t] == 0.0F && got.own[2].l[t] == got.own[0].l[t]));  // it has arrived
}

// ===========================================================================================================
// What changes while it plays, and what sleeps
// ===========================================================================================================

// Claim: a microphone that is moved, turned, or changed for another kind while notes ring is heard at its new
// place soon after, without a jump on the way; and then the sound is the one it would have had from the
// start, since the notes go on and only the filters are other ones. shown() tells where it is heard. Method:
// a chord that is held; the rig changes after 1/6 s, a helper works between two blocks; 0.3 s later against
// ByHand with the new rig from the first sample on, and in between no step from sample to sample larger than
// twice the largest elsewhere.
TEST_CASE("grand microphones: a place that changes while it plays", "[grand_piano][mics]") {
  const std::vector<Timed> chord{note_on(0, 36, 90), note_on(10, 60, 100), note_on(20, 24, 80)};
  constexpr std::uint64_t kSamples = 30000;
  constexpr std::size_t kChange = 8192, kThere = kChange + 14400;
  MicRig then = usual_rig();
  then.stand[0].at.place = {1.2, 0.5, 0.35};
  then.stand[1].at.aim = {0.3, -1.0, 0.2}, then.stand[1].at.kind = bdsm::output::MicKind::small_cardioid;
  then.stand[2].on = false, then.stand[3].flipped = true;
  const Stereo ref = ByHand(then, Desk{}).play(chord, kSamples);
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  MicHeard heard;
  for (int m = 0; m < kMics; ++m) (void)grand->microphones()->shown(m, heard);
  const Stereo side{std::vector<float>(kSamples), std::vector<float>(kSamples)};
  std::uint64_t t = 0;
  const Stereo got = play(
      *grand, chord, side, [] { return 256; },
      [&](int n) {
        if (t == kChange) grand->set_mic_rig(then), help(*grand->microphones());
        t += static_cast<std::uint64_t>(n);
      },
      [](int /*n*/) {});
  const double most = loudest(ref, kThere);
  REQUIRE((most > 1e-4 && loudest(got) < 0.8));
  CHECK(apart(got, ref, kThere) < 1e-6 * loudest(ref));
  double before = 0.0, during = 0.0;
  for (std::size_t i = 1; i < kThere; ++i) {
    double& step = i < kChange ? before : during;
    step = std::max(step, std::fabs(static_cast<double>(got.l[i]) - static_cast<double>(got.l[i - 1])));
  }
  CAPTURE(before, during);
  CHECK(during < 2.0 * before);
  // Where they are heard: only those that have a new table say so.
  REQUIRE(grand->microphones()->shown(0, heard));
  CHECK((heard.setting.place == then.stand[0].at.place && heard.best));
  REQUIRE(grand->microphones()->shown(1, heard));
  CHECK(heard.setting.kind == bdsm::output::MicKind::small_cardioid);
  CHECK_FALSE((grand->microphones()->shown(0, heard) || grand->microphones()->shown(3, heard)));
}

// Claim: when the piano has fallen asleep the microphones ring on for as long as their filters are, and then
// sleep too; asleep they give silence, wake when a table comes, and hear the next note from its first sample
// on, as a new instrument would. Method: a short note, everything still, until awake() ends; the time it
// took; a place that changes; another note against the same one on a fresh instrument (the filters' blocks
// lie otherwise, so not to the bit).
TEST_CASE("grand microphones: asleep they cost nothing, and wake", "[grand_piano][mics]") {
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  GrandMicrophones& mics = *grand->microphones();
  CHECK_FALSE(mics.awake());
  std::array<float, 480> l{}, r{};
  const auto push = [](GrandPiano& g, std::array<std::uint8_t, 3> m, int offset) {
    REQUIRE(g.push_midi(m.data(), 3, offset));
  };
  push(*grand, {0x90, 60, 80}, 5);
  grand->process(l.data(), r.data(), 480);
  CHECK(mics.awake());
  push(*grand, {0x80, 60, 64}, 0),
      push(*grand, {0xB0, 120, 0}, 1);  // the key is up, or its strings ring along
  int blocks = 0, asleep = 0;
  while (mics.awake() && blocks < 1000) {
    grand->process(l.data(), r.data(), 480);
    ++blocks;
    if (grand->live_piano()->asleep()) ++asleep;
  }
  CAPTURE(blocks, asleep);
  REQUIRE_FALSE(mics.awake());
  // The response's three seconds and some 0.4 s for delays and fades, in blocks of 10 ms.
  CHECK((asleep >= 300 && asleep <= 350));
  for (int b = 0; b < 3; ++b) {
    grand->process(l.data(), r.data(), 480);
    CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0F; }));
    CHECK(std::all_of(r.begin(), r.end(), [](float x) { return x == 0.0F; }));
  }
  // Somebody moves a microphone: they wake until it has arrived.
  MicRig rig = usual_rig();
  rig.stand[3].at.place.x = 1.3;
  grand->set_mic_rig(rig);
  help(mics);
  grand->process(l.data(), r.data(), 480);
  CHECK(mics.awake());
  MicHeard heard;
  CHECK((mics.shown(3, heard) && heard.setting.place.x == 1.3));
  for (int b = 0; b < 35; ++b) grand->process(l.data(), r.data(), 480);
  CHECK_FALSE(mics.awake());
  // A note.
  const std::unique_ptr<GrandPiano> fresh = with_microphones(rig);
  std::array<float, 480> fl{}, fr{};
  push(*grand, {0x90, 36, 90}, 100), push(*fresh, {0x90, 36, 90}, 100);
  double most = 0.0, off = 0.0;
  for (int b = 0; b < 20; ++b) {
    grand->process(l.data(), r.data(), 480);
    fresh->process(fl.data(), fr.data(), 480);
    for (std::size_t i = 0; i < 480; ++i) {
      most = std::max(most, std::fabs(static_cast<double>(fl[i])));
      off = std::max(
          {off, std::fabs(static_cast<double>(l[i] - fl[i])), std::fabs(static_cast<double>(r[i] - fr[i]))});
    }
  }
  CAPTURE(most, off);
  CHECK((most > 1e-4 && off < 1e-6 * most));
}

// Claim: on the live board the piano lingers as long as the front end says, and its microphones listen
// meanwhile: this piano, the same one after another prepare, and one that takes its place; for ever, and one
// that sleeps wakes. On the simplified board it says nothing. Method: a short note and everything still; how
// long each then stays awake, in blocks of 10 ms, against one without a word about it. (Short times all: a
// second of this piano takes more than a minute under the sanitizers.)
TEST_CASE("grand microphones: a piano that lingers, and they with it", "[grand_piano][mics][change]") {
  using namespace bdsmtest::grand_change;
  constexpr double kForEver = std::numeric_limits<double>::infinity();
  constexpr int kLong = 15;  // blocks: a piano without a word is asleep before that
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  std::array<float, 480> l{}, r{};
  const auto stilled = [&](GrandPiano& g) {
    const std::array<std::uint8_t, 3> on{0x90, 60, 80}, off{0x80, 60, 64}, still{0xB0, 120, 0};
    REQUIRE((g.push_midi(on.data(), 3, 5) && g.push_midi(off.data(), 3, 479)));
    g.process(l.data(), r.data(), 480);
    REQUIRE(g.push_midi(still.data(), 3, 0));
  };
  // Blocks until the live board's piano sleeps; `longest` if it doesn't.
  const auto awake_for = [&](GrandPiano& g, int longest) {
    int b = 0;
    for (; b < longest && !g.live_piano()->asleep(); ++b) g.process(l.data(), r.data(), 480);
    return b;
  };
  stilled(*grand);
  const int usual = awake_for(*grand, 4 * kLong);
  CHECK((usual > 0 && usual < kLong && grand->lingers_for() == 0.0));

  grand->linger_for(0.1);
  stilled(*grand);
  CHECK(std::abs(awake_for(*grand, 4 * kLong) - usual - 10) <= 6);  // a look more or less, and a block
  CHECK(grand->microphones()->awake());

  // Told while it sleeps: awake before the next block, which therefore has all its threads.
  REQUIRE(grand->live_piano()->asleep());
  grand->linger_for(kForEver);
  CHECK_FALSE(grand->live_piano()->asleep());
  grand->process(l.data(), r.data(), 480);
  CHECK((!grand->live_piano()->asleep() && grand->microphones()->awake()));
  CHECK(awake_for(*grand, kLong) == kLong);
  // The same piano prepared again, and another one in its place.
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);
  CHECK(awake_for(*grand, kLong) == kLong);
  GrandPiano::Made made;
  const bdsm::PianoTuning low = meantone(415.0);
  REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
  REQUIRE(grand->change_now(made) == Status::ok);
  CHECK((awake_for(*grand, kLong) == kLong && grand->has_tuning(&low)));
  grand->linger_for(0.0);
  CHECK(awake_for(*grand, kLong) < kLong);

  // The simplified board.
  GrandPiano simple(&few_keys);
  simple.linger_for(kForEver);
  REQUIRE(simple.prepare(kFs, 512) == Status::ok);
  stilled(simple);
  for (int b = 0; b < kLong; ++b) simple.process(l.data(), r.data(), 480);
  CHECK(simple.piano()->asleep());
}

// Claim: a prepare() keeps the piano and its microphones, and a settle() after it makes what a project has
// changed since, so that a render has it from its first sample on, also if somebody has moved microphones
// about while no audio ran, until every table was taken. Method: a rig set between two renders, without a
// helper and after many others with one, against an instrument that had it from the beginning.
TEST_CASE("grand microphones: a render has the rig from its first sample on", "[grand_piano][mics]") {
  MicRig rig = usual_rig();
  rig.stand[1].at.place = {1.6, 1.0, 0.3}, rig.travel = MicTravel::real;
  const Stereo ref = render(*with_microphones(rig));
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  const GrandMicrophones* const mics = grand->microphones();
  const Stereo usual = render(*grand);
  CHECK(apart(usual, ref) > 1e-3 * loudest(ref));
  grand->set_mic_rig(rig);
  REQUIRE(grand->prepare(kFs, 128) == Status::ok);
  CHECK(grand->microphones() == mics);  // kept
  REQUIRE(grand->microphones()->settle() == Status::ok);
  check_same(render(*grand), ref);
  for (int k = 0; k < 12; ++k) {
    MicRig other = usual_rig();
    for (auto& s : other.stand) s.at.place.x += 0.02 * (k + 1);
    grand->set_mic_rig(other), help(*grand->microphones());
  }
  grand->set_mic_rig(rig);
  REQUIRE(grand->prepare(kFs, 128) == Status::ok);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  check_same(render(*grand), ref);
}

// ===========================================================================================================
// Which files, and the memory
// ===========================================================================================================

/// The usual microphones on an instrument that was built in this tuning (null: as its tables are).
std::unique_ptr<GrandPiano> in_tuning(const bdsm::PianoTuning* tuning, const MicRig& rig = usual_rig()) {
  return with_microphones(rig, files(), &few_keys, tuning);
}

/// The change of the next two cases, in blocks as long as `block()` says.
template <class Block>
void change_and_compare(Block&& block) {
  using namespace bdsmtest::grand_change;
  const bdsm::PianoTuning low = meantone(415.0);
  const std::uint64_t total = 9000;
  std::vector<Timed> score = performance();
  score.push_back(note_on(5500, 60, 70)), score.push_back(note_on(5900, 24, 80));
  const Stereo side{std::vector<float>(total), std::vector<float>(total)};
  const auto nothing = [](int /*n*/) {};
  const auto hundred = [] { return 100; };
  const auto grand = in_tuning(nullptr);
  const Played p = play_change(*grand, score, side, &low, 1700, block);
  INFO("asked at " << p.asked << ", taken up at " << p.taken);
  const std::size_t waiting = first_at(score, p.asked);
  // 1. Until the fade begins nothing is different.
  const std::vector<Timed> heard(score.begin(), score.begin() + static_cast<std::ptrdiff_t>(waiting));
  const Stereo was = play(*in_tuning(nullptr), heard, side, hundred, nothing, nothing);
  check_same(part(p.out, 0, p.fades), part(was, 0, p.fades));
  // 2. The fade is on all that is heard, and then there is silence.
  double worst = 0.0;
  for (std::uint64_t i = p.fades; i < p.silent; ++i) {
    const double w =
        1.0 - bdsm::smoothstep(static_cast<double>(i - p.fades + 1) / static_cast<double>(kFade));
    const double full = static_cast<double>(was.l[i]);
    worst = std::max(worst, std::fabs(static_cast<double>(p.out.l[i]) - w * full) - 1.2e-7 * std::fabs(full));
  }
  CHECK(worst < 1e-9);
  CHECK(loudest(part(p.out, p.silent, p.taken)) == 0.0);
  // 3. From there on it is an instrument that was built in the new tuning.
  const Stereo rest{std::vector<float>(total - p.taken), std::vector<float>(total - p.taken)};
  check_same(part(p.out, p.taken, total), play(*in_tuning(&low), heard_by_the_new(score, waiting, p.taken),
                                               rest, hundred, nothing, nothing));
}

// Claim: when another piano takes the place of the one that plays, the microphones go over to it: the fade is
// on all that they still hear, their filters' three seconds too, and from the new piano's first sample on
// their sound is the one of an instrument that was prepared with that tuning. Method (this case and the next,
// change_and_compare): the performance and a change in it, in blocks of 100 and of lengths by chance, against
// instruments that were never changed.
TEST_CASE("grand microphones: another piano in the old one's place", "[grand_piano][mics][change]") {
  change_and_compare([] { return 100; });
}
TEST_CASE("grand microphones: another piano in the old one's place, in blocks by chance",
          "[grand_piano][mics][change]") {
  std::mt19937 rng(41);
  change_and_compare([&rng] { return 1 + static_cast<int>(rng() % 300); });
}

// Claim: over a change of the piano the microphones stay where they stand, with their tables and their desk;
// and one that is moved while the audio thread has no piano is heard at its new place as at any other time.
// Method: a microphone that is moved and turned over in the silence, whose table a helper makes a while after
// the new piano has come: from 0.4 s after that on a note sounds as on an instrument that was set up so from
// the start.
TEST_CASE("grand microphones: one that moves while another piano is coming", "[grand_piano][mics][change]") {
  using namespace bdsmtest::grand_change;
  const bdsm::PianoTuning low = meantone(415.0);
  MicRig moved = usual_rig();
  moved.stand[1].at.place.y += 0.2, moved.stand[1].flipped = true;
  const std::uint64_t longer = 40000;
  const Stereo quiet{std::vector<float>(longer), std::vector<float>(longer)};
  const std::vector<Timed> both{note_on(0, 36, 70), note_on(4000, 60, 60)};  // the change ends the first
  const std::vector<Timed> second{both.back()};
  const auto nothing = [](int /*n*/) {};
  const auto hundred = [] { return 100; };
  const auto grand = in_tuning(nullptr);
  GrandPiano::Made made;
  REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
  CHECK(made.live->in_blocks());  // that work, 4 ms on the board of record, is not left to the audio thread
  std::uint64_t t = 0;
  int stage = 0;
  const Stereo got = play(
      *grand, both, quiet, hundred,
      [&](int /*n*/) {
        if (t == 1000) REQUIRE(grand->ask_for(made) == Status::ok);
      },
      [&](int n) {
        t += static_cast<std::uint64_t>(n);
        if (stage == 0 && grand->has_left()) grand->set_mic_rig(moved), stage = 1;
        if (stage == 1 && t >= 3000) {
          REQUIRE(grand->change(made) == Status::ok);
          stage = 2;
        }
        if (stage == 2 && t >= 5000) help(*grand->microphones()), stage = 3;
      });
  REQUIRE(stage == 3);
  const Stereo want =
      part(play(*in_tuning(&low, moved), second, quiet, hundred, nothing, nothing), 25000, longer);
  CHECK(loudest(want) > 1e-4);
  CHECK(apart(part(got, 25000, longer), want) < 1e-5 * loudest(want));
}

// Claim: where another piano is to come, the microphones' own outputs end as the mix does: from the same tick
// on, with the same weights, and behind their desks, so that a microphone which its trim holds back is not
// cut off in the middle; then they are silent. Method: two notes that ring and a change that is asked for and
// never made, against the same instrument that nobody asks; every output has a microphone, one is 10 ms late.
TEST_CASE("grand microphones: their own outputs fade with the mix", "[grand_piano][mics][change]") {
  using namespace bdsmtest::grand_change;
  constexpr std::uint64_t kSamples = 4000, kAsk = 1700;
  const bdsm::PianoTuning low = meantone(415.0);
  const std::vector<Timed> notes{note_on(0, 36, 90), note_on(200, 60, 80)};
  MicRig rig = usual_rig();
  for (const std::size_t m : {0U, 1U}) rig.stand[m].to[3] = rig.stand[m + 2].to[4] = true;
  Desk desk;
  desk.trim_ms = {10.0, 0.0, 0.0, 0.0};
  const auto played = [&](bool asked) {
    const std::unique_ptr<GrandPiano> grand = with_microphones(rig, files(), &soft_keys);
    desk.give(*grand);
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    const auto ask = [&](std::uint64_t t) {
      if (asked && t == kAsk) REQUIRE(grand->ask_for(made) == Status::ok);
    };
    Outputs out = play_out(*grand, notes, kSamples, kEvery, [] { return 100; }, ask);
    CHECK(grand->has_left() == asked);
    return out;
  };
  const Outputs was = played(false), now = played(true);
  constexpr std::uint64_t kFades = tick_at(kAsk), kSilent = kFades + kFade;
  const auto ends = [&](const Stereo& got, const Stereo& on) {
    REQUIRE(loudest(part(on, kFades, kSilent)) > 1e-4);  // there is something to fade
    check_same(part(got, 0, kFades), part(on, 0, kFades));
    double off = 0.0;
    for (std::uint64_t t = kFades; t < kSilent; ++t) {
      const double w = 1.0 - bdsm::smoothstep(static_cast<double>(t - kFades + 1) / double{kFade});
      off = std::max({off, std::fabs(static_cast<double>(got.l[t]) - w * static_cast<double>(on.l[t])),
                      std::fabs(static_cast<double>(got.r[t]) - w * static_cast<double>(on.r[t]))});
    }
    CHECK(off < 1e-6 * loudest(on));
    CHECK(loudest(part(got, kSilent, kSamples)) == 0.0);
  };
  ends(now.main, was.main);
  for (std::size_t j = 0; j < was.own.size(); ++j) ends(now.own[j], was.own[j]);
}

/// What came of a piano that was changed while it played (changed_beside_threads).
struct ChangedLive {
  Stereo out;                ///< all that was played
  std::uint64_t strike = 0;  ///< the sample of the two notes at its end
  bool done = false;         ///< every change was made
  int failed = 0;            ///< calls that were refused
};

/// How much is heard of the two notes [samples].
constexpr std::uint64_t kTwoNotes = kSlow > 1.0 ? 6000 : 20000;

/// `grand`, bound to two pools (`later`: the board's), of which `first` and `second` participants play, the
/// caller in both, in blocks of 1 to 512 samples. A thread changes the piano into each of the tunings `to`
/// while it plays, another one makes the tables for a microphone that moves; notes and moves come by chance.
/// After the last change the microphone goes back to its place, and once everything is at rest two notes are
/// struck.
///
/// At rest: four seconds later everything has rung out. In a sanitizer's debug build, which takes a minute
/// for a second of this piano, the instrument is reset instead, as soon as the microphone is back.
///
/// The watchdog ends with this function, for it is there for the threads. What a case compares afterwards
/// runs on one thread, without a tick for the watchdog, and takes longer in such a build than one waits.
ChangedLive changed_beside_threads(GrandPiano& grand, const RtPool& later, int first, int second,
                                   std::span<const bdsm::PianoTuning* const> to) {
  constexpr bool kReset = kSlow > 1.0 && !bdsmtest::block_pool::kTsan;
  constexpr std::size_t kMoved = 2;  // the microphone
  bdsmtest::Watchdog wd = guard("the threads of a live piano that is changed", later);
  const TimeBound on(20.0 * kBoundS * kSlow);
  ChangedLive got;

  // 1. The front end's two threads: one changes the piano, one makes the tables.
  std::atomic<bool> stop{false}, done{false};
  std::atomic<int> failed{0};
  const auto rest = [] { std::this_thread::sleep_for(std::chrono::milliseconds(1)); };
  std::thread changes([&] {
    for (const bdsm::PianoTuning* const tuning : to) {
      GrandPiano::Made made;
      if (GrandPiano::make(grand.order(tuning), made) != Status::ok) ++failed;
      while (!stop.load() && grand.ask_for(made) != Status::ok) rest();
      while (!stop.load() && !grand.has_left()) rest();
      if (stop.load()) return;
      if (grand.change(made) != Status::ok) ++failed;
    }
    done = true;
  });
  std::thread tables([&] {
    std::vector<std::byte> room(grand.microphones()->scratch_bytes() + 64);
    std::byte* const s = room.data() + (64 - reinterpret_cast<std::uintptr_t>(room.data()) % 64) % 64;
    while (!stop.load())
      if (grand.microphones()->work(s) != MicPlacer::Work::done) rest();
  });

  // 2. The audio thread, which moves the microphone as well. (A front end's message thread would.)
  std::mt19937 rng(77);
  std::array<float, 512> l{}, r{};
  std::uint64_t t = 0;
  std::uint64_t since = 0;
  bool changing = true, struck = false;
  bool home = false;  // since sample `since` the microphone is heard at its place again, by its better table
  const auto push = [&](std::array<std::uint8_t, 3> m, int offset) {
    if (!grand.push_midi(m.data(), 3, offset)) ++failed;
  };
  while (got.strike == 0 || t < got.strike + kTwoNotes) {
    if (changing && t > 0 && (done.load() || !on.left())) {
      changing = false;
      grand.set_mic_rig(usual_rig());
      push({0xB0, 123, 0}, 0);
      if (!kReset) got.strike = (t / 32 + 1) * 32 + 192000;  // at a control tick, as a first sample is
    }
    if (kReset && !changing && got.strike == 0) {
      MicHeard heard;
      if (grand.microphones()->shown(kMoved, heard))
        home = heard.best && heard.setting.place == usual_rig().stand[kMoved].at.place, since = t;
      if (home && t > since + 2000) grand.reset(), got.strike = t;  // the table has faded in
    }
    int n = 1 + static_cast<int>(rng() % 512);
    if (changing && rng() % 4 == 0)
      push({0x90, static_cast<std::uint8_t>(kNotes[rng() % kNotes.size()]),
            static_cast<std::uint8_t>(20 + rng() % 40)},
           static_cast<int>(rng() % static_cast<unsigned>(n)));
    if (changing && rng() % 16 == 0) {
      MicRig moved = usual_rig();
      moved.stand[kMoved].at.place.x += 0.01 * static_cast<double>(rng() % 30);
      grand.set_mic_rig(moved);
    }
    if (got.strike != 0 && !struck && t + static_cast<std::uint64_t>(n) > got.strike) {
      push({0x90, 60, 70}, static_cast<int>(got.strike - t));
      push({0x90, 24, 80}, static_cast<int>(got.strike - t));
      struck = true;
    }
    grand.set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(first)));
    grand.set_participants_ahead(1 + static_cast<int>(rng() % static_cast<unsigned>(second)));
    grand.process(l.data(), r.data(), n);
    got.out.l.insert(got.out.l.end(), l.begin(), l.begin() + n);
    got.out.r.insert(got.out.r.end(), r.begin(), r.begin() + n);
    t += static_cast<std::uint64_t>(n);
    wd.tick();
  }
  stop = true;
  changes.join(), tables.join();
  got.done = done.load(), got.failed = failed.load();
  return got;
}

// Claim: a front end's thread may change the piano while two groups of threads play it and another thread
// makes tables for a microphone that moves: every piano is played in blocks that are open on both executors,
// and in the end the instrument is one that was prepared with the last tuning. Method:
// changed_beside_threads, three changes; the two notes at its end sound as on an instrument that has never
// been changed.
TEST_CASE("grand microphones: another piano while two groups of threads play",
          "[grand_piano][mics][change][tsan]") {
  using namespace bdsmtest::grand_change;
  const int cores = rt_participants(5);
  if (cores < 3) SKIP("fewer than three cores: no room for a worker in each group");
  const int first = cores >= 4 ? 3 : 2, second = cores - first + 1;  // the caller is in both
  RtPool now(first, rt_timing());
  RtPool later(second, rt_timing());
  bool realtime = false;
  REQUIRE(bdsmtest::rt_pool::start_workers(now, first - 1, realtime));
  REQUIRE(bdsmtest::rt_pool::start_workers(later, second - 1, realtime));
  const std::unique_ptr<GrandPiano> grand =
      with_microphones(usual_rig(), files(), &few_keys, nullptr, &now, &later);
  REQUIRE(grand->bind_executor<RtPool::Wait>(now) == Status::ok);
  REQUIRE(grand->bind_ahead<RtPool::Wait>(later) == Status::ok);
  const bdsm::PianoTuning low = meantone(415.0), high = meantone(443.0);
  const std::array<const bdsm::PianoTuning*, 3> tunings{&low, &high, &low};
  const ChangedLive got = changed_beside_threads(*grand, later, first, second, tunings);
  REQUIRE((got.done && got.failed == 0));
  CHECK(grand->has_tuning(&low));
  CHECK((grand->refused_blocks() == 0 && grand->refused_blocks_ahead() == 0));
  CHECK(grand->live_piano()->last_job_status() == Status::ok);

  const Stereo side{std::vector<float>(kTwoNotes), std::vector<float>(kTwoNotes)};
  const Stereo want = play(
      *in_tuning(&low), {note_on(0, 60, 70), note_on(0, 24, 80)}, side, [] { return 512; }, [](int /*n*/) {},
      [](int /*n*/) {});
  const Stereo heard = part(got.out, got.strike, got.strike + kTwoNotes);
  INFO("the loudest sample " << loudest(want) << ", the largest difference " << apart(heard, want));
  CHECK(loudest(want) > 1e-3);
  CHECK(apart(heard, want) < 1e-4 * loudest(want));
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // without either; the pools may go
}

// Claim: with microphones a keeper has five blocks in all: the piano's two (test_grand_change.cpp), the
// filters' plan, their memory with the tables and the case's rings, and the object that holds them; not the
// builder's memory, which no block of the audio thread reads. A prepare that keeps the piano keeps them
// there, and another piano in the old one's place leaves the microphones' three as they are. Method: a keeper
// that writes down what it has; the builder's memory is known by its size.
TEST_CASE("grand microphones: what they hear with is kept in place", "[grand_piano][mics][change][kept]") {
  bdsm::ModeTable of_board, of_air;
  REQUIRE((of_board.open(files().board) == Status::ok && of_air.open(files().air) == Status::ok));
  MicPlan::Spec cut;
  cut.sample_rate = kFs, cut.patterns = MicBuilder::patterns(of_board);
  bdsm::HeapArena room(MicPlan::required_bytes(cut));
  MicPlan plan;
  REQUIRE(plan.init(room, cut) == Status::ok);
  const std::size_t of_builder = MicBuilder::required_bytes(of_board, of_air, plan);

  bdsmtest::NotingKeeper keeper;
  {
    const auto grand = with_microphones();
    grand->keep_memory(&keeper);
    REQUIRE(keeper.holds.size() == 5);
    CHECK((keeper.holds.contains(grand->live_piano()) && keeper.holds.contains(grand->microphones())));
    for (const auto& [block, bytes] : keeper.holds) CHECK(bytes != of_builder);

    const std::map<const void*, std::size_t> before = keeper.holds;
    REQUIRE(grand->prepare(kFs, 64) == Status::ok);
    CHECK(keeper.holds == before);
    const bdsm::PianoTuning low = bdsmtest::grand_change::meantone(415.0);
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    REQUIRE(grand->change_now(made) == Status::ok);
    made.drop();
    CHECK(keeper.holds.size() == 5);
    CHECK((keeper.holds.contains(grand->live_piano()) && keeper.holds.contains(grand->microphones())));
    int stayed = 0;
    for (const auto& block : keeper.holds) stayed += before.contains(block.first) ? 1 : 0;
    CHECK(stayed == 3);  // the new piano was made beside the old one, so it lies elsewhere

    grand->use_microphones({}, {});
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    CHECK((grand->microphones() == nullptr && keeper.holds.size() == 2));
  }
  CHECK((keeper.holds.empty() && keeper.wrong == 0));
}

// Claim: the files have to belong to the soundboard that the piano stands on: others are named by misfit()
// and refused by prepare(); without a live board, or without files, there are no microphones and the board's
// own two play. Method: the files for another board, one array missing, half a file, the two in the wrong
// order; then a piano that is given good ones again.
TEST_CASE("grand microphones: refusals", "[grand_piano][mics]") {
  const MicBytes& good = files();
  CHECK(GrandMicrophones::misfit(board(), good.board, good.air) == nullptr);
  const std::vector<std::byte> other = board_for(kNotes, 4);
  CHECK(std::string(GrandMicrophones::misfit(other, good.board, good.air)) == "microphones.board");
  CHECK(GrandMicrophones::misfit(board(), good.air, good.board) != nullptr);
  CHECK(GrandMicrophones::misfit(board(), std::span(good.board).first(good.board.size() / 2), good.air) !=
        nullptr);

  GrandPiano grand(&few_keys);
  grand.use_microphones(good.board, good.air);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);  // the simplified board
  CHECK(grand.microphones() == nullptr);
  grand.use_live_board(other);
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);
  CHECK_FALSE(grand.prepared());
  grand.use_microphones({}, {});
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK((grand.on_live_board() && grand.microphones() == nullptr));
  for (const Stereo& pair : play_out(grand).own) CHECK(loudest(pair) == 0.0);  // nobody to hear there
  grand.use_live_board(board());
  grand.use_microphones(good.board, good.air);
  REQUIRE(grand.set_param(pp::output_gain_db, static_cast<float>(kOutputDb)));
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  REQUIRE(grand.microphones() != nullptr);
  REQUIRE(grand.microphones()->settle() == Status::ok);
  check_same(render(grand), render(*with_microphones()));
}

// Claim: nothing the audio thread calls allocates: notes, parameters, a rig that changes with new tables, a
// reset. Method: T5's hook on operator new; the helper works while the hook doesn't watch.
TEST_CASE("T5 grand microphones: no allocation on the audio thread", "[grand_piano][mics][rt][T5]") {
  const std::unique_ptr<GrandPiano> grand = with_microphones();
  std::array<std::array<float, 256>, 2 + 2 * std::size_t{kOwn}> room{};
  bdsm::engine::BlockBuffers io{.out_l = room[0].data(), .out_r = room[1].data()};
  for (std::size_t j = 0; j < std::size_t{kOwn}; ++j)
    io.further[j] = {room[2 + 2 * j].data(), room[3 + 2 * j].data()};
  MicRig rig = usual_rig();
  bdsmtest::rt::g_allocs = 0;
  for (int b = 0; b < 60; ++b) {
    if (b % 20 == 7) {
      rig.stand[at(b / 20)].at.place.z += 0.1, rig.stand[3].on = !rig.stand[3].on;
      rig.stand[0].to[4] = !rig.stand[0].to[4];
      grand->set_mic_rig(rig);
      help(*grand->microphones());
    }
    bdsmtest::rt::g_watch = true;
    const std::array<std::uint8_t, 3> on{0x90,
                                         static_cast<std::uint8_t>(kNotes[static_cast<std::size_t>(b) % 4]),
                                         static_cast<std::uint8_t>(b % 3 == 2 ? 0 : 80)};
    (void)grand->push_midi(on.data(), 3, (b * 37) % 256);
    (void)grand->set_param(pp::mic_a1_level_db + b % (kMics * pp::mic_entries), static_cast<float>(b % 3),
                           60);
    grand->process(io, 256);
    if (b == 30) grand->reset();
    bdsmtest::rt::g_watch = false;
  }
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}
