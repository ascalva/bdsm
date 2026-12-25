// -- Tests / T21's frozen reference: its own side ----------------------------------------------------------
// OBJECT:    frozen::Run (frozen_api.hpp) over the frozen code: a scene of the frozen library in the frozen
//            driver's ReferenceStepper, its records filled by the frozen recorder.
// INVARIANT: every header this file includes but its own API's is a frozen one; it computes nothing itself:
//            the samples are Scene::step's, the words the recorder's.
// ENFORCED:  structural (this target's include paths hold no other core than the frozen one, and its sources
//            are built with the engine's namespace renamed: the two checks below); test: test_t21_frozen.cpp.
// SEE:       frozen_api.hpp; tests/reference/CMakeLists.txt; tests/reference/tests/cpp/t21/driver.hpp.
//
// This file is not frozen: when the code is frozen again and its driver has changed, this is what follows it.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "frozen_api.hpp"
#include "t21/driver.hpp"
#include "t21/scenes.hpp"

#ifndef bdsm
#error "the frozen code must be built with the engine's namespace renamed (tests/reference/CMakeLists.txt)"
#endif
#ifdef BDSM_TODAYS_CORE_IN_REACH
#error "today's core/include is on the frozen code's include path (tests/reference/CMakeLists.txt)"
#endif

namespace frozen {
namespace {

namespace t21 = bdsm_frozen::t21;

/// The names of records.hpp's Part.
const char* name_of_part(t21::Part p) {
  return p == t21::Part::state ? "state" : p == t21::Part::shown ? "shown" : "trailing";
}

/// A layout in the API's terms.
std::vector<Quantity> quantities_of(const t21::Layout& l) {
  std::vector<Quantity> out;
  out.reserve(l.quantities.size());
  for (const t21::Quantity& q : l.quantities)
    out.push_back({q.name, t21::word_name(q.word), name_of_part(q.part), q.count});
  return out;
}

/// One scene in one precision.
template <class T>
class SceneRun final : public Run {
 public:
  /// `scene` is built.
  explicit SceneRun(std::unique_ptr<t21::Scene<T>> scene)
      : stepper_(std::move(scene)),
        recorder_(stepper_.scene().parts()),
        buffer_(recorder_.slot_words()),
        observer_(recorder_, buffer_),
        state_(recorder_.slot_words(), 0) {}

  [[nodiscard]] const char* error() const noexcept { return stepper_.error(); }

  [[nodiscard]] std::int64_t samples() const noexcept override { return stepper_.scene().samples(); }
  [[nodiscard]] std::vector<Event> events() const override {
    std::vector<Event> out;
    for (const t21::Event& e : stepper_.scene().events())
      out.push_back({e.sample, t21::event_name(e.kind), e.a, e.b, e.value});
    return out;
  }
  [[nodiscard]] std::vector<Quantity> begin_layout() const override {
    return quantities_of(recorder_.begin_layout());
  }
  [[nodiscard]] std::vector<Quantity> end_layout(bool audited) const override {
    return quantities_of(recorder_.end_layout(audited));
  }

  [[nodiscard]] std::int64_t position() const noexcept override { return stepper_.position(); }
  [[nodiscard]] int max_job() const noexcept override { return stepper_.max_job(); }
  [[nodiscard]] bool step(int n, bool audit) noexcept override {
    stepped_ = 0;
    observer_.start(stepper_.position(), n);
    if (!stepper_.step_block(n, audit, observer_) || !observer_.complete()) return false;
    for (int i = 0; i < n; ++i) {
      const std::span<const std::uint64_t> slot = std::as_const(buffer_).slot(i);
      // Empty past the buffer's end: step_block() has refused such a job, which GCC cannot know.
      if (slot.empty() || (slot[1] & t21::kSlotBad) != 0) return false;
    }
    stepped_ = n;
    audited_ = audit;
    return true;
  }
  [[nodiscard]] std::span<const std::uint64_t> begin_words(int i) const noexcept override {
    if (i < 0 || i >= stepped_ || !audited_) return {};
    return std::as_const(buffer_).slot(i).subspan(t21::kSlotHeader, recorder_.begin_layout().words);
  }
  [[nodiscard]] std::span<const std::uint64_t> end_words(int i) const noexcept override {
    if (i < 0 || i >= stepped_) return {};
    return std::as_const(buffer_).slot(i).subspan(t21::kSlotHeader + recorder_.begin_layout().words,
                                                  recorder_.end_layout(audited_).words);
  }
  [[nodiscard]] std::span<const std::uint64_t> state_words() noexcept override {
    recorder_.fill_begin(state_, stepper_.position(), false);
    recorder_.fill_end(state_, stepper_.position(), false);
    if ((state_[1] & t21::kSlotBad) != 0) return {};
    return std::span<const std::uint64_t>(state_).subspan(t21::kSlotHeader + recorder_.begin_layout().words,
                                                          recorder_.end_layout(false).words);
  }
  [[nodiscard]] Counts counts() const noexcept override { return {stepper_.taken().n, stepper_.refused().n}; }

 private:
  t21::ReferenceStepper<T> stepper_;    // the scene and the serial step
  t21::Recorder<T> recorder_;           // the records' layouts and fills
  t21::LockstepBuffer buffer_;          // the last job's records
  t21::RecordingObserver<T> observer_;  // which this fills
  std::vector<std::uint64_t> state_;    // state_words()'s slot
  int stepped_ = 0;                     // the last job's samples
  bool audited_ = false;                // and whether they were audited
};

template <class T>
std::unique_ptr<Run> open_as(const std::string& name, t21::Length length, std::uint64_t seed) {
  for (const t21::SceneEntry<T>& e : t21::library<T>()) {
    if (name != e.name) continue;
    std::unique_ptr<t21::Scene<T>> scene = e.build(length, seed);
    if (scene == nullptr) return nullptr;
    auto run = std::make_unique<SceneRun<T>>(std::move(scene));
    if (run->error() != nullptr) return nullptr;
    return run;
  }
  return nullptr;
}

}  // namespace

std::vector<std::string> scenes() {
  std::vector<std::string> out;
  for (const t21::SceneEntry<double>& e : t21::library<double>()) out.emplace_back(e.name);
  return out;
}

std::vector<std::string> kinds() {
  std::vector<std::string> out;
  for (int k = 0; k < t21::kEventKinds; ++k)
    out.emplace_back(t21::event_name(static_cast<t21::EventKind>(k)));
  return out;
}

std::unique_ptr<Run> open(const std::string& name, const std::string& length, std::uint64_t seed,
                          bool single_precision) {
  t21::Length l{};
  if (!t21::parse_length(length, l)) return nullptr;
  return single_precision ? open_as<float>(name, l, seed) : open_as<double>(name, l, seed);
}

}  // namespace frozen
