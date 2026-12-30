#pragma once
// -- Bench / bdsm_threads: the whole piano on the full soundboard, on one group of threads -----------------
// OBJECT:    FullPianoLoad, the default piano of 88 keys on the full soundboard in blocks of 32 samples,
//            at the real one's size, heard by four movable microphones, and played by MIDI through
//            FullPlayer as a plug-in would play it: a call for each of the host's blocks, and behind it
//            the work that stays on the host's own thread, the microphones and the case added up for two
//            channels. A host may call for any number of samples, and the piano may be let fall asleep.
// INVARIANT: the engine's own code. The board is the real one's table where the runner is given its file,
//            or a made-up one of its size (tests/cpp/made_loop_table.hpp); the microphones' tables hold
//            noise in the real ones' sizes; every run begins with the piano at rest and the same notes;
//            the threads change no bit of the sound, only when it is ready.
// ENFORCED:  test: ctest's bdsm_threads_smoke; test_full_player.cpp (the bits); review: report only.
// SEE:       main.cpp ("full"); assemblies/full_player.hpp (how a host's block is shared);
//            assemblies/loop_microphones.hpp; loads.hpp (the plays); crew.hpp (the pool); live_piano.hpp
//            (the same on the live board); bench/bench_full_piano.cpp (the piano without microphones and
//            without the real-time class); bench/bench_microphones.cpp (the microphones by themselves).
//
// Why not one table for both. The real board's table is computed from the geometry by tools that take
// hours, and is no part of the repository. What a block costs depends on how many modes, points and
// strings there are, and only little on the numbers: on when strings fall asleep, and on how far apart
// the memory lies. So a made-up board stands in for it where the file is not to be had. Its rows hardly
// feel it (coupling), so that no string gains anything from numbers that are no piano's.
//
// Asleep. As in the plug-in, a piano that has fallen silent goes to sleep, wakes nobody for a buffer that
// brings nothing to do, and is woken by a key (full_piano.hpp, "Asleep"). By itself it would do so at once.
// A plug-in keeps it awake while its host plays and for some time after (linger_for()), and so does this
// load, for as long as it is told to: for ever, unless a run is to measure what waking up costs.
//
// The microphones. Their filters are those of the live piano: the board's points on two bridges and in
// two directions, the patterns in which these push, and a table of answers for every microphone, all in the
// sizes that the Steinway B's files have. Noise in the tables costs what a real room costs.
//
// Along the strings. Told to, the strings hold the bridges in their own direction, too
// (FullPianoPlan::along), and loud ones are stretched (FullPianoPlan::metal). The board's file has to have
// that direction then; the made-up one gets it, with 24 points more, and the microphones get two more runs of
// points for it.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/full_player.hpp"
#include "bdsm/assemblies/loop_microphones.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "bdsm_threads/crew.hpp"
#include "bdsm_threads/loads.hpp"
#include "made_loop_table.hpp"

namespace bdsmbench {

/// Four microphones of the live piano's size, with noise in all their tables.
class NoiseMicrophones {
 public:
  static constexpr int kMics = 4;  ///< how many

  /// For a piano whose loop has these rows, its sound kept as long as a player of it needs.
  explicit NoiseMicrophones(bdsm::LoopRows of) : plan_memory_(Plan::required_bytes(cut(of.axes))) {
    // 1. The points and patterns: bass and treble bridge, up and across, and along if there are such rows.
    //    The patterns of the runs take turns, as their order from slow to fast has them. The last few are
    //    nobody's: a file has them in sixteens, and zeros where a bridge has no more.
    const int rows = of.count(), runs = 2 * of.axes, patterns = cut(of.axes).patterns[0];
    std::mt19937 random(1);
    std::uniform_real_distribution<double> some(-1.0, 1.0);
    if (plan_.init(plan_memory_, cut(of.axes)) != bdsm::Status::ok) return;
    const int points = kRun[at(runs)];
    pattern_.resize(at(points) * at(patterns));
    int q = 0;
    for (int i = 0; i < *std::max_element(kOfRun.begin(), kOfRun.end()); ++i)
      for (int r = 0; r < runs; ++r) {
        if (i >= kOfRun[at(r)]) continue;
        for (int p = kRun[at(r)]; p < kRun[at(r + 1)]; ++p)
          pattern_[at(p) * at(patterns) + at(q)] = some(random);
        ++q;
      }
    // 2. Every row pushes four points next to each other, all in one run.
    for (int i = 0; i < rows; ++i) {
      int first = i * points / rows, r = 0;
      while (first >= kRun[at(r + 1)]) ++r;
      first = std::min(first, kRun[at(r + 1)] - 4);
      for (int k = 0; k < 4; ++k) point_.push_back(first + k), weight_.push_back(some(random));
    }
    // 3. The filters, and a table for each of them.
    bdsm::output::MicFilters::Spec s;
    s.plan = &plan_, s.inputs = rows, s.points = points, s.point = point_, s.point_weight = weight_;
    s.pattern = pattern_, s.run = std::span(kRun).first(at(runs + 1)), s.mics = kMics,
    s.tables = kMics + 1;  // one more than are heard at once
    s.most_delay = 1500;
    const int kept = bdsm::FullPlayer<bdsm::LoopBoard, bdsm::LoopMicrophones>::kKept;
    const std::size_t bytes = bdsm::LoopMicrophones::required_bytes(s, kept);
    if (bytes == 0) return;
    memory_ = std::make_unique<bdsm::HeapArena>(bytes);
    if (ears_.init(*memory_, s, kept) != bdsm::Status::ok) return;
    for (int m = 0; m < kMics; ++m) {
      const int table = ears_.filters().borrow();
      double* const x = ears_.filters().numbers(table);
      for (std::size_t i = 0; i < plan_.numbers(); ++i) x[i] = 1e-3 * some(random);
      ears_.filters().hand_over(table, m, 100.0 * m, 0);
    }
    ears_.settle();
  }

