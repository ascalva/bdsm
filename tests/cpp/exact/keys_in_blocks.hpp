#pragma once
// -- Tests / Struck keys in blocks among exact neighbours: a candidate for the gate --------------------------
// OBJECT:    KeyInBlocks<B>, one key of an engine's piano that goes in blocks of B samples, by itself or in the
//            spine as its hammer comes and goes, in the place of the exact step's own computation of it (a
//            Deputy); and KeysInBlocks<B>, the exact step with every struck key replaced so: what the gate
//            then finds is the error of these keys alone.
// INVARIANT: the key takes its numbers and its state from the engine's plan and cluster and shares nothing
//            else with either; board, bridge and all other strings are the exact step's, in 32 digits.
// ENFORCED:  by construction; a call that a key in blocks cannot follow (a damper that falls inside a block, a
//            run that ends inside one) makes ok() false, and the gate fails.
// SEE:       gate.hpp (Candidate, and the rule); exact_step.hpp (Deputy); junctions/block_key.hpp (what is
//            judged); junctions/cluster_blocks.hpp (who does the same for the whole piano).
//
// One key's life, as whoever owns the strings of a piano in blocks has to arrange it:
//
//   calm    each string in blocks of its own: BlockDampedString if it has a damper, lifted or not, else
//           BlockString. Its pushes: the head's, and its answers to the row's moves
//   struck  at any sample s: the key takes the strings' states, which stand at the block's start, goes through
//           the samples 0 to s - 1 again (BlockKey::enter, catch_up), and its hammer flies
//   caught  the hammer has fallen back by the catch distance: it stops, and at the block's end the strings are
//           calm again
//
// A block is an engine's control tick or a part of one, so a run has to begin on a tick (the scenes' lead): the
// engine's dampers move there and nowhere else, but for the one that a blow lifts.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/exact_step.hpp"
#include "exact/gate.hpp"

