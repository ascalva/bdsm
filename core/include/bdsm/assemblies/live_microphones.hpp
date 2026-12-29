#pragma once
// -- Assemblies / LiveMicrophones: the microphones that hear a live piano -----------------------------------
// OBJECT:    LiveMicrophones, the microphones' filters (output/mic_filters.hpp) on the bridges of a live
//            piano: every string's end pushes on the points of the bridge that it stands on, and the filters'
//            rounds are worked out by the threads that make the board's passes.
// INVARIANT: the filters get the force of every string's end in every sample that the piano makes, in order
//            and without a gap, at the points and with the weights by which the board itself takes it; the
//            sound is the same to the bit for any number of threads (mic_rounds.hpp); no function of a buffer
//            allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_microphones.cpp (against filters that are fed end by end on one thread; the bits
//            on two groups of threads); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            wherever the compiler has it.
// SEE:       ADR-0007 13 (the microphones that one plays with); piano.hpp (set_listener); mic_rounds.hpp (the
//            rounds, and whose threads work on them); live_board.hpp (the points).
//
// Why from the forces. A microphone could listen to the board's modes, and today's two do. But its weights on
// them hold for one place, and to move it they would have to be found anew for 2,400 modes. The filters are
// made from where the bridge is pushed to where the microphone stands, the board and the air in between
// included, and a new place is a new table (output/mic_builder.hpp). So they ask the piano for nothing but
// the forces on its bridges, and the piano does not know who listens.
//
// Who calls what, in a host's buffer, on the audio thread:
//
//   the pools' owner   begin_block() of the strings' pool, then of the board's
//   the instrument     begin_buffer(p); piano.process(...), which tells the forces, sample after sample;
//                      take(out, n): the sound of the same samples, one signal for each microphone
//
// The first sample of a sound comes 1.5 ms after the force at the earliest, the time in which a sound goes
// half a meter, so the filters' work can wait for a gap between the passes.
//
// Not here: the tables, and where a microphone stands (whoever has filters() lends and hands them over);
// level, place between the speakers, the mix; the sound of the case and of the network, which come from the
// piano itself.

#include <algorithm>
#include <cstddef>
#include <span>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/assemblies/mic_rounds.hpp"
#include "bdsm/config.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// The microphones of a live piano (the overview). They own no memory: the arena, the plan of the filters and
/// the piano must outlive them, or an end to listening (leave()). One thread at a time, but for the builder's
/// side of filters(). Neither copyable nor movable: the piano and the board's group hold their address.
class LiveMicrophones {
 public:
  using Filters = output::MicFilters;

