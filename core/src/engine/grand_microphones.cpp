// -- Engine / GrandMicrophones: how they are made, what a tick decides, and the mix -------------------------
// OBJECT:    grand_microphones.hpp's functions: the parts built from the two files (misfit, init, make), the
//            first tables (settle), what the audio thread does at a tick (tick, aim_ways, listen) and for a
//            sub-block (before, mix, add_knocks, own).
// INVARIANT: that header's. Whatever can change a sample is decided at a control tick or at a parameter's own
//            sample, never at a block's edge.
// ENFORCED:  test: test_grand_microphones.cpp, as that header says.
// SEE:       grand_microphones.hpp (the model: the ways, the case, the sleep); mic_filters.hpp (what a way
//            is, and when a table takes its place).

#include "bdsm/engine/grand_microphones.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>

#include "bdsm/fp.hpp"
#include "bdsm/output/mic_points.hpp"
#include "bdsm/tables/sha256.hpp"

namespace bdsm::engine {

using output::GlidingDelay;
using output::MicBuilder;
using output::MicFilters;
using output::MicPlan;
using output::MicPoints;
using output::MicPulls;

namespace {

/// How long after it was handed over a table has taken its place everywhere [s]. The filters' longest layer
/// waits up to 75 ms for its next block, fades in that one, and lets the old table go in the one after it; a
/// way glides for some 0.2 s.
constexpr double kSettlesInS = 0.3;
/// A loudness this close to where it goes has arrived.
constexpr double kArrived = output::MicDesk::kArrived;

/// The points of the bridges by runs, and what each of them has of every pattern, as the filters want them.
struct Patterns {
  /// Copied from the board's file, whose arrays misfit() has looked at.
  explicit Patterns(const ModeTable& board) noexcept
      : weight(board.find("pattern.weight")),
        first(board.find("run.first")),
        memory(Arena::bytes_for<double>(weight.size()) + Arena::bytes_for<int>(first.size())),
        weights(memory.alloc<double>(weight.size())),
        run(memory.alloc<int>(first.size())) {
    if (memory.failed()) return;
    for (std::size_t i = 0; i < weights.size(); ++i)
      weights[i] = weight.number(i / weight.cols, i % weight.cols);
    for (std::size_t i = 0; i < run.size(); ++i) run[i] = static_cast<int>(first.number(i));
  }
  TableArray weight, first;   ///< the file's arrays
  HeapArena memory;           ///< for the two below
  std::span<double> weights;  ///< [points][patterns]
  std::span<int> run;         ///< [runs + 1]
};

}  // namespace

// ===========================================================================================================
// The preparing thread
// ===========================================================================================================

/// The files against each other, then against the soundboard, then what only the filters read of them.
const char* GrandMicrophones::misfit(std::span<const std::byte> live, std::span<const std::byte> board,
                                     std::span<const std::byte> air, MicPulls pulls) noexcept {
  ModeTable of_board, of_air;
  if (of_board.open(board) != Status::ok) return "the board's file";
  if (of_air.open(air) != Status::ok) return "the air's file";
  if (const char* const name = MicBuilder::missing(of_board, of_air, pulls); name != nullptr) return name;
  // Made for this soundboard, and not for another one that looks like it.
  const TableArray mark = of_board.find("microphones.board");
  const Sha256 its = sha256(live);
  if (!mark.is_bytes(its.size())) return "microphones.board";
  for (std::size_t i = 0; i < its.size(); ++i)
    if (mark.byte(i) != its[i]) return "microphones.board";
  const TableArray first = of_board.find("run.first"), weight = of_board.find("pattern.weight");
  if (!first.is(first.rows, 1) || first.rows < 2) return "run.first";
  const double points = first.number(first.rows - 1);
  const auto patterns = static_cast<std::size_t>(MicBuilder::patterns(of_board)[0]);
  if (weight.cols < patterns || !weight.is(static_cast<std::size_t>(points), weight.cols))
    return "pattern.weight";
  return pulls == MicPulls::three ? MicPoints::missing(of_board, pulls) : nullptr;
}

/// The sample-by-sample piano: it tells the filters its forces itself.
Status GrandMicrophones::init(LivePiano& piano, const LiveBoard& live, std::span<const std::byte> live_file,
                              std::span<const std::byte> board, std::span<const std::byte> air,
                              const MicRig& rig, int ahead) noexcept {
  leave();
  in_loop_ = false, pulls_ = MicPulls::two, piano_ = &piano;
  const Status made = set_up(piano, live, live_file, board, air, rig, ahead);
  if (made != Status::ok) piano_ = nullptr;
  return made;
}

/// The piano in blocks: it has a place for its ears, and gets the filters lent.
Status GrandMicrophones::init(FullGrand& piano, const LiveBoard& live, std::span<const std::byte> live_file,
                              std::span<const std::byte> board, std::span<const std::byte> air,
                              const MicRig& rig) noexcept {
  leave();
  in_loop_ = true, piano_ = nullptr, full_ = &piano;
  pulls_ = piano.has_metal() ? MicPulls::three : MicPulls::two;
  Status made = set_up(piano, live, live_file, board, air, rig, 1);
  if (made == Status::ok) made = piano.lend(&loop_);
  if (made != Status::ok) full_ = nullptr, ready_ = false;
  return made;
}

/// The parts, then the rig as it stands before anything has sounded.
template <class AnyPiano>
Status GrandMicrophones::set_up(const AnyPiano& piano, const LiveBoard& live,
                                std::span<const std::byte> live_file, std::span<const std::byte> board,
                                std::span<const std::byte> air, const MicRig& rig, int ahead) noexcept {
  ready_ = false;
  if (!piano.ready() || misfit(live_file, board, air, pulls_) != nullptr) return Status::invalid_argument;
  ModeTable of_board, of_air;  // opened by misfit() once: they can be
  (void)of_board.open(board), (void)of_air.open(air);
  fs_ = piano.spec().fs;
  if (const Status made = make(live, of_board, of_air, ahead); made != Status::ok) return made;
  find_case(piano);
  glide_ = 1.0 - std::exp(-1.0 / (kGlideS * fs_));
  settle_in_ = static_cast<int>(kSettlesInS * fs_);
  ring_out_ = plan_.end() + static_cast<int>(most_way_) + settle_in_;
  heard_.fill({}), placed_.fill(false);
  arranged_.clear();
  for (auto& box : shown_) box.clear();
  clean_ = true, time_ = 0;
  told_.fill(std::numeric_limits<double>::quiet_NaN()), news_ = false;
  take_rig(rig);
  wanted_ = rig;
  for (int m = 0; m < kMics; ++m) placer_.ask(m, rig.stand[at(m)].at);
  reset();
  ready_ = true;
  return Status::ok;
}

/// The plan first, since the sizes of the rest follow from it.
Status GrandMicrophones::make(const LiveBoard& live, const ModeTable& board, const ModeTable& air,
                              int ahead) noexcept {
  // 1. How a response of three seconds is cut at this rate.
  MicPlan::Spec cut;
  cut.sample_rate = fs_, cut.patterns = MicBuilder::patterns(board, pulls_);
  plan_memory_.reset(new (std::nothrow) HeapArena(MicPlan::required_bytes(cut)));
  if (plan_memory_ == nullptr) return Status::out_of_memory;
  if (const Status s = plan_.init(*plan_memory_, cut); s != Status::ok) return s;
  // 2. What the filters are made for. Which points an end pushes the small live board says, for the two
  //    directions that it has; for three of them the file says it, together with the patterns.
  const bool three = pulls_ == MicPulls::three;
  const Patterns patterns(board);
  HeapArena points_memory(three ? MicPoints::required_bytes(board, pulls_) : 0);
  MicPoints points;
  if (patterns.memory.failed()) return Status::out_of_memory;
  most_way_ = std::ceil(kFarthestS * fs_);
  MicFilters::Spec spec;
  spec.plan = &plan_;
  spec.pattern = patterns.weights, spec.run = patterns.run;
  if (three) {
    if (const Status s = points.init(points_memory, board, pulls_); s != Status::ok) return s;
    points.describe(spec);
  }
  spec.mics = kMics, spec.tables = kTables;
  spec.most_delay = static_cast<int>(most_way_), spec.most_block = kControlPeriod;
  // 3. Room for everything.
  const std::size_t ring = std::bit_ceil(
      static_cast<std::size_t>(GlidingDelay::reach(static_cast<int>(most_way_)) + kControlPeriod));
  const std::size_t of_builder = MicBuilder::required_bytes(board, air, plan_, pulls_);
  const std::size_t of_filters =
      in_loop_ ? MicsInLoop::required_bytes(live, spec) : LiveMicrophones::required_bytes(live, spec, ahead);
  if (of_builder == 0 || of_filters == 0) return Status::invalid_argument;
  builder_memory_.reset(new (std::nothrow) HeapArena(of_builder));
  memory_.reset(new (std::nothrow) HeapArena(of_filters + output::BetweenSamples::required_bytes() +
                                             kSides * Arena::bytes_for<double>(ring)));
  if (builder_memory_ == nullptr || memory_ == nullptr) return Status::out_of_memory;
  for (std::span<double>& side : ring_) side = memory_->alloc<double>(ring);
  ring_mask_ = ring - 1;
  // 4. The parts, one on the other.
  if (const Status s = between_.init(*memory_); s != Status::ok) return s;
  if (const Status s = builder_.init(*builder_memory_, board, air, plan_, pulls_); s != Status::ok) return s;
  if (const Status s =
          in_loop_ ? loop_.init(*memory_, live, spec) : mics_.init(*memory_, *piano_, live, spec, ahead);
      s != Status::ok)
    return s;
  HeapArena scratch(builder_.scratch());
  const std::span<std::byte> room = scratch.alloc<std::byte>(builder_.scratch());
  if (scratch.failed()) return Status::out_of_memory;
  if (const Status s = placer_.init(builder_, its_filters(), room.data()); s != Status::ok) return s;
  for (Knocks& k : knocks_) k = Knocks{}, k.delay.init(between_, fs_, 0.0);
  for (output::MicDesk& own : own_desk_)
    if (const Status s = own.prepare(fs_, kMics); s != Status::ok) return s;
  return desk_.prepare(fs_, kMics);
}

/// The case's middle is given from the middle of the board, with z away from the lid: the microphones' frame
/// begins at a corner of the board and has z towards the lid.
template <class AnyPiano>
void GrandMicrophones::find_case(const AnyPiano& piano) noexcept {
  const CaseBankSpec& bank = piano.spec().case_spec.bank;
  case_at_ = {0.5 * builder_.long_m() + bank.centre_dx_m, 0.5 * builder_.wide_m() + bank.centre_dy_m,
              -bank.centre_z_m};
  sound_m_s_ = bank.sound_speed_m_s;
  const CaseDescription& description = piano.case_noise().description();
  for (int j = 0; j < kSides; ++j) {
    // Without a case there is no distance to it either, and its knocks stay out.
    r0_[at(j)] = piano.spec().case_noise ? description.mic_distance_m[std::min(j, bank.mic_count - 1)] : 0.0;
    late_[at(j)] = piano.case_delay(j);
  }
}

/// Only a board that is computed from a piano's plan has an outline, and on all of these the hammers strike
/// along its front edge. Half-way along it, a line across the board leaves it for the last time at the open
/// side.
PianoPlan GrandMicrophones::plan() const noexcept {
  PianoPlan p = kPlate;
  p.long_m = builder_.long_m(), p.wide_m = p.side_m = builder_.wide_m();
  const TableArray corner = builder_.outline_m();
  if (corner.rows < 3) return p;
  p.strike_m = kSteinwayB.strike_m, p.side_m = 0.0;
  const double half = 0.5 * p.long_m;
  for (std::size_t i = 0; i < corner.rows; ++i) {
    const std::size_t j = i + 1 < corner.rows ? i + 1 : 0;
    const double x0 = corner.number(i, 0), x1 = corner.number(j, 0);
    if ((x0 < half) == (x1 < half)) continue;
    const double part = (half - x0) / (x1 - x0);
    p.side_m = std::fmax(p.side_m, corner.number(i, 1) + part * (corner.number(j, 1) - corner.number(i, 1)));
  }
  return p;
}

/// The filters' job lets go of the threads, and the piano of the filters. A full piano first gives the ears'
/// half what still waits for it in its ring: that half goes on with the next piano, and has to be as told_
/// says.
void GrandMicrophones::leave() noexcept {
  if (piano_ != nullptr) mics_.leave(*piano_);
  if (full_ != nullptr) {
    full_->catch_up();
    (void)full_->lend(nullptr);
    full_ = nullptr;
  }
  listening_ = false, participants_ = 1;
}

/// Where the case is and how late its knocks come (find_case) follow from the piano's description, which is
/// the same but for the strings.
void GrandMicrophones::move_to(LivePiano& piano) noexcept {
  leave();
  piano_ = &piano;
  reset();
}

/// The same, on the full board. The ears fit the new piano, for they fitted one of the same table.
void GrandMicrophones::move_to(FullGrand& piano) noexcept {
  leave();
  loop_.reset();
  full_ = &piano;
  (void)piano.lend(&loop_);
  reset();
}

/// All but the builder's memory. The plan says where the filters' pieces lie, so it is theirs as well.
void GrandMicrophones::keep(rt::MemoryKeeper* keeper) noexcept {
  if (plan_memory_ != nullptr) (void)plan_memory_->keep(keeper);
  if (memory_ != nullptr) (void)memory_->keep(keeper);
  (void)kept_.keep(keeper, this, sizeof(*this));
}

/// The placer moves a wish to the nearest place that is allowed, and says so.
bool GrandMicrophones::stands(int m, const output::MicSetting& s) const noexcept {
  output::MicSetting there = s;
  there.place = placer_.allowed(s.place);
  return placed_[at(m)] && heard_[at(m)].best && heard_[at(m)].setting == there;
}

/// A round of the filters without a force lets tables that have been handed over take their places, and tells
/// their ways; a clear() frees those that they have replaced. One such turn comes first, so that there is
/// room for what is missing, whatever has been moved while no audio ran; the other one puts that into place,
/// so that the ways are aimed before the first sample. The ears' half of a full piano does its part of a turn
/// by itself.
Status GrandMicrophones::settle() noexcept {
  if (piano_ == nullptr && full_ == nullptr) return Status::not_ready;
  if (full_ != nullptr) full_->catch_up();  // from here on nobody else is in the loop
  const auto inputs = in_loop_ ? std::size_t{0} : static_cast<std::size_t>(piano_->listener_inputs());
  HeapArena room(Arena::bytes_for<std::byte>(builder_.scratch()) + Arena::bytes_for<double>(inputs));
  const std::span<std::byte> scratch = room.alloc<std::byte>(builder_.scratch());
  const std::span<double> nothing = room.alloc<double>(inputs);
  if (room.failed()) return Status::out_of_memory;
  std::fill(nothing.begin(), nothing.end(), 0.0);
  const auto turn = [&]() noexcept {
    if (!in_loop_) {
      mics_.rest();
      MicFilters& f = mics_.filters();
      while (!f.full()) f.put(nothing.data());
      f.begin();
      f.run();
      clean_ = false;
    }
    time_ = 0;  // what follows is before the first sample, so it applies at once
    (void)look();
    aim_ways();
    if (in_loop_) {
      tell_ears(true);
      loop_.settle();
    }
    reset();
  };

  MicRig rig;
  if (arranged_.take(rig)) take_rig(rig);
  turn();
  for (int m = 0; m < kMics; ++m)
    if (const output::MicSetting& s = wanted_.stand[at(m)].at; !stands(m, s))
      (void)placer_.make(m, s, 0, scratch.data());
  turn();
  return Status::ok;
}

// ===========================================================================================================
// The message thread
// ===========================================================================================================

/// The places to the placer, which forgets those that are overtaken; the switches into the box.
void GrandMicrophones::arrange(const MicRig& rig) noexcept {
  if (!ready_) return;
  wanted_ = rig;
  for (int m = 0; m < kMics; ++m) placer_.ask(m, rig.stand[at(m)].at);
  arranged_.put(rig);
}

// ===========================================================================================================
// The audio thread: what a tick decides
// ===========================================================================================================

/// Nothing sounds, so every glide may be at its end. (The ears' half of a full piano is reset by that.)
void GrandMicrophones::reset() noexcept BDSM_NONBLOCKING {
  if (piano_ == nullptr && full_ == nullptr) return;
  if (!clean_) mics_.clear();
  clean_ = true;
  for (const std::span<double> side : ring_) std::fill(side.begin(), side.end(), 0.0);
  for (Knocks& k : knocks_) k.gain = k.target, k.delay.rest(k.delay.goal());
  desk_.reset();
  for (output::MicDesk& own : own_desk_) own.reset();
  time_ = 0, left_ = 0;
  listen(false);
}

/// The parameters' three and the rig's. One that doesn't go to the mix is mute in it, and its solo is not the
/// others' silence. A desk refuses only numbers that are none: then the strip stays.
void GrandMicrophones::give_strip(int m) noexcept BDSM_NONBLOCKING {
  output::MicStrip s = strip_[at(m)];
  if (!in_mix_[at(m)]) s.mute = true, s.solo = false;
  (void)desk_.set(m, s);
}

/// A microphone that is off neither counts for the ways nor hears the case; nor does one that goes nowhere.
void GrandMicrophones::take_rig(const MicRig& rig) noexcept BDSM_NONBLOCKING {
  delays_.travel = rig.travel;
  for (int m = 0; m < kMics; ++m) {
    const MicStand& s = rig.stand[at(m)];
    bool somewhere = false;
    for (const bool there : s.to) somewhere = somewhere || there;
    delays_.on[at(m)] = s.on && somewhere;
    if (!in_loop_) mics_.filters().set_on(m, delays_.on[at(m)]);
    strip_[at(m)].flipped = s.flipped, strip_[at(m)].solo = s.solo;
    in_mix_[at(m)] = s.to[0];
    give_strip(m);
    for (int j = 0; j < kOwn; ++j)  // all on the microphone's side of its pair
      (void)own_desk_[at(j)].set(
          m, {.pan = m % 2 == 0 ? -1.0 : 1.0, .flipped = s.flipped, .mute = !s.to[at(1 + j)]});
    place_knocks(m);
  }
}

/// Each new table: where its microphone now is, for the case; and on to whoever draws it.
bool GrandMicrophones::look() noexcept BDSM_NONBLOCKING {
  bool any = false;
  for (int m = 0; m < kMics; ++m) {
    if (!placer_.heard(m, heard_[at(m)])) continue;
    placed_[at(m)] = any = true;
    place_knocks(m);
    shown_[at(m)].put(heard_[at(m)]);
  }
  return any;
}

/// Its way, and its loudness: 1 / r, as much louder as the filters make the board.
void GrandMicrophones::place_knocks(int m) noexcept BDSM_NONBLOCKING {
  Knocks& k = knocks_[at(m)];
  const double r = length(heard_[at(m)].setting.place - case_at_);
  k.way = r / sound_m_s_ * fs_;
  const bool heard = delays_.on[at(m)] && placed_[at(m)];
  k.target = heard ? r0_[at(m % kSides)] / std::max(r, kNearCase) * heard_[at(m)].gain : 0.0;
  if (time_ == 0) k.gain = k.target;
}

/// The rule of the overview (MicDelays). What it does to the board's sound, `moved`, it does to the case's.
/// The filters of a full piano are not this thread's to ask; but the box that brought a table's news has said
/// how long its way is.
void GrandMicrophones::aim_ways() noexcept BDSM_NONBLOCKING {
  for (int m = 0; m < kMics; ++m) {
    delays_.has[at(m)] = in_loop_ ? placed_[at(m)] : mics_.filters().has_table(m);
    delays_.way[at(m)] = in_loop_ ? heard_[at(m)].way : mics_.filters().way(m);
  }
  const std::array<double, MicDelays::kMics> offsets = delays_.offsets();
  for (int m = 0; m < kMics; ++m) {
    const double way = delays_.way[at(m)], offset = offsets[at(m)];
    if (!in_loop_) mics_.filters().set_offset(m, offset);
    // Whole samples: what bangs needs no better time, and a delay at rest on one is a copy. (Every delay
    // reads some samples behind the present; it is the same kind that the filters have, so that cancels.)
    const double moved = std::clamp(way + offset, 0.0, most_way_) - way;
    Knocks& k = knocks_[at(m)];
    const double late = k.way + moved - late_[at(m % kSides)];
    k.delay.aim(std::round(std::clamp(late, 0.0, most_way_)));
    if (time_ == 0) k.delay.rest(k.delay.goal());
  }
}

/// One number after the other, as MicsInLoop counts them.
double GrandMicrophones::setting(int what) const noexcept BDSM_NONBLOCKING {
  if (what == MicsInLoop::kTravel) return static_cast<double>(delays_.travel);
  if (what < MicsInLoop::kTrim) return delays_.on[at(what - MicsInLoop::kOn)] ? 1.0 : 0.0;
  return delays_.trim[at(what - MicsInLoop::kTrim)];
}

/// What has not changed is not said again, so most ticks say nothing. If the ring is full the rest waits for
/// the next tick. Ears that rest would not see that a table has come, or that somebody has switched them on:
/// so with any news they are asked to work on until that has faded in.
void GrandMicrophones::tell_ears(bool at_once) noexcept BDSM_NONBLOCKING {
  if (full_ == nullptr) return;
  for (int what = 0; what < MicsInLoop::kSettings; ++what) {
    const double now = setting(what);
    if (told_[at(what)] == now) continue;
    if (at_once)
      loop_.change(what, now);
    else if (!full_->tell_ears(what, now))
      return;
    told_[at(what)] = now;
  }
  if (at_once || (news_ && full_->tell_ears(MicsInLoop::kListen, settle_in_))) news_ = false;
}

/// Between two process() calls of the piano. A round that nobody has finished is done here before the
/// filters are left alone; all it can hold is silence. A full piano is always heard.
void GrandMicrophones::listen(bool on) noexcept BDSM_NONBLOCKING {
  if (in_loop_ || on == listening_) return;
  listening_ = on;
  if (on) {
    mics_.listen_to(*piano_);
  } else {
    mics_.rest();
    piano_->set_listener(nullptr, nullptr);
  }
}

/// New places and tables, then the ways, which depend on them, then who sleeps.
void GrandMicrophones::tick() noexcept BDSM_NONBLOCKING {
  bool changed = false;
  if (MicRig rig; arranged_.take(rig)) take_rig(rig), changed = true;
  changed = look() || changed;
  aim_ways();
  if (in_loop_) {
    news_ = news_ || changed;
    return tell_ears();
  }
  if (!piano_->asleep())
    left_ = ring_out_;
  else if (changed)
    left_ = std::max(left_, settle_in_);
  listen(left_ > 0);
  left_ = std::max(0, left_ - kControlPeriod);
}

// ===========================================================================================================
// The audio thread: a sub-block
// ===========================================================================================================

/// A note between two ticks wakes the piano, and its first force must not be missed.
void GrandMicrophones::before() noexcept BDSM_NONBLOCKING {
  if (in_loop_) return;
  if (!listening_ && !piano_->asleep()) {
    left_ = ring_out_;
    listen(true);
  }
  if (!listening_ || offered_) return;
  mics_.begin_buffer(participants_);
  offered_ = true;
}

/// The board through the filters, the case beside it, and the desk.
void GrandMicrophones::mix(const double* const* knocks, double* left, double* right,
                           int n) noexcept BDSM_NONBLOCKING {
  std::array<double*, kMics> row{};
  for (int m = 0; m < kMics; ++m) row[at(m)] = row_[at(m)].data();
  if (full_ != nullptr) {
    for (int m = 0; m < kMics; ++m) loop_.sound(m, full_->heard() - n, n, row[at(m)]);
  } else if (listening_) {
    mics_.take(row.data(), n);
    clean_ = false;
  } else {
    for (Row& r : row_) std::fill_n(r.begin(), n, 0.0);
  }
  add_knocks(knocks, n);
  std::fill_n(left, n, 0.0);
  std::fill_n(right, n, 0.0);
  desk_.mix(row.data(), left, right, n);
  time_ += n;
}

/// The rows are as mix() has left them.
void GrandMicrophones::own(int j, double* left, double* right, int n) noexcept BDSM_NONBLOCKING {
  std::array<const double*, kMics> row{};
  for (int m = 0; m < kMics; ++m) row[at(m)] = row_[at(m)].data();
  std::fill_n(left, n, 0.0);
  std::fill_n(right, n, 0.0);
  own_desk_[at(j)].mix(row.data(), left, right, n);
}

/// The two built-in microphones' samples into their rings, and from there to each microphone of a side with
/// its own delay and loudness.
void GrandMicrophones::add_knocks(const double* const* knocks, int n) noexcept BDSM_NONBLOCKING {
  for (int j = 0; j < kSides; ++j)
    for (int i = 0; i < n; ++i) ring_[at(j)][static_cast<std::size_t>(time_ + i) & ring_mask_] = knocks[j][i];
  Row late;
  for (int m = 0; m < kMics; ++m) {
    Knocks& k = knocks_[at(m)];
    if (k.gain == 0.0 && k.target == 0.0) {
      k.delay.rest(k.delay.goal());
      continue;
    }
    k.delay.run(ring_[at(m % kSides)].data(), ring_mask_, time_, late.data(), n);
    Row& row = row_[at(m)];
    if (k.gain == k.target) {
      for (int i = 0; i < n; ++i) row[at(i)] = fmadd(k.gain, late[at(i)], row[at(i)]);
      continue;
    }
    for (int i = 0; i < n; ++i) {
      const double left_over = k.target - k.gain;
      k.gain = std::fabs(left_over) < kArrived ? k.target : fmadd(glide_, left_over, k.gain);
      row[at(i)] = fmadd(k.gain, late[at(i)], row[at(i)]);
    }
  }
}

}  // namespace bdsm::engine