  /// The piano's ears; not ready() where they were not made.
  [[nodiscard]] bdsm::LoopMicrophones& ears() noexcept { return ears_; }

 private:
  using Plan = bdsm::output::MicPlan;
  /// Where the runs of points begin; the last two are those along the strings.
  static constexpr std::array<int, 7> kRun{0, 16, 68, 84, 136, 152, 204};
  static constexpr std::array<int, 6> kOfRun{16, 51, 16, 51, 11, 37};  ///< the patterns of each run

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// How the filters are cut into layers, and how many patterns each of these hears: in the first one all.
  static Plan::Spec cut(int axes) {
    Plan::Spec s;
    s.sample_rate = PianoMessages::kFs, s.patterns = {144, 128, 112, 48};
    if (axes == 3) s.patterns = {192, 176, 144, 64};
    return s;
  }

  bdsm::HeapArena plan_memory_;  ///< the plan's
  Plan plan_;                    ///< how the filters are cut
  std::vector<double> pattern_;  ///< [point][pattern]
  std::vector<double> weight_;   ///< [row][4]
  std::vector<int> point_;       ///< [row][4]
  std::unique_ptr<bdsm::HeapArena> memory_;
  bdsm::LoopMicrophones ears_;
};

/// A full piano of all keys (the overview), for any play and any pool.
class FullPianoLoad {
 public:
  static constexpr int kMostThreads = 8;  ///< that share its blocks, at most, the caller among them
  /// By what factor somebody may hear more than the board's two microphones do, before the piano counts as
  /// silent (LoopSources::silent_energy): 44 dB, for a microphone close to the strings and a fader all up.
  static constexpr double kLouder = 158.0;