namespace bdsmtest::exact {

/// One key in blocks (the overview).
template <int B>
class KeyInBlocks final : public Deputy {
 public:
  /// Takes island `who` of the cluster `c` over, between two steps. catch_m: how far the hammer falls back
  /// before it is caught [m].
  KeyInBlocks(const bdsm::Cluster<double>& c, const typename CoupledStep<dd>::IslandId& who, double catch_m)
      : catch_m_(catch_m) {
    const bdsm::Cluster<double>& home = who.group < 0 ? c : *c.substep_group(who.group).fast();
    const double T = 1.0 / c.fs();
    // 1. The strings, each in a table of its own, and their ends.
    typename bdsm::BlockKey<B>::Size size;
    size.felts = static_cast<int>(who.felts.size());
    size.steps = who.group < 0 ? 1 : c.substep_group(who.group).substeps();
    const std::vector<double> strengths = CoupledStep<dd>::damper_strengths(c);
    strings_.reserve(who.strings.size());  // the key follows their moves: they must stay where they are
    for (std::size_t s = 0; s < who.strings.size(); ++s) {
      const auto& slot = (c.*reveal(ClusterStrings{}))[at(who.strings[s])];
      One& one = strings_.emplace_back();
      one.from = slot.s;
      one.end_place = slot.bd->u_b;
      one.end_speed = slot.bd->v_b;
      one.strength = one.next = strengths[at(who.strings[s])];
      size.partials[s] = slot.s->bank().modes();
      size.points = slot.s->dashpot_points();
      ok_ = ok_ && one.build(size.partials[s], size.steps, size.points, T);
      if (!ok_) return;
      const double held =
          slot.sub < 0 ? 0.0 : one.end_speed - c.substep_group(slot.sub).string(slot.sub_str).vhat;
      one.calm().load_state(*slot.s, held);
    }
    // 2. The key: its felts' rows as the cluster has them, each string on a row of its own.
    std::vector<typename bdsm::BlockKey<B>::template Unison<double>> unison(who.felts.size());
    std::vector<double> compressions;
    const bdsm::ModalBank<double>* hammer = nullptr;
    int port = 0, first = 0;
    bdsm::ContactLaw law;
    for (std::size_t f = 0; f < unison.size(); ++f) {
      const auto& slot = (home.*reveal(ClusterContacts{}))[at(who.felts[f].contact)];
      std::size_t t = 0;
      for (int i = 0; i < slot.count; ++i) {
        const auto& term = (home.*reveal(ClusterTerms{}))[at(slot.first + i)];
        const auto& p = (home.*reveal(ClusterPorts{}))[at(term.port)];
        if (p.kind == 0) {
          hammer = (home.*reveal(ClusterBanks{}))[at(p.owner)];
          ok_ = ok_ && term.coeff == 1.0 && hammer->weight(p.port, 0) == 1.0;
          continue;
        }
        const std::size_t s = 2 * f + t;
        ok_ = ok_ && s < strings_.size() &&
              (home.*reveal(ClusterStrings{}))[at(p.owner)].s == strings_[s].from;
        if (!ok_) return;
        unison[f].string[t] = strings_[s].from;
        unison[f].row[t] = static_cast<int>(s);
        unison[f].share[t++] = term.coeff;
        port = p.port;
      }
      law = slot.law;
      const bool away = slot.d < CoupledStep<dd>::kReach;
      if (away) first = static_cast<int>(f) + 1;
      compressions.push_back(away ? slot.d + CoupledStep<dd>::kAway : slot.d);
    }
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::BlockKey<B>::required_bytes(size));
    ok_ = ok_ && hammer != nullptr && key_.init(*arena_, size) == bdsm::Status::ok &&
          key_.build(std::span<const typename bdsm::BlockKey<B>::template Unison<double>>(unison), port, law,
                     hammer->y0(0), T) == bdsm::Status::ok;
    if (!ok_) return;
    for (std::size_t s = 0; s < strings_.size(); ++s)
      key_.follow(static_cast<int>(s), strings_[s].moves.data());
    // 3. The felts' gaps: such that the strings' places give the compressions that the engine has now.
    copy_states();
    for (std::size_t f = 0; f < unison.size(); ++f) {
      gaps_.push_back(compressions[f]);
      for (std::size_t t = 0; t < 2; ++t)
        gaps_[f] -= unison[f].share[t] *
                    key_.string(static_cast<int>(f), static_cast<int>(t)).place(strings_[2 * f + t].end_place);
    }
    // 4. A hammer in flight goes on.
    if (first == key_.felts()) return;
    enter();
    key_.fly(hammer->velocity(0), compressions.data(), first);
  }

  /// Everything that was asked for could be followed.
  [[nodiscard]] bool ok() const { return ok_; }
  [[nodiscard]] const bdsm::BlockKey<B>& key() const { return key_; }

  void run(std::span<double> pulls, std::span<double> forces) override {
    open();
    if (live_) {
      key_.template before<false>(sample_);
      for (std::size_t s = 0; s < pulls.size(); ++s) pulls[s] = key_.push(static_cast<int>(s), sample_);
      for (std::size_t f = 0; f < forces.size(); ++f) forces[f] = key_.force(static_cast<int>(f));
      return;
    }
    for (double& f : forces) f = 0.0;
    for (std::size_t s = 0; s < pulls.size(); ++s) {
      const One& one = strings_[s];
      ok_ = ok_ && one.next == one.strength;  // a calm string's damper moves at a block's edge only
      pulls[s] = one.pushes[at(sample_)] +
                 bdsm::block_answer(one.answers().data(), one.moves.data(), sample_);
    }
  }
  void moved(std::span<const double> moves) override {
    for (std::size_t s = 0; s < strings_.size(); ++s) {
      One& one = strings_[s];
      one.moves[at(sample_)] = moves[s];
      one.end_place += (one.end_speed + 0.5 * moves[s]) * one.from->bank().step() * key_steps();
      one.end_speed += moves[s];
    }
    if (live_) {
      key_.after(sample_);
      if (key_.clear(catch_m_)) (void)key_.stop();
    }
    if (++sample_ == B) close();
  }
  void set_dampers(std::span<const double> strengths) override {
    for (std::size_t s = 0; s < strings_.size(); ++s) {
      strings_[s].next = strengths[s];
      if (live_) set_on_key(s, strengths[s]);
      if (live_ || !open_) strings_[s].take_strength();
    }
  }
  void strike(const Throw& t) override {
    if (!live_) enter();
    // The blow has lifted the damper: from this sample on.
    for (std::size_t s = 0; s < strings_.size(); ++s) {
      set_on_key(s, strings_[s].next);
      strings_[s].take_strength();
    }
    key_.strike(t.speed_mps, t.first);
    ok_ = ok_ && key_.set_felt(t.law);
  }
  [[nodiscard]] std::array<double, 2> partial(int i, int n) const override {
    if (open_) return {std::nan(""), std::nan("")};  // inside a block nobody knows it
    const bdsm::BlockPartials& s =
        live_ ? static_cast<const bdsm::BlockPartials&>(key_.string(i / 2, i % 2)) : strings_[at(i)].calm();
    return {s.position(n), s.velocity(n)};
  }
  [[nodiscard]] double hammer() const override { return key_.speed(); }

