#pragma once
// -- Tests / T21's frozen reference: the live side ---------------------------------------------------------
// OBJECT:    FrozenReference, the frozen code's step (tests/reference) as the reference of a T21 run: a
//            driver.hpp Reference whose records come from a frozen::Run.
// INVARIANT: a quantity of the frozen records is compared with today's of the same name, kind, part and
//            length, or the run does not start, unless the test's Rename leaves it out; a quantity that
//            today's code has more is never compared; the report names what was not; no word is changed on
//            its way.
// ENFORCED:  test: test_t21_frozen.cpp (every scene without a difference; a change of one bit found at its
//            sample and place; records that do not meet refused, by name).
// SEE:       frozen_api.hpp (what the frozen code tells); driver.hpp (the run); ADR-0003 7.3 (why there is a
//            reference that does not change: its ReferenceCluster); scripts/freeze_reference.py.
//
// How the two meet. The frozen code records the same scene with its own recorder, so each side says what its
// words are, by name: "cluster0.string3.bank.q", 40 words. open() looks every frozen name up among today's
// and notes where its words go. Then a sample's record is a copy or two: words that are neighbours on both
// sides go together.
//
// Why by name. The live code moves on: a step that remembers more has more to record. Its new quantities have
// no frozen twin and are left out, while everything the reference knows must still be there, under its name.
// A quantity that is renamed, dropped or cut otherwise needs a word from its author: Rename below, or a new
// freeze.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "t21/driver.hpp"
#include "t21/frozen_api.hpp"

namespace bdsm::t21 {

/// The name that a quantity of the frozen records has today; empty: it is not compared.
using Rename = std::function<std::string(const std::string&)>;

/// One scene of the frozen library as a run's reference.
template <class T>
class FrozenReference final : public Reference<T> {
 public:
  FrozenReference(const std::string& scene, Length length, std::uint64_t seed, Rename rename = {})
      : length_(length),
        rename_(std::move(rename)),
        run_(frozen::open(scene, length_name(length), seed, std::is_same_v<T, float>)) {
    if (run_ == nullptr) {
      error_ = "the frozen library does not have this scene, or could not build it (freeze again?)";
      return;
    }
    for (const std::string& name : frozen::kinds()) kinds_.push_back(kind_of(name));
    for (const frozen::Event& e : run_->events()) {
      const int kind = kind_of(e.kind);
      if (kind < 0) error_ = "the frozen schedule has an event that this tree does not know";
      events_.push_back({e.sample, static_cast<EventKind>(std::max(kind, 0)), e.a, e.b, e.value});
    }
  }

  [[nodiscard]] const char* error() const noexcept override { return error_; }
  [[nodiscard]] Length length() const noexcept override { return length_; }
  [[nodiscard]] std::int64_t samples() const noexcept override { return run_->samples(); }
  [[nodiscard]] std::span<const Event> events() const noexcept override { return events_; }
  [[nodiscard]] std::int64_t position() const noexcept override { return run_->position(); }
  [[nodiscard]] int max_job() const noexcept override { return run_->max_job(); }

  [[nodiscard]] std::string open(const RecordLayouts& candidate, LockstepBuffer& records) override {
    records_ = &records;
    layouts_ = Common(candidate);
    std::string apart = begin_.meet(run_->begin_layout(), layouts_.begin(), rename_);
    if (apart.empty()) apart = plain_.meet(run_->end_layout(false), layouts_.end(false), rename_);
    if (apart.empty()) apart = audited_.meet(run_->end_layout(true), layouts_.end(true), rename_);
    return apart;
  }
  [[nodiscard]] const RecordLayouts& layouts() const noexcept override { return layouts_; }

  [[nodiscard]] bool step(int n, bool audit) noexcept override {
    const std::int64_t first = run_->position();
    if (!run_->step(n, audit)) return false;
    const std::size_t begin_words = layouts_.begin_layout().words;
    for (int i = 0; i < n; ++i) {
      const std::span<std::uint64_t> slot = records_->slot(i);
      if (slot.empty()) return false;  // past the buffer's end: run_ has refused such a job, unknown to GCC
      slot[0] = static_cast<std::uint64_t>(first + i);
      slot[1] = kSlotBegun | kSlotEnded | (audit ? kSlotAudited : 0);
      if (audit) begin_.copy(run_->begin_words(i), slot.subspan(kSlotHeader));
      (audit ? audited_ : plain_).copy(run_->end_words(i), slot.subspan(kSlotHeader + begin_words));
    }
    const frozen::Counts c = run_->counts();
    for (std::size_t k = 0; k < kinds_.size(); ++k) {
      if (kinds_[k] < 0) continue;
      taken_.n[kinds_[k]] = c.taken[k];
      refused_.n[kinds_[k]] = c.refused[k];
    }
    return true;
  }
  [[nodiscard]] bool hash_final(std::span<std::uint64_t> out) noexcept override {
    const std::span<const std::uint64_t> words = run_->state_words();
    return !words.empty() && plain_.hash(words, layouts_.final_layout(), out);
  }
  [[nodiscard]] const EventCounts& taken() const noexcept override { return taken_; }
  [[nodiscard]] const EventCounts& refused() const noexcept override { return refused_; }

