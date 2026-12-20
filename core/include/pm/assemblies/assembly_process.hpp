#pragma once
// -- Assemblies / process(): an assembly's per-sample work around its cluster's step, and its observer -----
// OBJECT:    what the assemblies' process() functions share (StringKey, BridgeKey, KeyChord): the
//            observer a caller may hand process() to see each sample's outputs in double, before their
//            cast to float (NoSampleObserver, the default, sees nothing), and the helpers that call it.
// INVARIANT: an observer changes no state of the assembly and no bit of its outputs: process() with an
//            observer writes the bits it writes without one, and a sample's output handed to the
//            observer is the double whose cast process() writes, to the bit.
// ENFORCED:  structural (an observer only reads: process() hands it its sample index, its Audit and
//            a view of doubles already computed; with NoSampleObserver every call compiles away); test:
//            test_assembly_process.cpp's "KeyChord: the observer sees each output in double, the bits
//            process() casts, and changes nothing" and its StringKey and BridgeKey twins.
// SEE:       key_chord.hpp (KeyChord::process), string_key.hpp (StringKey::process), bridge_key.hpp
//            (BridgeKey::process); the P3 plan, P3.3 ("the per-sample outputs in double", which T21's
//            records compare: tests/cpp/t21/records.hpp); ADR-0003 2.1 (Level 0: every output and
//            double intermediate bit for bit) and 2.4 item 9 (the float cast hides differences, so the
//            doubles are compared).
//
// An assembly (a piano key, a chord of keys) owns one cluster (junctions/cluster.hpp) and does its
// own work around each of the cluster's steps: before the step, with Audit, it takes the stored
// energy for its balance; after it, the hammers' catch (the backcheck), the outputs (a board
// velocity, the mics' pressure) and, with Audit, the balance E+ - E = outside work - dissipated. Its
// process(out, n) runs that loop n times. The work after the step is written as functions that
// process() calls, so that other callers can run the same work in the same order (the P3 plan,
// P3.3: the cluster's job hooks).
//
// Why an observer. process() writes its outputs as float. Level 0 compares every output and every
// double intermediate bit for bit (ADR-0003 2.1), and a cast to float hides most differences in the
// double it rounds: over 4,800 samples it hid every one (ADR-0003 2.4 item 9). So process() takes an
// optional observer, a template parameter, and hands it each sample's outputs in double, before the
// cast. The default, NoSampleObserver, does nothing, and its calls compile away: process() without an
// observer is the same code as before the observer existed. An observer's member functions must be
// nonblocking (PM_NONBLOCKING), since process() is.
//
// An observer's interface (NoSampleObserver shows it):
//
//   call                           when                                         sees
//   begin_sample(k, audited)       sample k of the call, before the cluster's   the state before
//                                  step (and after the energy an audited          the sample
//                                  sample's balance takes)
//   end_sample(k, audited, y)      after sample k's step, catch, outputs and     y: the sample's outputs
//                                  balance (and telemetry)                       in double, before the cast
//
// k counts the call's samples from 0 (out[k] is sample k's output); `audited` is process()'s Audit.
// What y holds is each assembly's: KeyChord's and StringKey's one output channel; BridgeKey's two
// channels, then the output path's double intermediates (BridgeKey::ObservedValue).
//
// Not here: the outputs themselves and their order (each assembly's file).

#include <span>
#include <type_traits>

#include "pm/config.hpp"

namespace pm {

// ===========================================================================================================
// The observer
// ===========================================================================================================

/// The default observer of an assembly's process(): it sees nothing, and process() skips every call
/// to it at compile time (observing). Its members show the interface an observer has (the file
/// comment); stateless.
struct NoSampleObserver {
  /// Before sample k's step: nothing.
  void begin_sample(int /*k*/, bool /*audited*/) noexcept PM_NONBLOCKING {}
  /// After sample k, with its outputs y in double before their cast: nothing.
  void end_sample(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept PM_NONBLOCKING {}
};

/// Whether process() hands obs anything: false for NoSampleObserver (at compile time) and for a null
/// pointer, else true. process() computes an output it does not write only when observed.
template <class Observer>
[[nodiscard]] constexpr bool observing(const Observer* obs) noexcept PM_NONBLOCKING {
  if constexpr (std::is_same_v<Observer, NoSampleObserver>) {
    return false;
  } else {
    return obs != nullptr;
  }
}

/// obs->begin_sample(k, audited), when observing(obs).
template <class Observer>
void observe_begin(Observer* obs, int k, bool audited) noexcept PM_NONBLOCKING {
  if (observing(obs)) obs->begin_sample(k, audited);
}

}  // namespace pm