 private:
  /// One string in blocks of its own, for as long as no hammer is near.
  struct One {
    const bdsm::CBString<double>* from = nullptr;
    std::unique_ptr<bdsm::HeapArena> arena;
    std::unique_ptr<bdsm::BlockString<B>> free;          ///< without a damper
    std::unique_ptr<bdsm::BlockDampedString<B>> damped;  ///< or with one, lifted or not
    double strength = 0.0, next = 0.0;                   ///< the damper's, and that of the next sample
    double end_place = 0.0, end_speed = 0.0;             ///< of the string's end, now
    double start_place = 0.0, start_speed = 0.0;         ///< and at the block's start
    std::array<double, B> pushes{}, moves{};             ///< the head's pushes; the end's moves

    bool build(int partials, int steps, int points, double T) {
      using bdsm::Status;
      if (points > 0) {
        arena = std::make_unique<bdsm::HeapArena>(
            bdsm::BlockDampedString<B>::required_bytes(partials, steps, points));
        damped = std::make_unique<bdsm::BlockDampedString<B>>();
        return damped->init(*arena, partials, steps, points) == Status::ok &&
               damped->build(*from, T, 1.0) == Status::ok && damped->set_strength(strength) == Status::ok;
      }
      arena = std::make_unique<bdsm::HeapArena>(bdsm::BlockString<B>::required_bytes(partials));
      free = std::make_unique<bdsm::BlockString<B>>();
      return free->init(*arena, partials) == Status::ok && free->build(*from, steps, T, 1.0) == Status::ok;
    }
    [[nodiscard]] bdsm::BlockPartials& calm() const {
      if (damped) return *damped;
      return *free;
    }
    [[nodiscard]] const std::array<double, B>& answers() const {
      return damped ? damped->answers() : free->answers();
    }
    void take_strength() {
      strength = next;
      if (damped) (void)damped->set_strength(strength);
    }
  };
  [[nodiscard]] double key_steps() const { return key_.string(0, 0).source().steps; }
  /// Per row, which is per string here, at the block's start if one is open and else now.
  [[nodiscard]] std::vector<double> places() const {
    std::vector<double> x;
    for (const One& s : strings_) x.push_back(open_ ? s.start_place : s.end_place);
    return x;
  }
  [[nodiscard]] std::vector<double> speeds() const {
    std::vector<double> x;
    for (const One& s : strings_) x.push_back(open_ ? s.start_speed : s.end_speed);
    return x;
  }
  void set_on_key(std::size_t s, double strength) {
    ok_ = ok_ && key_.set_strength(static_cast<int>(s / 2), static_cast<int>(s % 2), strength) ==
                     bdsm::Status::ok;
  }
  void copy_states() {
    for (std::size_t s = 0; s < strings_.size(); ++s) {
      key_.string(static_cast<int>(s / 2), static_cast<int>(s % 2)).copy_state(strings_[s].calm());
      set_on_key(s, strings_[s].strength);
      if (strings_[s].damped) strings_[s].damped->abandon();
    }
  }