 private:
  /// The candidate's layouts, whose quantities open() marks.
  struct Common : RecordLayouts {
    Common() = default;
    explicit Common(const RecordLayouts& candidate) : RecordLayouts(candidate) {}
    Layout& begin() noexcept { return begin_; }
    Layout& end(bool audited) noexcept { return audited ? audited_ : plain_; }
  };

  /// Where the words of one frozen layout go in today's.
  class Places {
   public:
    /// Finds every frozen quantity among today's (the overview) and marks those of `today` that have no
    /// frozen twin. Empty, or the first that does not meet, named.
    std::string meet(const std::vector<frozen::Quantity>& frozen_ones, Layout& today, const Rename& rename) {
      std::unordered_map<std::string, std::size_t> named;
      for (std::size_t q = 0; q < today.quantities.size(); ++q) {
        named.emplace(today.quantities[q].name, q);
        today.quantities[q].compared = false;
      }
      std::size_t from = 0;
      for (const frozen::Quantity& f : frozen_ones) {
        const std::size_t offset = from;
        from += f.count;
        const std::string name = rename ? rename(f.name) : f.name;
        if (name.empty()) continue;
        const auto found = named.find(name);
        if (found == named.end()) return "this tree does not record the reference's " + name;
        Quantity& q = today.quantities[found->second];
        if (q.compared) return "two quantities of the reference are called " + name;
        if (f.word != word_name(q.word) || f.count != q.count || f.part != part_name(q.part))
          return name + " is " + shape(f.count, f.word, f.part) + " in the reference and " +
                 shape(q.count, word_name(q.word), part_name(q.part)) + " in this tree";
        q.compared = true;
        twins_.push_back({offset, found->second, q.count});
        // Neighbours on both sides are copied in one.
        if (!copies_.empty() && copies_.back().from + copies_.back().count == offset &&
            copies_.back().to + copies_.back().count == q.offset)
          copies_.back().count += q.count;
        else
          copies_.push_back({offset, q.offset, q.count});
      }
      return {};
    }
    void copy(std::span<const std::uint64_t> from, std::span<std::uint64_t> to) const noexcept {
      for (const Copy& c : copies_)
        if (c.count != 0)
          std::memcpy(to.data() + c.to, from.data() + c.from, c.count * sizeof(std::uint64_t));
    }
    /// The hashes of frozen words as records.hpp's HashSink gives them, at the places of today's quantities.
    bool hash(std::span<const std::uint64_t> from, const Layout& today,
              std::span<std::uint64_t> out) const noexcept {
      if (out.size() < 2 * today.quantities.size()) return false;
      for (const Twin& t : twins_) {
        QuantityHash h(t.count);
        for (const std::uint64_t bits : from.subspan(t.from, t.count))
          h.add(today.quantities[t.q].word, bits);
        out[2 * t.q] = h.nan1;
        out[2 * t.q + 1] = h.raw;
      }
      return true;
    }

   private:
    /// `count` words, from the frozen record's word `from` to today's word `to`.
    struct Copy {
      std::size_t from, to, count;
    };
    /// A frozen quantity's words, and the index of today's quantity.
    struct Twin {
      std::size_t from, q, count;
    };
    static std::string shape(std::size_t count, const std::string& word, const std::string& part) {
      return std::to_string(count) + " words " + word + " (" + part + ")";
    }
    std::vector<Copy> copies_;
    std::vector<Twin> twins_;
  };

  /// The kind of event with this name in today's EventKind, or -1.
  static int kind_of(const std::string& name) {
    for (int k = 0; k < kEventKinds; ++k)
      if (name == event_name(static_cast<EventKind>(k))) return k;
    return -1;
  }

  Length length_;
  Rename rename_;
  std::unique_ptr<frozen::Run> run_;  // the scene, stepped by the frozen code
  const char* error_ = nullptr;
  std::vector<int> kinds_;             // today's kind for each of the frozen ones
  std::vector<Event> events_;          // the frozen schedule in today's kinds
  EventCounts taken_, refused_;        // after the last job
  Common layouts_;                     // today's, marked
  Places begin_, plain_, audited_;     // where the frozen words go in them
  LockstepBuffer* records_ = nullptr;  // the run's
};

}  // namespace bdsm::t21