  LiveMicrophones() noexcept = default;
  LiveMicrophones(const LiveMicrophones&) = delete;
  LiveMicrophones& operator=(const LiveMicrophones&) = delete;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The arena bytes that init() takes; 0 where it would refuse. Of `s` everything counts but its inputs and
  /// points, which are the piano's and the board's.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, Filters::Spec s,
                                                  int max_participants) noexcept {
    if (!b.ready() || max_participants < 1 || max_participants > rt::AheadJob::kMaxParticipants) return 0;
    const int seats = LiveBody::seats_for(b);
    HeapArena room(way_bytes(seats));
    take_way(s, b, seats, room, [](int end) { return end; });
    const std::size_t filters = Filters::required_bytes(s);
    // How many units a round has only init() finds out; a job for the most that there may be asks for 0.3 MB.
    const std::size_t job =
        rt::AheadJob::required_bytes(Filters::groups(), rt::AheadJob::kMaxUnits, max_participants);
    return filters == 0 || job == 0 ? 0 : filters + job;
  }
  /// The filters `s` for `piano`, which has been built on board b and has its blocks (blocks_ready()),
  /// silent, all tables free; for at most max_participants threads of the board's group, the caller among
  /// them. The points of `s.pattern` and `s.run` are the board's, a run's after the other's
  /// (LiveBoard::reads). They hear nothing before listen_to(). invalid_argument for a board or a number of
  /// threads that cannot be and for what Filters::invalid_field() names; out_of_memory for an arena too
  /// small. Either leaves them not ready().
  template <class P>
  Status init(Arena& arena, const P& piano, const LiveBoard& b, Filters::Spec s,
              int max_participants) noexcept {
    ready_ = false;
    rounds_.unbind();
    if (!b.ready() || piano.listener_inputs() < 2 * b.strings()) return Status::invalid_argument;
    HeapArena room(way_bytes(piano.listener_inputs()));
    take_way(s, b, piano.listener_inputs(), room, [&piano](int end) { return piano.seat_of_end(end); });
    if (const Status made = filters_.init(arena, s); made != Status::ok) return made;
    if (const Status made = rounds_.init(arena, filters_, max_participants); made != Status::ok) return made;
    ready_ = true;
    return Status::ok;
  }
  /// init() has succeeded, and no later one failed.
  [[nodiscard]] bool ready() const noexcept { return ready_; }

  /// The room that take_way() needs for so many inputs.
  [[nodiscard]] static std::size_t way_bytes(int seats) noexcept {
    return Arena::bytes_for<int>(4 * at(seats)) + Arena::bytes_for<double>(4 * at(seats));
  }
  /// The way from the strings to the points of the bridges, into the filters' spec, for `seats` inputs: input
  /// seat_of(i) is end i of board b (a string's end up and down, then all of them across), which pushes the
  /// four points that it reads. The other inputs push nothing. The two arrays lie in `room`, and the filters
  /// read them in their init() alone. Also for whoever hears the same strings on another board
  /// (engine/mics_in_loop.hpp).
  template <class SeatOf>
  static void take_way(Filters::Spec& s, const LiveBoard& b, int seats, Arena& room,
                       SeatOf&& seat_of) noexcept {
    const std::span<int> point = room.alloc<int>(4 * at(seats));
    const std::span<double> weight = room.alloc<double>(4 * at(seats));
    if (room.failed()) return;
    std::fill(point.begin(), point.end(), 0);
    std::fill(weight.begin(), weight.end(), 0.0);
    for (int end = 0; end < 2 * b.strings(); ++end) {
      const ReadsFour& reads = b.reads(end);
      for (std::size_t k = 0; k < 4; ++k) {
        point[4 * at(seat_of(end)) + k] = reads.at[k];
        weight[4 * at(seat_of(end)) + k] = reads.weight[k];
      }
    }
    s.inputs = seats, s.points = b.points(), s.point = point, s.point_weight = weight;
  }

  /// From the next sample on they hear `piano`, the one that init() was given: between two buffers.
  template <class P>
  void listen_to(P& piano) noexcept BDSM_NONBLOCKING {
    piano.set_listener(&LiveMicrophones::hear, this);
  }
  /// The threads that make its board's passes work out the rounds as well, whenever no pass waits for them.
  /// After the piano's bind_board_executor(); not_ready without. Off the audio thread, outside a buffer.
  template <class P>
  Status share_threads(P& piano) noexcept {
    return piano.stand_behind_board(rounds_);
  }
  /// The end of both: before the piano is built again, loses its threads or goes. Off the audio thread,
  /// outside a buffer.
  template <class P>
  void leave(P& piano) noexcept {
    piano.set_listener(nullptr, nullptr);
    rounds_.unbind();
  }

  /// The filters: their builder's side (borrow(), numbers(), hand_over()) for any thread, set_on() and
  /// set_offset() for the audio thread.
  [[nodiscard]] Filters& filters() noexcept BDSM_NONBLOCKING { return filters_; }
  /// The rounds' job, for what it tells of itself.
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return rounds_.job(); }

  // =========================================================================================================
  // The audio thread
  // =========================================================================================================

  /// A host's buffer begins, with so many participants of the board's group, the caller among them; before
  /// the piano's process().
  void begin_buffer(int participants) noexcept BDSM_NONBLOCKING { rounds_.begin_buffer(participants); }
  /// The sound of the next n samples, out[m][i] at microphone m [Pa]: after process(), as many as that has
  /// made.
  void take(double* const* out, int n) noexcept BDSM_NONBLOCKING { rounds_.take(out, n); }
  /// All sound forgotten, as for a host's reset; the tables stay. It writes some 30 MB.
  void clear() noexcept BDSM_NONBLOCKING { rounds_.clear(); }
  /// The round under way is done: for a program that may fork, before each of its calls returns
  /// (rt/ahead_job.hpp).
  void rest() noexcept BDSM_NONBLOCKING { rounds_.rest(); }

 private:
  /// What a piano calls after each sample (Piano::set_listener).
  static void hear(void* self, const double* forces) noexcept BDSM_NONBLOCKING {
    static_cast<LiveMicrophones*>(self)->rounds_.put(forces);
  }

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

  bool ready_ = false;
  Filters filters_;
  MicRounds<Filters> rounds_;  ///< last: its end waits for the threads that work on the filters
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
