#pragma once
// -- Tests / T21's frozen reference: how today's code and the frozen code speak ----------------------------
// OBJECT:    frozen::Run, one T21 scene stepped serially by the frozen code (tests/reference), and what it
//            tells: the scene's schedule, its records' layouts, every sample's records as 64-bit words.
// INVARIANT: only the standard library's types and the ones below cross between the two codes, and enums
//            cross by name: the frozen code is another namespace's with other types of the same names, and
//            an enum may gain a value in the live code alone; step() and what reads its records allocate
//            nothing.
// ENFORCED:  structural (this header names no type of the engine's, and the frozen code is built with the
//            engine's namespace renamed: the two could not be mixed up); test: test_t21_frozen.cpp.
// SEE:       frozen_run.cpp (the frozen side); frozen.hpp (the live side); records.hpp (what the words
//            are); tests/reference/CMakeLists.txt (the renaming); scripts/freeze_reference.py.
//
// This header is compiled twice, once on each side, and must read the same on both. So it cannot use the
// engine's namespace, whose name means another one there.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace frozen {

/// One quantity of a record: `count` words of one kind, which follow the quantity before it. `word` and
/// `part` are the names of records.hpp's Word and Part.
struct Quantity {
  std::string name;
  std::string word;
  std::string part;
  std::size_t count = 0;
};

/// One event of the scene's schedule, before the step of sample `sample`. `kind` is event_name()'s name.
struct Event {
  std::int64_t sample = 0;
  std::string kind;
  int a = 0;
  int b = 0;
  double value = 0.0;
};

/// The events taken and refused so far, by the index of their kind in kinds().
struct Counts {
  std::span<const std::int64_t> taken;
  std::span<const std::int64_t> refused;
};

/// A scene stepped by the frozen code, sample by sample (the serial step), and its records.
class Run {
 public:
  Run() = default;
  Run(const Run&) = delete;
  Run& operator=(const Run&) = delete;
  virtual ~Run() = default;

  /// The scene's samples and its schedule, in the order they apply.
  [[nodiscard]] virtual std::int64_t samples() const noexcept = 0;
  [[nodiscard]] virtual std::vector<Event> events() const = 0;
  /// The records' quantities in their order: the energies before an audited sample's step, and the states
  /// after a plain or an audited one's.
  [[nodiscard]] virtual std::vector<Quantity> begin_layout() const = 0;
  [[nodiscard]] virtual std::vector<Quantity> end_layout(bool audited) const = 0;

  /// The next sample, and the longest job from it: to the next control tick, at most 32 samples.
  [[nodiscard]] virtual std::int64_t position() const noexcept = 0;
  [[nodiscard]] virtual int max_job() const noexcept = 0;
  /// Steps n samples (1 to max_job()) from position(), all audited or all plain, and keeps their records
  /// until the next call. False, and nothing to read, if n is outside that or a record did not fit its
  /// layout.
  [[nodiscard]] virtual bool step(int n, bool audit) noexcept = 0;
  /// The records of sample i of the last job, laid out by begin_layout() (audited samples only) and
  /// end_layout().
  [[nodiscard]] virtual std::span<const std::uint64_t> begin_words(int i) const noexcept = 0;
  [[nodiscard]] virtual std::span<const std::uint64_t> end_words(int i) const noexcept = 0;
  /// The states as they stand now, laid out by end_layout(false): of the call's own store, to the next call.
  /// Empty if they did not fit their layout.
  [[nodiscard]] virtual std::span<const std::uint64_t> state_words() noexcept = 0;
  [[nodiscard]] virtual Counts counts() const noexcept = 0;
};

/// The scenes the frozen library has, by name, and the kinds of its events.
[[nodiscard]] std::vector<std::string> scenes();
[[nodiscard]] std::vector<std::string> kinds();

/// Scene `name` at a length ("quick", "tsan" or "full") and a seed, in float or in double; nullptr if the
/// frozen library has no such scene or length, or could not build it.
[[nodiscard]] std::unique_ptr<Run> open(const std::string& name, const std::string& length,
                                        std::uint64_t seed, bool single_precision);

}  // namespace frozen
