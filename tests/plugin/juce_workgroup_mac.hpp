#pragma once
// -- Tests / JUCE workgroup, macOS: a workgroup of a test's own, as JUCE delivers a host's ------------------
// OBJECT:    juce_workgroup's declaration; the definition and the reason for a file of its own are in
//            juce_workgroup_mac.cpp.
// INVARIANT: macOS only; no Objective-C type in it, so any test can include it.
// ENFORCED:  static (it compiles as C++ and as Objective-C++).
// SEE:       juce_workgroup_mac.cpp; test_plugin_pool.cpp (its user).

#include <juce_audio_basics/juce_audio_basics.h>

namespace bdsm::plugin::test {

/// `workgroup`, an os_workgroup_t or os_workgroup_interval_t, in the form in which JUCE hands a plug-in the
/// host's: with a reference of its own.
[[nodiscard]] juce::AudioWorkgroup juce_workgroup(void* workgroup);

}  // namespace bdsm::plugin::test
