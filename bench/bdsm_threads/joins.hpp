#pragma once
// -- Bench / bdsm_threads: a job with next to nothing in it -------------------------------------------------
// OBJECT:    JoinLoad, a cluster of eight strings of three or four modes, each on a host row of its own, and
//            a stamp at every sample's begin: what the job path's joins cost per sample where there is almost
//            no work to share (ADR-0003 4.3's S1: the free, the apply and the advance phase, a join after
//            each).
// INVARIANT: a sample's time is the driver's, from its begin to the next sample's in the same job, so
//            a job's opening and its last sample are in no time; the first jobs of a block are not kept,
//            until every worker woken with it has come in; the stamps go into room made off the audio thread.
// ENFORCED:  test: ctest's bdsm_threads_smoke; review: report only.
// SEE:       main.cpp ("joins"); crew.hpp (the blocks); ADR-0003 3.7 (a fork-join's 94-134 ns at 2 to 4
//            threads of one group, in a workgroup).
//
// Why eight rows. At P participants each phase still has a unit for every one of them, so every worker claims
// and counts; with fewer rows the workers of a large P would only watch. The eight units' own work, about a
// microsecond per sample at one participant, is shared out like any other, so the time at P holds 1/P of it
// at best: the row at P = 1 is printed for that.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/executor.hpp"

#include "bdsm_threads/machine.hpp"
#include "t21/builders.hpp"
#include "t21/scene.hpp"

namespace bdsmbench {

/// The cluster's hooks: a stamp at each sample's begin.
class SampleStamps {
 public:
  /// Room for n samples' times, and none kept yet. Off the audio thread.
  void reserve(std::size_t n) {
    us_.clear();
    us_.reserve(n);
  }
  /// Whether the next jobs' samples are kept.
  void keep(bool on) noexcept { keep_ = on; }
  /// The times kept, in microseconds.
  [[nodiscard]] const std::vector<double>& us() const noexcept { return us_; }

  BDSM_POOLS_ESCAPE_BEGIN
  /// The time since the sample before began, within a job (a vector's push_back into its reserved room).
  template <bool Audit>
  void at_sample_begin(int s) noexcept BDSM_NONBLOCKING {
    const std::uint64_t t = watch_.now();
    if (keep_ && s > 0 && us_.size() < us_.capacity()) us_.push_back(watch_.us(last_, t));
    last_ = t;
  }
  BDSM_POOLS_ESCAPE_END
  template <bool Audit>
  void after_tail(int /*s*/) noexcept BDSM_NONBLOCKING {}
  template <bool Audit>
  void at_sample_end(int /*s*/) noexcept BDSM_NONBLOCKING {}

 private:
  const Stopwatch& watch_ = stopwatch();
  std::vector<double> us_;
  std::uint64_t last_ = 0;  ///< the last sample's begin
  bool keep_ = false;
};

/// The nearly empty cluster and its hooks (the file comment).
template <class T>
class JoinLoad {
 public:
  static constexpr int kRows = 8;      ///< host rows, a string on each
  static constexpr int kJobs = 16;     ///< per block: 512 samples
  static constexpr int kWarmJobs = 4;  ///< of them, the first, not kept
  static constexpr int kBoardModes = 8;

  JoinLoad() {
    // The eight highest keys' first strings: three or four modes each, no damper.
    std::vector<bdsm::t21::DampedStringSpec> specs;
    for (const bdsm::t21::DampedStringSpec& s : bdsm::t21::piano_strings(true)) {
      const int row = s.note - (108 - kRows + 1);
      if (row < 0 || (!specs.empty() && specs.back().note == s.note)) continue;
      specs.push_back(s);
      specs.back().row = row;
      specs.back().w = 1.0;
    }
    strings_ = std::make_unique<bdsm::t21::DampedStrings<T>>(
        specs, kRows, false, 0.0, bdsm::t21::StringOrder::source, bdsm::t21::kSceneParticipants,
        bdsm::t21::BoardSplit{}, kBoardModes);
  }
  ~JoinLoad() { strings_->cluster.unbind_executor(); }
  JoinLoad(const JoinLoad&) = delete;
  JoinLoad& operator=(const JoinLoad&) = delete;

  /// The cluster was built with a unit per row.
  [[nodiscard]] bool ready() const {
    return strings_->ok && strings_->cluster.prepared() &&
           strings_->cluster.job_plan().table_units(bdsm::JobTable::apply) == kRows;
  }
  /// Its jobs on `executor` (null: none). Off the audio thread.
  [[nodiscard]] bool bind(bdsm::rt::Executor* executor) {
    strings_->cluster.unbind_executor();
    return executor == nullptr || strings_->cluster.template bind_executor<bdsm::pools::TimedSpin>(
                                      *executor, &stamps_) == bdsm::Status::ok;
  }
  /// One block's jobs; its samples' times are kept from the job kWarmJobs on, where `logged`.
  [[nodiscard]] bool block(int participants, bool logged) {
    for (int j = 0; j < kJobs; ++j) {
      stamps_.keep(logged && j >= kWarmJobs);
      if (strings_->cluster.template run_job<false>(bdsm::kControlPeriod, participants) != bdsm::Status::ok)
        return false;
    }
    return true;
  }
  /// The samples' times.
  [[nodiscard]] SampleStamps& stamps() noexcept { return stamps_; }

 private:
  SampleStamps stamps_;  ///< before the cluster, whose jobs call it
  std::unique_ptr<bdsm::t21::DampedStrings<T>> strings_;
};

}  // namespace bdsmbench