  /// The piano on the board of the block table in `file`, or on a made-up one if that is empty; `asks`:
  /// which strings are asked in a block; `along`: whether they hold the bridges along themselves, too;
  /// `metal`: whether loud ones are stretched, not without `along`. A file that is none, or another rate's or
  /// piano's, or one without that direction if it is wanted, leaves it not ready().
  FullPianoLoad(const std::string& file, bdsm::LoopStrings::Asks asks, bool along, bool metal)
      : spec_(std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(PianoMessages::kFs))) {
    // 1. The board, its loop still open.
    bdsm::ModeTable table;
    bdsm::LoopTable board;
    std::vector<std::byte> bytes;
    std::unique_ptr<bdsmtest::MadeLoop> made;
    if (file.empty()) {
      bdsmtest::MadeLoop::Size size = bdsmtest::MadeLoop::grand();
      size.coupling = 1e-2;
      if (along) size.directions = 3, size.points = 200;
      made = std::make_unique<bdsmtest::MadeLoop>(size);
      if (made->status != bdsm::Status::ok) return;
    } else if (!read(file, bytes) || table.open(bytes) != bdsm::Status::ok ||
               board.open(table) != bdsm::Status::ok) {
      return;
    }
    const bdsm::LoopTable& loop = made != nullptr ? made->loop : board;
    if (loop.rate_hz() != PianoMessages::kFs || !bdsm::LoopSources::fits(*spec_, loop)) return;
    of_board_ = std::make_unique<bdsm::HeapArena>(Board::required_bytes(loop));
    if (board_.init(*of_board_, loop) != bdsm::Status::ok) return;
    // 2. Who listens, and the piano, which keeps nothing of the strings' table.
    microphones_ = std::make_unique<NoiseMicrophones>(board_.rows());
    bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(*spec_));
    bdsm::PianoStringTable strings;
    if (bdsm::make_piano_strings(*spec_, of_strings, strings) != bdsm::Status::ok) return;
    bdsm::FullPlayerPlan plan;
    plan.piano.piano = spec_.get();
    plan.piano.table = &strings;
    plan.piano.mics = places_;
    plan.piano.case_spare = bdsm::CaseAhead::kUsualSpare;
    plan.piano.rounds.asks = asks;
    plan.piano.along = along, plan.piano.metal = metal;
    plan.piano.silent_j = bdsm::LoopSources::silent_energy(*spec_, loop, kLouder);
    plan.max_participants = kMostThreads;
    ready_ = player_->init(plan, board_, microphones_->ears()) == bdsm::Status::ok;
    made_up_ = file.empty(), modes_ = loop.counts().modes, points_ = loop.counts().points;
  }
  FullPianoLoad(const FullPianoLoad&) = delete;
  FullPianoLoad& operator=(const FullPianoLoad&) = delete;
  ~FullPianoLoad() { unbind(); }

  /// The board, the microphones and the piano were built.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// What it stands on, in a few words.
  [[nodiscard]] std::string text() const {
    return (made_up_ ? "a made-up board" : "the board of the file") + std::string(", ") +
           std::to_string(modes_) + " modes, " + std::to_string(points_) + " points, sound " +
           std::to_string(player_->delay()) + " samples late";
  }

  /// The start of a run: the piano at rest, on the crew's pool for more than one thread, awake for so many
  /// seconds after it has fallen silent (the overview, "Asleep"). unbind() before the crew goes.
  [[nodiscard]] bool bind(Crew& crew, int threads, double linger_s) {
    unbind();
    player_->reset();
    (void)player_->linger_for(linger_s);
    threads_ = threads, told_ = 0;
    return threads == 1 || player_->bind<bdsm::pools::TimedSpin>(crew.pool()) == bdsm::Status::ok;
  }
  /// Everything that was begun is done, and the pool let go.
  void unbind() { player_->unbind(); }

  /// A host's call for n samples, 1 to 512, with the play's messages, on the caller's thread, which opens a
  /// block of the crew's pool for it: for all threads, or for itself alone while the piano sleeps. Whether a
  /// key was struck goes to `struck`. False if the pool refused, or an event was lost.
  bool call(Crew& crew, PianoMessages& messages, int n, bool& struck) noexcept {
    // 1. The play has its messages by 32 samples. Those behind the call's end wait in the player.
    struck = false;
    const std::int64_t first_new = player_->time();
    for (; told_ < first_new + n; told_ += bdsm::kControlPeriod) {
      struck = messages.next() || struck;
      for (int i = 0; i < messages.count(); ++i) {
        bdsm::TimedMidi m = messages.messages()[i];
        m.offset += static_cast<std::int32_t>(told_ - first_new);
        player_->send(m);
      }
    }
    // 2. The piano.
    const int participants = player_->quiet() ? 1 : threads_;
    if (!crew.open(participants)) return false;
    player_->play(n, participants);
    // 3. The desk's work, on this thread: every microphone, and the case as it is heard there.
    const std::int64_t first = player_->heard() - n;
    for (auto& channel : out_) channel.fill(0.0);
    for (int m = 0; m < NoiseMicrophones::kMics; ++m) {
      microphones_->ears().sound(m, first, n, line_.data());
      for (int i = 0; i < n; ++i)
        out_[static_cast<std::size_t>(m % 2)][static_cast<std::size_t>(i)] +=
            line_[static_cast<std::size_t>(i)];
    }
    for (int c = 0; c < 2; ++c) {
      player_->knocks().sound(c, first, n, line_.data());
      for (int i = 0; i < n; ++i)
        out_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)] += line_[static_cast<std::size_t>(i)];
    }
    crew.close();
    return player_->lost() == 0;
  }
  /// What the strings do at the end of a run: read after unbind().
  [[nodiscard]] bdsm::LoopStrings::Census census() noexcept { return player_->piano().strings().census(); }

 private:
  using Board = bdsm::LoopBoard;
  using Player = bdsm::FullPlayer<Board, bdsm::LoopMicrophones>;

  /// All bytes of a file; false where there is none.
  static bool read(const std::string& name, std::vector<std::byte>& out) {
    std::FILE* const f = std::fopen(name.c_str(), "rb");
    if (f == nullptr) return false;
    std::fseek(f, 0, SEEK_END);
    out.resize(static_cast<std::size_t>(std::max(0L, std::ftell(f))));
    std::rewind(f);
    const bool all = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return all;
  }

  std::unique_ptr<bdsm::PianoSpec> spec_;
  std::array<bdsm::VirtualMicSpec, 2> places_{{{0.0, 0.0, 1.0}, {0.5, 0.0, 1.0}}};  ///< for the case's way
  std::unique_ptr<bdsm::HeapArena> of_board_;                                       ///< the board's memory
  Board board_;
  std::unique_ptr<NoiseMicrophones> microphones_;
  std::unique_ptr<Player> player_ = std::make_unique<Player>();    ///< the last: it lets the others go
  std::array<std::array<double, Player::kMostSamples>, 2> out_{};  ///< two channels of a host's block
  std::array<double, Player::kMostSamples> line_{};                ///< what one ear hears of it
  int threads_ = 1;                                                ///< of this run
  std::int64_t told_ = 0;                                          ///< whose messages the player has
  int modes_ = 0, points_ = 0;                                     ///< the board's
  bool made_up_ = true, ready_ = false;                            ///< no file; ready()
};

}  // namespace bdsmbench
