#pragma once
// -- Tests / a small grand with microphones: what the tests on both computed boards share -------------------
// OBJECT:    the microphones' files for the made live board (files); what a case sets at the desk (Desk); an
//            instrument with four microphones on either board (with_microphones), every output of it
//            (play_out), and what a front end's helper does for it (help); the reference for its sound: the
//            tables, the travel times and the desk's formulas by hand (MicsByHand); and another piano in the
//            place of the one that plays, on one thread and on several (change_and_compare,
//            changed_beside_threads).
// INVARIANT: MicsByHand owes nothing to the engine's grand_microphones.cpp and mics_in_loop.hpp: it uses the
//            filters, the builder and the placer, which have tests of their own, and writes the rest out
//            sample by sample. The files are made up; nothing is read from the disk.
// ENFORCED:  by construction.
// SEE:       grand_microphones.hpp (the formulas); grand_live_fixture.hpp (the piano); mic_files_fixture.hpp
//            (the files); grand_change_fixture.hpp (a change by hand); test_grand_microphones.cpp and
//            test_full_grand.cpp (the users).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_placer.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/mic_points.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "grand_change_fixture.hpp"
#include "grand_live_fixture.hpp"
#include "mic_bytes_fixture.hpp"
#include "mic_files_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "watchdog.hpp"

