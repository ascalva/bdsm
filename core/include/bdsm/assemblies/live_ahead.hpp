#pragma once
// -- Assemblies / LiveBodyAhead: the live board under the strings, its passes on threads of their own -------
// OBJECT:    a LiveBody whose passes over the modes are made ahead of the samples by a group of threads that
//            does nothing else; to the strings above it, it looks like a LiveBody.
// INVARIANT: the bits of a LiveBody on one thread, for any number of threads in the group, late ones or none;
//            whoever asks for the energy or takes the state out finds every pass done; no function of a
//            buffer allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_pass.cpp (the bits against one thread, workers late, absent or stopped at
//            random, buffers that end anywhere); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests wherever the compiler has it.
// SEE:       live_body.hpp (the board, and what the parts of a sample are); live_pass.hpp (the passes as a
//            job, and when its threads work); ADR-0012 6.2 (why two groups of threads);
//            junctions/cluster_blocks.hpp (the strings above, whose threads share out the samples).
//
// Who calls what, in a host's buffer:
//
//   the pools' owner   begin_block() of the strings' pool, then of the board's (ADR-0012 6.2: in this order)
//   the instrument     begin_buffer(p); its samples
//   the strings        begin() every four samples, or its two halves, and each sample or its parts, as on a
//                      LiveBody
//
// Without a group, without a pool, or with one participant, the caller makes the passes itself. At a buffer's
// end up to two of them stay open, and the group goes on with them. So a program that may fork calls rest()
// before each of its calls returns (rt/ahead_job.hpp: a fork).
//
// How far ahead. Measured under the piano's strings with four threads for these (the machine and the table of
// live_body.hpp, 2026-12-25): with one block the caller waits 3.3 us a sample for the passes where the board
// has three threads and 1.5 where it has four. With two blocks it waits 0.2 at most, but the sums of the
// samples between are larger and cost it 1.8 more. So two are better with three threads and one with four.
//
// Not here: the pools; how many threads each group should have; how the strings' threads share a sample.

#include <algorithm>
#include <cstddef>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/assemblies/live_pass.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// The live board with its passes on threads of their own (the overview). What a LiveBody does in the same
/// way is named below; the rest waits for the passes first. It owns no memory, and the arenas and the
/// executor must outlive it. Neither copyable nor movable: the job holds its address.
class LiveBodyAhead : private LiveBody {
 public:
  // =========================================================================================================
  // As a LiveBody
  // =========================================================================================================

  using LiveBody::kSamples;

  // Plan time.
  using LiveBody::ahead;
  using LiveBody::fits;
  using LiveBody::mics;
  using LiveBody::ready;
  using LiveBody::rows;
  using LiveBody::seats_for;

  // A sample, and its parts for whoever shares it out.
  using LiveBody::chunks;
  using LiveBody::cost_of_later;
  using LiveBody::gather;
  using LiveBody::heard;
  using LiveBody::kChunkSeats;
  using LiveBody::later;
  using LiveBody::later_pieces;
  using LiveBody::offer;
  using LiveBody::sample;
  using LiveBody::seat_of;
  using LiveBody::seats;
  using LiveBody::solve;
  using LiveBody::soon;
  using LiveBody::spread;

  // What the last sample left.
  using LiveBody::element_drive;
  using LiveBody::flow;
  using LiveBody::flows;
  using LiveBody::force;
  using LiveBody::forces;
  using LiveBody::move;
  using LiveBody::moves;
  using LiveBody::pressure;
  using LiveBody::store;  // after stop(), which has waited

