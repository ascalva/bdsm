// -- Output / MicPlacer: whose turn it is, and who does what ------------------------------------------------
// OBJECT:    what mic_placer.hpp describes: the word that the helpers share, the choice of the next place,
//            and the end of a table.
// INVARIANT: that header's. What is not atomic is written by one helper at a time, and each hands it to the
//            next with turn_: it stores the word with release, and whoever takes a piece or begins to choose
//            has loaded it with acquire. What a helper did with its piece comes to whoever ends the phase
//            through left_, which every helper counts down with both.
// ENFORCED:  that header's.
// SEE:       mic_placer.hpp (the overview).

#include "bdsm/output/mic_placer.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "bdsm/output/mic_level.hpp"

namespace bdsm::output {

namespace {

constexpr double kBefore = 1.0;  ///< the usual microphone's way from the open side [m]
constexpr double kAbove = 0.6;   ///< and its height over the board, 1.4 m over the floor [m]

/// Whether all three numbers are finite.
bool finite(Vec3 a) noexcept BDSM_NONBLOCKING {
  return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// The checks, the usual microphone's level, and then a placer that nobody has asked for anything.
Status MicPlacer::init(MicBuilder& builder, MicFilters& filters, std::byte* scratch) noexcept {
  builder_ = nullptr;
  if (!builder.ready() || !filters.ready()) return Status::invalid_argument;
  if (&builder.plan() != &filters.plan()) return Status::invalid_argument;  // tables of another cut
  const int table = filters.borrow();
  if (table == MicFilters::kNone) return Status::invalid_argument;
  builder_ = &builder, filters_ = &filters;

  // The usual microphone's level. Its table is of no other use.
  const std::span<double> numbers(filters.numbers(table), builder.plan().numbers());
  builder.build(request({kNobody, table, usual(), true}), numbers, scratch);
  usual_ = loudness_of(builder.plan(), numbers);
  filters.give_back(table);
  for (int phase = 0; phase < MicBuilder::kPhases; ++phase)
    if (const int n = builder.pieces(phase); n < 1 || n > Turn::kMostPieces) builder_ = nullptr;
  if (!ready()) return Status::invalid_argument;

  // Nothing asked for, nothing under way.
  for (rt::Newest<MicSetting>& box : asked_) box.clear();
  for (rt::Newest<MicHeard>& box : heard_) box.clear();
  has_asked_.fill(false), wish_.fill(Wish{});
  last_mic_ = passed_over_ = 0;
  step_back();
  return Status::ok;
}

/// It looks at the middle of the open side, straight across the board.
MicSetting MicPlacer::usual() const noexcept {
  MicSetting s;
  s.place = {0.5 * builder_->long_m(), builder_->wide_m() + kBefore, kAbove};
  s.aim = {0.0, -1.0, 0.0};
  return s;
}

// ===========================================================================================================
// The player's side
// ===========================================================================================================

/// The builder takes any place and any aim, but not numbers that are none.
bool MicPlacer::usable(int mic, const MicSetting& s) const noexcept BDSM_NONBLOCKING {
  const bool there = ready() && mic >= 0 && mic < filters_->mics();
  const bool numbers = finite(s.place) && finite(s.aim) && std::isfinite(s.pressure);
  return there && numbers;
}

/// Into the microphone's box, if it says something new. A window may well say the same sixty times a second,
/// and a box that is filled again would drop the better table each time.
void MicPlacer::ask(int mic, const MicSetting& s) noexcept BDSM_NONBLOCKING {
  if (!usable(mic, s) || (has_asked_[at(mic)] && s == last_asked_[at(mic)])) return;
  last_asked_[at(mic)] = s, has_asked_[at(mic)] = true;
  asked_[at(mic)].put(s);
}

/// Out of the other box, which the last helper of a table has filled.
bool MicPlacer::heard(int mic, MicHeard& to) noexcept BDSM_NONBLOCKING {
  return mic >= 0 && mic < kMics && heard_[at(mic)].take(to);
}

// ===========================================================================================================
// A helper's piece
// ===========================================================================================================

/// Takes the next piece by moving the word on, or, if no table is under way, the task of beginning one.
MicPlacer::Work MicPlacer::work(std::byte* scratch) noexcept {
  if (!ready()) return Work::nothing;
  std::uint32_t word = turn_.load(std::memory_order_acquire);
  for (;;) {
    const Turn turn(word);
    const bool idle = turn.phase == Turn::kIdle;
    if (!idle && turn.next >= turn.pieces) return Work::wait;  // also while somebody is choosing
    const std::uint32_t then = idle ? Turn(Turn::kChoosing, 0).word() : word + 1;
    if (!turn_.compare_exchange_weak(word, then, std::memory_order_acquire, std::memory_order_acquire))
      continue;  // another one was quicker; `word` is what there is now
    if (idle) return begin_next();
    // Nobody needs a table for a place that the hand has left: then the pieces are only counted.
    if (!overtaken()) builder_->piece(turn.phase, turn.next, scratch);
    if (left_.fetch_sub(1, std::memory_order_acq_rel) == 1) end_phase(turn.phase);
    return Work::done;
  }
}

/// The level is no matter of the builder's.
MicRequest MicPlacer::request(const Job& job) noexcept {
  const MicSetting& s = job.setting;
  return {s.place, s.aim, s.kind, s.pressure, !job.best};
}

// ===========================================================================================================
// What one helper does for all
// ===========================================================================================================

/// By the helper that has said "choosing". Without a free table the choice is forgotten and made anew later:
/// the wish is still there.
MicPlacer::Work MicPlacer::begin_next() noexcept {
  look_for_wishes();
  const bool any = choose();
  if (any) job_.table = filters_->borrow();
  if (!any || job_.table == MicFilters::kNone) {
    step_back();
    return any ? Work::wait : Work::nothing;
  }
  builder_->begin(request(job_), {filters_->numbers(job_.table), builder_->plan().numbers()});
  open(0);
  return Work::done;
}

/// A place that has gone away and come back before anybody looked is not a new one.
void MicPlacer::look_for_wishes() noexcept {
  for (int m = 0; m < filters_->mics(); ++m) {
    Wish& wish = wish_[at(m)];
    MicSetting s;
    if (!asked_[at(m)].take(s) || (wish.known && s == wish.setting)) continue;
    wish = {s, true, true, true};
  }
}

/// Rough tables first, but a better one that has waited for kPatience of them goes before the next.
bool MicPlacer::choose() noexcept {
  // In turn: the first one after the last that wants something.
  const int mics = filters_->mics();
  const auto next = [&](auto&& wants) {
    for (int i = 1; i <= mics; ++i)
      if (const int m = (last_mic_ + i) % mics; wants(wish_[at(m)])) return m;
    return kNobody;
  };
  const int moved = next([](const Wish& w) { return w.rough; });
  const int waiting = next([](const Wish& w) { return w.best && !w.rough; });
  if (moved == kNobody && waiting == kNobody) return false;

  job_.best = moved == kNobody || (waiting != kNobody && passed_over_ >= kPatience);
  job_.mic = last_mic_ = job_.best ? waiting : moved;
  job_.setting = wish_[at(job_.mic)].setting;
  passed_over_ = job_.best || waiting == kNobody ? 0 : passed_over_ + 1;
  return true;
}

/// The count first: whoever sees the word may be done with a piece at once.
void MicPlacer::open(int phase) noexcept {
  const int pieces = builder_->pieces(phase);
  left_.store(pieces, std::memory_order_relaxed);
  turn_.store(Turn(phase, pieces).word(), std::memory_order_release);
}

/// By the helper that did the last piece, while all others find nothing to take.
void MicPlacer::end_phase(int phase) noexcept {
  // If some pieces were only counted, this is still true: a box stays fresh until somebody chooses again.
  if (overtaken()) {
    filters_->give_back(job_.table);
    step_back();
    return;
  }
  if (phase + 1 < MicBuilder::kPhases) return open(phase + 1);
  hand_over(0);
  step_back();
}

/// The builder's response is what one hears; `even` changes how loud it is, and nothing else.
void MicPlacer::hand_over(std::int64_t from) noexcept {
  const MicPlan& plan = builder_->plan();
  const std::span<double> numbers(filters_->numbers(job_.table), plan.numbers());
  MicHeard now{job_.setting, job_.best, 1.0, builder_->delay()};
  now.setting.place = builder_->allowed(job_.setting.place);
  if (job_.setting.even) {
    // max(): a table without any sound stays so.
    now.gain = std::min(kMostGain, usual_ / std::max(loudness_of(plan, numbers), 1e-30));
    scale(numbers, now.gain);
  }
  filters_->hand_over(job_.table, job_.mic, now.way, from);
  heard_[at(job_.mic)].put(now);
  Wish& wish = wish_[at(job_.mic)];
  wish.rough = false;
  if (job_.best) wish.best = false;
}

/// All in one go, as if a hand had asked and there were one helper; what was asked for before is overtaken.
/// The helpers that have left may have done so in the middle of a table. That one is given up: the builder is
/// needed here, and whoever came back to finish it would write into the table of this one. Its wish stays.
bool MicPlacer::make(int mic, const MicSetting& s, std::int64_t from, std::byte* scratch) noexcept {
  if (!usable(mic, s)) return false;
  if (Turn(turn_.load(std::memory_order_acquire)).phase < Turn::kIdle) {
    filters_->give_back(job_.table);
    step_back();
  }
  job_ = {mic, filters_->borrow(), s, true};
  if (job_.table == MicFilters::kNone) return false;
  builder_->build(request(job_), {filters_->numbers(job_.table), builder_->plan().numbers()}, scratch);
  wish_[at(mic)] = {s, true, false, true};  // hand_over() marks it as done
  hand_over(from);
  return true;
}

}  // namespace bdsm::output