namespace bdsmtest::grand_mics {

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
using bdsm::output::MicPoints;
using bdsm::output::MicPulls;
using bdsm::output::Vec3;
using bdsmtest::MicBytes;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::engine::kFs;
using bdsmtest::engine::note_on;
using bdsmtest::engine::play;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::grand_live::board;
using bdsmtest::grand_live::check_same;
using bdsmtest::grand_live::few_keys;
using bdsmtest::grand_live::kNotes;
using bdsmtest::grand_live::kPerformance;
using bdsmtest::grand_live::performance;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::RtPool;
namespace pp = bdsm::engine::piano::param;

inline constexpr int kMics = MicRig::kMics;  ///< microphones
/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// The files, and the microphones by hand
// ===========================================================================================================

/// Those for the board that most cases play on.
inline const MicBytes& files() {
  static const MicBytes made(board());
  return made;
}
/// The same, which also know what the strings pull along themselves.
inline const MicBytes& files_with_three() {
  static const MicBytes made(board(), false, true);
  return made;
}

/// The output's level in all cases [dB]: made-up filters are louder than real ones, and the facade's limiter
/// has to stay out of what is compared.
inline constexpr double kOutputDb = -14.0;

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

/// What somebody hears of a piano without a facade [Pa].
struct Heard {
  std::array<std::vector<double>, kMics> board;  ///< each microphone, of the soundboard
  std::array<std::vector<double>, 2> knocks;     ///< the case, at the piano's own two
  /// Room for so many samples.
  explicit Heard(std::uint64_t samples) {
    for (auto& x : board) x.resize(samples);
    for (auto& x : knocks) x.resize(samples);
  }
};
/// Where a piano has its case's two microphones.
struct CaseHeardAt {
  std::array<double, 2> distance_m{};  ///< from the middle of the case
  std::array<int, 2> delay{};          ///< by how much later than the board's its sound comes [samples]
};

/// The microphones without GrandMicrophones: their tables, the rule for the travel times, and the overview's
/// formulas. Who the filters are, and who feeds them, is for whoever plays the piano. `three`: with the files
/// that know the pulls along the strings, and with these.
class MicsByHand {
 public:
  /// The tables' files opened, and everything ready to make them.
  MicsByHand(const MicRig& rig, const Desk& desk, bool three = false)
      : rig_(rig), desk_(desk), pulls_(three ? MicPulls::three : MicPulls::two) {
    const MicBytes& its = three ? files_with_three() : files();
    REQUIRE((of_board_.open(its.board) == Status::ok && of_air_.open(its.air) == Status::ok));
    MicPlan::Spec cut;
    cut.sample_rate = kFs, cut.patterns = MicBuilder::patterns(of_board_, pulls_);
    room(MicPlan::required_bytes(cut), [&](bdsm::Arena& a) { return plan_.init(a, cut); });
    room(MicBuilder::required_bytes(of_board_, of_air_, plan_, pulls_),
         [&](bdsm::Arena& a) { return builder_.init(a, of_board_, of_air_, plan_, pulls_); });
  }
  /// What the filters have to be, but for the way from the strings to the bridges' points; for three
  /// directions the file says that too, and `points` keeps it.
  [[nodiscard]] MicFilters::Spec filters() {
    MicFilters::Spec spec;
    spec.plan = &plan_, spec.pattern = files().weight, spec.run = files().run;
    if (pulls_ == MicPulls::three) {
      room(MicPoints::required_bytes(of_board_, pulls_),
           [&](bdsm::Arena& a) { return points_.init(a, of_board_, pulls_); });
      points_.describe(spec);
    }
    spec.mics = kMics, spec.tables = kMics + 1, spec.most_delay = kMost, spec.most_block = 64;
    return spec;
  }
  /// A table for every microphone into `f`, which takes them when take() is called, and then its delay by the
  /// rule: that one glides there, unless the filters are cleared afterwards.
  template <class Take>
  void set_up(MicFilters& f, Take&& take) {
    std::vector<std::byte> scratch(builder_.scratch() + 64);
    std::byte* const s = scratch.data() + (64 - reinterpret_cast<std::uintptr_t>(scratch.data()) % 64) % 64;
    REQUIRE(placer_.init(builder_, f, s) == Status::ok);
    for (int m = 0; m < kMics; ++m) {
      REQUIRE(placer_.make(m, rig_.stand[at(m)].at, 0, s));
      REQUIRE(placer_.heard(m, heard_[at(m)]));
    }
    take();  // now their ways are known
    double nearest = 1e9;
    for (int m = 0; m < kMics; ++m)
      if (rig_.stand[at(m)].on) nearest = std::min(nearest, f.way(m));
    for (int m = 0; m < kMics; ++m) {
      const double off = rig_.travel == MicTravel::nearest_first ? nearest
                         : rig_.travel == MicTravel::aligned     ? f.way(m)
                                                                 : 0.0;
      way_[at(m)] = std::clamp(f.way(m) - off + desk_.trim_ms[at(m)] * kFs / 1000.0, 0.0, double{kMost});
      moved_[at(m)] = way_[at(m)] - f.way(m);
      f.set_offset(m, way_[at(m)] - f.way(m));
      f.set_on(m, rig_.stand[at(m)].on);
    }
  }
  /// The desk, two numbers for each microphone, for a piano on a computed board with this gain [full
  /// scale/Pa].
  [[nodiscard]] Stereo mix(const Heard& heard, const CaseHeardAt& at_case, double gain_per_pa) const {
    bool solo = false;
    for (const auto& s : rig_.stand) solo = solo || s.solo;
    const std::size_t samples = heard.board[0].size();
    Stereo sum{std::vector<float>(samples), std::vector<float>(samples)};
    std::vector<double> left(samples), right(samples);
    for (int m = 0; m < kMics; ++m) {
      const auto& stand = rig_.stand[at(m)];
      if (desk_.mute[at(m)] || (solo && !stand.solo)) continue;
      const double g = std::pow(10.0, desk_.level_db[at(m)] / 20.0) * (stand.flipped ? -1.0 : 1.0);
      const double angle = (1.0 + desk_.pan[at(m)]) * 0.25 * 3.14159265358979323846;
      const std::vector<double> p = with_case(m, heard, at_case);
      for (std::size_t t = 0; t < samples; ++t)
        left[t] += g * std::cos(angle) * p[t], right[t] += g * std::sin(angle) * p[t];
    }
    const double full =
        gain_per_pa / GrandPiano::kLiveLevel * GrandPiano::kMicsLevel * std::pow(10.0, kOutputDb / 20.0);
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
  /// How late its filter is [samples].
  [[nodiscard]] double way(int m) const { return way_[at(m)]; }
  /// `make(arena)` in an arena of its own, for as long as this lasts.
  template <class Make>
  void room(std::size_t bytes, Make&& make) {
    REQUIRE(bytes > 0);
    memory_.push_back(std::make_unique<bdsm::HeapArena>(bytes));
    REQUIRE(make(*memory_.back()) == Status::ok);
  }

 private:
  static constexpr int kMost = 1920;  ///< GrandMicrophones::kFarthestS at 48 kHz [samples]

  /// p = board + (r_0 / r) p_0(t - (r - r_0) / c), as loud and as late as the board's sound was made.
  [[nodiscard]] std::vector<double> with_case(int m, const Heard& heard, const CaseHeardAt& at_case) const {
    std::vector<double> p = heard.board[at(m)];
    if (!rig_.stand[at(m)].on) return p;
    const std::size_t j = at(m) % 2;
    const std::vector<double>& knocks = heard.knocks[j];
    const double r = from_case(m), r0 = at_case.distance_m[j];
    const double gain = std::pow(10.0, desk_.case_db / 20.0) * heard_[at(m)].gain * r0 / std::max(r, 0.3);
    // The piano gives its own microphone's sound late already. The board's sound comes 8 samples later than
    // its way says, because a delay reads between samples; so does this one.
    const double late = r / 343.0 * kFs + moved_[at(m)] - at_case.delay[j];
    const auto behind = static_cast<std::size_t>(std::round(std::clamp(late, 0.0, double{kMost}))) + 8;
    for (std::size_t t = behind; t < p.size(); ++t) p[t] += gain * knocks[t - behind];
    return p;
  }

  MicRig rig_;
  Desk desk_;
  MicPulls pulls_;  ///< of two directions, or of three
  bdsm::ModeTable of_board_, of_air_;
  std::vector<std::unique_ptr<bdsm::HeapArena>> memory_;
  MicPlan plan_;
  MicBuilder builder_;
  MicPoints points_;
  MicPlacer placer_;
  std::array<MicHeard, kMics> heard_{};
  std::array<double, kMics> way_{}, moved_{};
};

// ===========================================================================================================
// An instrument with microphones
// ===========================================================================================================

/// An instrument with microphones, in a tuning (null: as its tables are), ready to play its first sample. On
/// the small live board, or on the full one, whose table is in `full`. With two pools (`now`, and `later` for
/// the small board) it can be bound to them, and is not yet.
inline std::unique_ptr<GrandPiano> with_microphones(const MicRig& rig = usual_rig(),
                                                    const MicBytes& its_files = files(),
                                                    GrandPiano::SpecOf its_spec = &few_keys,
                                                    const bdsm::PianoTuning* tuning = nullptr,
                                                    RtPool* now = nullptr, RtPool* later = nullptr,
                                                    std::span<const std::byte> full = {}) {
  auto grand = std::make_unique<GrandPiano>(its_spec);
  grand->use_tuning(tuning);
  grand->use_live_board(board()), grand->use_full_board(full);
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
inline void help(GrandMicrophones& mics) {
  std::vector<std::byte> room(mics.scratch_bytes() + 64);
  std::byte* const s = room.data() + (64 - reinterpret_cast<std::uintptr_t>(room.data()) % 64) % 64;
  int pieces = 0;
  while (mics.work(s) == MicPlacer::Work::done) REQUIRE(++pieces < 100000);
}

/// The loudest sample of both channels from `from` on.
inline double loudest(const Stereo& x, std::size_t from = 0) {
  double most = 0.0;
  for (std::size_t i = from; i < x.l.size(); ++i)
    most = std::max({most, std::fabs(static_cast<double>(x.l[i])), std::fabs(static_cast<double>(x.r[i]))});
  return most;
}
/// The largest difference between two of them from `from` on.
inline double apart(const Stereo& a, const Stereo& b, std::size_t from = 0) {
  double most = 0.0;
  for (std::size_t i = from; i < a.l.size(); ++i)
    most = std::max({most, std::fabs(static_cast<double>(a.l[i]) - static_cast<double>(b.l[i])),
                     std::fabs(static_cast<double>(a.r[i]) - static_cast<double>(b.r[i]))});
  return most;
}

/// The microphones' own outputs, besides the mix.
inline constexpr int kOwn = GrandMicrophones::kOwn;
/// Which of them a host asks for.
using Wanted = std::array<bool, kOwn>;
inline constexpr Wanted kEvery{true, true, true, true};  ///< every one

/// Every output of an instrument over one piece of time.
struct Outputs {
  Stereo main;                   ///< the mix
  std::array<Stereo, kOwn> own;  ///< the microphones' own; empty: nobody asked
};

/// few_keys(), softer: the microphones' own outputs have no gain that could keep them out of the limiter.
inline bdsm::PianoSpec soft_keys(double fs) noexcept {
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
inline Outputs play_out(GrandPiano& grand, const Wanted& wanted = kEvery) {
  return play_out(grand, performance(), kPerformance, wanted, [] { return 256; }, [](std::uint64_t /*t*/) {});
}

/// Whether the piano on a computed board, whichever it is, has fallen asleep. The full one's last block may
/// still be under way on other threads when process() has returned, and a piano with a block under way does
/// not sleep: so it is finished first, or the answer would be another one from run to run.
inline bool at_rest(const GrandPiano& grand) {
  grand.finish();
  return grand.on_full_board() ? grand.full_piano()->asleep() : grand.live_piano()->asleep();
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
    for (int b = 0; b < 40 && !at_rest(grand); ++b) run(480);
    run(32 - static_cast<int>(grand.sample_time() % 32) + past);
    REQUIRE(at_rest(grand));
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

// ===========================================================================================================
// Another piano in the old one's place
// ===========================================================================================================

/// The performance and a change of tuning in it, in blocks as long as `block()` says, against instruments
/// that were never changed. in_tuning(tuning) gives an instrument that was built in that one (null: as its
/// tables are).
template <class InTuning, class Block>
void change_and_compare(InTuning&& in_tuning, Block&& block) {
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

/// What came of a piano that was changed while it played (changed_beside_threads).
struct ChangedLive {
  Stereo out;                ///< all that was played
  std::uint64_t strike = 0;  ///< the sample of the two notes at its end
  bool done = false;         ///< every change was made
  int failed = 0;            ///< calls that were refused
};

/// How much is heard of the two notes [samples].
inline constexpr std::uint64_t kTwoNotes = kSlow > 1.0 ? 6000 : 20000;

/// `grand`, bound to two pools (`later`: the board's), of which `first` and `second` participants play, the
/// caller in both, in blocks of 1 to 512 samples; or to one, and then `later` is that one and `second` is 1.
/// A thread changes the piano into each of the tunings `to` while it plays, another one makes the tables for
/// a microphone that moves; notes and moves come by chance. After the last change the microphone goes back to
/// its place, and once everything is at rest two notes are struck.
///
/// At rest: four seconds later everything has rung out. In a sanitizer's debug build, which takes a minute
/// for a second of this piano, the instrument is reset instead, as soon as the microphone is back.
///
/// The watchdog ends with this function, for it is there for the threads. What a case compares afterwards
/// runs on one thread, without a tick for the watchdog, and takes longer in such a build than one waits.
inline ChangedLive changed_beside_threads(GrandPiano& grand, const RtPool& later, int first, int second,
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

}  // namespace bdsmtest::grand_mics
