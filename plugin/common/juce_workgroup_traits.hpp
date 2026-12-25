#pragma once
// -- Plugin / JUCE workgroup traits: the host's workgroups as JUCE delivers them, for the pool's ring ------
// OBJECT:    JuceGroupTraits, the calls a pools::WorkgroupRing makes on a juce::AudioWorkgroup; and
//            PluginGroups, the workgroups of a plug-in instance's workers: Membership over those traits on
//            macOS, NoGroups elsewhere.
// INVARIANT: null, same and store, on the audio thread, free nothing (store takes a reference); join and
//            leave act on the thread that calls them; clear, off the audio thread, is the only call that may
//            free.
// ENFORCED:  static: pools::GroupTraits (the static_assert below); test: tests/plugin/test_plugin_pool.cpp
//            (these calls on real workgroups, and one delivered through the processor); RealtimeSanitizer
//            over it on macOS (scripts/ci_local.sh plugins-rtsan).
// SEE:       workgroup_ring.hpp (the ring, its slots and who may free one); membership.hpp (which workgroup a
//            worker is in); ADR-0003 5.6 (the AU's and the Standalone's workgroups).
//
// JUCE hands a plug-in the host's workgroup in audioWorkgroupContextChanged(), as a juce::AudioWorkgroup: a
// counted reference without the raw handle. The ring keeps copies of it, and the workers join through it,
// each with a juce::WorkgroupToken of its own.
//
// What JUCE does not tell. Its join() reports nothing, and the token looks engaged whether the join worked or
// not. So join() here answers 0 always: the ring's count of failed joins stays 0 whatever happens, and a
// worker that the system refused counts as one in the host's workgroup. A refusal costs that worker its place
// beside the host's thread until the next workgroup comes, and nothing more: JUCE's token leaves only what it
// got into. The likely reason is a workgroup the host has cancelled, its device gone; it then delivers the
// next one. A thread that is not real time is no reason: macOS 15 and 27 let any thread join (ADR-0003 5.2's
// P6 note). The pool still lets in only workers whose class call succeeded (membership.hpp).

#include "worker_pool.hpp"

#if defined(__APPLE__)

#include <juce_audio_basics/juce_audio_basics.h>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/workgroup_ring.hpp"

namespace bdsm::plugin {

/// The ring's calls on JUCE's workgroups (workgroup_ring.hpp's GroupTraits).
struct JuceGroupTraits {
  using Group = juce::AudioWorkgroup;   ///< what the host delivers; without a workgroup it tests false
  using Stored = juce::AudioWorkgroup;  ///< a slot's copy: a reference of its own, kept in place (no heap)
  using Token = juce::WorkgroupToken;   ///< a worker's membership; reset on the worker's own thread

  // JUCE's calls carry no annotation that says they do not block, so they need the marks (escape.hpp, their
  // second use). RealtimeSanitizer stays on in all of them.
  BDSM_POOLS_ESCAPE_BEGIN
  /// No workgroup.
  [[nodiscard]] static bool null(const Group& g) noexcept BDSM_NONBLOCKING { return !static_cast<bool>(g); }
  /// The slot holds this workgroup.
  [[nodiscard]] static bool same(const Stored& s, const Group& g) noexcept BDSM_NONBLOCKING { return s == g; }
  /// Into an empty slot: one more reference to `g`.
  static void store(Stored& slot, const Group& g) noexcept BDSM_NONBLOCKING { slot = g; }
  /// The calling thread joins. Always 0: JUCE does not say (the overview).
  [[nodiscard]] static int join(const Stored& g, Token& token) noexcept BDSM_NONBLOCKING {
    g.join(token);
    return 0;
  }
  /// The calling thread leaves the workgroup `token` is for.
  static void leave(const Stored& /*g*/, Token& token) noexcept BDSM_NONBLOCKING { token.reset(); }
  BDSM_POOLS_ESCAPE_END

  /// Drops the slot's reference; the last one frees the workgroup. Off the audio thread.
  static void clear(Stored& slot) noexcept { slot = juce::AudioWorkgroup{}; }
  /// At a prepare: store()'s first reference made ready. JUCE's workgroups are libdispatch's.
  static void warm() noexcept { pools::OsGroupTraits::warm(); }
};
static_assert(pools::GroupTraits<JuceGroupTraits>);

/// The workgroups of an instance's workers.
using PluginGroups = pools::Membership<JuceGroupTraits>;

}  // namespace bdsm::plugin

#else

namespace bdsm::plugin {
using PluginGroups = NoGroups;  ///< no workgroups here
}  // namespace bdsm::plugin

#endif