  /// At a block's first sample: the heads.
  void open() {
    if (open_) return;
    open_ = true;
    for (One& s : strings_) {
      s.start_place = s.end_place, s.start_speed = s.end_speed;
      if (live_) continue;
      s.pushes.fill(0.0);
      if (s.damped)
        s.damped->head(s.end_speed, s.pushes.data());
      else
        s.free->head(s.pushes.data());
    }
    if (live_) key_.open(speeds().data());
  }
  /// Into the spine, wherever the block stands.
  void enter() {
    copy_states();
    key_.enter(places().data(), speeds().data(), gaps_.data());
    if (open_) key_.catch_up(sample_);
    if (!open_) {
      for (One& s : strings_) s.start_place = s.end_place, s.start_speed = s.end_speed;
      open_ = true;
    }
    live_ = true;
  }
  /// After a block's last sample: the tails. A key whose hammer has been caught is calm again.
  void close() {
    if (live_) {
      key_.close();
    } else {
      for (One& s : strings_) s.damped ? s.damped->tail(s.moves.data()) : s.free->tail(s.moves.data());
    }
    if (live_ && !key_.thrown()) {
      for (std::size_t s = 0; s < strings_.size(); ++s)
        strings_[s].calm().copy_state(key_.string(static_cast<int>(s / 2), static_cast<int>(s % 2)));
      live_ = false;
    }
    open_ = false;
    sample_ = 0;
  }

  double catch_m_ = 0.0;
  std::vector<One> strings_;  ///< in the island's order: unison string by unison string, two directions each
  std::unique_ptr<bdsm::HeapArena> arena_;
  bdsm::BlockKey<B> key_;
  std::vector<double> gaps_;  ///< BlockKey::enter's
  int sample_ = 0;            ///< the present block's next
  bool open_ = false;         ///< inside a block
  bool live_ = false;         ///< in the spine
  bool ok_ = true;
};

/// The exact step with every key that has a hammer in flight, or gets one in the run, in blocks of B samples.
template <int B>
class KeysInBlocks final : public Candidate {
 public:
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine, const std::vector<FeltId>& resting) override {
    for (const auto& k : keys_) misses_ += k->key().misses();
    keys_.clear();
    step_ = std::make_unique<CoupledStep<dd>>(take_over<dd>(engine, Order::as_listed, resting));
    if (!step_->refusal().empty()) return false;
    const auto islands = step_->islands();
    for (int i = 0; i < static_cast<int>(islands.size()); ++i) {
      if (islands[at(i)].felts.empty()) continue;
      // The default piano has one catch distance for all its keys.
      const double catch_m = engine.spec().keys[0].key.hammer.catch_distance_m;
      keys_.push_back(std::make_unique<KeyInBlocks<B>>(engine.cluster(), islands[at(i)], catch_m));
      if (!keys_.back()->ok()) return false;
      step_->hand_over(i, *keys_.back());
    }
    return true;
  }
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override { return follow(*step_, inputs, n); }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& /*truth*/) override {
    for (const auto& k : keys_)
      if (!k->ok()) return {};  // a state of another size: the gate fails
    step_->recall();
    return step_->state();
  }
  [[nodiscard]] std::uint64_t misses() const override {
    std::uint64_t all = misses_;
    for (const auto& k : keys_) all += k->key().misses();
    return all;
  }
  [[nodiscard]] const std::vector<std::unique_ptr<KeyInBlocks<B>>>& keys() const { return keys_; }

 private:
  std::unique_ptr<CoupledStep<dd>> step_;
  std::vector<std::unique_ptr<KeyInBlocks<B>>> keys_;
  std::uint64_t misses_ = 0;  ///< of the keys of earlier runs
};

}  // namespace bdsmtest::exact