  LiveBodyAhead() noexcept = default;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The arena bytes that init() takes; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, int ahead,
                                                  int max_participants) noexcept {
    const std::size_t body = LiveBody::required_bytes(b, ahead);
    if (body == 0 || !valid(ahead, max_participants)) return 0;
    return body + (max_participants > 1
                       ? rt::AheadJob::required_bytes(b.bands() + 1, units_for(b), max_participants)
                       : 0);
  }
  /// Build the body of board b, at rest, with the passes `ahead` blocks ahead and at most so many
  /// participants in the group, the caller among them. 1: there is no group; then look-ahead is only more
  /// work (live_body.hpp, "What it costs"). invalid_argument where required_bytes() is 0; else as
  /// LiveBody::init(). An executor that was bound is let go first, so the memory of an earlier init() may go
  /// only after an unbind().
  Status init(Arena& arena, const LiveBoard& b, int ahead, int max_participants) noexcept {
    unbind();
    whole_ = false, most_ = 0, participants_ = 1;
    if (!valid(ahead, max_participants)) return Status::invalid_argument;
    if (const Status s = LiveBody::init(arena, b, ahead); s != Status::ok) return s;
    if (max_participants > 1) {
      if (const Status s = pass_.init(arena, *this, max_participants); s != Status::ok) return s;
      most_ = max_participants;
    }
    whole_ = true;
    return Status::ok;
  }
  /// init() has succeeded, and no later one failed.
  [[nodiscard]] bool built() const noexcept { return whole_; }
  /// LiveBody::take_strings(), after which it is ready().
  Status take_strings(const double* z) noexcept {
    return whole_ ? LiveBody::take_strings(z) : Status::invalid_argument;
  }
  /// The threads of the group: ex's workers, which wait as Wait does (AheadJob::bind). not_ready without room
  /// for any. The passes that are open, if the body is in the middle of a motion, are made here first: no
  /// thread may join while one is. Off the audio thread, outside a buffer.
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& ex) noexcept {
    rest();
    return pass_.bind<Wait>(ex);
  }
  /// Another job for the group, which it does when no pass is open to it: rounds.bind_behind(job) as
  /// MicRounds has it (mic_rounds.hpp). After bind(); whatever unbind() ends, it ends for that one too.
  template <class Rounds>
  Status stand_behind(Rounds& rounds) noexcept {
    return rounds.bind_behind(pass_.job());
  }
  /// No threads but the caller's. Off the audio thread, outside a buffer.
  void unbind() noexcept {
    rest();
    pass_.unbind();
  }

  // =========================================================================================================
  // The caller's thread
  // =========================================================================================================

  /// A host's buffer begins, for which the pool has begun a block: with so many participants of the group,
  /// the caller among them; at least 1 count, and as many as init() has made room for. Passes that the last
  /// buffer has left open are offered again.
  void begin_buffer(int participants) noexcept BDSM_NONBLOCKING {
    participants_ = std::clamp(participants, 1, std::max(most_, 1));
    if (pass_.job().is_open()) (void)pass_.ask(participants_);
  }
  /// Every pass that is open is done, and nobody but the caller touches the board until the next begin().
  void rest() noexcept BDSM_NONBLOCKING { pass_.finish(); }

  /// The next block begins, after its pass; the ones that may be made then are open to the group.
  void begin() noexcept BDSM_NONBLOCKING {
    turn();
    open_ahead();
  }
  /// The two halves of that, as LiveBody has them: the next block ...
  void turn() noexcept BDSM_NONBLOCKING {
    if (most_ > 0)
      pass_.turn(participants_);
    else
      LiveBody::turn();
  }
  /// ... and the passes.
  void open_ahead() noexcept BDSM_NONBLOCKING {
    if (most_ > 0) (void)pass_.ahead(participants_);
  }

  /// LiveBody::clear(), when the group is at rest: like all that follows it waits for that.
  void clear() noexcept BDSM_NONBLOCKING { rest(), LiveBody::clear(); }
  /// LiveBody::load().
  template <class T>
  void load(const ModalBank<T>& bank) noexcept BDSM_NONBLOCKING {
    rest();
    LiveBody::load(bank);
  }
  /// LiveBody::stop().
  void stop() noexcept BDSM_NONBLOCKING { rest(), LiveBody::stop(); }
  /// LiveBody::energy(): it changes nothing.
  [[nodiscard]] double energy() noexcept BDSM_NONBLOCKING {
    rest();
    return LiveBody::energy();
  }
  /// LiveBody::audit_sample(), likewise.
  [[nodiscard]] BoardSampleAudit audit_sample() noexcept BDSM_NONBLOCKING {
    rest();
    return LiveBody::audit_sample();
  }

  /// How many units a pass has.
  [[nodiscard]] int pass_units() const noexcept { return units(); }
  /// The passes' job, for what it tells of itself.
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return pass_.job(); }

 private:
  /// There may be a group, and then there is something for it to do ahead.
  static constexpr bool valid(int ahead, int max_participants) noexcept {
    return max_participants >= 1 && max_participants <= rt::AheadJob::kMaxParticipants &&
           (ahead > 0 || max_participants == 1);
  }

  bool whole_ = false;       ///< init() has succeeded, the job's part of it too
  int most_ = 0;             ///< participants of the job at most; 0: there is none
  int participants_ = 1;     ///< and in this buffer
  LivePass<LiveBody> pass_;  ///< last: its end waits for the workers, which read the body
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
